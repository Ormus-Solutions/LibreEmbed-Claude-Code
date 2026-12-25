#!/usr/bin/env python3
"""Decision table for hooks/pre-tool-use.py. Commands are only passed as text, never run.

    python3 plugins/libre-embed-hooks/tests/test_pre_tool_use.py
"""
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HOOKS = Path(__file__).resolve().parent.parent / "hooks"
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location("pre_tool_use", HOOKS / "pre-tool-use.py")
hook = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hook)

CUBE = "STM32_Programmer_CLI -c port=usb1 "
DENY = [
    CUBE + "-ob RDP=0xCC",
    CUBE + "-ob nSWBOOT0=0 nBOOT1=1",
    CUBE + "--optionbytes BOOT_LOCK=1",
    CUBE + "-rdu",
    CUBE + "-e all",
    CUBE + "--erase all",
    CUBE + "-w build/app.bin 0x08000000 -ob RDP=0xBB",
    '"/Applications/STM32 CubeProgrammer/bin/STM32_Programmer_CLI" -c port=SWD -ob RDP=0xBB',
    r'& "C:\Program Files\ST\bin\STM32_Programmer_CLI.exe" -c port=usb1 -rdu',
    "STM32_Programmer_CLI -c port=usb1 \\\n  -ob RDP=0xBB",
    "dfu-util -a 0 -s 0x08000000:mass-erase:force -D app.bin",
    "dfu-util -a 0 -s 0x08000000:unprotect:force -D app.bin",
    'openocd -f board.cfg -c "init; reset halt; stm32g4x mass_erase 0; exit"',
    'openocd -f board.cfg -c "init; stm32g4x option_write 0 0x20 0x0 0x1; exit"',
    'openocd -f board.cfg -c "init; stm32l4x unlock 0"',
    "st-flash erase",
    "st-flash --reset erase",
    "st-flash --area=option write 0xAABBCCDD",
    "pyocd erase --chip -t stm32g474ceux",
    "stm32flash -k /dev/ttyUSB0",
    "cmake --build build && " + CUBE + "-e all",
    'bash -c "' + CUBE + '-rdu"',
    'echo "$(' + CUBE + '-rdu)"',
    'echo "' + CUBE + '-rdu" | sh',
    "bash <<EOF\n" + CUBE + "-rdu\nEOF",
]
ASK = [
    CUBE + "-w build/app.bin 0x08000000 -v",
    CUBE + "-hardRst",
    CUBE + "-halt",
    CUBE + "-e 0 1",
    CUBE + "-ob displ",
    "dfu-util -a 0 -s 0x08000000:leave -D app.bin",
    'openocd -f board.cfg -c "program app.elf verify reset exit"',
    'openocd -f board.cfg -c "init; reset halt"',
    "st-flash write app.bin 0x08000000",
    "st-flash reset",
    "pyocd reset",
    "pyocd erase --sector 0x08000000",
    "nrfjprog --program app.hex",
    "esptool.py --chip esp32 write_flash 0x0 app.bin",
    "idf.py -p /dev/ttyUSB0 flash",
    "west flash",
    "avrdude -p m328p -U flash:w:app.hex",
    "picotool load app.uf2",
    "pio run -t upload",
    "make flash",
    "make -C build flash_usb",
    "ninja -C build flash",
    "cmake --build build --target flash",
    "cmake --build build -t app-flash",
    "JLinkExe -CommanderScript flash.jlink",
    'arm-none-eabi-gdb app.elf -ex "target extended-remote :3333" -ex load',
    "python3 tools/flash.py --port usb1",
    "./tools/flash.sh",
    "cmake --build build && python3 tools/usb_dfu.py",
    "python3 tools/flash_dfu.py build/release/firmware.bin --part G474xE --keep-out 0x0807E000:0x2000",
    "python3 tools/flash_dfu.py build/release/firmware.bin --part G474xE --keep-out 0x0807E000:0x2000 --dry-run && python3 tools/flash_dfu.py build/release/firmware.bin --part G474xE --keep-out 0x0807E000:0x2000",
    "python3 tools/flash_dfu.py a.bin $(./flash.sh) --dry-run",
    "bash -c 'python3 tools/flash_dfu.py a.bin; true --dry-run'",
    "python3 tools/other_flash.py a.bin --dry-run",
]
ALLOW = [
    "cmake --build build",
    "cmake --preset debug -S . -B build",
    "cmake --build build --target test_flash_driver",
    "ctest --test-dir build",
    "make -j8",
    "STM32_Programmer_CLI -l usb",
    "STM32_Programmer_CLI --version",
    "dfu-util -l",
    "openocd --version",
    "arm-none-eabi-size build/app.elf",
    "python3 tests/test_flash.py",
    "cat tools/flash.py",
    "git add tools/flash.py",
    'git commit -m "docs: never run openocd mass_erase; or -rdu"',
    'grep -rn "STM32_Programmer_CLI -ob" docs | head',
    "cat > notes.md <<'EOF'\nNever run STM32_Programmer_CLI -ob RDP=0xCC\nEOF",
    "ls flash",
    "python3 tools/flash_dfu.py build/release/firmware.bin --part G474xE --keep-out 0x0807E000:0x2000 --dry-run",
    "python3 tools/flash_dfu.py build/release/firmware.bin --part G474xE --keep-out 0x0807E000:0x2000 --dry-run 2>&1 | tail -5",
    r"py -3 tools\flash_dfu.py build\release\firmware.bin --part G474xE --dry-run",
    "cmake --preset debug && cmake --build --preset debug",
    "cmake --preset host && cmake --build --preset host && ctest --preset host",
]
TOOLS = [
    ("Read", {"file_path": "keys/signing.pem"}, "ask"),
    ("Edit", {"file_path": r"C:\work\.env"}, "ask"),
    ("Read", {"file_path": ".env.example"}, None),
    ("Read", {"file_path": "src/flash.c"}, None),
    ("Grep", {"path": "config/secrets"}, "ask"),
    ("PowerShell", {"command": "STM32_Programmer_CLI.exe -c port=usb1 -ob RDP=0xBB"}, "deny"),
    ("mcp__stm32__write_option_bytes", {}, "deny"),
    ("mcp__stm32__lock_chip", {}, "deny"),
    ("mcp__stm32__erase_stm32", {}, "deny"),
    ("mcp__stm32__flash_firmware", {}, "ask"),
    ("mcp__files__delete_file", {}, None),
    ("mcp__kicad__delete_trace", {}, None),
    ("mcp__kicad__remove_hierarchical_sheet", {}, None),
    ("mcp__docs__search", {}, None),
]


