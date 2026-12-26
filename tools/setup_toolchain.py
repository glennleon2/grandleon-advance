"""Fetch the compiler, emulator cores and movie decoder the build uses.

    python tools/setup_toolchain.py            download what is missing, check it, unpack it
    python tools/setup_toolchain.py --verify   only check what is already here

Everything stays inside tools/ and build/. PATH and system settings are not changed.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import subprocess
import tarfile
import urllib.request
import zipfile
from dataclasses import dataclass
from pathlib import Path

import host
from movie_decoder import CHECKOUT, COMMIT, REPOSITORY

TOOLS = host.ROOT / "tools"
DOWNLOADS = TOOLS / "downloads"
ARM = "https://armkeil.blob.core.windows.net/developer/Files/downloads/gnu/14.2.rel1/binrel"
CORES = "https://buildbot.libretro.com/nightly"


@dataclass(frozen=True)
class Package:
    """An archive with a fixed checksum, unpacked into tools/."""

    name: str
    url: str
    sha256: str
    program: Path
    wrapped: bool  # its files lie inside one top folder, which is dropped


def compiler(archive, sha256):
    """The Arm GNU Toolchain; its checksums are the ones Arm publishes beside the archives."""
    return Package(
        "Arm GNU Toolchain 14.2.Rel1",
        f"{ARM}/arm-gnu-toolchain-14.2.rel1-{archive}",
        sha256,
        host.arm_tool("gcc"),
        wrapped=not archive.endswith(".zip"),
    )


COMPILERS = {
    ("windows", "x86_64"): compiler(
        "mingw-w64-i686-arm-none-eabi.zip",
        "6facb152ce431ba9a4517e939ea46f057380f8f1e56b62e8712b3f3b87d994e1",
    ),
    ("linux", "x86_64"): compiler(
        "x86_64-arm-none-eabi.tar.xz",
        "62a63b981fe391a9cbad7ef51b17e49aeaa3e7b0d029b36ca1e9c3b2a9b78823",
    ),
    ("linux", "arm64"): compiler(
        "aarch64-arm-none-eabi.tar.xz",
        "87330bab085dd8749d4ed0ad633674b9dc48b237b61069e3b481abd364d0a684",
    ),
    ("macos", "x86_64"): compiler(
        "darwin-x86_64-arm-none-eabi.tar.xz",
        "2d9e717dd4f7751d18936ae1365d25916534105ebcb7583039eff1092b824505",
    ),
    ("macos", "arm64"): compiler(
        "darwin-arm64-arm-none-eabi.tar.xz",
        "c7c78ffab9bebfce91d99d3c24da6bf4b81c01e16cf551eb2ff9f25b9e0a3818",
    ),
}
EMULATOR = Package(
    "mGBA 0.10.5",
    "https://github.com/mgba-emu/mgba/releases/download/0.10.5/mGBA-0.10.5-win64.7z",
    "b497a57c7d9093834dadc64f33a90f7c411439c21fdb8a0143255a45ea37563a",
    TOOLS / "mGBA-0.10.5-win64/mGBA.exe",
    wrapped=False,
)
CORE_FOLDERS = {
    ("windows", "x86_64"): "windows/x86_64",
    ("linux", "x86_64"): "linux/x86_64",
    ("linux", "arm64"): "linux/aarch64",
    ("macos", "x86_64"): "apple/osx/x86_64",
    ("macos", "arm64"): "apple/osx/arm64",
}
# libretro publishes only the newest build of a core, so its hash can differ from
# the tested one. That is reported, not refused.
TESTED_CORES = {
    "snes9x_libretro.dll": "94ea280e5740ef2def437e8b8a01dc0c840a51db20caae7823bdf92df5471e20",
    "mgba_libretro.dll": "9d35d0cba9a664a9c203da154500625b73bde209e5b31fde07a9e3a0a3f4b078",
}


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def download(url, target):
    """Fetch a file under a temporary name, so an interrupted download is never used."""
    print(f"Downloading {url}", flush=True)
    target.parent.mkdir(parents=True, exist_ok=True)
    partial = target.with_name(target.name + ".part")
    request = urllib.request.Request(url, headers={"User-Agent": "setup-toolchain"})
    with urllib.request.urlopen(request) as response, partial.open("wb") as stream:
        shutil.copyfileobj(response, stream)
    partial.replace(target)


def unpack(archive, package):
    """Unpack into tools/, refusing paths that lead outside it."""
    if archive.suffix == ".7z":
        # Windows' own tar reads this format; Python and Git's tar do not.
        tar = Path(os.environ["SystemRoot"], "System32/tar.exe")
        subprocess.run([str(tar), "-xf", str(archive), "-C", str(TOOLS)], check=True)
        return
    if archive.suffix == ".zip":
        with zipfile.ZipFile(archive) as files:
            files.extractall(TOOLS)
        return

    def without_top_folder(member, path):
        _, _, inside = member.name.partition("/")
        if not inside:
            return None
        links = {}
        if member.islnk():  # a hard link names its target from the archive's root
            links["linkname"] = member.linkname.partition("/")[2]
        return tarfile.tar_filter(member.replace(name=inside, **links), path)

    with tarfile.open(archive) as files:
        files.extractall(TOOLS, filter=without_top_folder if package.wrapped else "tar")


def install(package, verify_only):
    if not package.program.exists():
        if verify_only:
            raise SystemExit(f"Missing {package.name}. {host.SETUP}")
        archive = DOWNLOADS / package.url.rsplit("/", 1)[1]
        if not archive.exists():
            download(package.url, archive)
        actual = digest(archive)
        if actual != package.sha256:
            raise SystemExit(
                f"{archive} has SHA-256 {actual}, expected {package.sha256}. "
                "Remove it and run the setup again."
            )
        unpack(archive, package)
        if not package.program.exists():
            raise SystemExit(f"{archive} did not contain {package.program}")
    print(f"{package.name}: {package.program}")


def install_core(name, folder, verify_only):
    core = host.emulator_core(name)
    if not core.exists():
        if verify_only:
            raise SystemExit(f"Missing emulator core {core.name}. {host.SETUP}")
        archive = core.with_name(core.name + ".zip")
        download(f"{CORES}/{folder}/latest/{archive.name}", archive)
        with zipfile.ZipFile(archive) as files:
            files.extract(core.name, core.parent)
    tested = TESTED_CORES.get(core.name)
    note = "" if tested in (None, digest(core)) else " (a different build from the tested one)"
    print(f"{name} core: {core}{note}")


def install_decoder(verify_only):
    def git(*arguments):
        return subprocess.check_output(["git", *arguments], text=True).strip()

    if not CHECKOUT.exists():
        if verify_only:
            raise SystemExit(f"Missing movie decoder. {host.SETUP}")
        CHECKOUT.parent.mkdir(parents=True, exist_ok=True)
        # The recorded source hashes need the same line ends on every system.
        git("clone", "--quiet", "-c", "core.autocrlf=false", REPOSITORY + ".git", str(CHECKOUT))
        git("-C", str(CHECKOUT), "-c", "advice.detachedHead=false", "checkout", "--quiet", COMMIT)
    revision = git("-C", str(CHECKOUT), "rev-parse", "HEAD")
    if revision != COMMIT:
        raise SystemExit(f"The movie decoder is at {revision}, expected {COMMIT}.")
    print(f"Movie decoder: {CHECKOUT}")


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--verify", action="store_true", help="download nothing")
    verify_only = parser.parse_args().verify
    system = (host.SYSTEM, host.MACHINE)
    if system not in COMPILERS:
        raise SystemExit(f"No toolchain for {' '.join(system)}.")
    install(COMPILERS[system], verify_only)
    if host.WINDOWS:
        install(EMULATOR, verify_only)
    for name in ("mgba", "snes9x"):
        install_core(name, CORE_FOLDERS[system], verify_only)
    install_decoder(verify_only)


if __name__ == "__main__":
    main()
