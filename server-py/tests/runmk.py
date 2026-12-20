"""a run the game and server accept (src/car.c samples_ok): n samples in area `area`, packed as yt::CSampler::Save writes them"""
import struct
def run(n, area=29):
    ss = [struct.pack("<4f4hiI3f2h", 400000.0 + 1500.0 * i, 0.0, 300.0, 30000.0, 0, 0, 0, 0, 4, area, 1.0, 0.0, 0.0, 1, 1) for i in range(n)]
    col = bytes(ss[i][j] for j in range(48) for i in range(n))
    raw = bytearray(len(col)); prev = 0
    for i, b in enumerate(col): raw[i] = (b - prev) & 0xFF; prev = b
    body = struct.pack("<III", 0x70426A, 1, area) + struct.pack("<3I", 200, 0, 3) + struct.pack("<I", n) + bytes(raw)
    return body + struct.pack("<I", sum(body) & 0xFFFFFFFF)
