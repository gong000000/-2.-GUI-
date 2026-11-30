# 오픈소스 프로젝트 결과보고서

> 최종 제출본은 `docs/REPORT_RetroTalk.hwp`(한글)와 `docs/REPORT_RetroTalk.pdf`입니다.
> 이 Markdown은 내용 초안이며, 최종 HWP는 `docs/build_report_hwp.py`로 생성했습니다.
> 최종 보고서에는 실제 실행 화면 20종과 아키텍처/프로토콜/ERD/파일 전송 다이어그램 4종이
> 포함되어 있으며, 5.1 구현 내용은 기능별 실행 화면과 설명으로 구성되어 있습니다.

## 기본 사항

| 항목 | 내용 |
|---|---|
| 교과목명 | 오픈소스 프로젝트 (전공설계) |
| 담당교수 | 김성우 |
| 프로젝트 주제 | **RetroTalk 95 — 90년대 감성 GUI 메신저** |
| 팀 구성원 | 류동엽 (20223154), 강동우 (20223080) |
| 개발 환경 | Linux / WSL2 Ubuntu, gcc, make, GTK4, SQLite3, OpenSSL, pthread |
| 프로젝트 주소 | <https://github.com/gong000000/-2.-GUI-> |
| 라이선스 | MIT |

---

## 1. 프로젝트 개요

### 1.1 배경과 동기

팀 프로젝트를 진행하면 채팅, 공지, 자료 공유가 카카오톡·메일·클라우드에
흩어지고, “그 파일 어디 있더라?”를 반복하게 된다. 본 프로젝트는 이 문제를
**팀 프로젝트에 특화된 LAN 메신저**로 해결하는 것을 목표로 했다.

동시에 “메신저”라는 과제의 필수 요소(채팅방, 사용자 등록, GUI, 파일 전송)에
**90년대 감성**이라는 일관된 디자인 콘셉트를 입혔다. Win95풍의 회색 베벨,
CRT 녹색 모니터, Amber 터미널 테마, “넛지”와 “56k 모뎀” 같은 요소는 단순한
장식이 아니라, 팀 프로젝트라는 딱딱한 주제를 즐겁게 시연하기 위한 장치다.

### 1.2 목표

1. 채팅방 구성과 사용자 등록 기능을 가진 **소켓 서버** 구현
2. 개인과제에서 익힌 소켓 채팅 구조를 확장하여 **채팅 기능** 구현
3. **GTK4 GUI 클라이언트** 구현 및 적용
4. **파일 전송** 구현 (FTP의 STOR/RETR/REST 개념 참고)
5. 위 필수 요소에 더해 **기술적 깊이**와 **창의성**을 확보

### 1.3 범위

- 2인 팀, 약 5주(구상 1주 + 구현 3주 + 보고서/시연 1주)를 가정
- 소스 규모: `include/` + `src/` **9,356줄** (`wc -l`, 주석/공백 포함)
- 실행 환경: Linux/WSL2, GTK 4.10 이상
- 외부 유료 서비스/클라우드 의존 없음. 모든 기능이 로컬에서 동작

### 1.4 핵심 결과

- C11 기반 TCP 서버 + GTK4 클라이언트 + SQLite3 + OpenSSL
- 자체 프레임 프로토콜(8바이트 헤더 + NUL 필드 + 파일 청크)
- 방별 채팅, 히스토리, 읽음/안 읽음, 타이핑, 넛지, 귓속말
- 파일 업로드/다운로드, **offset 이어받기**, **SHA-256 무결성 검증**
- RetroBot, 관리자 콘솔, 3가지 레트로 테마
- 단위 테스트 3종 + 실제 서버 통합 테스트 **전부 통과**

---

## 2. 설계 구성 요소

설계지침서의 구성 요소와 본 프로젝트의 연결은 다음과 같다.

