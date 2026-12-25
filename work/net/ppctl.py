#!/usr/bin/env python3
"""ppctl - drive the live game session over adb: build plaintext -> XOR encrypt -> inject -> capture -> decode reply.

Currently implements the verified idempotent entity query (seq 0x03e2):
    query_entity(entity_id, key=..., token=...)

Requirements on the device: root adb, tcpdump, game running with the kcptap wrapper hooks installed
(/data/local/tmp/pp_kcptap triggered once after libkcpnet is loaded) so /data/local/tmp/pp_send_hex works.
"""
from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import protopp
from flowstat import read_pcap, parse_frame

ADB = os.environ.get("PP_ADB", str(os.path.abspath(os.path.join(HERE, "..", "..", "vendor", "sdk", "platform-tools", "adb.exe"))))
SERIAL = os.environ.get("PP_SERIAL", "192.168.103.155:44169")
DEV_TMP = "/data/local/tmp"
DEV_HEX = DEV_TMP + "/pp_send_hex"
DEV_PCAP = DEV_TMP + "/pp_q.pcap"

# Constants for the entity query observed in the live session (PacketHead service/method ids).
ENT_SEQ = 0x03E2
ENT_HEAD_SERVICE = 153
ENT_HEAD_METHOD = 277


def _adb(*args, check=False):
    r = subprocess.run([ADB, "-s", SERIAL, *args], capture_output=True)
    out = r.stdout.decode("utf-8", "replace")
    if check and r.returncode != 0:
        raise RuntimeError("adb failed: %s\n%s%s" % (" ".join(args), out, r.stderr.decode("utf-8", "replace")))
    return out


def _shell(cmd):
    return _adb("shell", cmd)


def enc_varint(v: int) -> bytes:
    out = bytearray()
    while True:
        b = v & 0x7F
        v >>= 7
        if v:
            out.append(b | 0x80)
        else:
            out.append(b)
            break
    return bytes(out)


def build_entity_query(entity_id: int, ts: int = 1798186340593,
                       service: int = ENT_HEAD_SERVICE, method: int = ENT_HEAD_METHOD) -> bytes:
    """Plaintext request body for "query entity info": seq 0x03e2, head f2/f3/f6, payload f1=entity_id."""
    head = b"\x10" + enc_varint(service) + b"\x18" + enc_varint(method) + b"\x30" + enc_varint(ts)
    payload = b"\x08" + enc_varint(entity_id & 0xFFFFFFFFFFFFFFFF)
    return protopp.build_plain(ENT_SEQ, head, payload)


def _decode_entity_response(payload: bytes):
    fields = protopp.pb_decode(payload)
    info = {"n_2307": 0, "retcode": None, "entity_id": None}
    for f in fields:
        if f["field"] == 1 and f["wire"] == 0:
            info["retcode"] = f["value"]
        if f["field"] == 2 and f["wire"] == 2:
            try:
                sub = protopp.pb_decode(f["value"])
                for g in sub:
                    if g["field"] == 1 and g["wire"] == 0:
                        info["entity_id"] = g["value"]
            except ValueError:
                pass
    return info


