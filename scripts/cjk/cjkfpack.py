#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
#
# Pack a raw CJKF v1 sparse font blob into the LZ4 block-compressed
# variant described in include/linux/cjk_sparse.h (flag
# CJK_SPARSE_FLAG_LZ4_BLOCKS).
#
# The glyph area is split into fixed-size blocks; each block is
# compressed with LZ4 (high-compression mode when liblz4 provides it)
# and stored raw when compression does not shrink it.  A 7-byte block
# directory (u32 file offset, u16 stored length, u8 flags with bit 0 =
# raw) is inserted after the page directory, page data offsets become
# offsets into the uncompressed stream, and the block size goes into
# the header's reserved[0..3].
#
# The packer validates its own output: it re-parses the container,
# decompresses every block and compares the stream with the input.
#
# Requires liblz4 (ctypes, liblz4.so.1).
#
# Usage:
#   cjkfpack.py INPUT.cjkf -o OUTPUT.cjkf [--block-size 8192]
#   cjkfpack.py --emit-test-blob > lz4-fixture.h
#
# --emit-test-blob builds the synthetic blob used by the KUnit tests
# (three pages, 48 glyphs, wide glyphs straddling block boundaries and
# incompressible blocks stored raw) and prints it as two C arrays.

import argparse
import ctypes
import struct
import sys

HEADER = struct.Struct("<4sHBBHHHHIIIIIHHI20s")
PAGE_ENTRY = struct.Struct("<IB3xI32s32s")
HEADER_SIZE = HEADER.size
FLAG_WIDE = 0x0001
FLAG_LZ4_BLOCKS = 0x0002
BLOCK_ENTRY = 7
BLOCK_RAW = 0x01
MIN_BLOCK = 512
MAX_BLOCK = 8192

lz4 = ctypes.CDLL("liblz4.so.1")
lz4.LZ4_compressBound.restype = ctypes.c_int
lz4.LZ4_compressBound.argtypes = [ctypes.c_int]
lz4.LZ4_compress_default.restype = ctypes.c_int
lz4.LZ4_compress_default.argtypes = [ctypes.c_char_p, ctypes.c_char_p,
				     ctypes.c_int, ctypes.c_int]
lz4.LZ4_compress_HC.restype = ctypes.c_int
lz4.LZ4_compress_HC.argtypes = [ctypes.c_char_p, ctypes.c_char_p,
				ctypes.c_int, ctypes.c_int, ctypes.c_int]
lz4.LZ4_decompress_safe.restype = ctypes.c_int
lz4.LZ4_decompress_safe.argtypes = [ctypes.c_char_p, ctypes.c_char_p,
				    ctypes.c_int, ctypes.c_int]


def lz4_compress(block, level):
	cap = lz4.LZ4_compressBound(len(block))
	dst = ctypes.create_string_buffer(cap)
	if level:
		n = lz4.LZ4_compress_HC(block, dst, len(block), cap, level)
	else:
		n = lz4.LZ4_compress_default(block, dst, len(block), cap)
	if n <= 0:
		raise SystemExit("liblz4 compression failed")
	return dst.raw[:n]


def lz4_decompress(comp, out_len):
	dst = ctypes.create_string_buffer(out_len)
	n = lz4.LZ4_decompress_safe(comp, dst, len(comp), out_len)
	if n != out_len:
		raise SystemExit(f"liblz4 round-trip mismatch ({n} != {out_len})")
	return dst.raw


