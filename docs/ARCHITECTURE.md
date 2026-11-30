# RetroTalk Architecture

## 1. 개요

RetroTalk는 하나의 TCP 서버와 여러 GTK4 클라이언트로 구성된다. 서버는 회원,
채팅방, 메시지, 파일 메타데이터를 SQLite에 저장하고, 클라이언트는 자체 프레임
프로토콜로 서버와 통신한다. 파일은 서버를 경유하여 업로드/다운로드되며,
다운로드 이어받기와 SHA-256 무결성 검증을 지원한다.

```text
+---------------------+          TCP           +----------------------+
| GTK4 Client         | <--------------------> | C Server             |
|  main/GTK thread    |                        |  main poll thread    |
|  connect thread     |                        |  per-client thread   |
|  reader thread      |                        |  download threads    |
|  upload thread      |                        |  admin console       |
+---------------------+                        +----------+-----------+
                                                          |
                                                     +----v-----+
                                                     | SQLite3  |
                                                     +----------+
```

---

## 2. 디렉터리와 모듈

### 공통 (`src/common`)

| 파일 | 역할 |
|---|---|
| `protocol.c` | 8바이트 프레임, NUL 필드, 파일 청크 직렬화/역직렬화 |
| `crypto.c` | SHA-256, PBKDF2-HMAC-SHA256, 랜덤 솔트, hex, 상수 시간 비교 |
| `util.c` | 문자열/시간/크기 포맷, 디렉터리 생성, 입력 검증, 파일명 sanitize |
| `log.c` | 타임스탬프/레벨/파일+stderr 로거 |

### 서버 (`src/server`)

| 파일 | 역할 |
|---|---|
| `main.c` | 설정 로드, 로그 초기화, 서버 실행/종료 |
| `config.c` | `server.conf` + CLI 파서 |
| `db.c` | SQLite 스키마와 모든 CRUD (mutex로 직렬화) |
| `server.c` | listen/accept, 클라이언트 수명주기, 브로드캐스트 |
| `session.c` | 프레임 디스패치, 회원/방/채팅/귓속말/넛지/읽음 |
| `files.c` | 업로드 상태, 다운로드 스레드, SHA-256 검증, resume |
| `bot.c` | RetroBot 명령 처리 |
| `admin.c` | 관리자 명령, 서버 콘솔 |

### 클라이언트 (`src/client`)

| 파일 | 역할 |
|---|---|
| `main.c` | GtkApplication 수명주기 |
| `net.c` | 접속/수신 스레드, thread-safe 송신 |
| `ui.c` | 화면 구성, 로그인/이벤트 디스패치, 테마 단축키 |
| `ui_chat.c` | 방/사용자 목록, 채팅 렌더링, 서버 프레임 처리 |
| `ui_files.c` | 업로드/다운로드, 전송 패널, 파일함, SHA-256 검증 |
| `ui_dialogs.c` | MOTD/프로필/방 생성/비밀번호/멤버/이모티콘 |
| `theme.c` | GTK CSS 로드, Win95/CRT/Amber 전환 |
| `settings.c` | `~/.config/retrotalk/client.ini` |
| `emoticons.c` | `:)` → ☺ 등 텍스트 이모티콘 확장 |

---

## 3. 서버 스레드 모델

### 메인 스레드

- `socket(AF_INET, SOCK_STREAM)`, `SO_REUSEADDR`, `bind`, `listen`
- `poll()`로 listen fd와 **wake pipe**를 감시
- SIGINT/SIGTERM 핸들러는 `running=0` 후 wake pipe에 1바이트 기록
- accept 후 클라이언트별 스레드 생성, `pthread_detach`
- 최대 접속자 수(`max_clients`) 초과 시 `ERROR` 후 close

### 클라이언트 세션 스레드

- `rt_recv_frame()`으로 프레임 단위 수신
- `SO_RCVTIMEO=5s`: 타임아웃마다 running/idle 확인
- 180초 idle 시 종료
- 로그인 전에는 REGISTER/LOGIN/PING/LOGOUT만 허용
- `send_lock`으로 한 클라이언트에 대한 프레임 경계를 보장

