# Copyright 2026 michyprima
# Makes data.h for the DS BIOS test: LZ77, run-length and Huffman data in the BIOS's formats, from fixed inputs
import random, struct, sys, heapq

def lz77(data, zero_disp=False):
    # Greedy LZ77 with copies of 3 to 18 bytes up to 4096 back; with zero_disp, copies from the byte just before
    # use displacement field 0, which the 16-bit BIOS functions get wrong (GBATEK)
    out = bytearray(struct.pack('<I', (len(data) << 8) | 0x10))
    i = 0
    while i < len(data):
        flag_pos = len(out); out.append(0); flags = 0
        for b in range(8):
            if i >= len(data): break
            best_len, best_disp = 0, 0
            for d in range(1, min(i, 4096) + 1):
                if d == 1 and not zero_disp: continue
                l = 0
                while l < 18 and i + l < len(data) and data[i + l] == data[i + l - d]: l += 1
                if l > best_len: best_len, best_disp = l, d
            if best_len >= 3:
                flags |= 0x80 >> b
                disp = best_disp - 1
                out += bytes([((best_len - 3) << 4) | (disp >> 8), disp & 0xFF])
                i += best_len
            else:
                out.append(data[i]); i += 1
        out[flag_pos] = flags
    while len(out) % 4: out.append(0)
    return bytes(out)

def rl(data):
    out = bytearray(struct.pack('<I', (len(data) << 8) | 0x30))
    i = 0
    while i < len(data):
        run = 1
        while run < 130 and i + run < len(data) and data[i + run] == data[i]: run += 1
        if run >= 3:
            out += bytes([0x80 | (run - 3), data[i]]); i += run
        else:
            j = i
            while j < len(data) and j - i < 128:
                if j + 2 < len(data) and data[j] == data[j + 1] == data[j + 2]: break
                j += 1
            out.append(j - i - 1); out += data[i:j]; i = j
    while len(out) % 4: out.append(0)
    return bytes(out)

def huffman(data, bits):
    symbols = []
    for byte in data:
        if bits == 4: symbols += [byte & 0xF, byte >> 4]
        else: symbols.append(byte)
    counts = {}
    for s in symbols: counts[s] = counts.get(s, 0) + 1
    heap = [(c, n, s) for n, (s, c) in enumerate(sorted(counts.items()))]
    if len(heap) == 1: heap.append((0, 999, (heap[0][2] + 1) & ((1 << bits) - 1)))
    heapq.heapify(heap); n = 1000
    while len(heap) > 1:
        a = heapq.heappop(heap); b = heapq.heappop(heap)
        heapq.heappush(heap, (a[0] + b[0], n, (a[2], b[2]))); n += 1
    root = heap[0][2]
    # Lay the tree out breadth first: each internal node's two children go in the next free pair
    table = [0, 0]; queue = [(root, 1)]; codes = {}
    def code_walk(node, code):
        if isinstance(node, tuple): code_walk(node[0], code + '0'); code_walk(node[1], code + '1')
        else: codes[node] = code
    code_walk(root, '')
    while queue:
        node, pos = queue.pop(0)
        slot = len(table); table += [0, 0]
        offset = (slot - (pos & ~1) - 2) // 2
        assert 0 <= offset < 64, 'tree too deep for the format'
        value = offset
        for k, child in enumerate(node):
            if isinstance(child, tuple):
                queue.append((child, slot + k))
            else:
                value |= 0x80 >> k
                table[slot + k] = child
        table[pos] = value
    while (len(table) + 4) % 4: table.append(0)
    table[0] = len(table) // 2 - 1
    stream = ''.join(codes[s] for s in symbols)
    while len(stream) % 32: stream += '0'
    out = bytearray(struct.pack('<I', (len(data) << 8) | 0x20 | bits)) + bytes(table)
    for i in range(0, len(stream), 32): out += struct.pack('<I', int(stream[i:i + 32], 2))
    return bytes(out)

def diff(data, size):
    # Differences between units of 1 or 2 bytes, from the first unit on
    out = bytearray(struct.pack('<I', (len(data) << 8) | 0x80 | size))
    prev = 0
    for i in range(0, len(data), size):
        value = int.from_bytes(data[i:i + size], 'little')
        out += ((value - prev) & ((1 << (8 * size)) - 1)).to_bytes(size, 'little')
        prev = value
    while len(out) % 4: out.append(0)
    return bytes(out)

random.seed(58)
def sample(size, alphabet):
    data = bytearray()
    while len(data) < size:
        if random.random() < 0.4 and len(data) > 4:
            start = random.randrange(len(data)); data += data[start:start + random.randrange(3, 20)]
        elif random.random() < 0.3:
            data += bytes([random.choice(alphabet)]) * random.randrange(3, 40)
        else:
            data.append(random.choice(alphabet))
    return bytes(data[:size])

small = list(range(20)) + [0x41, 0x80, 0xFE, 0xFF]
cases = [('lz', lz77(sample(400, small))), ('lz', lz77(sample(333, small))), ('lz', lz77(sample(300, small), True)),
    ('rl', rl(sample(400, small))), ('rl', rl(sample(257, small))), ('h4', huffman(sample(400, list(range(256))), 4)),
    ('h8', huffman(sample(400, small), 8)), ('h8', huffman(sample(130, small), 8)),
    ('d8', diff(sample(300, list(range(256))), 1)), ('d16', diff(sample(302, list(range(256))), 2)),
    ('raw', bytes(random.randrange(256) for _ in range(64)))]

with open(sys.argv[1], 'w') as f:
    f.write('// Generated by gen.py\n')
    for i, (kind, data) in enumerate(cases):
        f.write('__attribute__((aligned(4))) static const unsigned char case%d[] = {\n' % i)
        for j in range(0, len(data), 16): f.write('    ' + ', '.join('0x%02X' % b for b in data[j:j + 16]) + ',\n')
        f.write('};\n')
    # The DS callback tests use the compressed ones, by SWI; the GBA tests use them all, by kind
    kinds = {'lz': 0x12, 'rl': 0x15, 'h4': 0x13, 'h8': 0x13}
    f.write('static const struct Case cases[] = {\n')
    for i, (kind, data) in enumerate(cases):
        if kind in kinds: f.write('    { %d, case%d, %d },\n' % (kinds[kind], i, len(data)))
    f.write('};\n')
    f.write('#define DATA_LZ case0, case1, case2\n#define DATA_RL case3, case4\n#define DATA_HUFF case5, case6, case7\n')
    f.write('#define DATA_DIFF8 case8\n#define DATA_DIFF16 case9\n#define DATA_RAW case10\n')
