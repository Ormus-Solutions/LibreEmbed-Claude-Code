#!/usr/bin/env python3
"""Check where a firmware ELF file will be stored in flash. Standard library only, Python 3.9 or newer.

check_image.py firmware.elf --app 0x08000000:0x7E000 --keep-out 0x0807E000:0x2000

Fails when a part of the image lies outside the application area, when the flash pages it needs reach into a
keep-out area (crash log, settings, bootloader), or when the vector table is not aligned to 512 bytes.
"""
import argparse
import struct
import sys

PAGE = 0x1000  # 4 KB: right for both DBANK modes


def area(text):
    start, size = (int(x, 0) for x in text.split(":"))
    if size <= 0:
        raise ValueError(text)
    return start, start + size


def load_ranges(data):
    """(start, end) in flash of every loaded segment, by load address."""
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError("not a 32-bit little-endian ELF file")
    phoff = struct.unpack_from("<I", data, 28)[0]
    phentsize, phnum = struct.unpack_from("<HH", data, 42)
    ranges = []
    for i in range(phnum):
        kind, _, _, paddr, filesz = struct.unpack_from("<5I", data, phoff + i * phentsize)
        if kind == 1 and filesz:
            ranges.append((paddr, paddr + filesz))
    return sorted(ranges)


def vector_address(data):
    """Address of the section .isr_vector, or None."""
    shoff = struct.unpack_from("<I", data, 32)[0]
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 46)
    names = struct.unpack_from("<I", data, shoff + shstrndx * shentsize + 16)[0]
    for i in range(shnum):
        name, _, _, addr = struct.unpack_from("<4I", data, shoff + i * shentsize)
        start = names + name
        if data[start:data.index(b"\0", start)] == b".isr_vector":
            return addr
    return None


def problems(ranges, vector, app, keep_out):
    found = []
    if not ranges:
        found.append("the file has nothing to load")
    for start, end in ranges:
        if start < app[0] or end > app[1]:
            found.append("0x%08X-0x%08X is outside the application area 0x%08X-0x%08X"
                         % (start, end - 1, app[0], app[1] - 1))
        first, last = start // PAGE * PAGE, -(-end // PAGE) * PAGE
        for low, high in keep_out:
            if first < high and last > low:
                found.append("pages 0x%08X-0x%08X reach into the keep-out area 0x%08X-0x%08X"
                             % (first, last - 1, low, high - 1))
    if vector is None:
        found.append("no .isr_vector section")
    elif vector % 512:
        found.append("vector table at 0x%08X is not aligned to 512 bytes" % vector)
    return found


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("elf")
    parser.add_argument("--app", required=True, type=area, metavar="START:SIZE")
    parser.add_argument("--keep-out", action="append", default=[], type=area, metavar="START:SIZE")
    args = parser.parse_args(argv)
    with open(args.elf, "rb") as f:
        data = f.read()
    try:
        ranges = load_ranges(data)
        found = problems(ranges, vector_address(data), args.app, args.keep_out)
    except (ValueError, struct.error) as e:
        found = [str(e)]
    if found:
        for text in found:
            print("check_image: ERROR: " + text, file=sys.stderr)
        return 1
    used, size = ranges[-1][1] - args.app[0], args.app[1] - args.app[0]
    print("check_image: %d of %d bytes (%.1f %%), ends at 0x%08X" % (used, size, 100.0 * used / size, ranges[-1][1]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