def run(data, env=None):
    """Send raw bytes through the shell wrapper, as Claude Code does."""
    p = subprocess.run([shutil.which("bash"), str(HOOKS / "pre-tool-use.sh")], input=data,
                       stdout=subprocess.PIPE, env=env, check=True)
    return json.loads(p.stdout)["hookSpecificOutput"]["permissionDecision"] if p.stdout.strip() else None


class PreToolUse(unittest.TestCase):
    def check(self, tool, args, want):
        got = hook.decide({"tool_name": tool, "tool_input": args})
        with self.subTest(tool=tool, args=args):
            self.assertEqual(got and got[0], want)

    def test_commands(self):
        for want, commands in (("deny", DENY), ("ask", ASK), (None, ALLOW)):
            for command in commands:
                self.check("Bash", {"command": command}, want)

    def test_tools(self):
        for case in TOOLS:
            self.check(*case)


@unittest.skipUnless(shutil.which("bash"), "needs bash")
class Wrapper(unittest.TestCase):
    def test_end_to_end(self):
        for command, want in ((DENY[0], "deny"), (ASK[0], "ask"), (ALLOW[0], None)):
            data = json.dumps({"tool_name": "Bash", "tool_input": {"command": command}}).encode()
            self.assertEqual(run(data), want)

    def test_unreadable_input_asks(self):
        for data in (b"", b"not json", b"[]", b"{}"):
            self.assertEqual(run(data), "ask")

    @unittest.skipIf(os.name == "nt", "relies on a POSIX PATH")
    def test_no_working_python_asks(self):
        with tempfile.TemporaryDirectory() as d:
            for tool in ("cat", "dirname"):
                os.symlink(shutil.which(tool), os.path.join(d, tool))
            stub = Path(d, "python3")   # Like the Microsoft Store stub: found, but does not run
            stub.write_text("#!/bin/sh\nexit 9\n")
            stub.chmod(0o755)
            self.assertEqual(run(b'{"tool_name":"Bash"}', env={"PATH": d}), "ask")


if __name__ == "__main__":
    unittest.main()