def parse_raw(blob):
	(magic, version, cell_w, cell_h, narrow, wide, flags, pages,
	 dir_off, glyph_off, glyph_len, lic_off, lic_len,
	 baseline, em, uv, _res) = HEADER.unpack_from(blob, 0)
	if magic != b"CJKF" or version != 1:
		raise SystemExit("input is not a CJKF v1 blob")
	if flags & FLAG_LZ4_BLOCKS:
		raise SystemExit("input is already LZ4 packed")
	if flags & ~FLAG_WIDE:
		raise SystemExit("input has unknown flags")
	if dir_off + pages * PAGE_ENTRY.size > glyph_off or \
	   glyph_off + glyph_len > len(blob):
		raise SystemExit("input areas overlap or exceed the file")
	entries = []
	prev_end = glyph_off
	for i in range(pages):
		page_id, ptype, data, cov, wbm = \
			PAGE_ENTRY.unpack_from(blob, dir_off + i * PAGE_ENTRY.size)
		if ptype != 6:
			raise SystemExit(f"page {page_id:#x}: unsupported type")
		count = sum(bin(b).count("1") for b in cov)
		wid = sum(bin(b).count("1") for b in wbm)
		size = (count + wid) * narrow
		if data != prev_end or data + size > glyph_off + glyph_len:
			raise SystemExit(f"page {page_id:#x}: non-contiguous block")
		entries.append((page_id, data, cov, wbm))
		prev_end = data + size
	return {
		"blob": blob, "cell_w": cell_w, "cell_h": cell_h,
		"narrow": narrow, "wide": wide, "flags": flags,
		"pages": entries, "dir_off": dir_off, "glyph_off": glyph_off,
		"glyph_len": glyph_len, "lic_off": lic_off, "lic_len": lic_len,
		"baseline": baseline, "em": em, "uv": uv,
	}


def pack(raw, block_size, hc_level):
	if block_size < MIN_BLOCK or block_size > MAX_BLOCK or \
	   block_size & (block_size - 1):
		raise SystemExit("block size must be a power of two, "
				 f"{MIN_BLOCK}..{MAX_BLOCK}")
	stream = raw["blob"][raw["glyph_off"]:
			     raw["glyph_off"] + raw["glyph_len"]]
	nblocks = (len(stream) + block_size - 1) // block_size
	blocks = []
	for i in range(nblocks):
		block = stream[i * block_size:(i + 1) * block_size]
		comp = lz4_compress(block, hc_level)
		if len(comp) < len(block):
			blocks.append((comp, 0))
		else:
			blocks.append((block, BLOCK_RAW))

	dir_off = raw["dir_off"]
	block_dir_off = dir_off + len(raw["pages"]) * PAGE_ENTRY.size
	glyph_off = block_dir_off + nblocks * BLOCK_ENTRY
	glyph_off = (glyph_off + 3) & ~3
	area = bytearray()
	dir_area = bytearray()
	for comp, flags in blocks:
		dir_area += struct.pack("<IHB", glyph_off + len(area), len(comp),
					flags)
		area += comp

	hdr = bytearray(HEADER.pack(
		b"CJKF", 1, raw["cell_w"], raw["cell_h"],
		raw["narrow"], raw["wide"],
		raw["flags"] | FLAG_LZ4_BLOCKS, len(raw["pages"]),
		dir_off, glyph_off, len(area), raw["lic_off"],
		raw["lic_len"], raw["baseline"], raw["em"], raw["uv"],
		b"\0" * 20))
	struct.pack_into("<I", hdr, HEADER_SIZE - 20, block_size)

	page_area = bytearray()
	for page_id, data, cov, wbm in raw["pages"]:
		page_area += PAGE_ENTRY.pack(page_id, 6,
					     data - raw["glyph_off"], cov, wbm)

	out = bytearray(hdr)
	out += raw["blob"][raw["lic_off"]:raw["lic_off"] + raw["lic_len"]]
	out += page_area
	out += dir_area
	out += bytes(glyph_off - len(out))
	out += area
	decoded = decode(out)
	if decoded != stream:
		raise SystemExit("self-check: decoded stream differs from input")
	stats = {
		"stream": len(stream), "blocks": nblocks, "block_size": block_size,
		"raw_blocks": sum(1 for _c, f in blocks if f & BLOCK_RAW),
		"container": len(out),
	}
	return bytes(out), stats