### 브로드캐스트

- 방 멤버 ID를 DB에서 조회
- 온라인 클라이언트를 찾아 `client_ref()`로 수명 보장
- `send_lock`으로 프레임 전송
- 클라이언트 제거는 `clients_lock`으로 보호하고 refcount로 안전하게 해제

### 다운로드 스레드

- `FILE_DOWNLOAD` 요청마다 1개의 detached thread
- `FILE_READY` → 64KB `FILE_CHUNK` × N → `FILE_DONE`
- `FILE_CANCEL`은 `downloads` 리스트의 atomic cancel 플래그를 설정
- 클라이언트 refcount를 잡고 종료 시 해제

### 관리자 콘솔

- `stdin`에서 한 줄씩 읽어 `rt_admin_execute()` 호출
- 서버를 `stdin=DEVNULL`로 실행하면 스레드는 즉시 종료

---

## 4. 클라이언트 스레드 모델

- **GTK 메인 스레드**: 모든 위젯 접근, 이벤트 처리, 파일 쓰기/해시 검증
- **접속 스레드**: `getaddrinfo`/`connect` 후 reader 스레드 시작, 로그인 프레임 전송
- **수신 스레드**: `rt_recv_frame()` → `g_idle_add()`로 메인 스레드에 이벤트 전달
- **업로드 스레드**: SHA-256 계산, 64KB 청크 전송, 진행률 이벤트

스레드 간 공유:

- `app->send_lock`: 소켓 송신 직렬화
- `transfer->lock`: 진행률(`done`) 보호
- `atomic` connected/connecting/quitting/cancel
- GTK 위젯은 메인 스레드에서만 접근

---

## 5. SQLite 스키마

```sql
users(
  id, username UNIQUE, password_hash, salt, nickname,
  avatar, status, role, banned, created_at, last_seen
)

rooms(
  id, name UNIQUE, topic, owner_id, is_private,
  password_hash, password_salt, is_system, created_at
)

room_members(
  room_id, user_id, joined_at, last_read_id,
  PRIMARY KEY(room_id, user_id)
)

messages(
  id, room_id, sender_id, kind, content, file_id, created_at
)

files(
  id, room_id, uploader_id, name, size, sha256, stored_path, created_at
)
```

- `PRAGMA journal_mode=WAL`, `foreign_keys=ON`, `busy_timeout=5000`
- 모든 DB 접근은 `db->lock`으로 직렬화
- prepared statement만 사용 (SQL injection 방지)
- 최초 실행 시 `RetroBot` 계정과 `#lobby` 방 생성
- 모든 신규 사용자는 `#lobby`에 자동 가입

### unread 계산

`room_members.last_read_id`보다 큰 메시지 수를 `COUNT(*)`로 계산한다.
방 목록 조회 시 서브쿼리로 `unread`를 함께 반환한다.

---

## 6. 프로토콜/상태

- 프레임: `type(1) + flags(1) + reserved(2) + length(4, BE) + payload`
- 제어 payload: NUL 구분 UTF-8 필드
- 파일 청크: `transfer_id(u32) + offset(u64) + data_len(u32) + data`
- 최대 프레임 1MiB, 파일 100MiB, 청크 64KiB
- 상세 내용: [PROTOCOL.md](PROTOCOL.md)

### 세션 상태

```text
CONNECTED ── REGISTER/LOGIN ──▶ AUTHENTICATED
     │                              │
     └──── LOGOUT/ERROR ◀───────────┘
```

로그인 후 `#lobby` 자동 입장, 방 목록/사용자 목록/히스토리/파일 목록을 전송한다.

---

## 7. 파일 전송

### 업로드

