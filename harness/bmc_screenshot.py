# SPDX-License-Identifier: GPL-3.0-or-later
"""Save one frame of the BMC's remote screen (KVM over IP). View only: never sends input.

Run through harness/astra-screenshot, which sets BMC_HOST, BMC_USER and IPMI_PASSWORD."""
import base64
import os
import ssl
import struct
import sys

import websocket
from PIL import Image

host, user, pw = os.environ["BMC_HOST"], os.environ["BMC_USER"], os.environ["IPMI_PASSWORD"]
auth = base64.b64encode(f"{user}:{pw}".encode()).decode()
ws = websocket.create_connection(f"wss://{host}/kvm/0", timeout=20, subprotocols=["binary"],
                                 header=[f"Authorization: Basic {auth}"],
                                 sslopt={"cert_reqs": ssl.CERT_NONE, "check_hostname": False})
buf = b""


def rd(n):
    global buf
    while len(buf) < n:
        d = ws.recv()
        if not d:
            sys.exit("connection closed")
        buf += d if isinstance(d, bytes) else d.encode("latin1")
    out, buf = buf[:n], buf[n:]
    return out


print("server", rd(12))
ws.send_binary(b"RFB 003.008\n")
types = rd(rd(1)[0])
print("security", list(types))
if 1 not in types:
    sys.exit("needs a VNC password")
ws.send_binary(b"\x01")
if rd(4) != bytes(4):
    sys.exit("security refused")
ws.send_binary(b"\x01")  # shared
w, h = struct.unpack(">HH", rd(4))
rd(16)
name = rd(struct.unpack(">I", rd(4))[0])
print("name", name, w, h)
img, left = Image.new("RGB", (w, h)), w * h
# 32-bit little-endian xRGB, raw rectangles only
ws.send_binary(struct.pack(">Bxxx4B3H3Bxxx", 0, 32, 24, 0, 1, 255, 255, 255, 16, 8, 0))
ws.send_binary(struct.pack(">BxHi", 2, 1, 0))
ws.send_binary(struct.pack(">BBHHHH", 3, 0, 0, 0, w, h))
while left > 0:
    t = rd(1)[0]
    if t == 0:
        rd(1)
        for _ in range(struct.unpack(">H", rd(2))[0]):
            x, y, rw, rh, e = struct.unpack(">HHHHi", rd(12))
            if e != 0:
                sys.exit(f"encoding {e} not handled")
            img.paste(Image.frombytes("RGB", (rw, rh), rd(rw * rh * 4), "raw", "BGRX"), (x, y))
            left -= rw * rh
        if left > 0:
            ws.send_binary(struct.pack(">BBHHHH", 3, 1, 0, 0, w, h))
    elif t == 3:
        rd(3); rd(struct.unpack(">I", rd(4))[0])
    elif t != 2:
        sys.exit(f"message {t}")
img.save(sys.argv[1])
print("saved", sys.argv[1])
