"""Plays with a running server, written from docs/PROTOCOL.md alone. It shows that the document is enough.

    python3 tests/protocol.py 127.0.0.1:38600 [password [password for admins]]
"""

import hashlib
import hmac
import math
import os
import socket
import struct
import sys
import time

# --- X25519 (RFC 7748) and ChaCha20-Poly1305 (RFC 8439) ---

P = 2**255 - 19


def x25519(secret: bytes, point: bytes) -> bytes:
    k = bytearray(secret)
    k[0] &= 248
    k[31] = (k[31] & 127) | 64
    scalar = int.from_bytes(k, "little")
    u = int.from_bytes(point, "little") & (2**255 - 1)
    x1, x2, z2, x3, z3, swap = u, 1, 0, u, 1, 0
    for t in reversed(range(255)):
        bit = (scalar >> t) & 1
        if swap ^ bit:
            x2, x3, z2, z3 = x3, x2, z3, z2
        swap = bit
        a, b = (x2 + z2) % P, (x2 - z2) % P
        aa, bb = a * a % P, b * b % P
        e = (aa - bb) % P
        da, cb = (x3 - z3) * a % P, (x3 + z3) * b % P
        x3, z3 = (da + cb) ** 2 % P, x1 * (da - cb) ** 2 % P
        x2, z2 = aa * bb % P, e * (aa + 121665 * e) % P
    if swap:
        x2, z2 = x3, z3
    return (x2 * pow(z2, P - 2, P) % P).to_bytes(32, "little")


def chacha(key: bytes, nonce: bytes, counter: int, data: bytes) -> bytes:
    def rotate(v: int, n: int) -> int:
        return ((v << n) | (v >> (32 - n))) & 0xFFFFFFFF

    out = b""
    for block in range(0, len(data), 64):
        start = [*struct.unpack("<4I", b"expand 32-byte k"), *struct.unpack("<8I", key), counter + block // 64,
                 *struct.unpack("<3I", nonce)]
        s = start[:]
        for _ in range(10):
            for a, b, c, d in ((0, 4, 8, 12), (1, 5, 9, 13), (2, 6, 10, 14), (3, 7, 11, 15),
                               (0, 5, 10, 15), (1, 6, 11, 12), (2, 7, 8, 13), (3, 4, 9, 14)):
                for x, y, z, n in ((a, b, d, 16), (c, d, b, 12), (a, b, d, 8), (c, d, b, 7)):
                    s[x] = (s[x] + s[y]) & 0xFFFFFFFF
                    s[z] = rotate(s[z] ^ s[x], n)
        stream = struct.pack("<16I", *((x + y) & 0xFFFFFFFF for x, y in zip(s, start)))
        out += bytes(x ^ y for x, y in zip(data[block : block + 64], stream))
    return out


def tag(key: bytes, nonce: bytes, extra: bytes, sealed: bytes) -> bytes:
    once = chacha(key, nonce, 0, bytes(32))
    r = int.from_bytes(once[:16], "little") & 0x0FFFFFFC0FFFFFFC0FFFFFFC0FFFFFFF
    text = extra + bytes(-len(extra) % 16) + sealed + bytes(-len(sealed) % 16) + struct.pack("<QQ", len(extra), len(sealed))
    sum_ = 0
    for i in range(0, len(text), 16):
        sum_ = (sum_ + int.from_bytes(text[i : i + 16] + b"\x01", "little")) * r % (2**130 - 5)
    return ((sum_ + int.from_bytes(once[16:], "little")) % 2**128).to_bytes(16, "little")


def seal(key: bytes, number: int, extra: bytes, plain: bytes) -> bytes:
    nonce = bytes(4) + struct.pack("<Q", number)
    sealed = chacha(key, nonce, 1, plain)
    return sealed + tag(key, nonce, extra, sealed)


def unseal(key: bytes, number: int, extra: bytes, sealed: bytes) -> bytes:
    nonce = bytes(4) + struct.pack("<Q", number)
    if not hmac.compare_digest(tag(key, nonce, extra, sealed[:-16]), sealed[-16:]):
        raise ValueError("wrong tag")
    return chacha(key, nonce, 1, sealed[:-16])


# --- The protocol ---

def text(value: str) -> bytes:
    return bytes([len(value)]) + value.encode()


def read_text(data: bytes, at: int) -> tuple[str, int]:
    end = at + 1 + data[at]
    return data[at + 1 : end].decode(), end


def small(value: float, most: float) -> bytes:
    return struct.pack("<h", round(value / most * 32767))