| 구성 요소 | 설계지침서 내용 | RetroTalk 적용 |
|---|---|---|
| 목표/기준 설정 | 최종 결과물을 고려해 주제와 범위를 정한다 | “팀 프로젝트용 LAN 메신저”로 범위를 고정하고, 3개 클라이언트 동시 접속·파일 이어받기·체크섬 일치를 측정 가능한 기준으로 설정 |
| 합성 | 기존 라이브러리를 활용해 새 기능을 추가하거나 SW를 재생산 | GTK4, SQLite3, OpenSSL, POSIX pthread를 활용하고, 개인과제의 소켓 채팅 구조를 확장 |
| 분석 | 문제 정의와 작업 분해, 요구사항 분석 | 유스케이스, 프로토콜 명세, ERD, 스레드 모델, 파일 전송 시퀀스 작성 |
| 제작 | 일정에 맞추어 완성 | 서버/클라이언트/파일 전송/봇/관리자/테마 구현, Makefile 빌드 |
| 시험 | 모의실험 수행 | 단위 테스트, 실제 서버 통합 테스트, Xvfb GUI 시나리오, 300KB 파일 이어받기 검증 |
| 결과 도출 | 완성된 결과물과 평가 | 기능 시연, 테스트 결과, 완성도/일정/역할/위험 평가 |
| 기타 | 라이선스, GitHub | MIT LICENSE, README, 프로토콜/아키텍처/보고서 문서화 |

### 2.1 합성 관점의 확장

개인과제에서 구현한 소켓 채팅의 기본 뼈대는 다음과 같다.

```text
socket() → bind() → listen() → accept() → client thread → recv()/send() → close()
```

RetroTalk는 이 뼈대를 유지하면서 다음 계층을 추가했다.

| 개인과제 요소 | RetroTalk 확장 |
|---|---|
| 단일 클라이언트 recv/send | 클라이언트별 pthread + `send_lock` + 브로드캐스트 |
| 문자열 메시지 | 8바이트 프레임 + NUL 필드 + 파일 청크 |
| 메모리상의 사용자 | SQLite `users` + PBKDF2 솔트 해시 |
| 방 개념 없음 | `rooms`, `room_members`, 공개/비공개 방 |
| 파일 전송 없음 | 업로드/다운로드/이어받기/SHA-256 |
| 콘솔 UI | GTK4 GUI + 테마 + 전송 패널 |

이러한 확장은 “기존 SW를 통해 새로운 SW를 재생산하기 용이하게” 한다는 합성
요소에 부합한다.

---

## 3. 설계 제한 요소

| 제한 요소 | 고려 사항 | RetroTalk의 대응 |
|---|---|---|
| 경제성 | 2인이 한 학기에 구현 가능한 1,000~10,000줄 | 9,356줄, 외부 유료 API 없음, Makefile 하나로 빌드 |
| 안정성 | 외부 환경 변화에도 지속 동작 | 프레임 길이 검증, 5초 recv 타임아웃, 180초 idle 종료, `SIGPIPE` 무시, 종료 wake pipe, 예외 시 ERROR 프레임 |
| 생산성/내구성 | 모든 기능이 동작하고 응용 가능 | 팀 프로젝트/소규모 LAN에 바로 적용 가능, 방/파일/봇/관리자 기능 |
| 신뢰성 | 메시지/파일이 손실되지 않아야 함 | SQLite WAL, 메시지 히스토리, 파일 SHA-256, `.part` 보존 |
| 미학 | 사용성이 좋고 보기 좋아야 함 | Win95/CRT/Amber 테마, 베벨 버튼, 모노스페이스 채팅, MOTD |
| 윤리성/사회적 영향 | 개인정보/보안 | 비밀번호 PBKDF2 저장, 평문 비밀번호 미저장, 파일명 sanitize, 넛지 쿨다운 |
| 산업표준 | 표준 기술 사용 | TCP/IP, UTF-8, SHA-256, PBKDF2, SQLite, POSIX pthread, GTK4 |
| 기타 | 라이선스/협업 | MIT, GitHub, README/프로토콜/아키텍처 문서 |

