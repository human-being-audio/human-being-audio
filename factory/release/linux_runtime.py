"""What the Linux plug-ins need from the system they run on, held to studio.json's platforms.linux,
which the website prints as each plug-in's Linux requirements.

  check PATH...       every ELF under PATH needs no newer glibc or libstdc++ than studio.json states,
                      and every library it links or opens by name is one studio.json lists: in libraries,
                      or in optionalLibraries when it only opens it, so it runs where the library is missing
  packages            the packages that provide those libraries, one choice per line (a|b: a, else b)
  distros             expect, image and name of every distribution studio.json says it runs or fails on
  load --expect runs|fails NAME PATH...
                      inside one of those distributions: load every VST3 and CLAP under PATH and resolve
                      every app; on a distribution it fails on, every plug-in must be refused for its glibc
Runs under the Python of Debian 12, so it reads studio.json itself rather than importing release.py."""

from __future__ import annotations

import argparse
import ctypes
import json
import os
import re
import struct
import subprocess
import sys
from collections.abc import Iterable, Iterator, Sequence
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LINUX = json.loads((ROOT / "studio.json").read_text(encoding="utf-8"))["platforms"]["linux"]
# The C and C++ runtimes are part of every distribution; their versions are what glibc and glibcxx state.
RUNTIME = {
    "libc.so.6",
    "libm.so.6",
    "libdl.so.2",
    "librt.so.1",
    "libpthread.so.0",
    "ld-linux-x86-64.so.2",
    "libstdc++.so.6",
    "libgcc_s.so.1",
}
SONAME = re.compile(rb"(?<![\w.+-])(lib[\w+-]+\.so(?:\.\d+)*)(?![\w.+-])")
SHT_DYNAMIC, SHT_GNU_VERNEED, DT_NEEDED = 6, 0x6FFFFFFE, 1


def version(text: str) -> tuple[int, ...]:
    return tuple(int(part) for part in text.split("."))


def elf_files(paths: Iterable[Path]) -> Iterator[Path]:
    for path in paths:
        for file in sorted(path.rglob("*")) if path.is_dir() else [path]:
            if file.is_file() and not file.is_symlink():
                with file.open("rb") as handle:
                    if handle.read(4) == b"\x7fELF":
                        yield file


def dynamic(data: bytes) -> tuple[set[str], set[str], set[str]] | None:
    """The libraries an x86-64 ELF links (DT_NEEDED), the symbol versions it needs from them
    (.gnu.version_r) and the library names it holds as strings, which is how it opens one by name."""
    if data[4:6] != b"\x02\x01" or struct.unpack_from("<H", data, 16)[0] not in (2, 3):
        return None
    (shoff,) = struct.unpack_from("<Q", data, 0x28)
    entsize, count = struct.unpack_from("<HH", data, 0x3A)
    sections = [struct.unpack_from("<IIQQQQIIQQ", data, shoff + i * entsize) for i in range(count)]

    def text(table: int, offset: int) -> str:
        start = sections[table][4] + offset
        return data[start : data.index(b"\0", start)].decode()

    needed: set[str] = set()
    versions: set[str] = set()
    for _, kind, _, _, offset, size, link, info, _, _ in sections:
        if kind == SHT_DYNAMIC:
            for at in range(offset, offset + size, 16):
                tag, value = struct.unpack_from("<qQ", data, at)
                if tag == 0:
                    break
                if tag == DT_NEEDED:
                    needed.add(text(link, value))
        elif kind == SHT_GNU_VERNEED:
            at = offset
            for _ in range(info):
                _, entries, _, aux, following = struct.unpack_from("<HHIII", data, at)
                entry = at + aux
                for _ in range(entries):
                    _, _, _, name, after = struct.unpack_from("<IHHII", data, entry)
                    versions.add(text(link, name))
                    entry += after
                at += following
    named = {bytes(match.group(1)).decode() for match in SONAME.finditer(data)}
    # "libvulkan.so" is a loader's fallback for "libvulkan.so.1": the versioned name is the requirement.
    opened = {name for name in named if not any(other.startswith(name + ".") for other in named)}
    return needed, versions, opened


def newest(versions: Iterable[str], prefix: str) -> tuple[int, ...]:
    found = [version(name[len(prefix) :]) for name in versions if re.fullmatch(re.escape(prefix) + r"[\d.]+", name)]
    return max(found, default=())


