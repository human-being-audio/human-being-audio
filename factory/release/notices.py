#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Writes THIRD-PARTY-NOTICES.txt, which every installer puts beside LICENSE: each third-party component an
official build contains, under the version cmake/StudioDependencies.cmake pins, with its own licence text read
from the sources that pin fetched. Most of those licences ask for their notice to travel with the binary.

    python3 factory/release/notices.py --cache "$HOME/.cache/CPM"     # after a pin changes, then commit the file

The cache is the CPM_SOURCE_CACHE a dev build filled. test_notices.py compares the committed file's pins with
the CMake file's, which needs no sources.
"""

import argparse
import hashlib
import json
import re
import struct
import sys
import textwrap
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import catalog

ROOT = Path(__file__).resolve().parents[2]
NOTICES = "THIRD-PARTY-NOTICES.txt"
PINS = "cmake/StudioDependencies.cmake"
HOLDER = "Sean Dearnaley"
REPOSITORY = "https://github.com/human-being-audio/human-being-audio"
RULE = "=" * 78


def pins(root=ROOT):
    """What cmake/StudioDependencies.cmake fetches: a package's VERSION, or the commit of an archive without one."""
    found = {}
    for block in re.findall(r"CPMAddPackage\((.*?)\n    \)", (root / PINS).read_text(encoding="utf-8"), re.S):
        name = re.search(r"NAME (\S+)", block)
        version = re.search(r"VERSION (\S+)", block)
        commit = re.search(r"/archive/([0-9a-f]{40})\.tar\.gz", block)
        if name:
            if version:
                found[name.group(1)] = version.group(1)
            elif commit:
                found[name.group(1)] = commit.group(1)[:12]
    return found


def pin_line(found):
    """The line of the notices file a pin change must change: test_notices.py reads it back."""
    return "Pins: " + ", ".join(f"{name} {found[name]}" for name in sorted(SHIPPED_PINS))


# The pins whose sources reach an installer. The shader compiler's and the test framework's do not.
SHIPPED_PINS = (
    "JUCE",
    "visage",
    "freetype_source",
    "clap_source",
    "clap_helpers_source",
    "clap-juce-extensions",
    "nlohmann_json",
    "mts_esp_source",
    "pocketfft_source",
)


def read(path):
    data = path.read_bytes()
    try:
        return data.decode("utf-8")
    except UnicodeDecodeError:
        return data.decode("latin-1")


def source(cache, package, holds, accept=lambda directory: True):
    """The fetched source directory of `package` that holds the file `holds` and passes `accept`. A cache keeps
    the sources of earlier pins too, under names that do not say which is which: two that would write different
    notices stop the run."""
    found = [Path(str(candidate)[: -len(holds) - 1]) for candidate in sorted((cache / package).glob(f"*/{holds}"))]
    found = [directory for directory in found if accept(directory)]
    if not found:
        sys.exit(
            f"{cache / package}: no fetched source holds {holds} at the pinned version. Configure any product "
            f"with -DCPM_SOURCE_CACHE={cache} first, so CPM fetches what {PINS} pins."
        )
    if len({(directory / holds).read_bytes() for directory in found}) > 1:
        sys.exit(
            f"{cache / package}: {', '.join(directory.name for directory in found)} hold different {holds} "
            f"files, and only one is the pinned version's. Delete {cache / package}, configure any product so "
            "CPM fetches the pin again, and run this again."
        )
    return found[0]


def juce_version(directory):
    return json.loads(read(directory / "JUCE.spdx.json"))["packages"][0]["versionInfo"]


def header_comment(path):
    """A source file's opening comment, for a library that ships its licence nowhere else."""
    lines = []
    for line in read(path).splitlines():
        lines.append(re.sub(r"^\s*(/\*|\*/|\*)? ?", "", line))
        if "*/" in line:
            break
    return "\n".join(lines).strip()


def font_notice(path):
    """A font's own copyright and licence lines, from its name table."""
    data = path.read_bytes()
    for index in range(struct.unpack(">H", data[4:6])[0]):
        tag, _, table, _ = struct.unpack(">4sIII", data[12 + 16 * index : 28 + 16 * index])
        if tag == b"name":
            _, count, strings = struct.unpack(">HHH", data[table : table + 6])
            lines: dict[int, str] = {}
            for record in range(count):
                platform, _, _, name, length, offset = struct.unpack(
                    ">HHHHHH", data[table + 6 + 12 * record : table + 18 + 12 * record]
                )
                raw = data[table + strings + offset : table + strings + offset + length]
                lines.setdefault(name, raw.decode("utf-16-be" if platform in (0, 3) else "latin-1").strip())
            copyright, licence = lines.get(0, ""), lines.get(13, "")
            # Some fonts repeat the copyright line as their licence description.
            return prose(*[line for line in (copyright, "" if licence[:20] == copyright[:20] else licence) if line])
    sys.exit(f"{path}: no name table to read the font's copyright from")


