"""RetroTalk 서버 통합 테스트.

실제 서버 바이너리를 띄우고 TCP 프로토콜로 회원가입/로그인/방/채팅/
귓속말/봇/파일 업로드/다운로드/이어받기/체크섬/관리자 권한을 검증한다.
"""
import faulthandler
import hashlib
import os
import random
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import proto

ROOT = Path(__file__).resolve().parent.parent
SERVER = ROOT / "build" / "retrotalk-server"
ERR_AUTH = 1
KIND_FILE = 3
PORT = 0


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def start_server(tmp):
    port = free_port()
    cmd = [
        str(SERVER),
        "--port", str(port),
        "--db", str(tmp / "test.db"),
        "--files", str(tmp / "files"),
        "--log", str(tmp / "server.log"),
        "--motd", str(ROOT / "assets" / "motd.txt"),
        "--admin", "admin",
    ]
    proc = subprocess.Popen(cmd, cwd=str(ROOT), stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True)
    deadline = time.time() + 8
    while time.time() < deadline:
        try:
            s = socket.create_connection(("127.0.0.1", port), timeout=0.2)
            s.close()
            return proc, port
        except OSError:
            if proc.poll() is not None:
                out = proc.stdout.read() if proc.stdout else ""
                raise RuntimeError(f"server exited early:\n{out}")
            time.sleep(0.05)
    raise RuntimeError("server did not start")


def wait_until(c, wanted, pred=None, timeout=6.0):
    """wanted 타입이 pred를 만족할 때까지 읽는다. 다른 프레임은 pending에 보관."""
    wanted_set = set(wanted) if isinstance(wanted, (list, tuple, set)) else {wanted}
    deadline = time.monotonic() + timeout
    while True:
        for i, (t, p) in enumerate(c.pending):
            if t in wanted_set:
                f = proto.parse_fields(p)
                if pred is None or pred(f):
                    c.pending.pop(i)
                    return t, f
        left = max(0.1, deadline - time.monotonic())
        if os.environ.get("RT_TEST_DEBUG"):
            print(f"  wait {sorted(wanted_set)} left={left:.2f}", flush=True)
        t, p = c.recv_socket(left)
        if os.environ.get("RT_TEST_DEBUG"):
            print(f"  recv {proto.NAMES.get(t, hex(t))} "
                  f"{proto.parse_fields(p)[:4]}", flush=True)
        if t in wanted_set:
            f = proto.parse_fields(p)
            if pred is None or pred(f):
                return t, f
        c.pending.append((t, p))


def expect(c, wanted, pred=None, timeout=6.0):
    return wait_until(c, wanted, pred, timeout)[1]


def register(username, nickname, password="password123"):
    c = proto.Client(port=PORT)
    c.send(proto.C2S_REGISTER, username, password, nickname)
    welcome = expect(c, proto.S2C_WELCOME)
    assert welcome[1] == username, welcome
    lobby = expect(c, proto.S2C_ROOM_JOINED, lambda f: f[1] == "lobby")
    return c, int(lobby[0]), welcome


def create_room(c, name, private=False, password="", topic="test topic"):
    c.send(proto.C2S_ROOM_CREATE, name, topic, "1" if private else "0", password)
    ok = expect(c, proto.S2C_OK, lambda f: int(f[0]) == proto.C2S_ROOM_CREATE)
    joined = expect(c, proto.S2C_ROOM_JOINED, lambda f: f[1] == name)
    return int(joined[0]), ok


def join_room(c, room_id, password=""):
    c.send(proto.C2S_ROOM_JOIN, room_id, password)
    joined = expect(c, proto.S2C_ROOM_JOINED, lambda f: int(f[0]) == room_id)
    return joined


def send_chat(c, room_id, text):
    c.send(proto.C2S_CHAT, room_id, text)


def wait_chat(c, room_id, text, timeout=6.0):
    def pred(f):
        return (len(f) >= 8 and int(f[1]) == room_id and f[6] == text)
    return expect(c, proto.S2C_CHAT, pred, timeout)