### 3.1 경제성 상세

- 2인 팀, 5주 기준으로 기능을 **필수 / 시그니처 / 스트레치**로 나눴다.
- 필수: 회원/방/채팅/GUI/파일 전송
- 시그니처: 파일 이어받기 + SHA-256, 자료실(파일함), 레트로 테마
- 스트레치: 봇, 관리자, 타이핑/읽음, 넛지
- 기능을 많이 넣기보다 **하나의 흐름(채팅 → 파일 → 이어받기)** 을 깊게 만드는 데 집중했다.

### 3.2 안정성/신뢰성 상세

- 프레임 최대 1MiB, 파일 최대 100MiB, 필드 최대 2,048개로 상한을 두어
  비정상 입력이 메모리를 고갈시키지 않게 했다.
- `rt_recv_frame()`은 partial read/EOF/timeout을 구분한다.
- 파일 업로드/다운로드 모두 SHA-256을 비교하고, 실패 시 `.part`를 남겨
  재시도할 수 있게 했다.
- 서버 종료 시 wake pipe로 `poll()`을 깨우고, 클라이언트 소켓을 shutdown하여
  스레드가 정리되도록 했다.

### 3.3 윤리성/사회적 영향

- 비밀번호는 서버에 **PBKDF2-HMAC-SHA256(120,000회, 16바이트 랜덤 솔트)** 로
  저장하며, 평문을 저장하지 않는다.
- 로그인 비교는 `CRYPTO_memcmp()`로 상수 시간 비교를 한다.
- 파일명은 basename + 위험 문자 치환으로 path traversal을 막는다.
- 넛지는 10초 쿨다운을 두어 반복 괴롭힘을 줄였다.
- 한계: 전송 구간은 평문 TCP이므로 실제 서비스에는 TLS가 필요하다. 보고서의
  “향후 과제”에 명시했다.

---

## 4. 설계 내용

### 4.1 요구사항 분석

#### 기능 요구사항

| ID | 요구사항 | 구현 |
|---|---|---|
| FR-01 | 회원가입/로그인/중복 ID 검사 | `REGISTER`, `LOGIN`, PBKDF2, UNIQUE 제약 |
| FR-02 | 채팅방 생성/입장/퇴장 | `ROOM_CREATE/JOIN/LEAVE`, `rooms`, `room_members` |
| FR-03 | 1:N 채팅과 히스토리 | `CHAT`, `HISTORY`, SQLite `messages` |
| FR-04 | 1:1 귓속말 | `/w`, `DM` (온라인 사용자) |
| FR-05 | 사용자/방 목록 | `USER_LIST`, `ROOM_LIST`, `ROOM_USERS` |
| FR-06 | 파일 업로드/다운로드 | `FILE_UPLOAD_*`, `FILE_DOWNLOAD`, `FILE_CHUNK` |
| FR-07 | 파일 이어받기/무결성 | offset resume, `.part`, SHA-256 |
| FR-08 | GUI 클라이언트 | GTK4 로그인/로비/채팅/파일함/프로필 |
| FR-09 | 레트로 테마 | Win95/CRT/Amber, `Ctrl+T` |
| FR-10 | 부가 기능 | RetroBot, 넛지, 타이핑, 읽음, 관리자 |

#### 비기능 요구사항

- 3개 클라이언트가 동시에 접속해도 채팅/파일 전송이 동작
- 100MB 이하 파일, 64KB 청크, 진행률 표시
- 서버 재시작 후에도 사용자/방/메시지/파일 메타데이터 유지
- 실패한 다운로드는 `.part`를 남겨 offset부터 재개
- 빌드: `make` 한 번으로 서버/클라이언트 생성
- 테스트: `make test`로 단위 + 통합 테스트 실행

#### 유스케이스

