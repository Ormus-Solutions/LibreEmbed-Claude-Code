"""Tests for tools/. They never start a flash tool: subprocess.call is replaced."""
import contextlib
import io
import os
import struct
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import check_image  # noqa: E402
import flash_dfu  # noqa: E402


def image(size=0x1000, base=0x08000000, stack=0x20020000):
    return struct.pack("<II", stack, base + 0x201) + b"\xff" * (size - 8)


class Flash(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        patch = mock.patch.object(flash_dfu.subprocess, "call", return_value=0)
        self.call = patch.start()
        self.addCleanup(patch.stop)

    def run_tool(self, *args, data=None, name="fw.bin", tty=True, typed="FLASH fw.bin", tool="/x/dfu-util"):
        path = os.path.join(self.dir.name, name)
        with open(path, "wb") as f:
            f.write(image() if data is None else data)
        out = io.StringIO()
        with mock.patch.object(flash_dfu.shutil, "which", return_value=tool), \
                mock.patch.object(flash_dfu.sys, "stdin", mock.Mock(isatty=lambda: tty)), \
                mock.patch("builtins.input", return_value=typed), \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            try:
                code = flash_dfu.main([path] + list(args))
            except SystemExit as e:
                code = e.code
        return code, out.getvalue()

    def refused(self, *args, **kw):
        code, text = self.run_tool(*args, **kw)
        self.assertEqual(code, 2, text)
        self.call.assert_not_called()

    def test_confirmed(self):
        self.assertEqual(self.run_tool("--part", "G474xE")[0], 0)
        cmd = self.call.call_args[0][0]
        self.assertEqual(cmd[:7], ["/x/dfu-util", "-d", ",0483:df11", "-a", "0", "-s", "0x08000000"])
        self.assertNotIn("leave", " ".join(cmd))

    def test_dry_run(self):
        for backend in ("dfu-util", "cubeprog"):
            code, text = self.run_tool("--part", "G474xE", "--dry-run", "--backend", backend, tty=False, tool=None)
            self.assertEqual(code, 0, text)
        self.call.assert_not_called()

    def test_confirmation(self):
        self.refused("--part", "G474xE", typed="y")
        self.refused("--part", "G474xE", typed="")
        self.refused("--part", "G474xE", tty=False)

    def test_forbidden_options(self):
        for word in ("--mass-erase", "-ob", "--rdp", "-rdu", "-e", "--unprotect", "--force", "--option-bytes",
                     "--readunprotect", "-otp"):
            self.refused("--part", "G474xE", word)

    def test_addresses(self):
        for address in ("0x1FFF7800", "0x1FFF7000", "0x40022020", "0x20000000", "0x08000800", "0x0807F800",
                        "0x08080000", "0"):
            self.refused("--part", "G474xE", "--address", address)
        self.refused("--part", "G474xE", data=image(0x80008))
        self.refused("--part", "G473xC", data=image(0x20008))  # Into the gap between the banks
        self.assertEqual(self.run_tool("--part", "G473xC", "--dbank", "single", "--dry-run", data=image(0x20008))[0], 0)
        self.assertEqual(self.run_tool("--part", "G473xC", "--dry-run", data=image(0x20000))[0], 0)

    def test_keep_out(self):
        keep = ("--part", "G474xE", "--keep-out", "0x0807E000:0x2000")
        self.refused(*keep, data=image(0x7E001))
        self.assertEqual(self.run_tool(*keep, "--dry-run", data=image(0x7E000))[0], 0)

    def test_images(self):
        self.refused("--part", "G474xE", name="fw.hex")
        self.refused("--part", "G474xE", data=b"")
        self.refused("--part", "G474xE", data=b"\0" * 4096)
        self.refused("--part", "G474xE", data=image(base=0x08008000))  # Linked for another address
        self.refused("--part", "G474xE", "--serial", "1 -e all")


class Image(unittest.TestCase):
    APP, LOG = (0x08000000, 0x0807E000), [(0x0807E000, 0x08080000)]

    def test_ranges(self):
        good = [(0x08000000, 0x08001000)]
        self.assertEqual(check_image.problems(good, 0x08000000, self.APP, self.LOG), [])
        self.assertEqual(len(check_image.problems(good, 0x08000100, self.APP, self.LOG)), 1)
        self.assertEqual(len(check_image.problems(good, None, self.APP, self.LOG)), 1)
        self.assertEqual(len(check_image.problems([(0x08000000, 0x0807E004)], 0x08000000, self.APP, self.LOG)), 2)
        self.assertEqual(len(check_image.problems([], 0x08000000, self.APP, self.LOG)), 1)
        # A bootloader below the application shares no page with it
        self.assertEqual(len(check_image.problems([(0x08007FFF, 0x08009000)], 0x08008000, (0x08007000, 0x08010000),
                                                  [(0x08000000, 0x08008000)])), 1)


if __name__ == "__main__":
    unittest.main()