def decode(blob):
	(magic, version, cell_w, cell_h, narrow, wide, flags, pages,
	 dir_off, glyph_off, glyph_len, lic_off, lic_len,
	 _baseline, _em, _uv, _res) = HEADER.unpack_from(blob, 0)
	if magic != b"CJKF" or version != 1 or \
	   not flags & FLAG_LZ4_BLOCKS:
		raise SystemExit("not an LZ4-packed CJKF v1 blob")
	block_size = struct.unpack_from("<I", blob, HEADER_SIZE - 20)[0]
	if block_size < MIN_BLOCK or block_size > MAX_BLOCK or \
	   block_size & (block_size - 1):
		raise SystemExit("bad block size in header")
	stream_len = 0
	for i in range(pages):
		page_id, ptype, data, cov, wbm = \
			PAGE_ENTRY.unpack_from(blob, dir_off + i * PAGE_ENTRY.size)
		if ptype != 6 or data != stream_len:
			raise SystemExit(f"page {page_id:#x}: bad offset/type")
		count = sum(bin(b).count("1") for b in cov)
		wid = sum(bin(b).count("1") for b in wbm)
		stream_len += (count + wid) * narrow
	nblocks = (stream_len + block_size - 1) // block_size
	block_dir_off = dir_off + pages * PAGE_ENTRY.size
	if block_dir_off + nblocks * BLOCK_ENTRY > glyph_off:
		raise SystemExit("block directory overlaps the glyph area")
	stream = bytearray()
	prev_end = glyph_off
	for i in range(nblocks):
		boff, blen, bflags = struct.unpack_from(
			"<IHB", blob, block_dir_off + i * BLOCK_ENTRY)
		expect = min(block_size, stream_len - i * block_size)
		if bflags & ~BLOCK_RAW or not blen or boff < prev_end or \
		   boff + blen > glyph_off + glyph_len:
			raise SystemExit(f"block {i}: bad entry")
		comp = bytes(blob[boff:boff + blen])
		if bflags & BLOCK_RAW:
			if blen != expect:
				raise SystemExit(f"block {i}: raw length")
			stream += comp
		else:
			if blen >= expect:
				raise SystemExit(f"block {i}: compressed length")
			stream += lz4_decompress(comp, expect)
		prev_end = boff + blen
	return bytes(stream)


# --------------------------------------------------------------------
# Synthetic fixture for the KUnit tests: three pages, 48 glyphs, a
# 1072-byte stream in blocks of 512.  A wide glyph starts at 496 and
# another at 1008, so both block boundaries splice two blocks; page 1
# and page 2 glyphs are pseudo-random so their blocks stay raw.

TEST_LICENSE = b"SPDX-License-Identifier: GPL-2.0\n"
TEST_BLOCK = 512
TEST_PAGES = [
	# page id, widths ([2, 1] * 8: wide glyphs at even indices)
	(0x4e, [2, 1] * 8, "pattern"),
	(0x65, [1] * 7 + [2] * 9, "random"),
	(0x66, [1] * 14 + [2] * 2, "random"),
]


def xorshift(state):
	state ^= (state << 13) & 0xffffffff
	state ^= state >> 17
	state ^= (state << 5) & 0xffffffff
	return state & 0xffffffff


def glyph_bytes(kind, g, size):
	if kind == "pattern":
		return bytes(0xff if (j % 16) == (g % 16) else 0
			     for j in range(size))
	state = (0x12345678 ^ (g * 2654435761)) & 0xffffffff
	out = bytearray()
	for _ in range(size):
		state = xorshift(state)
		out.append(state & 0xff)
	return bytes(out)