def upload_file(c, room_id, name, data):
    sha = hashlib.sha256(data).hexdigest()
    tid = random.randint(1000, 900000)
    c.send(proto.C2S_FILE_UPLOAD_BEGIN, tid, room_id, name, len(data), sha)
    expect(c, proto.S2C_FILE_UPLOAD_READY, lambda f: int(f[0]) == tid)
    offset = 0
    while offset < len(data):
        chunk = data[offset:offset + 64 * 1024]
        c.send_raw(proto.C2S_FILE_UPLOAD_CHUNK,
                   proto.file_chunk(tid, offset, chunk))
        offset += len(chunk)
    c.send(proto.C2S_FILE_UPLOAD_END, tid)
    done = expect(c, proto.S2C_FILE_DONE, lambda f: int(f[0]) == tid)
    assert done[2] == sha, done
    return tid, int(done[1]), sha


def read_download(c, tid, stop_after=None, start_offset=0, timeout=8.0):
    data = bytearray()
    deadline = time.monotonic() + timeout
    while True:
        left = max(0.1, deadline - time.monotonic())
        t, p = c.recv_socket(left)
        if t == proto.S2C_FILE_READY:
            f = proto.parse_fields(p)
            assert int(f[0]) == tid, f
            assert int(f[5]) == start_offset, (f[5], start_offset)
        elif t == proto.S2C_FILE_CHUNK:
            ftid, off, chunk = proto.parse_file_chunk(p)
            if ftid != tid:
                continue
            assert off == start_offset + len(data), (off, start_offset, len(data))
            data += chunk
            if stop_after is not None and len(data) >= stop_after:
                return bytes(data), False
        elif t == proto.S2C_FILE_DONE:
            f = proto.parse_fields(p)
            if int(f[0]) == tid:
                return bytes(data), True
        else:
            c.pending.append((t, p))


