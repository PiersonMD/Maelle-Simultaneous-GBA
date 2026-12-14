/*
    Copyright 2026 michyprima

    This file is part of Maelle.

    Maelle is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License
    as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
    version.

    Maelle is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
    warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
    details.

    You should have received a copy of the GNU General Public License along with Maelle. If not, see
    <https://www.gnu.org/licenses/>.
*/

// The DS BIOSes' decompressors that read their data through functions the caller gives (SWIs 0x12, 0x13 and 0x15),
// which have to run as code so they can call those. They work as the BIOSes' do, as checked against them with
// tests/hlebios: Open gets the source, destination and parameter and gives the header, whose upper 24 bits are the
// size, or a negative error; each byte or word is read by address; Close, if there is one, gets the address after the
// last one read, and a negative result from it is returned instead of the size

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

struct Callbacks {
    int (*open)(u32 src, u32 dst, u32 param);
    int (*close)(u32 src);
    u32 (*get8)(u32 src);
    u32 (*get16)(u32 src);
    u32 (*get32)(u32 src);
};

static int finish(const struct Callbacks *cb, u32 src, int result) {
    if (cb->close) {
        int closed = cb->close(src);
        if (closed < 0) return closed;
    }
    return result;
}

int lz77ByCallback16(u32 src, u32 dst, u32 param, const struct Callbacks *cb) {
    // LZ77 written a halfword at a time, so a byte waits for the next before it's stored, and copies read back from
    // what's been stored: a copy from the byte just before the pending one reads memory not written yet, as GBATEK
    // notes; an odd last byte is never stored
    int header = cb->open(src, dst, param);
    int remaining = header >> 8, result = remaining;
    u32 pos = src, pending = 0, shift = 0;
    if (header < 0) return finish(cb, pos + 1, header);
    pos = src + 3;
    while (remaining > 0) {
        u32 flags = cb->get8(++pos);
        for (int block = 8; block-- > 0; flags <<= 1) {
            if (!(flags & 0x80)) {
                pending |= cb->get8(++pos) << shift;
                remaining--;
                if (!(shift ^= 8)) {
                    *(volatile u16*)dst = pending;
                    dst += 2;
                    pending = 0;
                }
            }
            else {
                u32 first = cb->get8(++pos);
                int length = (first >> 4) + 3;
                u32 disp = (cb->get8(++pos) | ((first & 0xF) << 8)) + 1;
                u32 lane = (8 - shift) ^ ((disp & 1) << 3);
                remaining -= length;
                while (length-- > 0) {
                    u32 back = ((((8 - shift) >> 3) + disp) >> 1) << 1;
                    u32 half = *(volatile u16*)(dst - back);
                    lane ^= 8;
                    pending |= ((half & (0xFF << lane)) >> lane) << shift;
                    if (!(shift ^= 8)) {
                        *(volatile u16*)dst = pending;
                        dst += 2;
                        pending = 0;
                    }
                }
            }
            if (remaining <= 0) break;
        }
    }
    return finish(cb, pos + 1, result);
}

int rlByCallback16(u32 src, u32 dst, u32 param, const struct Callbacks *cb) {
    // Run-length data written a halfword at a time, the same way
    int header = cb->open(src, dst, param);
    int remaining = header >> 8, result = remaining;
    u32 pos = src, pending = 0, shift = 0;
    if (header < 0) return finish(cb, pos + 1, header);
    pos = src + 3;
    while (remaining > 0) {
        u32 flag = cb->get8(++pos);
        int count = flag & 0x7F;
        if (!(flag & 0x80)) {
            count += 1;
            remaining -= count;
            while (count-- > 0) {
                pending |= cb->get8(++pos) << shift;
                if (!(shift ^= 8)) {
                    *(volatile u16*)dst = pending;
                    dst += 2;
                    pending = 0;
                }
            }
        }
        else {
            count += 3;
            remaining -= count;
            u32 value = cb->get8(++pos);
            while (count-- > 0) {
                pending |= value << shift;
                if (!(shift ^= 8)) {
                    *(volatile u16*)dst = pending;
                    dst += 2;
                    pending = 0;
                }
            }
        }
    }
    return finish(cb, pos + 1, result);
}

int huffByCallback(u32 src, u32 dst, u8 *temp, const struct Callbacks *cb) {
    // Huffman data: the tree is copied into the temporary buffer byte by byte, then the bitstream is read a word at
    // a time, most significant bit first, and the output written a word at a time
    int header = cb->open(src, dst, (u32)temp);
    u32 bits = header & 0xF, perWord = (bits & 7) + 4, top = 32 - bits;
    int remaining = header >> 8, result = remaining;
    if (header < 0) return finish(cb, src, header);
    src += 4;
    u32 size = cb->get8(src);
    temp[0] = size;
    for (u32 i = 1; i < size * 2 + 2; i++)
        temp[i] = cb->get8(++src);
    src++;
    u8 *root = temp + 1, *node = root;
    u32 count = 0, value = 0;
    while (remaining > 0) {
        u32 word = cb->get32(src);
        src += 4;
        for (int bit = 32; bit-- > 0; word <<= 1) {
            u32 entry = *node, right = word >> 31;
            node = (u8*)(((((u32)node >> 1) + (entry & 0x3F) + 1) << 1) + right);
            if ((entry << right) & 0x80) {
                value = (value >> bits) | (*node << top);
                node = root;
                if (++count == perWord) {
                    *(volatile u32*)dst = value;
                    dst += 4;
                    remaining -= 4;
                    count = 0;
                }
            }
            if (remaining <= 0) break;
        }
    }
    return finish(cb, src, result);
}
