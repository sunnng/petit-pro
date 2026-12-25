#!/usr/bin/env python3
"""Petit Planet (星布谷地) realtime protocol codec: decode -> encode -> send.

Wire facts (verified on device, Android 16 / build 1.0.0, see REPORT.md):
  * UDP 5341 carries concatenated KCP-variant frames.
  * Frame = 32-byte header + payload:
        token[4] | conv u32 | cmd u8 | wnd u16 | frg u8 | ts u32 | sn u32 | una u32 | len u32 | rsv u32
    `token` is per-session (taken from the first 4 bytes of any frame of the session; also the "magic").
    cmd 0x51 = data (has payload), 0x52 = ack (no payload).
  * Data payload = plaintext XOR 4096-byte session key, repeated (key extracted from process memory).
  * Plaintext = 10-byte F0DEC header + protobuf wire message:
        45 67 | u16 BE seq | u16 BE f4 | u32 BE f6 | protobuf...
    The server's response carries seq+1 (observed on every c2s/s2c pair).

Only the Python standard library is used.
"""
from __future__ import annotations

import struct
import socket

KCP_HDR = 32
CMD_DATA = 0x51
CMD_ACK = 0x52
PLAIN_MAGIC = b"\x45\x67"


# --------------------------------------------------------------------------- #
# generic helpers
# --------------------------------------------------------------------------- #
def _as_bytes(x):
    return bytes.fromhex(x) if isinstance(x, str) else bytes(x)


