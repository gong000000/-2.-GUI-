# RetroTalk 95

> 90년대 감성의 LAN 메신저 — 채팅방, 사용자 등록, 파일 전송, 그리고 약간의 모뎀 소리.

RetroTalk은 **C11 + GTK4 + POSIX TCP 소켓 + pthread + SQLite3 + OpenSSL**로 만든
GUI 메신저입니다. 단순한 채팅 예제에 그치지 않고, 자체 프레임 프로토콜, 채팅방/회원
영속화, 파일 업로드·다운로드·이어받기·SHA-256 무결성 검증, 서버 내장 봇, 관리자
콘솔까지 포함합니다.

- GitHub: <https://github.com/gong000000/-2.-GUI->
- License: [MIT](LICENSE)
- 개발 환경: Linux / WSL2 Ubuntu, gcc, make, GTK4, SQLite3, OpenSSL

---

## 1. 스크린샷

| 로그인 | 회원가입 |
|---|---|
| ![login](docs/screenshots/login.png) | ![register](docs/screenshots/register.png) |

| Win95 테마 | CRT 테마 |
|---|---|
| ![chat](docs/screenshots/chat.png) | ![crt](docs/screenshots/chat-crt.png) |

| Amber 테마 | 파일 업로드 |
|---|---|
| ![amber](docs/screenshots/chat-amber.png) | ![upload](docs/screenshots/file-upload.png) |

파일함과 전송 패널:

![file box](docs/screenshots/file-box.png)

---

## 2. 주요 기능

### 필수 요구사항

| 과제 요구사항 | RetroTalk 구현 |
|---|---|
| 채팅방 구성과 사용자 등록 기능을 가진 소켓 서버 | TCP 서버, 회원가입/로그인, 공개·비공개 채팅방 생성/입장/퇴장, SQLite 영속화 |
| 개인과제 소켓 채팅 프로그램 활용 | `socket/bind/listen/accept` + 클라이언트별 pthread + `recv/send` 루프를 그대로 확장 |
| GTK 또는 Qt GUI 클라이언트 | GTK4 Widgets 클라이언트, 로그인/로비/채팅/파일함/프로필 화면 |
| 파일 전송 (FTP 참고) | 64KB 청크 업로드/다운로드, offset 이어받기, SHA-256 체크섬, `.part` 임시 파일 |

### 차별화 기능

- **RetroTalk 95 테마**: Win95 / CRT / Amber 3가지, `Ctrl+T`로 전환
- **넛지(Nudge)**: 상대 화면을 깜빡이고 비프음, 10초 쿨다운
- **타이핑 표시 / 읽음 표시 / 안 읽은 메시지 배지**
- **RetroBot**: `/help`, `/time`, `/roll 2d6`, `/8ball`, `/joke`, `/who`, `/motd`
- **귓속말**: `/w 아이디 메시지`
- **이모티콘 확장**: `:)` → ☺, `<3` → ♥ 등
- **관리자 콘솔**: `users`, `rooms`, `stats`, `motd`, `kick`, `ban`, `unban`, `shutdown`
- **파일함**: 방별 파일 목록, 업로더/크기/시간, 다운로드
- **자체 프로토콜**: 8바이트 길이 프레임 + NUL 구분 UTF-8 필드

---

## 3. 기술 스택과 구조

```text
┌────────────────────┐        TCP (custom framed protocol)        ┌────────────────────┐
│  GTK4 Client       │  ───────────────────────────────────────▶  │  C Server          │
│  - 로그인/로비     │  ◀───────────────────────────────────────  │  - accept loop     │
│  - 채팅/파일함     │                                            │  - client threads  │
│  - 전송 패널       │                                            │  - rooms / broadcast│
└────────────────────┘                                            │  - file relay      │
                                                                  │  - RetroBot        │
                                                                  │  - admin console   │
                                                                  └─────────┬──────────┘
                                                                            │
                                                                       ┌────▼────┐
                                                                       │ SQLite3 │
                                                                       │ users   │
                                                                       │ rooms   │
                                                                       │ messages│
                                                                       │ files   │
                                                                       └─────────┘
```

- **언어**: C11
- **GUI**: GTK4 Widgets, GtkCssProvider
- **네트워크**: POSIX TCP, IPv4, pthread
- **DB**: SQLite3 (WAL, prepared statement, foreign key)
- **암호**: OpenSSL EVP (PBKDF2-HMAC-SHA256 120,000회, SHA-256)
- **빌드**: GNU Make + pkg-config
- **플랫폼**: Linux / WSL2 (GTK 4.10 이상, `GtkFileDialog` 사용)

### 스레드 모델

- 서버 메인 스레드: `poll()`로 listen socket과 종료 wake pipe를 감시
- 클라이언트마다 1개의 세션 스레드: `recv` 5초 타임아웃, 180초 idle 시 종료
- 파일 다운로드마다 1개의 전송 스레드: 64KB 청크를 `send_lock`으로 직렬화
- 클라이언트: GTK 메인 스레드 + 접속 스레드 + 수신 스레드 + 업로드 스레드
- GTK 위젯은 메인 스레드에서만 접근하고, 네트워크 이벤트는 `g_idle_add()`로 전달

