# RetroTalk Protocol Specification

RetroTalk는 TCP 위에 **길이 기반 프레임**과 **NUL 구분 UTF-8 필드**를 사용하는
자체 프로토콜을 사용한다. 파일 데이터만 예외적으로 바이너리 헤더를 사용한다.

- 엔디언: 모든 숫자는 **big-endian**
- 최대 프레임 크기: 1 MiB
- 최대 파일 크기: 100 MiB
- 파일 청크 크기: 64 KiB
- 문자열: UTF-8, NUL(`0x00`) 종료
- 채팅 텍스트에는 NUL을 포함할 수 없다.

---

## 1. 프레임 형식

```text
+--------+--------+----------+------------------+----------------------+
| type   | flags  | reserved | length (u32, BE) | payload (length byte)|
| 1 byte | 1 byte | 2 bytes  | 4 bytes          | ...                  |
+--------+--------+----------+------------------+----------------------+
```

- `type`: 메시지 타입 (아래 표)
- `flags`: 현재 0
- `reserved`: 현재 0
- `length`: payload 길이 (최대 1,048,576)
- payload: 제어 메시지는 NUL 구분 필드, 파일 청크는 별도 형식

### 제어 메시지 payload

예: `CHAT`의 payload

```text
"1\0hello retro\0"
```

필드는 순서대로 해석하며, 마지막 필드도 NUL로 끝난다. 클라이언트와 서버 모두
필드 개수를 검증한다.

### 파일 청크 payload

```text
+----------------+----------------+----------------+------------------+
| transfer_id u32| offset u64     | data_len u32   | data (data_len)  |
+----------------+----------------+----------------+------------------+
```

`offset`은 파일 시작부터의 바이트 위치다. 수신 측은 offset이 현재 기록 위치와
같은지 확인한 뒤 기록한다.

---

## 2. 메시지 타입

### Client → Server

| 타입 | 값 | 필드 |
|---|---:|---|
| `REGISTER` | 0x01 | username, password, nickname |
| `LOGIN` | 0x02 | username, password |
| `LOGOUT` | 0x03 | (없음) |
| `PING` | 0x04 | (없음) |
| `ROOM_LIST` | 0x05 | (없음) |
| `ROOM_CREATE` | 0x06 | name, topic, is_private, password |
| `ROOM_JOIN` | 0x07 | room_id, password |
| `ROOM_LEAVE` | 0x08 | room_id |
| `ROOM_USERS` | 0x09 | room_id |
| `CHAT` | 0x0A | room_id, text |
| `TYPING` | 0x0B | room_id |
| `NUDGE` | 0x0C | room_id |
| `READ` | 0x0D | room_id, last_message_id |
| `HISTORY` | 0x0E | room_id, before_id, limit |
| `PROFILE` | 0x0F | nickname, status, avatar |
| `DM` | 0x10 | target_username, text |
| `FILE_LIST` | 0x11 | room_id |
| `FILE_UPLOAD_BEGIN` | 0x12 | transfer_id, room_id, name, size, sha256 |
| `FILE_UPLOAD_CHUNK` | 0x13 | (binary chunk) |
| `FILE_UPLOAD_END` | 0x14 | transfer_id |
| `FILE_DOWNLOAD` | 0x15 | transfer_id, file_id, offset |
| `FILE_CANCEL` | 0x16 | transfer_id |
| `ADMIN` | 0x17 | command, arg1, arg2 |

### Server → Client

| 타입 | 값 | 필드 |
|---|---:|---|
| `OK` | 0x80 | request_type, message |
| `ERROR` | 0x81 | code, message |
| `WELCOME` | 0x82 | user_id, username, nickname, role, motd, server_time |
| `ROOM_LIST` | 0x83 | count, [room_id, name, topic, owner_name, is_private, is_member, member_count, unread] × N |
| `ROOM_JOINED` | 0x84 | room_id, name, topic, owner_name, is_private, member_count, is_system |
| `ROOM_USERS` | 0x85 | room_id, count, [user_id, username, nickname, status, avatar, online] × N |
| `USER_LIST` | 0x86 | count, [user_id, username, nickname, status, avatar, online] × N |
| `CHAT` | 0x87 | message_id, room_id, sender_id, sender_name, kind, timestamp, text, file_id |
| `HISTORY` | 0x88 | room_id, count, [message_id, sender_id, sender_name, kind, timestamp, text, file_id] × N |
| `TYPING` | 0x89 | room_id, nickname |
| `NUDGE` | 0x8A | sender_name, room_id |
| `READ_STATE` | 0x8B | room_id, nickname, last_message_id |
| `DM` | 0x8C | message_id, sender_name, target_name, timestamp, text |
| `FILE_LIST` | 0x8D | room_id, count, [file_id, name, size, sha256, uploader_name, timestamp] × N |
| `FILE_READY` | 0x8E | transfer_id, file_id, name, size, sha256, offset |
| `FILE_CHUNK` | 0x8F | (binary chunk) |
| `FILE_DONE` | 0x90 | transfer_id, file_id, sha256 |
| `FILE_PROGRESS` | 0x91 | transfer_id, received, total |
| `MOTD` | 0x92 | text |
| `PONG` | 0x93 | timestamp |
| `KICKED` | 0x94 | reason |
| `SERVER_SHUTDOWN` | 0x95 | reason |
| `FILE_UPLOAD_READY` | 0x96 | transfer_id |

