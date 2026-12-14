"""Verify the Windows client without loading any image. Only publish checked files."""
import argparse
import hashlib
import json
import mmap
from pathlib import Path
import re
import shutil
import stat
import struct
import tempfile

ROOT = Path(__file__).resolve().parents[1]
GAME = ROOT / "Game"
CLIENT = "x64/TClient.exe"
LAUNCHER = "TLauncher.Wpf.exe"
SUSPECT = "Data/Action/MON113.TAC"
BAD_SHA = "3c5118ec37088f2aa22fae7ba090a498e8281c3ad8a377b75e270580a0db0ae5"
# Tracked launcher from the initial audit. A new publish must match the local build.
LAUNCHER_SHA = "2eb5672497e8880f0160f184753187249d1833d3821eaad511855490e399c362"
EXCLUDED = {"gameguard", "hshield", "gameguard.des", "4storyeu.ini", "uninstall.exe",
            "uninstall.ini", "img", "game_files.md", "url.txt", "tclientmp.mpc"}
DATA_TYPES = set(".araz .cfg .idx .jpg .lst .mpc .mpq .png .pnd .qpd .tac .tcd .tfx "
                 ".tga .tif .tim .tis .tma .tmd .tmh .tmu .tob .tpf .ttx .txt".split())
# Browser links are restricted to user actions in ClientLinks.h. Microsoft metadata
# and symbol URLs are present in the linked libraries and launcher bundle.
SOCIAL = {"twitter.com", "www.facebook.com"}
HOSTS = {
    CLIENT: SOCIAL | {"schemas.microsoft.com", "msdl.microsoft.com"},
    LAUNCHER: {"aka.ms", "en.4story.gameforge.com", "crl.microsoft.com", "schemas.microsoft.com",
               "www.microsoft.com", "docs.microsoft.com", "learn.microsoft.com"},
}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def pe_offset(data, start=0):
    """Check MZ and its relative PE signature, including images appended to assets."""
    while (pos := data.find(b"MZ", start)) != -1:
        if pos + 64 > len(data):
            break
        header = pos + struct.unpack_from("<I", data, pos + 60)[0]
        if data[header:header+4] == b"PE\0\0":
            return header
        start = pos + 2
    return None


def check_links(data, name):
    markers = ("90.180.197.162", "event.loc", "urldownloadtofile", "silverangel")
    if name == CLIENT:
        # SDL's own optional keyboard-grab code imports SetWindowsHookExW.
        markers += ("setwindowshookexa", "wmic ", "mail.zemiinc.co.kr", "www.4story.com/forum/",
                    "_event.url", "araz4story.com", "ehsvc.dll", "szmachinenamelocalized")
    for encoding in ("latin1", "utf-16le"):
        for token in markers:
            require(token.encode(encoding) not in data, f"{name}: blocked marker {token}")
    # The .NET bundle contains assembly versions. The native image includes an AVIF spec number.
    for match in re.finditer(rb"(?<![\d.])(?:\d{1,3}\.){3}\d{1,3}(?![\d.])", data):
        address = match.group()
        if name == LAUNCHER and address.endswith(b".0.0.0"):
            continue
        if name == CLIENT and address == b"8.11.14.1":
            continue
        require(address == b"127.0.0.1", f"{name}: unreviewed IP {address!r}")
    # Read ASCII and UTF-16LE URLs without concatenating adjacent NUL-terminated strings.
    for pattern, encoding in ((rb"https?://[a-z0-9._@:-]+", "ascii"),
                              (rb"h\x00t\x00t\x00p\x00(?:s\x00)?:\x00/\x00/\x00(?:[a-z0-9._@:-]\x00)+", "utf-16le")):
        for match in re.finditer(pattern, data):
            scheme, host = match.group().decode(encoding).split("://")
            require(host in HOSTS.get(name, ()), f"{name}: unreviewed host {host}")
            require(host not in SOCIAL or scheme == "https", f"{name}: insecure social link")