class Player:
    def __init__(self, address: tuple[str, int], password: str) -> None:
        self.address = address
        self.net = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.net.settimeout(0.02)
        self.number = 1
        self.received = 0
        self.stream = b""
        self.out = b""
        self.confirmed = 0
        self.players: dict[int, str] = {}
        self.states: dict[int, tuple] = {}
        self.chat: list[str] = []
        self.me = -1
        self.levels: dict[int, int] = {}
        self.rules: dict[int, int] = {}
        self.orders: list[tuple[int, int, str]] = []
        self.voices: list[tuple[int, int, int, bytes]] = []
        self.join(password)

    def ask(self, packet: bytes, kind: int) -> bytes:
        for _ in range(20):
            self.net.sendto(packet, self.address)
            try:
                answer = self.net.recv(2000)
            except TimeoutError:
                time.sleep(0.1)
                continue
            if answer[:5] == b"XLNK" + bytes([kind]):
                return answer
            if answer[:5] == b"XLNK\x06":
                raise SystemExit(f"refused, reason {answer[14]}")
        raise SystemExit("no answer")

    def join(self, password: str) -> None:
        here = self.ask((b"XLNK\x01\x01" + b"abcd").ljust(128, b"\0"), 2)
        assert here[6:10] == b"abcd"
        print("game:", read_text(here, 13)[0], "players:", here[11], "of", here[12], "password:", here[10])
        secret = os.urandom(32)
        mine = x25519(secret, (9).to_bytes(32, "little"))
        answer = self.ask((b"XLNK\x03\x01" + mine).ljust(128, b"\0"), 4)
        cookie, theirs, has_password = answer[6:30], answer[30:62], answer[62]
        hashed = hashlib.sha256(b"XyraLink password" + password.encode()).digest() if has_password else bytes(32)
        mixed = x25519(secret, theirs) + hashed
        info = b"XyraLink keys 1\0" + mine + theirs
        first = hmac.digest(hmac.digest(cookie, mixed, "sha256"), info + b"\x01", "sha256")
        second = hmac.digest(hmac.digest(cookie, mixed, "sha256"), first + info + b"\x02", "sha256")
        self.send_key, self.receive_key = first, second
        start = b"XLNK\x05\x01" + mine + cookie
        body = (text("Python") + text("The document") + b"\2").ljust(64, b"\0")
        self.net.sendto(start + seal(first, 0, start, body), self.address)

    def send(self, records: bytes) -> None:
        start = b"\xd7\x01" + struct.pack("<Q", self.number)
        self.net.sendto(start + seal(self.send_key, self.number, start, records), self.address)
        self.number += 1

    def message(self, kind: int, body: bytes) -> None:
        self.out += struct.pack("<BH", kind, len(body)) + body

    def receive(self) -> None:
        try:
            packet = self.net.recv(2000)
        except TimeoutError:
            return
        if packet[:5] == b"XLNK\x06":
            raise SystemExit(f"refused, reason {packet[14]}")
        if packet[0] != 0xD7:
            return
        records = unseal(self.receive_key, struct.unpack_from("<Q", packet, 2)[0], packet[:10], packet[10:])
        reply = b""
        at = 0
        while at < len(records):
            kind, size = struct.unpack_from("<BH", records, at)
            body = records[at + 3 : at + 3 + size]
            at += 3 + size
            if kind == 0x01:
                reply += struct.pack("<BH", 0x02, 4) + body
            elif kind == 0x10:
                who, _, flags, x, y, z = struct.unpack_from("<BIH3f", body)
                assert len(body) == 1 + 4 + 40
                self.states[who] = (flags, x, y, z)
            elif kind == 0x11:
                assert len(body) == 2 + 4 + 39
            elif kind == 0x13:
                self.voices.append((*struct.unpack_from("<BBH", body), body[4:]))
            elif kind == 0x21:
                self.confirmed = struct.unpack("<I", body)[0]
            elif kind == 0x20:
                offset = struct.unpack_from("<I", body)[0]
                new = body[4 + self.received - offset :] if offset <= self.received else b""
                self.received += len(new)
                self.stream += new
                reply += struct.pack("<BHI", 0x21, 4, self.received)
        self.take_messages()
        if reply:
            self.send(reply)

    def take_messages(self) -> None:
        while len(self.stream) >= 3:
            kind, size = struct.unpack_from("<BH", self.stream)
            if len(self.stream) < 3 + size:
                return
            body, self.stream = self.stream[3 : 3 + size], self.stream[3 + size :]
            if kind == 0x40:
                self.me = body[0]
            elif kind == 0x41:
                self.rules = dict(struct.iter_unpack("<BH", body[2:]))
            elif kind == 0x51:
                self.levels[body[0]] = body[1]
            elif kind == 0x52:
                order, _, number = struct.unpack_from("<BBH", body)
                self.orders.append((order, number, read_text(body, 16)[0]))
            elif kind == 0x42:
                self.players[body[0]] = read_text(body, 1)[0]
            elif kind == 0x43:
                self.players.pop(body[0], None)
            elif kind == 0x48:
                self.chat.append(f"{self.players.get(body[0], 'me')}: {read_text(body, 1)[0]}")

    def tell(self) -> None:
        now = time.monotonic()
        state = struct.pack("<H3f", 0, 100 + math.cos(now) * 3, 200 + math.sin(now) * 3, 30)
        state += small(-math.sin(now) * 3, 400) + small(math.cos(now) * 3, 400) + small(0, 400)
        state += small(0, 3.2) + small(0, 600) * 3 + struct.pack("<IHb5B", 0, 0, 0, 100, 0, 0, 0, 0)
        assert len(state) == 40
        records = struct.pack("<BHBI", 0x10, 45, 0, int(now * 1000) & 0xFFFFFFFF) + state
        rest = self.out[self.confirmed :]
        if rest:
            records += struct.pack("<BHI", 0x20, 4 + len(rest), self.confirmed) + rest
        self.send(records)