def section(text, start, end):
    """The lines of `text` from the line that is `start` up to the line that is `end`."""
    lines = text.splitlines()
    first = lines.index(start)
    return "\n".join(lines[first : lines.index(end, first)]).strip()


def prose(*paragraphs):
    """The studio's own words, wrapped: every other text is its owner's, left as written."""
    return "\n\n".join(textwrap.fill(paragraph, 100) for paragraph in paragraphs)


def asio_product(root=ROOT):
    studio = catalog.studio(root)
    slug = studio["platforms"]["windows"]["asioProduct"]
    product = studio["products"][slug]
    if product["license"] != "GPL-3.0-or-later":
        raise ValueError(
            f"{slug}: review the ASIO SDK notice and platforms.windows.asioProduct before changing the licence"
        )
    return product["name"]


def components(cache, found, root=ROOT):
    """(name, version, where it is used, licence name, licence text or None when the text is an appendix)."""
    asio = asio_product(root)
    juce = source(cache, "juce", "JUCE.spdx.json", lambda directory: juce_version(directory) == found["JUCE"])
    bundled = {
        package["name"]: package["versionInfo"] for package in json.loads(read(juce / "JUCE.spdx.json"))["packages"]
    }
    modules = juce / "modules"
    graphics, formats = modules / "juce_graphics", modules / "juce_audio_formats/codecs"
    plugin_formats = modules / "juce_audio_processors_headless/format_types"
    visage = source(cache, "visage", "LICENSE", lambda directory: directory.name.startswith(found["visage"] + "-"))
    freetype = source(cache, "freetype_source", "docs/FTL.TXT")
    clap = source(cache, "clap_source", "LICENSE")
    clap_helpers = source(cache, "clap_helpers_source", "LICENSE")
    clap_juce = source(cache, "clap-juce-extensions", "LICENSE.md")
    json_library = source(cache, "nlohmann_json", "LICENSE.MIT")
    fft = source(cache, "pocketfft_source", "pocketfft_hdronly.h")
    mts_esp = source(cache, "mts_esp_source", "LICENSE")

    def in_juce(name, where, licence, text):
        version = bundled[name]
        return (name, "as JUCE vendors it" if version == "NOASSERTION" else version, f"JUCE, {where}", licence, text)

    return [
        (
            "JUCE",
            found["JUCE"],
            "every plug-in and app: the framework they are built on",
            "JUCE 9 Commercial Licence (Starter/Indie); AGPL-3.0-only (Livecut Redux)",
            prose(
                "Copyright (c) Raw Material Software Limited",
                "Official builds of Human Being Audio's PolyForm-Noncommercial-1.0.0 plug-ins use JUCE under "
                "the commercial JUCE 9 End User Licence Agreement (https://juce.com/legal/juce-9-licence/). "
                "Livecut Redux (GPL-3.0-or-later) uses JUCE under its AGPLv3 option; the full text of the GNU "
                "Affero General Public License, version 3, is at the end of this file. Anyone building other "
                "plug-ins from source uses JUCE under either a commercial JUCE licence or AGPLv3 in accordance "
                "with JUCE's licence terms. Its source is at https://github.com/juce-framework/JUCE.",
            ),
        ),
        in_juce("VST3 SDK", "the VST3 plug-ins", "MIT", read(plugin_formats / "VST3_SDK/LICENSE.txt")),
        in_juce(
            "pslextensions",
            "the VST3 plug-ins",
            "public domain",
            header_comment(plugin_formats / "pslextensions/ipslcontextinfo.h"),
        ),
        in_juce(
            "AudioUnitSDK",
            "the Audio Units on macOS",
            "Apache-2.0",
            read(modules / "juce_audio_plugin_client/AU/AudioUnitSDK/LICENSE.txt"),
        ),
        in_juce(
            "ASIO SDK",
            f"{asio} standalone app on Windows only",
            "GPL-3.0-only",
            read(modules / "juce_audio_devices/native/asio/LICENSE.txt").strip()
            + "\n\n"
            + prose(
                f"Only {asio} (GPL-3.0-or-later) links the ASIO SDK on Windows, under its GPLv3 option; "
                "the licence text is the GNU General Public License at the end of this file. All other studio "
                "plug-ins omit ASIO support and use WASAPI and DirectSound in their Windows standalone builds."
            ),
        ),
        in_juce("zlib", "compression", "Zlib", read(modules / "juce_core/zip/zlib/LICENSE")),
        in_juce("HarfBuzz", "text shaping", "MIT-Modern-Variant", read(graphics / "fonts/harfbuzz/COPYING")),
        in_juce("SheenBidi", "text direction", "Apache-2.0", read(graphics / "unicode/sheenbidi/LICENSE")),
        in_juce("LunaSVG", "SVG drawing", "MIT", read(graphics / "drawables/lunasvg/LICENSE")),
        in_juce("PlutoVG", "SVG drawing", "MIT", read(graphics / "drawables/lunasvg/plutovg/LICENSE")),
        in_juce("libpng", "PNG images", "libpng-2.0", read(graphics / "image_formats/pnglib/LICENSE")),
        in_juce(
            "jpeglib",
            "JPEG images",
            "IJG",
            prose("This software is based in part on the work of the Independent JPEG Group.")
            + "\n\n"
            + section(read(graphics / "image_formats/jpglib/README"), "LEGAL ISSUES", "REFERENCES"),
        ),
        in_juce("libwebp", "WebP images", "BSD-3-Clause", read(graphics / "image_formats/libwebp/COPYING")),
        in_juce(
            "FLAC",
            "FLAC audio files",
            "BSD-3-Clause",
            header_comment(sorted((formats / "flac/libFLAC").glob("*.c"))[0]),
        ),
        in_juce("libogg", "Ogg audio files", "BSD-3-Clause", read(formats / "ogg/COPYING")),
        in_juce("libvorbis", "Ogg Vorbis audio files", "BSD-3-Clause", read(formats / "vorbis/COPYING")),
        in_juce("Opus", "Opus audio files", "BSD-3-Clause", read(formats / "opus/opus/COPYING")),
        in_juce("opusfile", "Opus audio files", "BSD-3-Clause", read(formats / "opus/opusfile/COPYING")),
        in_juce("libopusenc", "Opus audio files", "BSD-3-Clause", read(formats / "opus/libopusenc/COPYING")),
        (
            "Visage",
            found["visage"],
            "every editor except Afterbar's: the drawing and windowing library",
            "MIT",
            read(visage / "LICENSE"),
        ),
        (
            "FreeType",
            found["freetype_source"],
            "Visage, text",
            "FTL",
            prose(
                "Portions of this software are copyright (c) The FreeType Project (https://freetype.org). All rights "
                "reserved."
            )
            + "\n\n"
            + read(freetype / "docs/FTL.TXT"),
        ),
        (
            "stb",
            "as Visage vendors it",
            "Visage, images",
            "MIT or public domain",
            read(visage / "visage_graphics/third_party/stb/LICENSE"),
        ),
        (
            "Lucide",
            "as Visage vendors it",
            "Visage, mouse cursors",
            "ISC",
            read(visage / "visage_windowing/cursors/LICENSE"),
        ),
        (
            "Droid Sans Mono",
            "as Visage vendors it",
            "Visage, a built-in font",
            "Apache-2.0",
            font_notice(visage / "visage_graphics/fonts/DroidSansMono.ttf")
            + "\n\n"
            + prose("The text of the Apache License, version 2.0, is under AudioUnitSDK above."),
        ),
        (
            "Lato",
            "as Visage vendors it",
            "Visage, a built-in font",
            "OFL-1.1",
            font_notice(visage / "visage_graphics/fonts/Lato-Regular.ttf")
            + "\n\n"
            + prose("The text of the SIL Open Font License, version 1.1, is under Inter below."),
        ),
        (
            "Vulkan headers",
            "as the build machine supplies them",
            "Visage on Linux",
            "Apache-2.0 OR MIT",
            prose(
                "Copyright The Khronos Group Inc.",
                "Used under the Apache License, version 2.0, whose text is under AudioUnitSDK above.",
            ),
        ),
        (
            "Inter",
            "as modules/visage-ui/fonts holds it",
            "every editor: the typeface",
            "OFL-1.1",
            read(ROOT / "modules/visage-ui/fonts/LICENSE.txt"),
        ),
        ("CLAP", found["clap_source"], "the CLAP plug-ins", "MIT", read(clap / "LICENSE")),
        ("clap-helpers", found["clap_helpers_source"], "the CLAP plug-ins", "MIT", read(clap_helpers / "LICENSE")),
        (
            "clap-juce-extensions",
            found["clap-juce-extensions"],
            "the CLAP plug-ins",
            "MIT",
            read(clap_juce / "LICENSE.md"),
        ),
        (
            "pocketfft",
            found["pocketfft_source"],
            "Kindred offline spectral analysis",
            "BSD-3-Clause",
            read(fft / "pocketfft_hdronly.h").split("*/", 1)[0].removeprefix("/*").strip(),
        ),
        (
            "JSON for Modern C++",
            found["nlohmann_json"],
            "presets and sessions",
            "MIT",
            read(json_library / "LICENSE.MIT"),
        ),
        (
            "MTS-ESP",
            found["mts_esp_source"],
            "polyphonic synths: live microtuning client",
            "0BSD",
            read(mts_esp / "LICENSE"),
        ),
        ("HIIR", "1.50", "oversampling filters", "WTFPL", read(ROOT / "modules/dsp/third_party/hiir/license.txt")),
        (
            "Livecut and BBCut",
            "as Livecut Redux ports them",
            "Livecut Redux only",
            "GPL-2.0-or-later",
            prose(
                "Livecut, Copyright 2003-2004 Remy Muller, implements the BBCut cutting procedures of Nick Collins. "
                "Both were released under the GNU General Public License, version 2 or later. Livecut Redux ports "
                "them under version 3 or later, the GNU General Public License at the end of this file."
            ),
        ),
    ]