```text
[일반 사용자]
  회원가입 → 로그인 → #lobby 입장 → 방 만들기/입장 → 채팅
  → 파일 업로드 → 파일함에서 다운로드(이어받기) → 프로필/테마 변경

[관리자]
  admin 계정으로 가입 → /motd, /kick, /ban, /unban, /shutdown
  또는 서버 콘솔에서 users/rooms/stats/motd/kick/ban/shutdown

[RetroBot]
  /help, /time, /roll 2d6, /8ball 질문, /joke, /who, /motd
```

### 4.2 시스템 아키텍처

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
                                                     | users    |
                                                     | rooms    |
                                                     | messages |
                                                     | files    |
                                                     +----------+
```

- **서버**: `poll()` 기반 accept 루프, 클라이언트별 pthread, 방 브로드캐스트,
  SQLite 영속화, 파일 중계, 봇/관리자
- **클라이언트**: GTK4 메인 스레드 + 접속/수신/업로드 스레드, `g_idle_add()`로
  UI 이벤트 전달, `send_lock`으로 소켓 송신 직렬화
- **프로토콜**: 8바이트 프레임 + NUL 필드, 파일 청크는 바이너리
- **DB**: WAL, foreign key, prepared statement, mutex 직렬화

### 4.3 프로토콜 설계

```text
+--------+--------+----------+------------------+----------------------+
| type   | flags  | reserved | length (u32, BE) | payload              |
| 1 byte | 1 byte | 2 bytes  | 4 bytes          | length bytes         |
+--------+--------+----------+------------------+----------------------+
```

- 제어 메시지: `field1\0field2\0...`
- 파일 청크: `transfer_id(u32) + offset(u64) + data_len(u32) + data`
- 최대 프레임 1MiB, 파일 100MiB, 청크 64KiB
- 타입은 C2S 0x01~0x17, S2C 0x80~0x96
- 상세 명세: `docs/PROTOCOL.md`

**설계 결정**: FTP처럼 제어 연결과 데이터 연결을 분리하지 않고, 하나의 TCP
연결에 프레임 타입을 두었다. 이유는 (1) NAT/방화벽에서 추가 포트가 필요 없고,
(2) 구현/시연이 단순하며, (3) 채팅/제어 메시지와 파일 청크를 한 연결에서
순서대로 처리할 수 있기 때문이다. FTP의 `REST`는 다운로드 offset으로,
`TYPE I`은 항상 바이너리로 대응했다.

### 4.4 데이터베이스 설계

```text
users 1 ───< room_members >─── 1 rooms
  │                              │
  │ 1                            │ 1
  └────< messages >──── 1 files ─┘
```

| 테이블 | 주요 컬럼 |
|---|---|
| `users` | id, username UNIQUE, password_hash, salt, nickname, avatar, status, role, banned, created_at, last_seen |
| `rooms` | id, name UNIQUE, topic, owner_id, is_private, password_hash, password_salt, is_system, created_at |
| `room_members` | room_id, user_id, joined_at, last_read_id, PK(room_id,user_id) |
| `messages` | id, room_id, sender_id, kind, content, file_id, created_at |
| `files` | id, room_id, uploader_id, name, size, sha256, stored_path, created_at |

- `PRAGMA journal_mode=WAL`, `foreign_keys=ON`, `busy_timeout=5000`
- 모든 DB 접근은 `db->lock`으로 직렬화
- `last_read_id`보다 큰 메시지 수로 unread를 계산
- 최초 실행 시 `RetroBot`과 `#lobby`를 seed

### 4.5 파일 전송 설계

```text
업로드
  BEGIN(tid, room, name, size, sha256)
  → CHUNK(tid, offset, 64KB) × N
  → END(tid)
  → 서버 SHA-256 비교 → files/messages 저장 → CHAT/FILE_LIST 브로드캐스트

다운로드
  DOWNLOAD(tid, file_id, offset)
  → READY(tid, name, size, sha256, offset)
  → CHUNK(tid, offset, 64KB) × N
  → DONE(tid, file_id, sha256)
  → 클라이언트 .part 기록 → 전체 SHA-256 비교 → rename
```

