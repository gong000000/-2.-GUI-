"""데모용 계정/로비 메시지를 서버에 심는다. (서버가 실행 중이어야 함)"""
import os
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests"))
import proto

PORT = int(os.environ.get("RT_PORT", "9090"))


def connect():
    return proto.Client(port=PORT)


def register_or_login(username, password, nickname):
    c = connect()
    c.send(proto.C2S_REGISTER, username, password, nickname)
    t, payload = c.recv_raw(5)
    if t == proto.S2C_WELCOME:
        print(f"registered {username}")
    else:
        # 이미 존재하는 계정이면 로그인
        c.close()
        c = connect()
        c.send(proto.C2S_LOGIN, username, password)
        t, payload = c.recv_raw(5)
        if t != proto.S2C_WELCOME:
            raise RuntimeError(f"login failed for {username}: {proto.parse_fields(payload)}")
        print(f"logged in {username}")
    lobby_id = None
    for _ in range(30):
        t, payload = c.recv_raw(2)
        if t == proto.S2C_ROOM_JOINED:
            fields = proto.parse_fields(payload)
            if fields[1] == "lobby":
                lobby_id = fields[0]
                break
    return c, lobby_id


def main():
    alice, lobby_id = register_or_login("alice", "password123", "Alice")
    bob, _ = register_or_login("bob", "password123", "Bob")
    if not lobby_id:
        raise RuntimeError("lobby id not found")

    alice.send(proto.C2S_ROOM_CREATE, "retro", "90년대 감성 채팅방", "0", "")
    time.sleep(0.5)
    bob.send(proto.C2S_CHAT, lobby_id, "안녕! 56k 모뎀은 잘 돌아가?")
    alice.send(proto.C2S_CHAT, lobby_id, "응, 오늘도 낭만적이야 ☺")
    # 서버가 프레임을 처리할 시간을 준 뒤 정상 종료한다.
    time.sleep(1.5)
    print("demo seed done")
    alice.close()
    bob.close()


if __name__ == "__main__":
    main()
