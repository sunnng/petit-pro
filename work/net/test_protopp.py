#!/usr/bin/env python3
"""Acceptance tests for protopp: decode(captured) / encode(plain, ctx) / send(encoded, session)."""
import os
import socket
import sys
import threading
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import protopp
from flowstat import read_pcap, parse_frame

KEY = open(os.path.join(HERE, "xor_key_2937.bin"), "rb").read()
PCAP = os.path.join(HERE, "game2.pcap")
TOKEN = bytes.fromhex("a3f70200")


def captured_datagrams():
    """Yield (direction, raw UDP payload) for UDP/5341 datagrams in game2.pcap."""
    for ts, lt, f, orig in read_pcap(PCAP):
        r = parse_frame(lt, f)
        if not r or r[0] != "udp":
            continue
        _, src, dst, sp, dp, _, _, _, payload = r
        if dp == 5341:
            yield "c2s", payload
        elif sp == 5341:
            yield "s2c", payload


class TestDecodeEncode(unittest.TestCase):
    def test_key_shape(self):
        self.assertEqual(len(KEY), 4096)
        self.assertEqual(KEY[:8].hex(), "30536b592be482f2")

    def test_decode_first_captured_datagram(self):
        c2s = [p for d, p in captured_datagrams() if d == "c2s"]
        self.assertTrue(c2s)
        dec = protopp.decode(c2s[0].hex(), KEY)
        self.assertEqual(dec["token"], TOKEN)
        self.assertTrue(dec["frames"])
        frames = [f for f in dec["frames"] if f["cmd"] == protopp.CMD_DATA]
        self.assertTrue(frames)
        f0 = frames[0]
        self.assertEqual(f0["plain"][:2], b"\x45\x67")
        self.assertEqual(f0["plain"][:4], bytes.fromhex("45672857"))
        self.assertEqual(f0["seq"], 0x2857)
        self.assertIn("protobuf", f0)
        # first protobuf field observed on wire: field 2 varint 0x155
        self.assertEqual(f0["protobuf"][0]["field"], 2)
        self.assertEqual(f0["protobuf"][0]["value"], 0x155)

    def test_roundtrip_every_captured_data_frame(self):
        seen = set()
        n = 0
        for direction, payload in captured_datagrams():
            if payload[:4] != TOKEN:
                continue
            dec = protopp.decode(payload, KEY)
            for fr in dec["frames"]:
                if fr["cmd"] != protopp.CMD_DATA or not fr["cipher"]:
                    continue
                n += 1
                enc_hex = protopp.encode(fr, {"key": KEY})
                self.assertEqual(enc_hex, fr["cipher"].hex(), "cipher roundtrip mismatch, %s sn=%s" % (direction, fr["sn"]))
                # plaintext re-encode from raw bytes yields same ciphertext as well
                self.assertEqual(protopp.encode(fr["plain"], {"key": KEY}), fr["cipher"].hex())
                seen.add((fr["conv"], fr["sn"], bytes(fr["cipher"])))
        self.assertGreaterEqual(len(seen), 51)
        self.assertGreaterEqual(n, len(seen))  # retransmitted frames share the same (conv,sn,cipher)

    def test_kcptap_inprocess_sample(self):
        # captured by the in-process kcptap hook: kcptap: create#0 len=110 data=...
        hex40 = "75347ab42bef82f2e6203a4c" + "bab1cf29b93e4d0d09c8b46d6c16a53bb85d8eceaf68d61b5c42f097"
        pt = protopp.xor_stream(bytes.fromhex(hex40), KEY)
        self.assertEqual(pt[:12], bytes.fromhex("456711ed000b000000571043"))
        # the logged sample is only 40 bytes; check the header fields directly (protobuf tail is truncated)
        seq, f4, f6 = __import__("struct").unpack_from(">HHI", pt, 2)
        self.assertEqual((seq, f4, f6), (0x11ED, 0x000B, 0x57))
        # self-inverse
        self.assertEqual(protopp.xor_stream(pt, KEY).hex(), hex40)

    def test_build_frame_parse(self):
        head = bytes.fromhex("180b3001")            # PacketHead: field3=11, field6=1
        payload = bytes.fromhex("10d50218d204")     # business payload
        plain = protopp.build_plain(0x2222, head, payload)
        ct = bytes.fromhex(protopp.encode(plain, {"key": KEY}))
        fr = protopp.build_frame(TOKEN, 0x11223344, protopp.CMD_DATA, sn=9, una=10, payload=ct, ts=0x55)
        frames = protopp.parse_frames(fr, TOKEN)
        self.assertEqual(len(frames), 1)
        self.assertEqual((frames[0]["conv"], frames[0]["sn"], frames[0]["una"], frames[0]["ts"]), (0x11223344, 9, 10, 0x55))
        dec = protopp.decode(fr.hex(), KEY)
        x = dec["frames"][0]
        self.assertEqual((x["seq"], x["head_len"], x["payload_len"]), (0x2222, 4, 6))
        self.assertEqual(x["head"], head)
        self.assertEqual(x["payload"], payload)
        self.assertEqual(x["plain"], plain)


class TestSend(unittest.TestCase):
    def test_send_udp_loopback(self):
        srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        srv.bind(("127.0.0.1", 0))
        srv.settimeout(2.0)
        port = srv.getsockname()[1]
        got = {}

        def rx():
            try:
                data, addr = srv.recvfrom(65535)
                got["data"] = data
            except Exception as e:  # pragma: no cover
                got["err"] = e

        t = threading.Thread(target=rx, daemon=True)
        t.start()
        payload = bytes.fromhex("45672857000d00000034")
        n = protopp.send(payload, {"host": "127.0.0.1", "port": port})
        t.join(2.0)
        srv.close()
        self.assertEqual(n, len(payload))
        self.assertEqual(got.get("data"), payload)
        self.assertNotIn("err", got)

    def test_send_dry_run(self):
        self.assertEqual(protopp.send(b"\x01\x02\x03", {"host": "127.0.0.1", "dry_run": True}), 3)


if __name__ == "__main__":
    unittest.main(verbosity=2)