def query_entity(entity_id: int, key: bytes, token: bytes, *, timeout: float = 4.0,
                 head_ts: int = 1798186340593, pcap_out: str | None = None) -> dict:
    """Send a crafted entity query through the game's live KCP client and return the decoded server reply.

    Returns dict: {"ok", "entity_id", "retcode", "responses": [seq...], "entity": {...}|None, "injected_sn"}
    """
    key = bytes.fromhex(key) if isinstance(key, str) else key
    token = bytes.fromhex(token) if isinstance(token, str) else token
    plain = build_entity_query(entity_id, ts=head_ts)
    cipher = bytes.fromhex(protopp.encode(plain, {"key": key}))

    # arm: make sure the wrapper sees the trigger file disappear (resets g_send_done), then appear
    _shell("rm -f " + DEV_HEX)
    time.sleep(2.2)
    _shell("su -c 'rm -f %s; nohup tcpdump -i any -s 0 -U -w %s >/dev/null 2>&1 &'" % (DEV_PCAP, DEV_PCAP))
    time.sleep(0.5)
    tmphex = os.path.join(HERE, "ppctl_last_hex.txt")
    with open(tmphex, "w") as f:
        f.write(cipher.hex())
    _adb("push", tmphex, DEV_HEX)
    time.sleep(timeout)
    _shell("su -c 'pkill tcpdump; sleep 1'")
    local = pcap_out or os.path.join(HERE, "ppctl_last.pcap")
    _adb("pull", DEV_PCAP, local)
    # stop further triggers
    _shell("rm -f " + DEV_HEX)

    rows = []
    for ts_, lt, f, orig in read_pcap(local):
        r = parse_frame(lt, f)
        if not r or r[0] != "udp":
            continue
        _, src, dst, sp, dp, _, _, _, payload = r
        if not (dp == 5341 or sp == 5341) or not payload.startswith(token):
            continue
        d = "c2s" if dp == 5341 else "s2c"
        for fr in protopp.parse_frames(payload, token):
            if fr["cmd"] == protopp.CMD_DATA and fr["payload"]:
                rows.append((d, fr["sn"], fr["payload"]))
    inj = [i for i, (d, sn, c) in enumerate(rows) if d == "c2s" and c == cipher]
    result = {"ok": False, "entity_id": entity_id, "retcode": None, "responses": [], "entity": None,
              "injected_sn": None}
    if not inj:
        result["error"] = "injected ciphertext not found in capture"
        return result
    start = inj[0]
    result["injected_sn"] = rows[start][1]
    ent = None
    for d, sn, c in rows[start + 1: start + 40]:
        if d != "s2c":
            continue
        pt = protopp.xor_stream(c, key)
        try:
            p = protopp.parse_plain(pt)
        except ValueError:
            continue
        if p["seq"] == 0x2307:
            f = {x["field"]: x for x in p["payload_fields"]}
            try:
                f1 = {x["field"]: x["value"] for x in protopp.pb_decode(f[1]["value"])}
                f2 = {x["field"]: x["value"] for x in protopp.pb_decode(f[2]["value"])}
                packed = list(protopp.pb_decode_varnints(f[3]["value"])) if hasattr(protopp, "pb_decode_varnints") else None
                if packed is None:
                    packed = []
                    i = 0
                    while i < len(f[3]["value"]):
                        v, i = protopp._read_varint(f[3]["value"], i)
                        packed.append(v)
                ent = {"f1": f1, "f2": f2, "f3_packed": packed, "f4": f[4]["value"] if 4 in f else None}
            except Exception as e:  # noqa
                ent = {"raw_hex": p["payload"].hex(), "parse_error": str(e)}
            result["responses"].append({"seq": "0x2307", "sn": sn})
        elif p["seq"] == 0x03E3:
            info = _decode_entity_response(p["payload"])
            result["responses"].append({"seq": "0x03e3", "sn": sn, **info})
            if info.get("retcode") is not None:
                result["retcode"] = info["retcode"]
    result["entity"] = ent
    result["ok"] = ent is not None and result["retcode"] is None
    return result


def main(argv):
    if len(argv) >= 2 and argv[0] == "entity":
        key_path = os.environ.get("PP_KEY", os.path.join(HERE, "xor_key_15906.bin"))
        token_hex = os.environ.get("PP_TOKEN", "f2f60200")
        key = open(key_path, "rb").read()
        res = query_entity(int(argv[1]) if argv[1].isdigit() else int(argv[1], 0), key, bytes.fromhex(token_hex))
        print(json.dumps(res, ensure_ascii=False, indent=1))
        return 0 if res["ok"] else 1
    print(__doc__)
    return 2


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