def check(paths: Sequence[Path]) -> None:
    files = list(elf_files(paths))
    if not files:
        sys.exit(f"No ELF files under {', '.join(map(str, paths))}")
    glibc: tuple[int, ...] = ()
    glibcxx: tuple[int, ...] = ()
    libraries: set[str] = set()
    linked: set[str] = set()
    for file in files:
        info = dynamic(file.read_bytes())
        if info is None:
            continue
        needed, versions, opened = info
        glibc = max(glibc, newest(versions, "GLIBC_"))
        glibcxx = max(glibcxx, newest(versions, "GLIBCXX_"))
        libraries |= (needed | opened) - RUNTIME
        linked |= needed
    problems: list[str] = []
    if glibc > version(LINUX["glibc"]):
        problems.append(
            f"needs glibc {'.'.join(map(str, glibc))}, newer than the {LINUX['glibc']} studio.json "
            "states. Load it on each distribution of platforms.linux (linux-distros.sh) and update "
            "glibc, runsOn and doesNotRunOn, which the website prints."
        )
    if glibcxx > version(LINUX["glibcxx"]):
        problems.append(
            f"needs GLIBCXX_{'.'.join(map(str, glibcxx))}, newer than the {LINUX['glibcxx']} "
            "studio.json states. Update platforms.linux.glibcxx and retest its distributions."
        )
    optional = set(LINUX.get("optionalLibraries", {}))
    unlisted = sorted(libraries - set(LINUX["libraries"]) - optional, key=str.lower)
    if unlisted:
        problems.append(
            f"uses {', '.join(unlisted)}, which studio.json's platforms.linux.libraries doesn't "
            "list. Add each with the package that provides it on every distribution listed there."
        )
    hard = sorted(linked & optional, key=str.lower)
    if hard:
        problems.append(
            f"links {', '.join(hard)}, which studio.json's platforms.linux.optionalLibraries lists as "
            "opened only when present: a file that links it doesn't load without it. Open it with "
            "dlopen, or move it to libraries."
        )
    print(
        f"{len(files)} ELF files need glibc {'.'.join(map(str, glibc))}, GLIBCXX_{'.'.join(map(str, glibcxx))} "
        f"and {', '.join(sorted(libraries, key=str.lower))}"
    )
    if problems:
        sys.exit("\n".join(problems))


class ClapEntry(ctypes.Structure):
    """clap/entry.h's clap_plugin_entry_t."""

    _fields_ = [
        ("version", ctypes.c_uint32 * 3),
        ("init", ctypes.CFUNCTYPE(ctypes.c_bool, ctypes.c_char_p)),
        ("deinit", ctypes.CFUNCTYPE(None)),
        ("get_factory", ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_char_p)),
    ]


def has_factory(plugin: Path) -> bool:
    """Whether a plug-in loads and hands a host its factory, as a VST3 (GetPluginFactory) or a CLAP (clap_entry)."""
    library = ctypes.CDLL(str(plugin))
    if plugin.suffix == ".so":
        factory = library.GetPluginFactory
        factory.restype = ctypes.c_void_p
        return bool(factory())
    entry = ClapEntry.in_dll(library, "clap_entry")
    if not entry.init(str(plugin).encode()):
        return False
    try:
        return bool(entry.get_factory(b"clap.plugin-factory"))
    finally:
        entry.deinit()


def load(expect: str, name: str, paths: Sequence[Path]) -> None:
    """Load what the archive holds as a host and a user would: each VST3 and CLAP through dlopen and its
    factory, each app through the dynamic linker's own resolution."""
    confstr_glibc = os.confstr("CS_GNU_LIBC_VERSION")
    parts = confstr_glibc.split() if confstr_glibc else []
    if len(parts) < 2:
        sys.exit(f"{name}: could not read glibc version from CS_GNU_LIBC_VERSION")
    glibc = parts[1]
    floor = version(LINUX["glibc"])
    files = list(elf_files(paths))
    plugins = [
        file
        for file in files
        if (file.parent.name == "x86_64-linux" and file.suffix == ".so") or file.suffix == ".clap"
    ]
    apps = [file for file in files if file not in plugins]
    if not any(plugin.suffix == ".so" for plugin in plugins):
        sys.exit(f"No VST3 under {', '.join(map(str, paths))}")
    if expect == "runs":
        if version(glibc) < floor:
            sys.exit(f"{name} has glibc {glibc}, older than the {LINUX['glibc']} studio.json states")
        for library in LINUX["libraries"]:
            ctypes.CDLL(library)
        for plugin in plugins:
            if not has_factory(plugin):
                sys.exit(f"{plugin.name} returned no plug-in factory on {name}")
            print(f"{name} (glibc {glibc}) loads {plugin.name}")
        for app in apps:
            resolved = subprocess.run(["ldd", str(app)], capture_output=True, text=True, check=True).stdout
            if "not found" in resolved:
                sys.exit(f"{app.name} doesn't resolve on {name}:\n{resolved}")
            print(f"{name} (glibc {glibc}) resolves {app.name}")
        return
    if version(glibc) >= floor:
        sys.exit(f"{name} has glibc {glibc}, so studio.json can't say the plug-ins don't run there")
    for plugin in plugins:
        try:
            ctypes.CDLL(str(plugin))
        except OSError as error:
            if not re.search(r"version `GLIBC_[\d.]+' not found", str(error)):
                raise
            print(f"{name} (glibc {glibc}) refuses {plugin.name}: {error}")
        else:
            sys.exit(f"{plugin.name} now loads on {name}: move it to platforms.linux.runsOn in studio.json")


def main(argv: Sequence[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("check").add_argument("paths", nargs="+", type=Path)
    commands.add_parser("packages")
    commands.add_parser("distros")
    loading = commands.add_parser("load")
    loading.add_argument("--expect", choices=("runs", "fails"), required=True)
    loading.add_argument("name")
    loading.add_argument("paths", nargs="+", type=Path)
    args = parser.parse_args(argv)
    if args.command == "check":
        check(args.paths)
    elif args.command == "packages":
        print("\n".join(sorted(set(LINUX["libraries"].values()))))
    elif args.command == "distros":
        for expect, key in (("runs", "runsOn"), ("fails", "doesNotRunOn")):
            for distro in LINUX[key]:
                print(f"{expect}\t{distro['image']}\t{distro['name']}")
    else:
        load(args.expect, args.name, args.paths)


if __name__ == "__main__":
    main()