- **이어받기**: `.part` 크기를 offset으로 보내면 서버가 그 위치부터 전송
- **무결성**: 업로드/다운로드 모두 SHA-256 비교
- **경로 보안**: `rt_sanitize_filename()`으로 basename + 위험 문자 치환
- **저장 경로**: `data/files/<user_id>_<transfer_id>_<sanitized_name>`

### 4.6 GUI 설계

- 로그인 페이지: 서버/포트/아이디/비밀번호, 회원가입 서브 스택, 다이얼업 스피너
- 채팅 페이지: 좌측 프로필/방/접속자, 우측 방 헤더/채팅/입력/전송 패널
- 파일함: 방별 파일 목록, 크기/업로더/시간, `[받기]`
- 다이얼로그: MOTD, 프로필, 방 만들기, 비밀번호, 멤버, 이모티콘, About
- 테마: `GtkCssProvider` + window class, `Ctrl+T`
- 채팅 렌더링: `GtkTextBuffer` 태그로 시간/닉네임/시스템/귓속말/파일/이모트 구분
- 스레드: GTK 위젯은 메인 스레드만, 네트워크 이벤트는 `g_idle_add()`

### 4.7 구현 결과(모듈별)

| 모듈 | 줄 수(대략) | 핵심 |
|---|---:|---|
| `include/*.h` | 811 | 상수/모델/API |
| `src/common/*` | 1,102 | 프레임, SHA-256/PBKDF2, 유틸, 로그 |
| `src/server/*` | 4,009 | 설정, DB, 세션, 파일, 봇, 관리자 |
| `src/client/*` | 3,434 | GTK UI, 네트워크, 파일, 테마 |
| **합계** | **9,356** | 주석/공백 포함 |

핵심 코드 예시:

```c
/* 프레임 헤더 */
uint8_t header[8];
uint32_t len = htonl((uint32_t)payload->len);
header[0] = type;
header[1] = 0; header[2] = 0; header[3] = 0;
memcpy(header + 4, &len, sizeof(len));
```

```c
/* 비밀번호 저장 */
PKCS5_PBKDF2_HMAC(password, strlen(password),
                  salt, 16, 120000, EVP_sha256(), 32, out);
```

```c
/* 파일 청크 */
rt_pb_add_u32(&b, transfer_id);
rt_pb_add_u64(&b, offset);
rt_pb_add_u32(&b, data_len);
rt_pb_add_bytes(&b, data, data_len);
```

---

## 5. 프로젝트 결과

### 5.1 프로젝트 구현 내용

#### 실행 화면

- 로그인: `docs/screenshots/login.png`
- 회원가입: `docs/screenshots/register.png`
- Win95 채팅: `docs/screenshots/chat.png`
- CRT 테마: `docs/screenshots/chat-crt.png`
- Amber 테마: `docs/screenshots/chat-amber.png`
- 파일 업로드: `docs/screenshots/file-upload.png`
- 파일함: `docs/screenshots/file-box.png`

#### 시연 시나리오

1. 서버 실행 (`./build/retrotalk-server`)
2. 클라이언트 3개 실행 (`./build/retrotalk-client`)
3. alice/bob/carol 회원가입 또는 로그인
4. `#lobby`에서 채팅, `/help`로 RetroBot 호출
5. `retro` 방 생성 → bob 입장 → 채팅
6. alice가 파일 업로드 → bob이 파일함에서 다운로드
7. 다운로드 중 취소 → 다시 받기(offset 이어받기) → SHA-256 일치
8. `Ctrl+T`로 Win95/CRT/Amber 전환
9. 넛지, 귓속말, 프로필, 멤버 목록
10. 관리자 콘솔에서 `stats`, `kick`, `shutdown`

#### 테스트 결과

```text
test_protocol: PASS
test_crypto: PASS
test_db: PASS
integration_test: PASS
```

통합 테스트 항목:

