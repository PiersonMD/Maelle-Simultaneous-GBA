#!/usr/bin/env python3
# Reads the capturepolys.bin that a `./build-wiiu-debug.sh capture` build of Maelle writes next to capture.bin: for each 3D
# frame in its ring, the polygons and vertices the renderer got, the 3D rendering registers, and the texture and palette
# of the last 2 polygons with translucent texture formats. Without arguments past the file it lists the 3D frames; with a
# 3D frame ID (capture.py lists which ones each frame's rows came from) it prints that frame's registers and polygons
# The file has a header of 5 big-endian words (magic, slot count, slot size, polygon size, vertex size), then the slots,
# as src/core/frame_capture.h and Gpu3DRenderer::drawScanline lay them out
# Usage: capturepolys.py <capturepolys.bin> [3D frame ID]
import struct, sys

POLYGONS, VERTICES, TEXTURE, PALETTE = 2048, 6144, 0x10000, 64

def load(path):
    data = open(path, 'rb').read()
    magic, count, size, psize, vsize = struct.unpack('>5I', data[:20])
    assert magic == 0x504F4C59, hex(magic)
    assert (psize, vsize) == (32, 24), 'polygon or vertex layout differs from this reader'
    slots = {}
    for k in range(count):
        slot = data[20 + k * size:20 + (k + 1) * size]
        rid, pcount, vcount = struct.unpack('>3I', slot[:12])
        if rid:
            slots[rid] = (pcount, vcount, slot)
    return slots

def polygons(slot):
    pcount, vcount, data = slot
    pbase, vbase = 12, 12 + POLYGONS * 32
    out = []
    for i in range(pcount):
        p = data[pbase + i * 32:pbase + (i + 1) * 32]
        tex, pal = struct.unpack('>II', p[:8])
        sizes, sizet = struct.unpack('>HH', p[8:12])
        first, = struct.unpack('>H', p[18:20])
        size, wshift = p[20], struct.unpack('b', p[21:22])[0]
        poly = dict(index=i, texture=tex, palette=pal, sizeS=sizes, sizeT=sizet, format=p[12], size=size, wShift=wshift,
            wBuffer=p[22], crossed=p[23], mode=p[25], alpha=p[26], id=p[27], transNewDepth=p[28], depthEqual=p[29],
            fog=p[30], vertices=[])
        for k in range(size):
            o = vbase + (first + k) * 24
            poly['vertices'].append(struct.unpack('>iiiihhI', data[o:o + 24]))
        out.append(poly)
    return out

def registers(slot):
    data = slot[2]
    base = 12 + POLYGONS * 32 + VERTICES * 24
    disp, clear, fogc, cdepth, fogoff, aref = struct.unpack('>6I', data[base:base + 24])
    regs = dict(disp3DCnt=disp, clearColor=clear, fogColor=fogc, clearDepth=cdepth, fogOffset=fogoff, alphaTestRef=aref,
        fogTable=list(data[base + 24:base + 56]),
        edgeColor=list(struct.unpack('>8H', data[base + 56:base + 72])),
        toonTable=list(struct.unpack('>32H', data[base + 72:base + 136])))
    textures = []
    o = base + 128
    for k in range(2):
        index, tex, pal, size = struct.unpack('>4I', data[o:o + 16])
        if size:
            textures.append(dict(polygon=index, texture=tex, palette=pal, texels=data[o + 16:o + 16 + size],
                colors=data[o + 16 + TEXTURE:o + 16 + TEXTURE + PALETTE]))
        o += 16 + TEXTURE + PALETTE
    return regs, textures

def main():
    slots = load(sys.argv[1])
    if len(sys.argv) < 3:
        for rid in sorted(slots):
            print(f'3D frame {rid}: {slots[rid][0]} polygons, {slots[rid][1]} vertices')
        return
    slot = slots[int(sys.argv[2])]
    regs, textures = registers(slot)
    for k, v in regs.items():
        print(f'{k}: {v:X}' if isinstance(v, int) else f'{k}: {v}')
    for t in textures:
        print(f'texture of polygon {t["polygon"]}: address {t["texture"]:X}, palette {t["palette"]:X}, {len(t["texels"])} bytes')
    for p in polygons(slot):
        print(f'{p["index"]}: format {p["format"]} texture {p["texture"]:X} mode {p["mode"]} alpha {p["alpha"]} id {p["id"]}'
            f' equal {p["depthEqual"]} newdepth {p["transNewDepth"]} fog {p["fog"]} wbuffer {p["wBuffer"]} |'
            + ' '.join('(%d,%d z%d w%d s%d t%d c%05X)' % v for v in p['vertices']))

main()