자세한 내용은 [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), 프로토콜은
[docs/PROTOCOL.md](docs/PROTOCOL.md)를 참고하세요.

---

## 4. 빌드 및 실행

### 의존성 (Ubuntu / WSL2)

```bash
sudo apt update
sudo apt install -y build-essential pkg-config \
    libgtk-4-dev libsqlite3-dev libssl-dev
```

> GTK 4.10 이상이 필요합니다. Ubuntu 24.04/26.04, 최근 WSL2 Ubuntu에서 동작 확인.

### 빌드

```bash
make            # server + client
make server
make client
```

### 서버 실행

```bash
./build/retrotalk-server
# 또는 설정 파일/옵션 지정
./build/retrotalk-server --port 9090 --db data/retrotalk.db \
    --files data/files --admin admin
```

`server.conf`를 두면 자동으로 읽습니다. 옵션은 `--help` 참고.

- 최초 실행 시 `data/`와 SQLite DB, `#lobby` 방, `RetroBot` 계정이 생성됩니다.
- `admin`이라는 아이디로 **가입하면 자동으로 관리자 권한**이 부여됩니다.
  (시연용 정책이며, 실제 서비스에서는 별도 관리자 인증이 필요합니다.)
- 서버 콘솔에서 `users`, `rooms`, `stats`, `motd`, `kick`, `ban`, `shutdown` 사용 가능.

### 클라이언트 실행

```bash
./build/retrotalk-client
```

1. 서버 주소(기본 `127.0.0.1`)와 포트(기본 `9090`) 입력
2. `회원가입`으로 계정 생성 또는 로그인
3. 왼쪽 채팅방 목록에서 방 선택
4. 메시지 입력 후 Enter
5. `[FILE]`로 파일 전송, `[파일함]`에서 다운로드
6. `Ctrl+T` 또는 `[테마]`로 Win95/CRT/Amber 전환

### 데모/스크린샷 재현 (선택)

```bash
sudo apt install -y xvfb xdotool imagemagick
bash scripts/demo_ui.sh        # 로그인/채팅/테마 스크린샷
bash scripts/demo_file.sh      # 파일 업로드/파일함 스크린샷
bash scripts/demo_register.sh  # 회원가입 플로우
```

---

## 5. 파일 전송 설계

RetroTalk의 파일 전송은 FTP의 **STOR/RETR/REST** 개념을 참고했습니다.

```text
업로드
  Client ── FILE_UPLOAD_BEGIN(transfer_id, room, name, size, sha256) ──▶ Server
  Client ── FILE_UPLOAD_CHUNK(transfer_id, offset, 64KB) ─────────────▶ Server
  Client ── FILE_UPLOAD_END(transfer_id) ─────────────────────────────▶ Server
  Server ── FILE_UPLOAD_READY / FILE_PROGRESS / FILE_DONE ────────────▶ Client
  Server: SHA-256 검증 → files 테이블 저장 → 파일 메시지 브로드캐스트

다운로드
  Client ── FILE_DOWNLOAD(transfer_id, file_id, offset) ──────────────▶ Server
  Server ── FILE_READY(transfer_id, name, size, sha256, offset) ─────▶ Client
  Server ── FILE_CHUNK(transfer_id, offset, 64KB) × N ───────────────▶ Client
  Server ── FILE_DONE(transfer_id, file_id, sha256) ─────────────────▶ Client
  Client: *.part에 기록 → 전체 SHA-256 검증 → 최종 파일로 rename
```

- **이어받기**: 클라이언트가 `.part` 파일 크기를 offset으로 보내면 서버가 그 위치부터 전송
- **무결성**: 업로드/다운로드 모두 SHA-256 비교, 실패 시 `.part` 보존
- **파일 크기 제한**: 100MB, 청크 64KB
- **파일명 보안**: basename + 위험 문자 치환으로 path traversal 방지
- **서버 저장 경로**: `data/files/<user_id>_<transfer_id>_<sanitized_name>`

---

## 6. 테스트

```bash
make test
```

| 테스트 | 내용 |
|---|---|
| `tests/test_protocol.c` | 프레임/필드/파일 청크 직렬화, 600개 필드 |
| `tests/test_crypto.c` | SHA-256 표준 벡터, PBKDF2 가입/검증, hex, 파일 해시 |
| `tests/test_db.c` | 회원/로그인/방/메시지/파일/차단/읽음 |
| `tests/integration_test.py` | 실제 서버 기동 후 회원가입, 방, 채팅, 타이핑, 넛지, 귓속말, 봇, 프로필, 파일 업로드/다운로드/이어받기, 관리자 권한 |