def document(cache, root=ROOT):
    found = pins(root)
    out = [
        "Human Being Audio: third-party notices",
        RULE,
        "",
        f"Copyright (C) 2026 {HOLDER}.",
        "",
        prose(
            "Each Human Being Audio plug-in is licensed under the LICENSE file beside this one: PolyForm "
            "Noncommercial License 1.0.0 for all studio plug-ins except Livecut Redux, which is free software "
            "under the GNU General Public License, version 3 or later. Buying an official build (or downloading "
            "one of our free plug-ins from humanbeingaudio.com) also grants a perpetual licence to use it in "
            "commercial and non-commercial audio production; see https://humanbeingaudio.com/terms#license. "
            "The complete source of every version, with the scripts that build it, is at the address below, "
            "under a tag for each release, such as tract-form/v1.2.3.",
            REPOSITORY,
            "The official builds also contain the software below. Each part stays under its own licence, which "
            "follows it. A plug-in holds only the parts it uses, and a format or system it is not built for "
            "leaves its parts out.",
        ),
        "",
        "VST is a registered trademark of Steinberg Media Technologies GmbH.",
        "ASIO is a registered trademark of Steinberg Media Technologies GmbH.",
        "Other companies' product names belong to their owners.",
        "",
        pin_line(found),
        "Written by factory/release/notices.py from the sources those pins fetch. Edit the script, not this file.",
        "",
    ]
    first_with = {}
    for name, version, used, licence, text in components(cache, found, root):
        text = "\n".join(line.rstrip() for line in text.strip().splitlines())
        digest = hashlib.sha256(text.encode()).hexdigest()
        out += [RULE, f"{name} ({version})", f"Used in: {used}", f"Licence: {licence}", RULE, ""]
        out += [f"The same text as under {first_with[digest]} above."] if digest in first_with else [text]
        first_with.setdefault(digest, name)
        out.append("")
    for title, path in (
        ("PolyForm Noncommercial License 1.0.0", "LICENSE"),
        ("GNU General Public License, version 3", "modules/LICENSE"),
        ("GNU Affero General Public License, version 3", "factory/release/licenses/AGPL-3.0.txt"),
    ):
        out += [RULE, title, RULE, "", read(root / path).rstrip(), ""]
    return "\n".join(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--cache", type=Path, required=True, help="the CPM_SOURCE_CACHE a build filled")
    arguments = parser.parse_args()
    (ROOT / NOTICES).write_text(document(arguments.cache.expanduser()), encoding="utf-8")
    print(f"Wrote {NOTICES}")


if __name__ == "__main__":
    main()