def main():
    global PORT
    faulthandler.dump_traceback_later(120, exit=True)
    tmp = Path(tempfile.mkdtemp(prefix="retrotalk-it-"))
    proc = None
    clients = []
    try:
        proc, PORT = start_server(tmp)
        print("step: server started", flush=True)

        alice, lobby_id, _ = register("alice", "Alice")
        clients.append(alice)
        bob, _, _ = register("bob", "Bob")
        clients.append(bob)
        print("step: registered alice/bob", flush=True)

        # 잘못된 비밀번호 / 중복 가입
        bad = proto.Client(port=PORT)
        bad.send(proto.C2S_LOGIN, "alice", "wrong")
        err = expect(bad, proto.S2C_ERROR)
        assert int(err[0]) == ERR_AUTH, err
        bad.close()

        dup = proto.Client(port=PORT)
        dup.send(proto.C2S_REGISTER, "alice", "password123", "Alice2")
        err = expect(dup, proto.S2C_ERROR)
        assert int(err[0]) != 0
        dup.close()

        # 공개방 + 비공개방
        retro_id, _ = create_room(alice, "retro")
        secret_id, _ = create_room(alice, "secret", True, "pass1234")
        join_room(bob, retro_id)
        print("step: rooms created", flush=True)

        bob.send(proto.C2S_ROOM_JOIN, secret_id, "")
        err = expect(bob, proto.S2C_ERROR)
        assert int(err[0]) != 0
        bob.send(proto.C2S_ROOM_JOIN, secret_id, "wrong")
        err = expect(bob, proto.S2C_ERROR)
        assert int(err[0]) != 0
        join_room(bob, secret_id, "pass1234")
        print("step: private room", flush=True)

        # 채팅 / 히스토리
        send_chat(alice, retro_id, "hello retro")
        wait_chat(alice, retro_id, "hello retro")
        wait_chat(bob, retro_id, "hello retro")
        alice.send(proto.C2S_HISTORY, retro_id, 0, 50)
        hist = expect(alice, proto.S2C_HISTORY,
                      lambda f: int(f[0]) == retro_id and int(f[1]) >= 1)
        assert int(hist[1]) >= 1
        assert any("hello retro" in x for x in hist)

        # 타이핑
        bob.send(proto.C2S_TYPING, retro_id)
        typing = expect(alice, proto.S2C_TYPING, lambda f: int(f[0]) == retro_id)
        assert typing[1] == "Bob"

        # 넛지 + 쿨다운
        alice.send(proto.C2S_NUDGE, retro_id)
        expect(bob, proto.S2C_NUDGE, lambda f: int(f[1]) == retro_id)
        alice.send(proto.C2S_NUDGE, retro_id)
        err = expect(alice, proto.S2C_ERROR)
        assert int(err[0]) == 6, err

        # 귓속말
        alice.send(proto.C2S_DM, "bob", "psst")
        dm = expect(bob, proto.S2C_DM, lambda f: f[4] == "psst")
        assert dm[1] == "Alice"
        expect(alice, proto.S2C_DM, lambda f: f[4] == "psst")

        # RetroBot
        send_chat(alice, lobby_id, "/help")
        bot = expect(alice, proto.S2C_CHAT,
                     lambda f: f[3] == "RetroBot" and "/help" in f[6])
        assert "/roll" in bot[6]

        # 프로필
        alice.send(proto.C2S_PROFILE, "AliceX", "testing", "★")
        expect(alice, proto.S2C_OK, lambda f: int(f[0]) == proto.C2S_PROFILE)
        expect(alice, proto.S2C_USER_LIST,
               lambda f: any(x == "AliceX" for x in f))
        print("step: chat/bot/profile", flush=True)

        # 파일 업로드
        data = os.urandom(300 * 1024 + 123)
        tid, file_id, sha = upload_file(alice, retro_id, "demo.bin", data)
        expect(alice, proto.S2C_FILE_LIST,
               lambda f: "demo.bin" in f)
        expect(bob, proto.S2C_CHAT,
               lambda f: len(f) >= 8 and int(f[4]) == KIND_FILE
               and f[6] == "demo.bin")

        # 다운로드 (전체)
        dl_tid = random.randint(1000000, 1900000)
        bob.send(proto.C2S_FILE_DOWNLOAD, dl_tid, file_id, 0)
        downloaded, complete = read_download(bob, dl_tid)
        assert complete
        assert downloaded == data
        assert hashlib.sha256(downloaded).hexdigest() == sha
        print("step: upload/download", flush=True)

        # 이어받기: 100KB 받고 중단 -> offset부터 재개
        part1_tid = random.randint(2000000, 2900000)
        bob.send(proto.C2S_FILE_DOWNLOAD, part1_tid, file_id, 0)
        part1, complete = read_download(bob, part1_tid, stop_after=100 * 1024)
        assert not complete
        assert part1 == data[:len(part1)]
        bob.send(proto.C2S_FILE_CANCEL, part1_tid)
        time.sleep(0.2)

        part2_tid = random.randint(3000000, 3900000)
        bob.send(proto.C2S_FILE_DOWNLOAD, part2_tid, file_id, len(part1))
        rest, complete = read_download(bob, part2_tid, start_offset=len(part1))
        assert complete
        resumed = part1 + rest
        assert resumed == data, (len(resumed), len(data))
        assert hashlib.sha256(resumed).hexdigest() == sha
        print("step: resume", flush=True)

        # 파일 목록
        bob.send(proto.C2S_FILE_LIST, retro_id)
        files = expect(bob, proto.S2C_FILE_LIST,
                       lambda f: int(f[0]) == retro_id and "demo.bin" in f)
        assert files

        # 관리자 계정 + 권한
        admin, _, welcome = register("admin", "Admin")
        clients.append(admin)
        assert welcome[3] == "1", welcome
        alice.send(proto.C2S_ADMIN, "users", "", "")
        err = expect(alice, proto.S2C_ERROR)
        assert int(err[0]) == 3, err
        admin.send(proto.C2S_ADMIN, "stats", "", "")
        ok = expect(admin, proto.S2C_OK, lambda f: int(f[0]) == proto.C2S_ADMIN)
        assert "RetroTalk" in ok[1]

        print("integration_test: PASS")
    finally:
        for c in clients:
            c.close()
        if proc:
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
        log = tmp / "server.log"
        if log.exists() and os.environ.get("RT_TEST_VERBOSE"):
            print(log.read_text(encoding="utf-8", errors="replace")[-3000:])
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    main()