통합 테스트는 300KB+ 파일을 실제로 전송하고, 100KB 지점에서 중단한 뒤 offset부터
재개하여 **전체 파일 SHA-256이 일치**하는지 검증합니다.

---

## 7. 프로젝트 구조

```text
retrotalk/
├── Makefile
├── README.md
├── LICENSE
├── server.conf
├── include/
│   ├── common.h        # 공통 상수/메시지 타입/모델
│   ├── protocol.h      # 프레임/필드 API
│   ├── crypto.h        # SHA-256/PBKDF2
│   ├── db.h            # SQLite API
│   ├── server.h        # 서버/세션/파일 인터페이스
│   └── client.h        # GTK 클라이언트 구조체
├── src/
│   ├── common/         # protocol, crypto, util, log
│   ├── server/         # main, config, server, session, db, files, bot, admin
│   └── client/         # main, net, ui, ui_chat, ui_files, ui_dialogs, theme, settings, emoticons
├── assets/
│   ├── retrotalk.css   # Win95/CRT/Amber 테마
│   └── motd.txt
├── tests/
│   ├── test_protocol.c
│   ├── test_crypto.c
│   ├── test_db.c
│   ├── proto.py
│   └── integration_test.py
├── scripts/
│   ├── demo_ui.sh
│   ├── demo_file.sh
│   ├── demo_register.sh
│   ├── seed_demo.py
│   └── screenshot.sh
└── docs/
    ├── ARCHITECTURE.md
    ├── PROTOCOL.md
    ├── PLAN.md
    ├── REPORT.md
    ├── REPORT_RetroTalk.hwp
    ├── REPORT_RetroTalk.pdf
    ├── build_report_hwp.py
    ├── diagrams/
    └── screenshots/
```

---

## 8. 요구사항과의 연결 (보고서용)

- **채팅방 구성**: `rooms`, `room_members`, `ROOM_CREATE/JOIN/LEAVE`, 공개/비공개(비밀번호)
- **사용자 등록**: `users`, PBKDF2 솔트 해시, 중복 ID 검사, 관리자 역할
- **개인과제 활용**: 기존 소켓 채팅의 `accept → thread → recv/send` 구조를 유지하고
  `protocol/session/db/files` 계층을 추가. 자세한 확장 표는 `docs/REPORT.md` 참고
- **GTK GUI**: GTK4 Widgets, CSS 테마, 로그인/로비/채팅/파일함/프로필/멤버/MOTD
- **파일 전송**: 청크, 진행률, 이어받기, SHA-256, 파일함, FTP의 REST 개념

---

## 9. 팀 역할

| 팀원 | 학번 | GitHub | 담당 |
|---|---|---|---|
| 류동엽 | 20223154 | [@gong000000](https://github.com/gong000000) | 서버 코어, 프로토콜, SQLite, 파일 전송, 통합 테스트 |
| 강동우 | 20223080 | [@pizza0420](https://github.com/pizza0420) | GTK4 클라이언트, 테마, 파일 UI, 테스트/문서 |

> 실제 수행 과정에서 역할을 조정했다면 `docs/REPORT.md`의 5.4 역할 수행 평가를
> 실제 기록에 맞게 수정하세요.

### 최종 결과보고서

- 한글(HWP): [`docs/REPORT_RetroTalk.hwp`](docs/REPORT_RetroTalk.hwp)
- PDF: [`docs/REPORT_RetroTalk.pdf`](docs/REPORT_RetroTalk.pdf)
- 표지, 설계 구성/제한 요소, 아키텍처·프로토콜·ERD·파일 전송 다이어그램 4종,
  실제 실행 화면 20종, 테스트 결과, 일정/역할/위험 평가를 포함한 28쪽 보고서입니다.
- 5.1 구현 내용에는 회원가입/로그인 오류, 채팅방, 파일 저장, RetroBot,
  타이핑/넛지 화면을 추가로 캡처해 기능별 설명과 함께 수록했습니다.
- HWP는 Windows + 한컴오피스에서 `docs/build_report_hwp.py`로 재생성할 수 있습니다.

---

## 10. 알려진 한계와 확장

- 전송 구간은 평문 TCP입니다. 비밀번호는 **저장 시** PBKDF2로 보호하지만,
  실제 서비스에서는 TLS(`QSslSocket`/OpenSSL)가 필요합니다.
- 파일은 서버 중계(relay) 방식입니다. P2P 직접 전송은 NAT/방화벽 처리가 필요합니다.
- 단일 서버 구조이며, 다중 서버/페더레이션은 지원하지 않습니다.
- GUI는 Linux/GTK4 기준입니다. Windows/macOS 네이티브 빌드는 별도 포팅이 필요합니다.
- 대용량 파일(수 GB)은 100MB 제한과 단일 `.part` 해시 방식으로 인해 추가 최적화가 필요합니다.

---

## 11. 라이선스

MIT License. `LICENSE` 파일을 참고하세요.

RetroTalk 95 — “오늘도 56k 모뎀의 낭만을 즐겨 보세요.”