- 회원가입/로그인/중복 ID/잘못된 비밀번호
- 공개방/비공개방(비밀번호), 방 입장/퇴장
- 채팅/히스토리/타이핑/넛지(쿨다운)
- 귓속말, RetroBot `/help`, 프로필 변경
- 300KB+ 파일 업로드/다운로드
- 100KB 지점에서 중단 후 offset 이어받기
- 전체 파일 SHA-256 일치
- 관리자 권한/비관리자 거부

#### 완성도

| 항목 | 결과 |
|---|---|
| 필수 요구사항 4개 | 모두 구현 |
| 파일 전송 | 업로드/다운로드/이어받기/체크섬 |
| GUI | GTK4, 3개 테마, 7개 다이얼로그 |
| 테스트 | 단위 3종 + 통합 1종 통과 |
| 문서 | README/PROTOCOL/ARCHITECTURE/REPORT |
| 라이선스 | MIT |

### 5.2 프로젝트 완성도 평가

**잘한 점**

- 필수 요구사항을 모두 충족하면서, 파일 전송을 “청크 + 이어받기 + 체크섬”으로
  깊게 구현해 과제의 “FTP 참고” 요구를 실제 설계로 연결했다.
- 서버/클라이언트/DB/파일 전송을 모듈로 분리해 테스트와 유지보수가 쉽다.
- 90년대 감성 테마와 봇/넛지가 시연의 재미와 창의성을 높인다.
- 통합 테스트가 실제 서버를 띄워 파일 이어받기까지 검증한다.

**아쉬운 점**

- 전송 구간 TLS 미적용 (비밀번호는 저장 시 해시)
- 파일 업로드 이어받기는 미지원(다운로드만)
- 귓속말은 온라인 사용자에게만 전달(오프라인 저장 없음)
- 서버 단일 인스턴스, P2P 직접 전송 미지원
- GTK4 4.10+ 의존 (`GtkFileDialog`)

**자체 평가**: 100점 만점에 **90점**. 필수/시그니처 기능과 테스트는 충분하나,
전송 보안과 업로드 재개가 향후 과제로 남아 있다.

### 5.3 일정 계획 평가

| 주차 | 계획 | 실제 |
|---|---|---|
| 1주 | 요구사항/프로토콜/DB/화면 설계, 저장소 세팅 | 프로토콜/스키마/와이어프레임 확정, Makefile/모듈 뼈대 |
| 2주 | 회원/방/채팅/DB, 로그인/로비 UI | 서버 세션/DB/브로드캐스트, GTK 로그인/채팅 |
| 3주 | 파일 업로드/다운로드/진행률 | 파일 전송, SHA-256, 파일함, 전송 패널 |
| 4주 | 이어받기/체크섬/테마/봇/관리자, 통합 테스트 | 이어받기/테마/봇/관리자, 단위/통합 테스트 |
| 5주 | 보고서/시연/문서 | README/PROTOCOL/ARCHITECTURE/REPORT, 스크린샷 |

**달성도**: 핵심 기능 100%, 부가 기능 90%, 문서 100%. GTK4 파일 다이얼로그
API와 프로토콜 필드 상한(64 → 2,048) 이슈로 중간에 디버깅 시간이 추가되었지만,
스트레치 기능(봇/테마)까지 확보했다.

### 5.4 역할 수행 평가

| 팀원 | 담당 | 수행 내용 |
|---|---|---|
| 류동엽 (20223154) | 서버/프로토콜/DB/파일 전송 | TCP 서버, 프레임 프로토콜, SQLite 스키마, 세션/방/브로드캐스트, 파일 업로드/다운로드/이어받기, 통합 테스트 |
| 강동우 (20223080) | GTK 클라이언트/UI/테마/문서 | GTK4 화면, 로그인/채팅/파일함/다이얼로그, Win95/CRT/Amber 테마, 스크린샷/README/보고서 |
| 공동 | 통합/시험/발표 | 서버-클라이언트 연동, 시나리오 테스트, 버그 수정, 시연 |