def command(what: int, player: int, number: int, words: str) -> bytes:
    return struct.pack("<BBH", what, player, number) + text(words)


def talk_to_each_other(address: tuple[str, int], password: str, admin_password: str) -> None:
    """Two players who stand next to each other, and one of them is an admin."""
    admin, other = Player(address, password), Player(address, password)
    admin.message(0x50, command(1, 0, 0, admin_password))
    piece = struct.pack("<BhB", 1, 0, 0) + bytes(160)
    start = told = time.monotonic()
    count = 0
    while time.monotonic() - start < 4:
        admin.receive()
        other.receive()
        if time.monotonic() - told < 0.05:
            continue
        told = time.monotonic()
        admin.tell()
        other.tell()
        if count == 10:
            other.send(struct.pack("<BHBB", 0x13, 2, 1, 0))  # wants to hear
            admin.message(0x50, command(2, 14, 5, ""))
            admin.message(0x50, command(8, other.me, 1, ""))
            admin.message(0x50, command(10, 0, 0, "Race at nine"))
            other.message(0x50, command(2, 15, 3, ""))  # is no admin, so nothing happens
        if 20 < count < 30:
            admin.send(struct.pack("<BHBBBH", 0x13, 5 + len(piece), 0, 0, 0, count) + piece)
        count += 1
    assert other.levels.get(admin.me) == 1 and other.levels.get(other.me, 0) == 0, other.levels
    assert other.rules[14] == 5 and other.rules[15] == 1 and len(other.rules) == 20, other.rules
    assert (2, 1, "") in other.orders and (4, 0, "Race at nine") in other.orders, other.orders
    assert [voice[:3] for voice in other.voices] == [(admin.me, 0, i) for i in range(21, 30)], other.voices
    assert all(voice[3] == piece for voice in other.voices) and not admin.voices
    for player in (admin, other):
        player.send(struct.pack("<BHB", 0x03, 1, 1))
    print("admins and voices ok")


def main() -> None:
    host, port = sys.argv[1].split(":")
    player = Player((host, int(port)), sys.argv[2] if len(sys.argv) > 2 else "")
    player.message(0x44, struct.pack("<BBQHI", 0, 0, 0x1234, 1, 0xABCD))
    player.message(0x48, b"\0" + text("hello from the document"))
    start = told = time.monotonic()
    while time.monotonic() - start < 5:
        player.receive()
        if time.monotonic() - told > 0.05:
            told = time.monotonic()
            player.tell()
    print("I am", player.me, "and the others are", player.players)
    print("states of", sorted(player.states), player.chat)
    player.send(struct.pack("<BHB", 0x03, 1, 1))
    if player.me < 0 or not player.players or not player.states or not any("hello" in line for line in player.chat):
        raise SystemExit("something is missing")
    print("ok")
    if len(sys.argv) > 3:
        talk_to_each_other((host, int(port)), sys.argv[2], sys.argv[3])


if __name__ == "__main__":
    main()
