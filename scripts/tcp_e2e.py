#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.9"
# dependencies = []
# ///
"""End-to-end WebSocket smoke test for the ChatServer protocol.

Covers: chat login, user search, add-friend apply + notify, friend auth +
notify, text chat message + notify. Requires the stack running and mock
accounts seeded (scripts/mock_accounts.sh).
"""
import base64
import json
import os
import socket
import struct
import sys
import urllib.request
import uuid

GATE = "http://127.0.0.1:8080"

MSG_LOGIN = 1005
MSG_LOGIN_RSP = 1006
ID_SEARCH_REQ = 1007
ID_SEARCH_RSP = 1008
ID_ADD_REQ = 1009
ID_ADD_RSP = 1010
ID_NOTIFY_ADD = 1011
ID_AUTH_REQ = 1013
ID_AUTH_RSP = 1014
ID_NOTIFY_AUTH = 1015
ID_TEXT_REQ = 1017
ID_TEXT_RSP = 1018
ID_NOTIFY_TEXT = 1019
ID_FILE_REQ = 1025
ID_FILE_RSP = 1026
ID_NOTIFY_FILE = 1027
ID_HISTORY_REQ = 1028
ID_HISTORY_RSP = 1029

results = []


def xor_string(s):
    # the client obfuscates the password before it reaches GateServer
    code = len(s) % 255
    return "".join(chr(ord(ch) ^ code) for ch in s)


def check(name, ok, detail=""):
    results.append((name, ok))
    print(f"[{'PASS' if ok else 'FAIL'}] {name} {detail}")


def http_post(path, obj):
    req = urllib.request.Request(
        GATE + path,
        data=json.dumps(obj).encode(),
        headers={"Content-Type": "application/json"},
    )
    return json.loads(urllib.request.urlopen(req).read().decode())


class Conn:
    """Minimal RFC6455 client: one WebSocket binary message carries one chat frame."""

    def __init__(self, host, port, name):
        self.name = name
        self.sock = socket.create_connection((host, int(port)), timeout=5)
        self.sock.settimeout(5)
        self._buf = b""
        self.pending = []
        self._handshake(host, int(port))

    def _handshake(self, host, port):
        key = base64.b64encode(os.urandom(16)).decode()
        request = (
            "GET /chat HTTP/1.1\r\n"
            f"Host: {host}:{port}\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            f"Sec-WebSocket-Key: {key}\r\n"
            "Sec-WebSocket-Version: 13\r\n\r\n"
        )
        self.sock.sendall(request.encode())
        response = b""
        while b"\r\n\r\n" not in response:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise EOFError(f"{self.name}: handshake closed")
            response += chunk
        head, _, self._buf = response.partition(b"\r\n\r\n")
        status = head.split(b"\r\n", 1)[0]
        if b" 101 " not in status:
            raise ConnectionError(f"{self.name}: websocket upgrade failed: {status!r}")

    @staticmethod
    def _frame(opcode, payload):
        # client-to-server frames must be masked
        header = bytearray([0x80 | opcode])
        length = len(payload)
        if length < 126:
            header.append(0x80 | length)
        elif length < 65536:
            header.append(0x80 | 126)
            header += struct.pack(">H", length)
        else:
            header.append(0x80 | 127)
            header += struct.pack(">Q", length)
        mask = os.urandom(4)
        header += mask
        return bytes(header) + bytes(b ^ mask[i % 4] for i, b in enumerate(payload))

    def _read_exact(self, n):
        while len(self._buf) < n:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise EOFError(f"{self.name}: connection closed")
            self._buf += chunk
        out, self._buf = self._buf[:n], self._buf[n:]
        return out

    def _read_frame(self):
        first, second = self._read_exact(2)
        fin = bool(first & 0x80)
        opcode = first & 0x0F
        masked = bool(second & 0x80)
        length = second & 0x7F
        if length == 126:
            length = struct.unpack(">H", self._read_exact(2))[0]
        elif length == 127:
            length = struct.unpack(">Q", self._read_exact(8))[0]
        mask = self._read_exact(4) if masked else None
        payload = self._read_exact(length)
        if mask:
            payload = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
        return fin, opcode, payload

    def _recv_message(self):
        data = b""
        while True:
            fin, opcode, payload = self._read_frame()
            if opcode == 0x9:  # ping
                self.sock.sendall(self._frame(0xA, payload))
                continue
            if opcode == 0xA:  # pong
                continue
            if opcode == 0x8:  # close
                raise EOFError(f"{self.name}: connection closed")
            if opcode in (0x1, 0x2):
                data = payload
            elif opcode == 0x0:  # continuation
                data += payload
            else:
                raise ConnectionError(f"{self.name}: unexpected opcode {opcode}")
            if fin:
                return data

    def send(self, mid, obj):
        body = json.dumps(obj).encode()
        self.sock.sendall(self._frame(0x2, struct.pack(">HH", mid, len(body)) + body))

    def recv(self):
        message = self._recv_message()
        if len(message) < 4:
            raise ConnectionError(f"{self.name}: short frame")
        mid, ln = struct.unpack(">HH", message[:4])
        body = json.loads(message[4:4 + ln].decode())
        return mid, body

    def expect(self, mid, what):
        # drain already-buffered frames first
        for i, (m, b) in enumerate(self.pending):
            if m == mid:
                return self.pending.pop(i)[1]
        while True:
            m, b = self.recv()
            if m == mid:
                return b
            self.pending.append((m, b))

    def close(self):
        try:
            self.sock.sendall(self._frame(0x8, b""))
        except OSError:
            pass
        self.sock.close()