`kind`: `0=CHAT`, `1=SYSTEM`, `2=EMOTE`, `3=FILE`

---

## 3. 에러 코드

| 코드 | 의미 |
|---:|---|
| 0 | OK |
| 1 | 인증 실패 |
| 2 | 대상 없음 |
| 3 | 권한 없음 |
| 4 | 프로토콜 오류 |
| 5 | 파일 오류 |
| 6 | 속도 제한(넛지 쿨다운 등) |
| 7 | 서버 오류 |
| 8 | 중복 |
| 9 | 차단된 계정 |

---

## 4. 주요 시퀀스

### 4.1 회원가입/로그인

```text
Client                                  Server
  │ REGISTER(user, pw, nick)              │
  │──────────────────────────────────────▶│
  │                                       │ PBKDF2-SHA256(salt, 120k)
  │                                       │ INSERT users
  │                                       │ INSERT room_members(#lobby)
  │◀──────────────────────────────────────│ WELCOME
  │◀──────────────────────────────────────│ ROOM_LIST
  │◀──────────────────────────────────────│ USER_LIST
  │◀──────────────────────────────────────│ ROOM_JOINED(#lobby)
  │◀──────────────────────────────────────│ HISTORY(#lobby)
  │◀──────────────────────────────────────│ FILE_LIST(#lobby)
  │◀──────────────────────────────────────│ ROOM_USERS(#lobby)
  │◀──────────────────────────────────────│ CHAT("...접속했습니다.", SYSTEM)
```

로그인은 같은 계정의 기존 접속이 있으면 기존 연결에 `KICKED`를 보내고 새 연결로
교체한다.

### 4.2 채팅

```text
Client ── CHAT(room_id, text) ──▶ Server
Server: INSERT messages
Server ── CHAT(message_id, ..., kind, timestamp, text) ──▶ 방 멤버 전체
Client: 현재 방이면 렌더링, 아니면 unread 증가
Client ── READ(room_id, last_message_id) ──▶ Server
Server ── READ_STATE(room_id, nickname, last_id) ──▶ 방 멤버
```

### 4.3 파일 업로드

```text
Client ── FILE_UPLOAD_BEGIN(tid, room, name, size, sha256) ──▶ Server
Server: data/files/<user>_<tid>_<name> 생성, SHA-256 컨텍스트 초기화
Server ── FILE_UPLOAD_READY(tid) ──▶ Client
Client ── FILE_UPLOAD_CHUNK(tid, offset, data) × N ──▶ Server
Server: pwrite/append, SHA-256 업데이트, 1MB마다 FILE_PROGRESS
Client ── FILE_UPLOAD_END(tid) ──▶ Server
Server: SHA-256 비교
  ├─ 불일치: 파일 삭제 + ERROR
  └─ 일치: files INSERT, messages(kind=FILE) INSERT,
           CHAT/FILE_LIST 브로드캐스트, FILE_DONE(tid, file_id, sha)
```

### 4.4 파일 다운로드와 이어받기

```text
Client ── FILE_DOWNLOAD(tid, file_id, offset) ──▶ Server
Server: offset부터 FILE_READY + FILE_CHUNK × N + FILE_DONE
Client: *.part에 기록 → 전체 SHA-256 비교 → rename(*.part, 최종 파일)
```

이어받기는 같은 `FILE_DOWNLOAD`에 `offset = 현재 .part 크기`를 넣어 다시 요청하면
된다. 서버는 별도 상태를 저장하지 않고 파일을 seek하여 스트리밍한다.

중단:

```text
Client ── FILE_CANCEL(tid) ──▶ Server
Server: 다운로드 스레드의 cancel 플래그 설정
Client: .part 파일은 그대로 유지
```

---

## 5. 보안/제한

- 비밀번호는 서버에 **PBKDF2-HMAC-SHA256(120,000회, 16바이트 랜덤 솔트)** 로 저장
- 로그인 비교는 `CRYPTO_memcmp` 상수 시간 비교
- 파일명은 basename + 위험 문자 치환, 경로 traversal 차단
- 프레임 최대 1MiB, 파일 최대 100MiB, 사용자/방/텍스트 길이 제한
- 전송 계층은 TCP를 사용하며, 프레임 계층과 독립적으로 설계

---

## 6. 예시 (Python)

```python
import socket, struct

def frame(t, payload):
    return struct.pack("!BBHI", t, 0, 0, len(payload)) + payload

def fields(*values):
    return b"\0".join(str(v).encode() for v in values) + b"\0"

s = socket.create_connection(("127.0.0.1", 9090))
s.sendall(frame(0x02, fields("alice", "password123")))  # LOGIN
```

전체 구현은 `tests/proto.py`와 `tests/integration_test.py`를 참고.
