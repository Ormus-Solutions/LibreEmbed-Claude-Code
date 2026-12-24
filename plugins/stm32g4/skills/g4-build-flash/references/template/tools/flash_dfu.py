#!/usr/bin/env python3
"""Write one .bin file to an STM32G4 over its USB bootloader. Standard library only, Python 3.9 or newer.

flash_dfu.py build/release/firmware.bin --part G474xE --keep-out 0x0807E000:0x2000 --dry-run

It uses dfu-util or STM32_Programmer_CLI and always asks a person to type a confirmation. It can only write the
main flash. It has no way to pass other options on, so it cannot touch option bytes or read protection, and it
cannot mass erase. The board must already be in the USB bootloader (BOOT0 high at reset). Make the
actuators safe first: the outputs float while the bootloader runs.
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys

BASE = 0x08000000
BANK2 = 0x08040000
PAGE = 0x1000
USB_ID = "0483:df11"
FORBIDDEN = re.compile(r"mass|erase|protect|rdp|rdu|option|^-+ob|^-e$|force|unlock|otp", re.I)
# Writable areas. On 256 KB parts these depend on the DBANK option, which this script cannot read.
PARTS = {
    "G474xE": {"dual": [(BASE, BASE + 0x80000)], "single": [(BASE, BASE + 0x80000)]},
    "G473xC": {"dual": [(BASE, BASE + 0x20000), (BANK2, BANK2 + 0x20000)], "single": [(BASE, BASE + 0x40000)]},
}
PARTS["G473xE"] = PARTS["G474xE"]
PARTS["G474xC"] = PARTS["G473xC"]


class Refused(Exception):
    pass


def area(text):
    start, size = (int(x, 0) for x in text.split(":"))
    if size <= 0:
        raise ValueError(text)
    return start, start + size


def check(data, name, address, areas, keep_out):
    """Raise Refused unless this image can be written at this address."""
    if not name.lower().endswith(".bin"):
        raise Refused("only .bin files: other formats carry their own addresses")
    if len(data) < 8:
        raise Refused("the file is too short")
    if address % PAGE:
        raise Refused("the address must be on a 4 KB border")
    end = address + len(data)
    if not any(low <= address and end <= high for low, high in areas):
        raise Refused("0x%08X-0x%08X is not inside one flash bank area of this part" % (address, end - 1))
    last = -(-end // PAGE) * PAGE
    for low, high in keep_out:
        if address < high and last > low:
            raise Refused("the image would erase pages in the keep-out area 0x%08X-0x%08X" % (low, high - 1))
    stack, reset = int.from_bytes(data[0:4], "little"), int.from_bytes(data[4:8], "little")
    if not (0x20000000 < stack <= 0x20020000 or 0x10000000 < stack <= 0x10008000) or stack % 8:
        raise Refused("the first word 0x%08X is not a stack address: not a firmware image?" % stack)
    if not (reset & 1 and address <= reset < end):
        raise Refused("the reset vector 0x%08X is outside the image: linked for another address?" % reset)


def command(backend, tool, path, address, serial, start):
    if backend == "dfu-util":
        cmd = [tool, "-d", "," + USB_ID, "-a", "0"]
        if serial:
            cmd += ["-S", "," + serial]
        return cmd + ["-s", "0x%08X%s" % (address, ":leave" if start else ""), "-D", path]
    cmd = [tool, "-c", "port=usb1"]
    if serial:
        cmd.append("sn=" + serial)
    cmd += ["-w", path, "0x%08X" % address, "-v"]
    return cmd + (["--start", "0x%08X" % address] if start else [])


def find_tool(backend):
    names = {"dfu-util": "dfu-util", "cubeprog": "STM32_Programmer_CLI"}
    for key in ([backend] if backend != "auto" else ["dfu-util", "cubeprog"]):
        path = shutil.which(names[key])
        if path:
            return key, path
    return None, None


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    for word in argv:
        if word.startswith("-") and FORBIDDEN.search(word):
            print("REFUSED: %s. This script never changes option bytes or read protection and never mass-erases."
                  % word, file=sys.stderr)
            return 2

    p = argparse.ArgumentParser(description=__doc__.splitlines()[0], allow_abbrev=False)
    p.add_argument("image")
    p.add_argument("--part", required=True, choices=sorted(PARTS))
    p.add_argument("--dbank", choices=["dual", "single"], default="dual", help="as delivered: dual")
    p.add_argument("--address", type=lambda x: int(x, 0), default=BASE)
    p.add_argument("--keep-out", action="append", default=[], type=area, metavar="START:SIZE")
    p.add_argument("--backend", choices=["auto", "dfu-util", "cubeprog"], default="auto")
    p.add_argument("--serial", help="USB serial number, when several boards are connected")
    p.add_argument("--start", action="store_true", help="start the new firmware afterwards. It may move actuators")
    p.add_argument("--dry-run", action="store_true", help="check and show the command, do not run it")
    args = p.parse_args(argv)

    try:
        if args.serial and not re.fullmatch(r"[0-9A-Za-z]{1,32}", args.serial):
            raise Refused("the serial number may only have letters and digits")
        path = os.path.abspath(args.image)
        try:
            with open(path, "rb") as f:
                data = f.read()
        except OSError as e:
            raise Refused(str(e))
        check(data, path, args.address, PARTS[args.part][args.dbank], args.keep_out)
        backend, tool = find_tool(args.backend)
        if tool is None:
            if not args.dry_run:
                raise Refused("found neither dfu-util nor STM32_Programmer_CLI on PATH")
            backend = "dfu-util" if args.backend == "auto" else args.backend
            tool = {"dfu-util": "dfu-util", "cubeprog": "STM32_Programmer_CLI"}[backend]
        cmd = command(backend, tool, path, args.address, args.serial, args.start)
        digest = hashlib.sha256(data).hexdigest()
        print("Image    %s\nSize     %d bytes\nSHA-256  %s\nTarget   %s at 0x%08X-0x%08X\nCommand  %s" % (
            path, len(data), digest, args.part, args.address, args.address + len(data) - 1, " ".join(cmd)))
        if args.dry_run:
            print("Dry run: nothing was written and no USB device was opened.")
            return 0

        if not sys.stdin.isatty():
            raise Refused("the confirmation must be typed by a person in a terminal")
        want = "FLASH " + os.path.basename(path)
        print("\nThis replaces the firmware. Are all actuators safe?")
        if input("Type  %s  to continue: " % want).strip() != want:
            raise Refused("not confirmed")
        with open(path, "rb") as f:
            if hashlib.sha256(f.read()).hexdigest() != digest:
                raise Refused("the file changed while waiting")
    except Refused as e:
        print("REFUSED: %s" % e, file=sys.stderr)
        return 2
    return subprocess.call(cmd)


if __name__ == "__main__":
    sys.exit(main())