def check_sources(folder):
    # Check application code separately from the statically linked SDL library.
    forbidden = re.compile(rb"\b(?:SetWindowsHookEx[AW]?|WH_KEYBOARD_LL|SDL_SetWindowKeyboardGrab|"
                           rb"SDL_WINDOW_KEYBOARD_GRABBED|HwidManager|TMailSender|URLDownloadToFile[AW]?|"
                           rb"OpenSCManager[AW]?|_?popen|wmic|USE_GG|USE_HS|USE_XTRAP|USE_HWID_AUTH)\b", re.I)
    for path in folder.rglob("*"):
        if path.suffix.lower() not in {".c", ".cc", ".cpp", ".cxx", ".h", ".hpp", ".inl", ".inc"}:
            continue
        name = path.relative_to(folder).as_posix()
        data = path.read_bytes()
        match = forbidden.search(data)
        if match:
            raise ValueError(f"{name}: retired client code {match.group().decode()}")
        require(not re.search(rb"\bShellExecute(?:Ex)?[AW]?\s*\(", data),
                f"{name}: direct shell execution")
        if name != "ClientLinks.h":
            require(not re.search(rb"\bOpenURL\s*\(", data),
                    f"{name}: browser actions must go through ClientLinks.h")


def check_image(path, name, digest):
    data = path.read_bytes()
    header = pe_offset(data)
    require(data.startswith(b"MZ") and header is not None and
            header == struct.unpack_from("<I", data, 60)[0] and
            data[header+4:header+6] == b"\x64\x86" and data[header+24:header+26] == b"\x0b\x02"
            and not struct.unpack_from("<H", data, header+22)[0] & 0x2000,
            f"{name}: expected an AMD64 PE32+ executable")
    if name == CLIENT:
        require(pe_offset(data, 2) is None, f"{name}: embedded PE image")
    else:
        # The single-file .NET bundle legitimately embeds multiple PE images.
        build = ROOT / "build/launcher-x64" / LAUNCHER
        require(digest == LAUNCHER_SHA or (build.is_file() and sha(build) == digest),
                f"{name}: unknown launcher")
    check_links(data.lower(), name)


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def check_file(path, name):
    digest = sha(path)
    require(digest != BAD_SHA, f"{name}: known disguised DLL")
    if name in (CLIENT, LAUNCHER):
        check_image(path, name, digest)
        return digest
    lower = name.lower()
    require(lower not in (SUSPECT.lower(), "data/event.loc"), f"{name}: prohibited file")
    cache = re.fullmatch(r"data/cache/[0-9]+", lower)
    require(path.suffix.lower() in DATA_TYPES or lower == "config.ini" or cache,
            f"{name}: unexpected file type")
    if path.stat().st_size:
        with path.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
            require(pe_offset(data) is None, f"{name}: PE image in data")
            if cache:
                require(data[:8] == b"\x89PNG\r\n\x1a\n", f"{name}: expected PNG")
    if path.suffix.lower() in {".cfg", ".txt"}:
        check_links(path.read_bytes().lower(), name)
    if lower == "config.ini":
        # The local workspace uses a loopback patch server and the checked x64 executable.
        # Localized chat labels may be ANSI. Inspect ASCII keys without transcoding them.
        raw = path.read_bytes().removeprefix(b"\xef\xbb\xbf").lower()
        require(b"\0" not in raw, "Unsupported config encoding")
        values = raw.decode("utf-8", errors="replace")
        check_links(raw, name)
        allowed = {"address": "127.0.0.1", "exe": "x64/tclient.exe", "newsurl": "", "homeurl": ""}
        for line in values.splitlines():
            key, _, value = line.partition("=")
            key = key.strip()
            if key in allowed:
                require(value.strip().replace("\\", "/") == allowed[key], f"{name}: unreviewed {key}")
    return digest