def build_test_blob():
	cell_w, cell_h, narrow, wide = 8, 16, 16, 32
	pages = []
	stream = bytearray()
	for page_index, (page_id, widths, kind) in enumerate(TEST_PAGES):
		cov = bytearray(32)
		wbm = bytearray(32)
		for idx in range(16):
			cov[idx >> 3] |= 1 << (idx & 7)
			if widths[idx] == 2:
				wbm[idx >> 3] |= 1 << (idx & 7)
			g = page_index * 16 + idx
			stream += glyph_bytes(kind, g, wide if widths[idx] == 2
					      else narrow)
		pages.append((page_id, bytes(cov), bytes(wbm)))
	dir_off = HEADER_SIZE + len(TEST_LICENSE)
	glyph_off = dir_off + len(pages) * PAGE_ENTRY.size
	hdr = HEADER.pack(b"CJKF", 1, cell_w, cell_h, narrow, wide,
			  FLAG_WIDE, len(pages), dir_off, glyph_off,
			  len(stream), HEADER_SIZE, len(TEST_LICENSE),
			  cell_h - 3, cell_h, 0x0f00, b"\0" * 20)
	out = bytearray(hdr)
	out += TEST_LICENSE
	off = glyph_off
	for page_id, cov, wbm in pages:
		out += PAGE_ENTRY.pack(page_id, 6, off, cov, wbm)
		count = sum(bin(b).count("1") for b in cov)
		wid = sum(bin(b).count("1") for b in wbm)
		off += (count + wid) * narrow
	out += stream
	return bytes(out)


def emit_c_array(f, name, data):
	f.write(f"static const u8 {name}[{len(data)}] = {{\n")
	for i in range(0, len(data), 12):
		f.write("\t" + " ".join(f"0x{b:02x}," for b in data[i:i + 12]) +
			"\n")
	f.write("};\n\n")


def emit_test_blob():
	raw = build_test_blob()
	raw_parsed = parse_raw(raw)
	packed, stats = pack(raw_parsed, TEST_BLOCK, 12)
	out = sys.stdout
	out.write("/* Generated by scripts/cjk/cjkfpack.py --emit-test-blob;\n")
	out.write(" * do not edit.  Synthetic CJKF v1 fixture: 3 pages, 48\n")
	out.write(f" * glyphs, {stats['stream']}-byte stream, {TEST_BLOCK}-byte blocks,\n")
	out.write(f" * {stats['raw_blocks']} of {stats['blocks']} blocks stored raw.\n")
	out.write(" */\n\n")
	out.write(f"#define CJK_LZ4_TEST_RAW_SIZE {len(raw)}\n")
	out.write(f"#define CJK_LZ4_TEST_BLOB_SIZE {len(packed)}\n")
	out.write(f"#define CJK_LZ4_TEST_STREAM_SIZE {stats['stream']}\n")
	out.write(f"#define CJK_LZ4_TEST_BLOCK_SIZE {TEST_BLOCK}\n")
	out.write(f"#define CJK_LZ4_TEST_GLYPHS 48\n\n")
	emit_c_array(out, "cjk_lz4_test_raw", raw)
	emit_c_array(out, "cjk_lz4_test_blob", packed)


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("input", nargs="?")
	ap.add_argument("-o", "--output")
	ap.add_argument("--block-size", type=int, default=8192)
	ap.add_argument("--no-hc", action="store_true",
			help="use LZ4_compress_default instead of HC level 12")
	ap.add_argument("--emit-test-blob", action="store_true",
			help="print the KUnit fixture instead of packing a file")
	args = ap.parse_args()

	if args.emit_test_blob:
		emit_test_blob()
		return
	if not args.input or not args.output:
		sys.exit("usage: cjkfpack.py INPUT.cjkf -o OUTPUT.cjkf "
			 "[--block-size N] [--no-hc]")

	blob = open(args.input, "rb").read()
	raw = parse_raw(blob)
	packed, stats = pack(raw, args.block_size, 0 if args.no_hc else 12)
	with open(args.output, "wb") as f:
		f.write(packed)
	print(f"{args.input} -> {args.output}: {stats['container']} B "
	      f"({100.0 * stats['container'] / len(blob):.1f}% of {len(blob)}), "
	      f"{stats['blocks']} blocks of {stats['block_size']} B, "
	      f"{stats['raw_blocks']} raw, stream {stats['stream']} B",
	      file=sys.stderr)


if __name__ == "__main__":
	main()
