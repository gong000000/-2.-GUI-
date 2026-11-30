"""RetroTalk 와이어 프로토콜의 최소 Python 구현 (통합 테스트용)."""
import socket
import struct

# client -> server
C2S_REGISTER = 0x01
C2S_LOGIN = 0x02
C2S_LOGOUT = 0x03
C2S_PING = 0x04
C2S_ROOM_LIST = 0x05
C2S_ROOM_CREATE = 0x06
C2S_ROOM_JOIN = 0x07
C2S_ROOM_LEAVE = 0x08
C2S_ROOM_USERS = 0x09
C2S_CHAT = 0x0A
C2S_TYPING = 0x0B
C2S_NUDGE = 0x0C
C2S_READ = 0x0D
C2S_HISTORY = 0x0E
C2S_PROFILE = 0x0F
C2S_DM = 0x10
C2S_FILE_LIST = 0x11
C2S_FILE_UPLOAD_BEGIN = 0x12
C2S_FILE_UPLOAD_CHUNK = 0x13
C2S_FILE_UPLOAD_END = 0x14
C2S_FILE_DOWNLOAD = 0x15
C2S_FILE_CANCEL = 0x16
C2S_ADMIN = 0x17

# server -> client
S2C_OK = 0x80
S2C_ERROR = 0x81
S2C_WELCOME = 0x82
S2C_ROOM_LIST = 0x83
S2C_ROOM_JOINED = 0x84
S2C_ROOM_USERS = 0x85
S2C_USER_LIST = 0x86
S2C_CHAT = 0x87
S2C_HISTORY = 0x88
S2C_TYPING = 0x89
S2C_NUDGE = 0x8A
S2C_READ_STATE = 0x8B
S2C_DM = 0x8C
S2C_FILE_LIST = 0x8D
S2C_FILE_READY = 0x8E
S2C_FILE_CHUNK = 0x8F
S2C_FILE_DONE = 0x90
S2C_FILE_PROGRESS = 0x91
S2C_MOTD = 0x92
S2C_PONG = 0x93
S2C_KICKED = 0x94
S2C_SERVER_SHUTDOWN = 0x95
S2C_FILE_UPLOAD_READY = 0x96

NAMES = {v: k for k, v in list(globals().items())
         if k.startswith(("C2S_", "S2C_")) and isinstance(v, int)}


def frame(msg_type, payload):
    return struct.pack("!BBHI", msg_type, 0, 0, len(payload)) + payload


def fields(*values):
    out = []
    for v in values:
        if isinstance(v, bytes):
            out.append(v)
        else:
            out.append(str(v).encode("utf-8"))
    return b"\0".join(out) + b"\0"


def parse_fields(payload):
    if not payload:
        return []
    parts = payload.split(b"\0")
    if parts and parts[-1] == b"":
        parts.pop()
    return [p.decode("utf-8", "replace") for p in parts]


def file_chunk(transfer_id, offset, data):
    return struct.pack("!IQI", transfer_id, offset, len(data)) + data


def parse_file_chunk(payload):
    transfer_id, offset, n = struct.unpack("!IQI", payload[:16])
    return transfer_id, offset, payload[16:16 + n]


def recv_exact(sock, n):
    buf = b""
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("server closed connection")
        buf += chunk
    return buf


class Client:
    def __init__(self, host="127.0.0.1", port=9090, timeout=5.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(timeout)
        self.pending = []

    def send(self, msg_type, *values):
        self.sock.sendall(frame(msg_type, fields(*values)))

    def send_raw(self, msg_type, payload):
        self.sock.sendall(frame(msg_type, payload))

    def recv_socket(self, timeout=5.0):
        """pending을 건드리지 않고 소켓에서 직접 한 프레임을 읽는다."""
        self.sock.settimeout(timeout)
        header = recv_exact(self.sock, 8)
        msg_type, _flags, _reserved, length = struct.unpack("!BBHI", header)
        payload = recv_exact(self.sock, length) if length else b""
        return msg_type, payload

    def recv_raw(self, timeout=5.0):
        if self.pending:
            return self.pending.pop(0)
        return self.recv_socket(timeout)

    def recv(self, timeout=5.0):
        msg_type, payload = self.recv_raw(timeout)
        return msg_type, parse_fields(payload)

    def wait_for(self, wanted, timeout=5.0, keep=None):
        """wanted 타입이 나올 때까지 읽는다. 다른 프레임은 pending에 보관한다."""
        wanted_set = set(wanted) if isinstance(wanted, (list, tuple, set)) else {wanted}
        for i, (msg_type, payload) in enumerate(self.pending):
            if msg_type in wanted_set:
                self.pending.pop(i)
                return msg_type, payload
        deadline = __import__("time").monotonic() + timeout
        while True:
            left = max(0.1, deadline - __import__("time").monotonic())
            msg_type, payload = self.recv_socket(left)
            if msg_type in wanted_set:
                return msg_type, payload
            if keep is not None:
                keep.append((msg_type, payload))
            else:
                self.pending.append((msg_type, payload))

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass
