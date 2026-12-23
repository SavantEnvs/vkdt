#!/usr/bin/env python3
"""Regenerates the non-jpg seed files under mayhem/fuzz_i-*/testsuite/ (jpg seeds come from libjpeg)."""
import gzip, os, struct
here = os.path.dirname(os.path.abspath(__file__))
def w(t, name, data):
    d = os.path.join(here, t if t.startswith("fuzz_") else "fuzz_i-" + t, "testsuite"); os.makedirs(d, exist_ok=True)
    open(os.path.join(d, name), "wb").write(data)
# PFM: colour and grey, 4x2
w("pfm", "rgb.pfm", b"PF\n4 2\n-1.0\n" + struct.pack("<24f", *[i / 24 for i in range(24)]))
w("pfm", "grey.pfm", b"f\n4 2\n-1.0\n" + struct.pack("<8f", *[i / 8 for i in range(8)]))
# Radiance HDR: flat (uncompressed) and new-style RLE scanlines, 8x2
hdr = b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 8\n"
w("hdr", "flat.hdr", hdr + bytes([128, 64, 32, 129] * 16))
line = bytes([2, 2, 0, 8])
for ch in range(4): line += bytes([128 + 8, 100 + 10 * ch])
w("hdr", "rle.hdr", hdr + line + line)
# LUT: header magic 1234, version 2, channels, datatype, wd, ht
def lut(ch, dt, wd, ht, sz):
    return struct.pack("<IHBBII", 1234, 2, ch, dt, wd, ht) + bytes(range(256)) * (wd * ht * ch * sz // 256 + 1)
w("lut", "rgba_ui8.lut", lut(4, 2, 4, 4, 1)[:12 + 64])
w("lut", "rgb_f32.lut", lut(3, 1, 2, 2, 4)[:12 + 48])
w("lut", "ssbo_f16.lut", lut(2, 16, 4, 2, 2)[:12 + 32])
# OBJ
w("obj", "tri.obj", b"# cube bit\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\nf 2/2/1 4/3/1 3/1/1\n")
w("obj", "quad.obj", b"v -1 -1 0\nv 1 -1 0\nv 1 1 0\nv -1 1 0\nf 1 2 3 4\n")
# BC1 (gzip): 'bc1z' version 1 wd ht + 8 bytes per 4x4 block
w("bc1", "8x8.bc1", gzip.compress(b"bc1z" + struct.pack("<III", 1, 8, 8) + bytes(range(32))))

# OpenEXR: uncompressed scanline image, 4x2, half B/G/R channels
def attr(name, typ, val): return name.encode() + b"\0" + typ.encode() + b"\0" + struct.pack("<i", len(val)) + val
def chan(n): return n.encode() + b"\0" + struct.pack("<iBBBBii", 1, 0, 0, 0, 0, 1, 1)
wd, ht = 4, 2
hdr = struct.pack("<ii", 20000630, 2)
hdr += attr("channels", "chlist", chan("B") + chan("G") + chan("R") + b"\0")
hdr += attr("compression", "compression", b"\0")
hdr += attr("dataWindow", "box2i", struct.pack("<iiii", 0, 0, wd - 1, ht - 1))
hdr += attr("displayWindow", "box2i", struct.pack("<iiii", 0, 0, wd - 1, ht - 1))
hdr += attr("lineOrder", "lineOrder", b"\0")
hdr += attr("pixelAspectRatio", "float", struct.pack("<f", 1.0))
hdr += attr("screenWindowCenter", "v2f", struct.pack("<ff", 0, 0))
hdr += attr("screenWindowWidth", "float", struct.pack("<f", 1.0))
hdr += b"\0"
chunk = 8 + 3 * wd * 2
off = len(hdr) + 8 * ht
body = b"".join(struct.pack("<Q", off + i * (chunk)) for i in range(ht))
for y in range(ht):
    px = b"".join(struct.pack("<H", 0x3800 + 0x100 * c + 16 * x + y) for c in range(3) for x in range(wd))
    body += struct.pack("<ii", y, len(px)) + px
w("exr", "half.exr", hdr + body)

# ICC display profile for tools/read-icc: 128 byte header, tag table (rXYZ gXYZ bXYZ rTRC gTRC bTRC), tag data.
# All big endian. XYZ tags hold s15Fixed16 numbers (the sRGB primaries, D50 adapted), curv tags one u8Fixed8 gamma.
def be32(v): return struct.pack(">I", v & 0xffffffff)
def icc(gamma_u8f8):
    names = [b"rXYZ", b"gXYZ", b"bXYZ", b"rTRC", b"gTRC", b"bTRC"]
    prim = [(0.4360, 0.2225, 0.0139), (0.3851, 0.7169, 0.0971), (0.1431, 0.0606, 0.7141)]
    base = 128 + 4 + 12 * len(names)
    data, table = b"", b""
    for i, n in enumerate(names):
        if n.endswith(b"XYZ"):
            blk = b"XYZ " + bytes(4) + b"".join(be32(int(round(c * 65536))) for c in prim[i])
        else:
            blk = b"curv" + bytes(4) + be32(1) + struct.pack(">H", gamma_u8f8) + bytes(2)
        table += n + be32(base + len(data)) + be32(len(blk))
        data += blk
    hdr = be32(base + len(data)) + b"lcms" + be32(0x02400000) + b"mntrRGB XYZ " + bytes(128 - 24)
    return hdr[:128] + be32(len(names)) + table + data
w("fuzz_read-icc", "srgb.icc", icc(0x0233))
w("fuzz_read-icc", "gamma18.icc", icc(0x01cd))

# Minimal DNG for the i-raw module (rawspeed): 8x8, 16 bit uncompressed, RGGB CFA, one strip.
def dng():
    wd = ht = 8
    pix = b"".join(struct.pack("<H", 1000 + 37 * (y * wd + x)) for y in range(ht) for x in range(wd))
    def rat(n, d=1000): return struct.pack("<ii", n, d)
    ents = []  # (tag, type, count, payload)
    def short(t, *v): ents.append((t, 3, len(v), struct.pack("<%dH" % len(v), *v)))
    def long_(t, *v): ents.append((t, 4, len(v), struct.pack("<%dI" % len(v), *v)))
    def byte(t, *v): ents.append((t, 1, len(v), bytes(v)))
    def asc(t, s): ents.append((t, 2, len(s) + 1, s.encode() + b"\0"))
    long_(254, 0); long_(256, wd); long_(257, ht); short(258, 16); short(259, 1); short(262, 32803)
    asc(271, "vkdt"); asc(272, "seed")
    ents.append((273, 4, 1, None))  # StripOffsets, patched below
    short(274, 1); short(277, 1); long_(278, ht); long_(279, len(pix)); short(284, 1)
    short(33421, 2, 2); byte(33422, 0, 1, 1, 2); byte(50706, 1, 4, 0, 0); asc(50708, "vkdt seed")
    short(50714, 0); short(50717, 4095)
    ents.append((50721, 10, 9, b"".join(rat(v) for v in (1000, 0, 0, 0, 1000, 0, 0, 0, 1000))))
    ents.append((50728, 5, 3, b"".join(struct.pack("<II", 1000, 1000) for _ in range(3))))
    short(50778, 21)
    ents.sort(key=lambda e: e[0])
    ifd_len = 2 + 12 * len(ents) + 4
    extra_off = 8 + ifd_len
    extra = b""
    body = struct.pack("<H", len(ents))
    data_start = extra_off + sum((len(e[3]) + 1) & ~1 for e in ents if e[3] is not None and len(e[3]) > 4)
    for t, ty, cnt, pay in ents:
        if pay is None: pay = struct.pack("<I", data_start)
        if len(pay) > 4:
            body += struct.pack("<HHII", t, ty, cnt, extra_off + len(extra)); extra += pay + bytes(len(pay) & 1)
        else:
            body += struct.pack("<HHI", t, ty, cnt) + pay.ljust(4, b"\0")
    body += struct.pack("<I", 0)
    assert extra_off + len(extra) == data_start
    return b"II*\0" + struct.pack("<I", 8) + body + extra + pix
w("raw", "seed.dng", dng())

# MotionCam .mcraw for the i-mcraw module: container header, camera metadata, one frame (64x4, every block 0 bits wide with
# reference 0x123), its metadata, then the index and the footer. See Container.hpp / RawData.cpp of motioncam-decoder.
import json
def mcraw():
    cam = {"blackLevel": [64, 64, 64, 64], "whiteLevel": 1023, "sensorArrangment": "rggb",
           "colorMatrix1": [1, 0, 0, 0, 1, 0, 0, 0, 1], "apertures": [1.8], "focalLengths": [4.4],
           "extraData": {"audioSampleRate": 48000, "audioChannels": 2,
                         "postProcessSettings": {"metadata": {"build.model": "seed", "build.manufacturer": "vkdt"}}}}
    frame = {"width": 64, "height": 4, "compressionType": 7, "asShotNeutral": [0.5, 1.0, 0.6], "originalWidth": 64,
             "originalHeight": 4, "lensShadingMapWidth": 2, "lensShadingMapHeight": 2, "lensShadingMap": [[1.0] * 4] * 4}
    meta_block = lambda b: struct.pack("<II", 3, len(b)) + b
    def block_meta(ref): return struct.pack("<I", 64) + bytes([ref >> 8, ref & 255])  # one 64 entry block, 0 bits, reference
    buf = struct.pack("<IIII", 64, 4, 16, 16 + 6) + block_meta(0) + block_meta(0x123)
    out = b"MOTION " + bytes([3]) + meta_block(json.dumps(cam).encode())
    frame_off = len(out)
    out += struct.pack("<II", 2, len(buf)) + buf + meta_block(json.dumps(frame).encode())
    idx_off = len(out)
    out += struct.pack("<qq", frame_off, 1000)
    out += struct.pack("<II", 0, 0) + struct.pack("<Iiq", 0x8A905612, 1, idx_off)
    return out
w("mcraw", "seed.mcraw", mcraw())
