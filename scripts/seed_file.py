"""데모용 파일을 lobby에 업로드한다. (서버가 실행 중이어야 함)"""
import hashlib
import random
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests"))
import proto

PORT = 9090
c = proto.Client(port=PORT)
c.send(proto.C2S_LOGIN, "alice", "password123")
lobby = None
for _ in range(40):
    t, p = c.recv_raw(3)
    if t == proto.S2C_ROOM_JOINED:
        f = proto.parse_fields(p)
        if f[1] == "lobby":
            lobby = int(f[0])
            break
    if t == proto.S2C_ERROR:
        raise RuntimeError(proto.parse_fields(p))
if lobby is None:
    raise RuntimeError("lobby not found")

data = (ROOT / "assets" / "motd.txt").read_bytes()
sha = hashlib.sha256(data).hexdigest()
tid = random.randint(1000, 900000)
c.send(proto.C2S_FILE_UPLOAD_BEGIN, tid, lobby, "retrotalk-upload.txt", len(data), sha)
for _ in range(20):
    t, p = c.recv_raw(3)
    if t == proto.S2C_FILE_UPLOAD_READY:
        break
offset = 0
while offset < len(data):
    chunk = data[offset:offset + 64 * 1024]
    c.send_raw(proto.C2S_FILE_UPLOAD_CHUNK, proto.file_chunk(tid, offset, chunk))
    offset += len(chunk)
c.send(proto.C2S_FILE_UPLOAD_END, tid)
for _ in range(40):
    t, p = c.recv_raw(3)
    if t == proto.S2C_FILE_DONE:
        print("seed file done")
        break
    if t == proto.S2C_ERROR:
        raise RuntimeError(proto.parse_fields(p))
time.sleep(0.8)
c.close()
