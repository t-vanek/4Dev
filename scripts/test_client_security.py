"""Use inert byte fixtures only. No samples are loaded or executed."""
import hashlib
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import client_security as security


class ClientSecurityTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def write(self, name, data=b"fixture"):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path

    def test_disguised_and_embedded_image(self):
        header = b"MZ" + bytes(58) + (64).to_bytes(4, "little") + b"PE\0\0"
        for prefix in (b"", b"legitimate-looking data"):
            with self.subTest(prefix=prefix), self.assertRaisesRegex(ValueError, "PE image"):
                security.check_file(self.write("test.TAC", prefix + header), "test.TAC")
        security.check_file(self.write("test.TAC", b"MZ" + bytes(100)), "test.TAC")

    def test_denied_digest_under_another_name(self):
        path = self.write("different.TMH")
        with patch.object(security, "BAD_SHA", hashlib.sha256(b"fixture").hexdigest()):
            with self.assertRaisesRegex(ValueError, "known disguised DLL"):
                security.check_file(path, path.name)

    def test_prohibited_files(self):
        for name in (security.SUSPECT, "Data/EVENT.LOC", "Data/other.dll", "x64/other.EXE",
                     "x64/other.cmd", "Data/Cache/555"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                security.check_file(self.write(name), name)

    def test_unapproved_endpoints_and_command_markers(self):
        for data in (b"address=example.org", b"exe=other.exe", b"newsurl=http://bad.invalid",
                     b"homeurl=file:///local", b"90.180.197.162", b"192.0.2.1"):
            with self.subTest(data=data), self.assertRaises(ValueError):
                security.check_file(self.write("config.ini", data), "config.ini")
        for text in ("https://bad.invalid/test", "event.loc", "urldownloadtofile"):
            for encoding in ("ascii", "utf-16le"):
                with self.subTest(text=text, encoding=encoding), self.assertRaises(ValueError):
                    security.check_links(text.encode(encoding), security.CLIENT)

    def test_workspace_exclusions_are_errors_in_package(self):
        for name in ("GameGuard/old.des", "HShield/a.dll", "Uninstall.exe", "Uninstall.ini", "TClientMP.mpc",
                     "4storyEU.ini", "URL.txt", "trace.log", "crash.dmp", "Img/private.jpg"):
            with self.subTest(name=name):
                folder = self.root / name.replace("/", "-")
                self.write(f"{folder.name}/{name}")
                self.assertEqual(security.inventory(folder, strict=False), {})
                with self.assertRaisesRegex(ValueError, "excluded"):
                    security.inventory(folder, strict=True)

    def test_retired_client_integrations(self):
        for data in (b"wmic cpu get", b"SetWindowsHookExA", b"_event.url", b"mail.zemiinc.co.kr",
                     b"http://twitter.com", b"https://www.4story.cz/user/register"):
            for encoding in ("ascii", "utf-16le"):
                with self.subTest(data=data, encoding=encoding), self.assertRaises(ValueError):
                    security.check_links(data.lower().decode().encode(encoding), security.CLIENT)
        security.check_links(b"setwindowshookexw https://www.facebook.com/4story/", security.CLIENT)

    def test_no_application_hooks_or_uncontrolled_links(self):
        for data in (b"SetWindowsHookExW", b"SDL_SetWindowKeyboardGrab", b"WH_KEYBOARD_LL",
                     b"CTWindow::OpenURL(address)", b"ShellExecuteExA()", b"HwidManager", b"_popen"):
            self.write("Window.cpp", data)
            with self.subTest(data=data), self.assertRaises(ValueError):
                security.check_sources(self.root)
        self.write("Window.cpp", b"ClientLinks::Open(window, ClientLinks::Account)")
        self.write("ClientLinks.h", b"CTWindow::OpenURL(url)")
        security.check_sources(self.root)

    def test_browser_exception_is_limited_to_the_reviewed_header(self):
        for path, code in (("sub/ClientLinks.h", b"CTWindow::OpenURL(url)"),
                           ("ClientLinks.h", b"ShellExecuteW()"),
                           ("sub/input.cc", b"SetWindowsHookExW")):
            fixture = self.write(path, code)
            with self.subTest(path=path), self.assertRaisesRegex(ValueError, path):
                security.check_sources(self.root)
            fixture.unlink()

    def test_no_package_after_failed_verification(self):
        source = self.write("a.TAC")
        destination = self.root / "output"
        with self.assertRaisesRegex(ValueError, "Missing"):
            security.publish({"a.TAC": source}, {}, destination)
        self.assertFalse(destination.exists())
        destination.mkdir()
        with self.assertRaisesRegex(ValueError, "new package"):
            security.publish({}, {}, destination)


if __name__ == "__main__":
    unittest.main()