def check_imports(folder, hashes):
    evidence = ROOT / "Gameforge"
    manifest = json.loads((evidence / "client-import/manifest.json").read_bytes())
    # The Gor repair superseded the imported quest file. The old x86 EXE was retired.
    expected = {f["path"]: f["after_sha256"] for f in manifest["files"] if f["path"] != "TClient.exe"}
    expected["TQuest.mpq"] = json.loads((evidence / "gor-full-audit/after.json").read_bytes())["source_quest_sha256"]
    for name, digest in expected.items():
        require(hashes.get(name.lower()) == digest, f"{name}: missing or changed imported asset")

    # The checked index maps the original MON113 animations into this combined pack.
    actions = next(r for r in manifest["resources"] if r["path"] == "Index/TClientA.IDX")
    parts = sorted((x for x in actions["added"] if x["source_file"] == SUSPECT),
                   key=lambda x: x["source_offset"])
    pack = (folder / actions["pack"]).read_bytes()
    original = b"".join(pack[x["offset"]:x["offset"] + x["bytes"]] for x in parts)
    reference = json.loads((evidence / "reference.json").read_bytes())
    pinned = next(f for f in reference["files"] if f["path"] == SUSPECT)
    require(len(parts) == 18 and hashlib.sha256(original).hexdigest() == pinned["sha256"],
            "MON113 animation records differ from the pinned client")
    return len(expected)


def inventory(folder, strict):
    def visit(directory):
        for path in directory.iterdir():
            name = path.relative_to(folder).as_posix()
            info = path.lstat()
            require(not (stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0)
                         & stat.FILE_ATTRIBUTE_REPARSE_POINT), f"{name}: link or reparse point")
            if name.lower() in EXCLUDED or path.suffix.lower() in {".log", ".dmp", ".bak", ".applied"}:
                require(not strict, f"{name}: excluded from distribution")
                continue
            if path.is_dir():
                yield from visit(path)
            else:
                require(stat.S_ISREG(info.st_mode), f"{name}: expected regular file")
                yield name, path
    return dict(visit(folder))


def verify(folder, client=None, launcher=None, strict=False):
    check_sources(ROOT / "Client/TClient")
    files = inventory(folder, strict)
    if client:
        files[CLIENT] = client
    if launcher:
        files[LAUNCHER] = launcher
    for name in (CLIENT, LAUNCHER, "config.ini"):
        require(name in files, f"Missing {name}")
    if strict:
        expected = inventory(GAME, strict=False)
        changed = files.keys() ^ expected.keys()
        require(not changed, f"Package file list differs from workspace: {sorted(changed)[:5]}")
        require(sha(files["config.ini"]) == sha(ROOT / "Client/package.ini"), "Unexpected package config.ini")
    hashes = {name.lower(): check_file(path, name) for name, path in files.items()}
    require(len(hashes) == len(files), "Case-insensitive path collision")
    if not client:
        builds = (ROOT / "build").glob("*/bin/TClient.exe")
        require(any((p.parents[1] / "CMakeCache.txt").is_file() and sha(p) == hashes[CLIENT.lower()]
                    for p in builds),
                "Client differs from all local builds")
    count = check_imports(folder, hashes)
    print(f"Verified {len(files)} files, {count} import hashes and 18 original MON113 records.")
    return files, hashes


def publish(files, hashes, destination):
    destination = destination.resolve()
    require(not destination.exists() and not destination.is_relative_to(GAME.resolve()),
            "Use a new package directory outside Game")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as temp:
        stage = Path(temp) / "Game"
        for name, source in files.items():
            target = stage / name
            target.parent.mkdir(parents=True, exist_ok=True)
            if name == "config.ini":
                # Never ship the player's personal graphics, chat or key bindings.
                target.write_bytes((ROOT / "Client/package.ini").read_bytes())
            else:
                shutil.copyfile(source, target)
        _, staged = verify(stage, strict=True)
        require(staged == {**hashes, "config.ini": sha(ROOT / "Client/package.ini")},
                "Package changed while copying")
        stage.rename(destination)
    print(f"Verified package: {destination}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--client", type=Path, help="Newly linked client, before CMake deploy")
    parser.add_argument("--launcher", type=Path, help="Newly published launcher, before deploy")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--package", type=Path)
    mode.add_argument("--verify-package", type=Path)
    args = parser.parse_args()
    if args.verify_package and (args.client or args.launcher):
        parser.error("Cannot override images when verifying a package")
    try:
        files, hashes = verify(args.verify_package or GAME, args.client, args.launcher,
                               strict=bool(args.verify_package))
        if args.package:
            publish(files, hashes, args.package)
    except (OSError, ValueError, StopIteration, KeyError) as error:
        raise SystemExit(f"Client security check failed: {error}") from error