def xor_stream(data: bytes, key: bytes) -> bytes:
    """XOR `data` with the repeating `key` (the whole cipher: plaintext XOR key[i % len(key)])."""
    if not key:
        raise ValueError("empty key")
    k = key
    if len(k) < len(data):
        k = (k * ((len(data) // len(k)) + 1))
    return bytes(a ^ b for a, b in zip(data, k))


# --------------------------------------------------------------------------- #
# protobuf wire format (schemaless)
# --------------------------------------------------------------------------- #
def _read_varint(b: bytes, i: int):
    r = 0
    s = 0
    while True:
        if i >= len(b):
            raise ValueError("truncated varint")
        c = b[i]
        i += 1
        r |= (c & 0x7F) << s
        if c < 0x80:
            return r, i
        s += 7
        if s > 70:
            raise ValueError("varint too long")


def pb_decode(b: bytes):
    """Decode a protobuf wire message without a schema.

    Returns a list of dicts: {field, wire, value, nested?}
      wire 0 = varint, 1 = fixed64, 2 = length-delimited, 5 = fixed32.
    Length-delimited values that themselves parse cleanly as a message get `nested`.
    """
    out = []
    i = 0
    n = len(b)
    while i < n:
        tag, i = _read_varint(b, i)
        field, wire = tag >> 3, tag & 7
        if field == 0:
            raise ValueError("field number 0")
        if wire == 0:
            v, i = _read_varint(b, i)
            out.append({"field": field, "wire": 0, "value": v})
        elif wire == 1:
            if i + 8 > n:
                raise ValueError("fixed64 overrun")
            out.append({"field": field, "wire": 1, "value": b[i:i + 8]})
            i += 8
        elif wire == 2:
            l, i = _read_varint(b, i)
            if i + l > n:
                raise ValueError("length-delimited overrun")
            chunk = b[i:i + l]
            i += l
            item = {"field": field, "wire": 2, "value": chunk}
            if l > 0:
                try:
                    nested = pb_decode(chunk)
                    if nested:
                        item["nested"] = nested
                except ValueError:
                    pass
            out.append(item)
        elif wire == 5:
            if i + 4 > n:
                raise ValueError("fixed32 overrun")
            out.append({"field": field, "wire": 5, "value": b[i:i + 4]})
            i += 4
        else:
            raise ValueError("unsupported wire type %d" % wire)
    return out


def pb_to_jsonable(fields):
    out = []
    for f in fields:
        d = {"field": f["field"], "wire": f["wire"]}
        v = f["value"]
        if isinstance(v, (bytes, bytearray)):
            d["value_hex"] = bytes(v).hex()
            try:
                d["value_ascii"] = bytes(v).decode("utf-8")
            except UnicodeDecodeError:
                pass
        else:
            d["value"] = v
        if "nested" in f:
            d["nested"] = pb_to_jsonable(f["nested"])
        out.append(d)
    return out


# --------------------------------------------------------------------------- #
# KCP-variant framing
# --------------------------------------------------------------------------- #
def parse_frames(datagram: bytes, token: bytes | None = None):
    """Split a UDP payload into KCP frames. `token` defaults to the first 4 bytes of the datagram."""
    datagram = _as_bytes(datagram)
    if len(datagram) < KCP_HDR:
        return []
    if token is None:
        token = datagram[:4]
    token = _as_bytes(token)
    frames = []
    p = 0
    while p + KCP_HDR <= len(datagram):
        if datagram[p:p + 4] != token:
            break
        conv, = struct.unpack_from("<I", datagram, p + 4)
        cmd = datagram[p + 8]
        wnd, = struct.unpack_from("<H", datagram, p + 9)
        frg = datagram[p + 11]
        ts, sn, una, ln, rsv = struct.unpack_from("<IIIII", datagram, p + 12)
        end = p + KCP_HDR + ln
        if end > len(datagram):
            raise ValueError("truncated KCP frame: len=%d have=%d" % (ln, len(datagram) - p - KCP_HDR))
        frames.append({
            "token": token, "conv": conv, "cmd": cmd, "wnd": wnd, "frg": frg, "ts": ts,
            "sn": sn, "una": una, "len": ln, "reserved": rsv,
            "payload": datagram[p + KCP_HDR:end],
            "raw": datagram[p:end],
        })
        p = end
    return frames


def build_frame(token: bytes, conv: int, cmd: int, sn: int, una: int, payload: bytes = b"",
                ts: int = 0, wnd: int = 0, frg: int = 1, reserved: int = 0) -> bytes:
    """Build one KCP-variant frame (32-byte header + payload)."""
    token = _as_bytes(token)
    if len(token) != 4:
        raise ValueError("token must be 4 bytes")
    payload = _as_bytes(payload)
    hdr = token + struct.pack("<IBHBIIIII", conv & 0xFFFFFFFF, cmd & 0xFF, wnd & 0xFFFF, frg & 0xFF,
                              ts & 0xFFFFFFFF, sn & 0xFFFFFFFF, una & 0xFFFFFFFF, len(payload), reserved & 0xFFFFFFFF)
    assert len(hdr) == KCP_HDR
    return hdr + payload


# --------------------------------------------------------------------------- #
# plaintext (F0DEC 10-byte header + protobuf)
# --------------------------------------------------------------------------- #
PLAIN_TRAILER = b"\x89\xab"


def parse_plain(plain: bytes):
    """Parse a decrypted plaintext frame.

    Layout (verified on all 51 decoded frames of game2.pcap):
        45 67 | seq u16 BE | head_len u16 BE | payload_len u32 BE
              | head protobuf (head_len bytes) | payload protobuf (payload_len bytes) | 89 AB
    `head` is Proto.PacketHead (seen fields 2, 3, 6); `payload` is the business protobuf.
    The 89 AB at the end is a fixed marker on every frame, NOT a variable checksum.
    """
    plain = _as_bytes(plain)
    if len(plain) < 12:
        raise ValueError("plaintext shorter than minimum frame (12 bytes)")
    if plain[:2] != PLAIN_MAGIC:
        raise ValueError("bad plaintext magic %s (wrong key or wrong session?)" % plain[:2].hex())
    if plain[-2:] != PLAIN_TRAILER:
        raise ValueError("bad plaintext trailer %s (expected 89ab)" % plain[-2:].hex())
    seq, head_len, payload_len = struct.unpack_from(">HHI", plain, 2)
    body = plain[10:-2]
    if head_len + payload_len != len(body):
        raise ValueError("length fields mismatch: head=%d payload=%d body=%d" % (head_len, payload_len, len(body)))
    head = body[:head_len]
    payload = body[head_len:head_len + payload_len]
    head_fields = pb_decode(head) if head else []
    payload_fields = pb_decode(payload) if payload else []
    return {
        "seq": seq, "head_len": head_len, "payload_len": payload_len,
        "head": head, "payload": payload,
        "head_fields": head_fields, "payload_fields": payload_fields,
        "protobuf": head_fields + payload_fields,
        "trailer": PLAIN_TRAILER,
    }


def build_plain(seq: int, head: bytes, payload: bytes) -> bytes:
    """Build a plaintext frame: 10-byte header + PacketHead bytes + payload bytes + 89 AB."""
    head = _as_bytes(head)
    payload = _as_bytes(payload)
    return (PLAIN_MAGIC + struct.pack(">HHI", seq & 0xFFFF, len(head), len(payload))
            + head + payload + PLAIN_TRAILER)


# --------------------------------------------------------------------------- #
# decode / encode / send
# --------------------------------------------------------------------------- #
def decode(captured_hex, key, token: bytes | None = None, conv: int | None = None):
    """decode(captured_hex) -> decoded datagram.

    captured_hex : one UDP datagram (hex str or bytes) captured on UDP 5341, can hold several KCP frames.
    key          : 4096-byte session XOR key (bytes, or path handled by caller).
    token, conv  : optional session filter (if given, frames not matching are skipped/raise).

    Returns {"token", "conv", "key_len", "frames": [...]} where each frame has header fields, "cipher",
    and for data frames: "plain" (bytes), "plain_hex", "seq", "f4", "f6", "protobuf", "protobuf_json".
    """
    datagram = _as_bytes(captured_hex)
    key = _as_bytes(key)
    frames = parse_frames(datagram, token)
    out = {"token": None, "conv": None, "key_len": len(key), "frames": []}
    for fr in frames:
        if conv is not None and fr["conv"] != conv:
            continue
        if out["token"] is None:
            out["token"] = fr["token"]
            out["conv"] = fr["conv"]
        item = {k: fr[k] for k in ("token", "conv", "cmd", "wnd", "frg", "ts", "sn", "una", "len", "reserved")}
        item["cipher"] = fr["payload"]
        if fr["cmd"] == CMD_DATA and fr["payload"]:
            plain = xor_stream(fr["payload"], key)
            item["plain"] = plain
            item["plain_hex"] = plain.hex()
            p = parse_plain(plain)
            item.update(p)
            item["protobuf_json"] = pb_to_jsonable(p["protobuf"])
        out["frames"].append(item)
    return out


def encode(plain_obj, ctx) -> str:
    """encode(plain_obj, ctx) -> ciphertext hex.

    plain_obj : plaintext frame bytes / hex, or a dict with "plain".
    ctx       : {"key": bytes}  (the session key).
    The transform is its own inverse: encode(xor(cipher, key), ctx) == cipher.
    """
    ctx_key = _as_bytes(ctx["key"]) if not isinstance(ctx, dict) or "key" in ctx else _as_bytes(ctx)
    if isinstance(plain_obj, dict):
        plain_obj = plain_obj.get("plain") or plain_obj.get("plaintext") or plain_obj.get("plain_hex")
    plain = _as_bytes(plain_obj)
    return xor_stream(plain, ctx_key).hex()


def send(encoded_bytes, session: dict, timeout: float = 2.0) -> int:
    """send(encoded_bytes, session) -> bytes sent.

    encoded_bytes : opaque UDP datagram (hex str or bytes), e.g. output of encode() wrapped with build_frame().
    session       : {"host": "...", "port": 5341, "local_port": optional int, "sock": optional socket,
                     "dry_run": optional bool}
    The datagram is sent to the game server from this process. NOTE: the live KCP session is bound to the
    game's own UDP socket (source port + token/conv). A datagram from a foreign socket is only useful for
    fresh-handshake experiments; for in-session injection use the in-process path (see REPORT.md §7.5).
    """
    data = _as_bytes(encoded_bytes)
    if session.get("dry_run"):
        return len(data)
    sock = session.get("sock")
    own = sock is None
    if own:
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        if session.get("local_port"):
            sock.bind((session.get("local_host", "0.0.0.0"), int(session["local_port"])))
        sock.settimeout(timeout)
    try:
        return sock.sendto(data, (session["host"], int(session.get("port", 5341))))
    finally:
        if own:
            sock.close()


# --------------------------------------------------------------------------- #
# CLI
# --------------------------------------------------------------------------- #
def _main(argv):
    import argparse
    import json
    ap = argparse.ArgumentParser(description="Petit Planet UDP-5341 codec")
    ap.add_argument("cmd", choices=["decode", "reencode", "selftest"])
    ap.add_argument("hexdatagram", nargs="?")
    ap.add_argument("--key", required=False, help="path of the 4096-byte XOR key")
    a = ap.parse_args(argv)
    if a.cmd == "selftest":
        key = bytes(range(256)) * 16
        plain = build_plain(0x1234, bytes.fromhex("180b"), bytes.fromhex("10d50218d2043001"))
        token = bytes.fromhex("a3f70200")
        frame = build_frame(token, 0x11223344, CMD_DATA, sn=9, una=10, payload=xor_stream(plain, key), ts=0x55)
        dec = decode(frame.hex(), key)
        enc = encode(dec["frames"][0], {"key": key})
        assert enc == xor_stream(plain, key).hex(), "roundtrip mismatch"
        assert dec["frames"][0]["seq"] == 0x1234 and dec["frames"][0]["head"] == bytes.fromhex("180b")
        assert dec["frames"][0]["payload"] == bytes.fromhex("10d50218d2043001")
        print("selftest ok:", json.dumps(dec["frames"][0]["protobuf_json"]))
        return 0
    if not a.hexdatagram or not a.key:
        ap.error("decode/reencode need <hexdatagram> and --key")
    key = open(a.key, "rb").read()
    dec = decode(a.hexdatagram, key)
    if a.cmd == "decode":
        for fr in dec["frames"]:
            print(json.dumps({k: (v.hex() if isinstance(v, (bytes, bytearray)) else v)
                              for k, v in fr.items() if k not in ("plain", "protobuf")}, ensure_ascii=False, default=str))
        return 0
    for fr in dec["frames"]:
        if fr["cmd"] == CMD_DATA and fr.get("plain") is not None:
            ok = encode(fr, {"key": key})
            print("reencode match:", ok == fr["cipher"].hex(), "len:", len(fr["cipher"]))
    return 0


if __name__ == "__main__":
    import sys
    raise SystemExit(_main(sys.argv[1:]))