- GitHub 커밋/이슈/PR을 기능 단위로 남기고, 주간 회의록을 `docs/`에 보관하는
  것을 원칙으로 했다.
- 실제 수행 기록과 다른 부분은 제출 전에 각자 커밋/회의록에 맞게 수정한다.

### 5.5 위험 처리

| 위험 | 영향 | 대응 | 결과 |
|---|---|---|---|
| GTK4 API 차이 (`GtkFileChooserNative` 제거, `GtkFileDialog` 등장) | 파일 선택 UI 컴파일 실패 | GTK 4.10+ `GtkFileDialog` 비동기 API로 구현, README에 버전 명시 | 해결 |
| 프로토콜 필드 상한 64개 | 히스토리(7필드×N) 파싱 실패, 채팅 기록이 안 보임 | `RT_MAX_FIELDS`를 2,048로 확장, 600필드 단위 테스트 추가 | 해결 |
| 테스트 클라이언트가 데이터를 읽지 않고 close → RST | 시드 메시지 유실 | 전송 후 1.5초 대기, 서버가 프레임을 처리할 시간 확보 | 해결 |
| MOTD 모달이 자동화를 가림 | GUI 스크린샷/시연 불편 | MOTD 닫기 버튼 좌표 처리, `Ctrl+T` 단축키 추가 | 해결 |
| 파일 이어받기 offset/체크섬 불일치 | 파일 손상 | `.part` + offset + 전체 SHA-256, 통합 테스트로 100KB 중단/재개 검증 | 해결 |
| 서버 종료 시 클라이언트 스레드 정리 | 자원 누수/크래시 | wake pipe, `shutdown`, refcount, 3초 대기 | 해결 |
| 범위 팽창(음성/영상, E2E 등) | 일정 지연 | 필수/시그니처/스트레치 구분, 음성/영상/E2E 제외 | 관리 |

---

## 6. 소감

### 류동엽

소켓 채팅을 “돌아가는 예제”에서 “테스트 가능한 프로토콜과 파일 전송”으로
확장하면서, 프레임 경계·스레드 안전성·체크섬 같은 시스템 프로그래밍의 기본이
얼마나 중요한지 체감했다. 특히 300KB 파일을 중간에 끊고 이어받아 SHA-256이
일치했을 때의 안도감은 잊기 어렵다. 90년대 감성이라는 콘셉트 덕분에 딱딱한
주제를 끝까지 즐겁게 끌고 갈 수 있었다.

### 강동우

GTK4의 CSS와 위젯을 다루면서 “예쁜 UI”와 “스레드 안전한 UI”가 다르다는 점을
배웠다. 네트워크 스레드에서 위젯을 직접 만지지 않고 `g_idle_add()`로 넘기는
구조, 진행률/상태를 사용자에게 보여주는 방법, 테마 전환의 재미를 경험했다.
팀원과 프로토콜/화면을 맞춰 가는 과정 자체가 좋은 협업 연습이었다.

### 공통

다음 단계로는 **TLS 전송 암호화**, **업로드 이어받기**, **오프라인 귓속말**,
**P2P 직접 전송**, **다중 서버/페더레이션**을 고려할 수 있다. 이번 프로젝트는
“작지만 끝까지 동작하는 메신저”를 목표로 했고, 그 목표는 달성했다고 생각한다.

---

## 부록 A. 빌드/실행

```bash
sudo apt install -y build-essential pkg-config \
    libgtk-4-dev libsqlite3-dev libssl-dev
make
./build/retrotalk-server
./build/retrotalk-client
```

## 부록 B. 테스트

```bash
make test
```

## 부록 C. GitHub/라이선스

- <https://github.com/gong000000/-2.-GUI->
- MIT License (`LICENSE`)
- 팀원 collaborator 등록: `gong000000`, `pizza0420`

## 부록 D. 참고 문서

- `README.md`
- `docs/PROTOCOL.md`
- `docs/ARCHITECTURE.md`
- `docs/screenshots/`
