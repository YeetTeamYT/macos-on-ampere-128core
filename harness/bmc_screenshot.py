# SPDX-License-Identifier: GPL-3.0-or-later
"""Save one frame of the BMC's remote screen (KVM over IP). View only: never sends input.

Run through harness/astra-screenshot, which sets BMC_HOST, BMC_USER and IPMI_PASSWORD."""
import base64
import io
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
# Ask for raw only: the placeholder frame sent first is easy to skip then, and real frames come as Tight JPEG anyway.
ws.send_binary(struct.pack(">BxHi", 2, 1, 0))
ws.send_binary(struct.pack(">BBHHHH", 3, 0, 0, 0, w, h))
while True:
    t = rd(1)[0]
    if t == 0:
        rd(1)
        for _ in range(struct.unpack(">H", rd(2))[0]):
            x, y, rw, rh, e = struct.unpack(">HHHHi", rd(12))
            if e == 0:
                rd(rw * rh * 4)
                continue
            if e != 7:
                sys.exit(f"encoding {e} not handled")
            jpeg = rd(1)[0] >> 4 == 9
            if not jpeg:
                sys.exit("Tight rectangle is not JPEG")
            size = shift = 0
            while True:
                b = rd(1)[0]
                size |= (b if shift == 14 else b & 0x7F) << shift
                shift += 7
                if shift == 21 or b < 0x80:
                    break
            img = Image.open(io.BytesIO(rd(size))).convert("RGB")
            img.save(sys.argv[1])
            print("saved", sys.argv[1], *img.size)
            sys.exit(0)
        ws.send_binary(struct.pack(">BBHHHH", 3, 1, 0, 0, w, h))
    elif t == 3:
        rd(3)
        rd(struct.unpack(">I", rd(4))[0])
    elif t != 2:
        sys.exit(f"message {t}")
