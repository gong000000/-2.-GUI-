"""보고서용 타이핑 표시 데모: bob으로 로그인해 lobby에 TYPING을 보낸다."""
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests"))
import proto

PORT = 9090
c = proto.Client(port=PORT)
c.send(proto.C2S_LOGIN, "bob", "password123")
lobby = None
for _ in range(40):
    t, p = c.recv_raw(3)
    if t == proto.S2C_ROOM_JOINED:
        f = proto.parse_fields(p)
        if f[1] == "lobby":
            lobby = int(f[0])
            break
if lobby is None:
    raise RuntimeError("lobby not found")
time.sleep(0.5)
c.send(proto.C2S_TYPING, lobby)
time.sleep(4)
c.close()