def login(email):
    r = http_post("/user_login", {"email": email, "passwd": xor_string("123456")})
    if r.get("error") != 0:
        raise SystemExit(f"http login failed for {email}: {r}")
    return r


def tcp_login(cred, name):
    c = Conn(cred["host"], cred["port"], name)
    c.send(MSG_LOGIN, {"uid": cred["uid"], "token": cred["token"]})
    rsp = c.expect(MSG_LOGIN_RSP, name)
    check(f"{name} ws login", rsp.get("error") == 0, f"error={rsp.get('error')}")
    check(f"{name} login payload", rsp.get("name") == name, f"name={rsp.get('name')}")
    return c


def main():
    # Fetch A's rendezvous first, then WebSocket-login A so its server's login
    # count rises before B asks for a server — this spreads A and B onto
    # different ChatServers and exercises the cross-node gRPC notify path.
    a_cred = login("mock1@test.com")
    a = tcp_login(a_cred, "mock1")
    b_cred = login("mock2@test.com")
    b = tcp_login(b_cred, "mock2")
    print(f"mock1 uid={a_cred['uid']} -> {a_cred['host']}:{a_cred['port']}")
    print(f"mock2 uid={b_cred['uid']} -> {b_cred['host']}:{b_cred['port']}")
    cross = (a_cred["host"], a_cred["port"]) != (b_cred["host"], b_cred["port"])
    print(f"cross-node: {cross}")

    # 1. search user by name (server returns a flat user object)
    a.send(ID_SEARCH_REQ, {"uid": "mock2"})
    rsp = a.expect(ID_SEARCH_RSP, "mock1")
    found = rsp.get("uid") == b_cred["uid"] and rsp.get("name") == "mock2"
    check("search user by name", rsp.get("error") == 0 and found, f"rsp={rsp}")

    # 2. add friend apply -> notify peer
    a.send(ID_ADD_REQ, {
        "uid": a_cred["uid"],
        "applyname": "mock1",
        "bakname": "mock1",
        "touid": b_cred["uid"],
    })
    rsp = a.expect(ID_ADD_RSP, "mock1")
    check("add-friend apply rsp", rsp.get("error") == 0, f"error={rsp.get('error')}")
    notify = b.expect(ID_NOTIFY_ADD, "mock2")
    check("peer got add-friend notify",
          notify.get("applyuid") == a_cred["uid"], f"notify={notify}")

    # 3. friend auth (peer approves) -> notify applicant
    b.send(ID_AUTH_REQ, {
        "fromuid": b_cred["uid"],
        "touid": a_cred["uid"],
        "back": "hi-mock1",
    })
    rsp = b.expect(ID_AUTH_RSP, "mock2")
    check("auth-friend rsp", rsp.get("error") == 0, f"error={rsp.get('error')}")
    notify = a.expect(ID_NOTIFY_AUTH, "mock1")
    check("applicant got auth notify",
          notify.get("fromuid") == b_cred["uid"], f"notify={notify}")

    # 4. text chat -> rsp to sender + notify to peer
    text_id = f"e2e-text-{uuid.uuid4().hex}"
    a.send(ID_TEXT_REQ, {
        "fromuid": a_cred["uid"],
        "touid": b_cred["uid"],
        "text_array": [{"msgid": text_id, "content": "hello from mock1"}],
    })
    rsp = a.expect(ID_TEXT_RSP, "mock1")
    check("text chat rsp", rsp.get("error") == 0, f"error={rsp.get('error')}")
    notify = b.expect(ID_NOTIFY_TEXT, "mock2")
    ok = (notify.get("fromuid") == a_cred["uid"]
          and notify.get("text_array", [{}])[0].get("content") == "hello from mock1")
    check("peer got text notify", ok, f"notify={notify}")

    # 5. stored history: the newest page comes back oldest-first with a cursor per row
    a.send(ID_HISTORY_REQ, {"touid": b_cred["uid"], "limit": 50})
    rsp = a.expect(ID_HISTORY_RSP, "mock1")
    msgs = rsp.get("text_array", [])
    seqs = [m.get("seq") for m in msgs]
    check("history rsp", rsp.get("error") == 0 and rsp.get("touid") == b_cred["uid"],
          f"rsp={rsp}")
    check("history ends with the message just sent",
          bool(msgs) and msgs[-1].get("content") == "hello from mock1",
          f"last={msgs[-1] if msgs else None}")
    check("history is oldest-first and cursored", seqs == sorted(seqs) and all(seqs),
          f"seqs={seqs}")

    # 6. media metadata (voice) -> rsp + notify, then its single chunk is relayed
    media_id = f"e2e-media-{uuid.uuid4().hex}"
    media_meta = {
        "fileid": media_id,
        "name": "voice.ogg",
        "size": 8,
        "duration_ms": 1200,
    }
    a.send(ID_TEXT_REQ, {
        "fromuid": a_cred["uid"],
        "touid": b_cred["uid"],
        "text_array": [{
            "msgid": media_id,
            "content": "voice.ogg",
            "type": "voice",
            "meta": media_meta,
        }],
    })
    rsp = a.expect(ID_TEXT_RSP, "mock1")
    check("media metadata rsp", rsp.get("error") == 0, f"error={rsp.get('error')}")
    notify = b.expect(ID_NOTIFY_TEXT, "mock2")
    item = notify.get("text_array", [{}])[0]
    check("peer got media metadata",
          item.get("type") == "voice" and item.get("meta", {}).get("fileid") == media_id,
          f"item={item}")

    payload = base64.b64encode(b"OggSdata").decode()
    a.send(ID_FILE_REQ, {
        "fromuid": a_cred["uid"],
        "touid": b_cred["uid"],
        "fileid": media_id,
        "filename": "voice.ogg",
        "filesize": 8,
        "index": 0,
        "total": 1,
        "kind": "voice",
        "data": payload,
    })
    rsp = a.expect(ID_FILE_RSP, "mock1")
    check("media chunk rsp",
          rsp.get("error") == 0 and rsp.get("fileid") == media_id, f"rsp={rsp}")
    chunk = b.expect(ID_NOTIFY_FILE, "mock2")
    check("peer got media chunk",
          chunk.get("fileid") == media_id and chunk.get("kind") == "voice"
          and chunk.get("data") == payload, f"chunk={chunk}")

    # 7. history keeps the media type and metadata
    a.send(ID_HISTORY_REQ, {"touid": b_cred["uid"], "limit": 50})
    rsp = a.expect(ID_HISTORY_RSP, "mock1")
    msgs = rsp.get("text_array", [])
    stored = [m for m in msgs if m.get("msgid") == media_id]
    check("history stores media type/meta",
          len(stored) == 1 and stored[0].get("type") == "voice"
          and stored[0].get("meta", {}).get("fileid") == media_id,
          f"stored={stored}")

    a.close()
    b.close()

    failed = [n for n, ok in results if not ok]
    print(f"\n{len(results) - len(failed)}/{len(results)} passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