1. 클라이언트가 파일 SHA-256을 먼저 계산
2. `FILE_UPLOAD_BEGIN(tid, room, name, size, sha)` 전송
3. 서버가 `data/files/<user>_<tid>_<name>` 생성, SHA-256 컨텍스트 초기화
4. 64KB 청크를 순서대로 전송 (`offset == received` 검증)
5. `FILE_UPLOAD_END`에서 SHA-256 비교
6. 일치하면 `files` + `messages(kind=FILE)` 저장 후 방에 브로드캐스트

### 다운로드/이어받기

1. 클라이언트가 저장 경로 선택, `.part` 존재 시 크기를 offset으로 사용
2. `FILE_DOWNLOAD(tid, file_id, offset)` 전송
3. 서버가 offset부터 파일을 읽어 `FILE_READY`/`FILE_CHUNK`/`FILE_DONE` 전송
4. 클라이언트는 `.part`에 기록 후 전체 SHA-256 비교
5. 일치하면 `rename(.part, final)`, 불일치하면 `.part` 보존

### FTP와의 비교

| FTP | RetroTalk |
|---|---|
| 제어 연결 + 데이터 연결 | 단일 TCP 연결, 프레임 타입으로 제어/데이터 구분 |
| `STOR` | `FILE_UPLOAD_BEGIN` + `CHUNK` + `END` |
| `RETR` | `FILE_DOWNLOAD` + `FILE_CHUNK` |
| `REST offset` | `FILE_DOWNLOAD`의 offset |
| `TYPE I` | 항상 바이너리 |
| 무결성 검사 없음 | SHA-256 필수 |

단일 연결을 선택한 이유: NAT/방화벽 환경에서 추가 포트가 필요 없고, 구현/시연이
단순하며, 앱 프로토콜에 제어 메시지를 함께 실을 수 있기 때문이다.

---

## 8. GUI 구조

- `GtkApplicationWindow` + `GtkHeaderBar`
- `GtkStack`: 로그인 페이지 / 채팅 페이지
- 로그인: 서버/포트/아이디/비밀번호, 회원가입 서브 스택
- 채팅: `GtkPaned`
  - 좌측: 프로필, 방 목록, 접속자 목록
  - 우측: 방 헤더, `GtkTextView` 채팅, 입력창, 전송 패널
- 파일함: 방별 파일 목록 + `[받기]`
- 테마: `GtkCssProvider` + window CSS class (`theme-win95/crt/amber`)
- 단축키: `Ctrl+T` 테마 전환
- MOTD/프로필/방 생성/비밀번호/멤버: 별도 `GtkWindow`

### 렌더링

`GtkTextBuffer` 태그로 timestamp/nick/system/dm/file/emote 색을 구분한다.
이모티콘은 표시 직전에 유니코드 기호로 확장한다. 채팅 기록은 서버에서 받아
`GtkTextView`에 순서대로 삽입하고 마지막 mark로 스크롤한다.

---

## 9. 보안

- PBKDF2-HMAC-SHA256, 16바이트 랜덤 솔트, 120,000회
- `CRYPTO_memcmp` 상수 시간 비교
- 파일명 sanitize + basename으로 path traversal 방지
- 프레임/필드/텍스트/파일 크기 제한
- 로그인 전 프레임 제한, 최대 접속자 수 제한
- **한계**: 전송 구간 평문 TCP. TLS는 향후 과제.

---

## 10. 테스트 전략

| 계층 | 방법 |
|---|---|
| 프로토콜 | `socketpair`로 프레임/필드/파일 청크 왕복 |
| 암호 | SHA-256 표준 벡터, PBKDF2 가입/검증, 파일 해시 |
| DB | `:memory:` SQLite로 회원/방/메시지/파일/차단 |
| 통합 | 실제 서버 바이너리 + Python 클라이언트로 전체 시나리오 |
| UI | Xvfb + xdotool + ImageMagick으로 로그인/채팅/테마/파일 업로드 캡처 |

통합 테스트는 300KB 파일을 업로드하고, 다운로드 중 100KB에서 중단한 뒤
offset부터 재개하여 전체 SHA-256이 일치하는지 검증한다.
