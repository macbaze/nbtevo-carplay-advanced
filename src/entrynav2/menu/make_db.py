#!/usr/bin/env python3
"""Writes the text and image databases of the Entry Evo settings menu (src/entrynav2/menu/): CarPlayMenu_ALL_Texts.zip holds
<lang>.txt ("id=text" lines, 100000 the language's name, as the HMI's own plugin apps), CarPlayMenu_ALL_Images.zip holds
<imageId>.png. Reproducible: the same input gives the same bytes.

Usage: make_db.py <output dir> <icon png>
The Entry Evo HMI is given ASCII only (as the EntryNav2-Android-Auto project does): no language writes anything but English
here; LANG_TEXTS is where a language's own wording goes (ASCII, as long as that rule holds).
"""

import struct
import sys
import zipfile
import zlib
from pathlib import Path

LANGS = {
    "de": "Deutsch",
    "en-UK": "English (UK)",
    "en-US": "English (US)",
    "es-ES": "Espanol",
    "es-US": "Espanol (US)",
    "fr-FR": "Francais",
    "fr-CA": "Francais (CA)",
    "it": "Italiano",
    "pt": "Portugues",
    "ru": "Russian",
}
TEXTS = {
    1: "CarPlay Advanced Settings",
    10: "CarPlay directions in the HUD",
    11: "Fill toward the turn",
    12: "Blink near the turn",
    13: "HUD debug log",
    20: "Applies after a restart of the head unit",
    21: "Applies when the phone connects for CarPlay",
    # The rows are cut at the list's edge, not wrapped (LT_List): a text must fit one row of the wide list.
    14: "Test directions in the cluster and HUD",
    15: "Pretend directions for 20 s: an arrow, a street, a distance",
    # 16 / 17: since 2026-12-22 the position goes out on CARPLAY's own timer (the hook sits in the slot CARPLAY's own code
    # calls once a second); the build of 2026-12-21 sent from the hook's own thread and CARPLAY died with core dumps.
    16: "Send car positioning data to CarPlay",
    17: "The car's own position, to the phone once a second",
    30: " ",  # the preview's (empty) title
}
LANG_TEXTS = {}
FIXED_DATE = (2026, 12, 18, 0, 0, 0)  # the same date in every archive: reproducible files


def add(archive, name, data):
    """Store one member, compressed, with the fixed date."""
    info = zipfile.ZipInfo(name, FIXED_DATE)
    info.compress_type = zipfile.ZIP_DEFLATED
    archive.writestr(info, data)


def write_texts(path):
    """One <lang>.txt per language: the English texts, overridden by the language's own."""
    with zipfile.ZipFile(path, "w") as archive:
        for lang, langname in LANGS.items():
            texts = dict(TEXTS)
            texts.update(LANG_TEXTS.get(lang, {}))
            body = f"100000={langname}\n" + "".join(f"{key}={value}\n" for key, value in sorted(texts.items()))
            if not body.isascii():
                raise SystemExit(f"FAIL: {lang} texts must stay ASCII")
            add(archive, lang + ".txt", body.encode("utf-8"))


def clear_png(w, h):
    # A fully transparent RGBA PNG (no image library): the entry button's preview shows nothing until the menu opens.
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    raw = b"".join(bytes(1 + 4 * w) for _ in range(h))  # filter byte 0 + transparent pixels, per row
    return (
        bytes([0x89])
        + b"PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw, 9))
        + chunk(b"IEND", b"")
    )


def write_images(path, icon):
    """55001 the entry row's icon (63 x 54), 55002 the preview (549 x 484, transparent)."""
    with zipfile.ZipFile(path, "w") as archive:
        add(archive, "55001.png", icon.read_bytes())
        add(archive, "55002.png", clear_png(549, 484))


def main():
    if len(sys.argv) != 3:
        raise SystemExit("Usage: make_db.py <output dir> <icon png>")
    out, icon = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    write_texts(out / "CarPlayMenu_ALL_Texts.zip")
    write_images(out / "CarPlayMenu_ALL_Images.zip", icon)
    print("wrote CarPlayMenu_ALL_Texts.zip, CarPlayMenu_ALL_Images.zip in", out)


if __name__ == "__main__":
    main()
