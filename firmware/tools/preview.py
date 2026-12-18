#!/usr/bin/env python3
"""Draw every screen as PNG images on this computer, with the firmware's own layout code.

    python3 firmware/tools/preview.py [--dashboard FILE] [--states FILE] [--out DIR]

Defaults: examples/dashboard.example.json and examples/preview-states.json (made-up readings), output to
firmware/.pio/preview/. Needs g++ and the firmware's libraries, which PlatformIO downloads on the first build
(`pio run` or `pio pkg install` in firmware/); exits 77 when they aren't there yet.

Fails when a screen draws outside the 400x300 panel.
"""
import argparse
import os
import struct
import subprocess
import sys
import zlib
from pathlib import Path

FW = Path(__file__).resolve().parents[1]
REPO = FW.parent


def libdeps() -> Path | None:
    for env in sorted((FW / ".pio" / "libdeps").glob("*")):
        if (env / "Adafruit GFX Library").is_dir() and (env / "U8g2_for_Adafruit_GFX").is_dir() and (env / "ArduinoJson").is_dir():
            return env
    return None


def ppm_to_png(src: Path, dst: Path) -> None:
    data = src.read_bytes()
    header_end = 0
    fields = 0
    while fields < 4:  # P6 width height maxval
        while data[header_end:header_end + 1].isspace():
            header_end += 1
        while not data[header_end:header_end + 1].isspace():
            header_end += 1
        fields += 1
    header_end += 1
    w, h = 400, 300
    raw = data[header_end:]
    rows = b"".join(b"\x00" + raw[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")
    dst.write_bytes(png)
    src.unlink()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--dashboard", default=str(REPO / "examples" / "dashboard.example.json"))
    ap.add_argument("--states", default=str(REPO / "examples" / "preview-states.json"))
    ap.add_argument("--out", default=str(FW / ".pio" / "preview"))
    a = ap.parse_args()

    deps = libdeps()
    if deps is None:
        print("preview: the firmware's libraries aren't downloaded yet (run pio pkg install in firmware/)")
        return 77
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    build = FW / ".pio" / "preview-build"
    build.mkdir(parents=True, exist_ok=True)
    gfx, u8 = deps / "Adafruit GFX Library" / "src", deps / "U8g2_for_Adafruit_GFX" / "src"
    inc = ["-I", str(FW / "tools" / "preview" / "stub"), "-I", str(gfx), "-I", str(u8),
           "-I", str(deps / "ArduinoJson" / "src"), "-I", str(FW / "lib" / "dashcore" / "src"), "-I", str(FW / "src")]
    flags = ["-O1", "-DARDUINO=100", "-w", "-DARDUINOJSON_ENABLE_ARDUINO_STRING=0", "-DARDUINOJSON_ENABLE_ARDUINO_STREAM=0",
             "-DARDUINOJSON_ENABLE_ARDUINO_PRINT=0", "-DARDUINOJSON_ENABLE_PROGMEM=0"]
    objs = []
    for src, cc in [(gfx / "Adafruit_GFX.cpp", "g++"), (u8 / "U8g2_for_Adafruit_GFX.cpp", "g++"),
                    (u8 / "u8g2_fonts.c", "gcc"), (FW / "lib" / "dashcore" / "src" / "dashcore.cpp", "g++"),
                    (FW / "src" / "screens.cpp", "g++"), (FW / "tools" / "preview" / "preview.cpp", "g++")]:
        obj = build / (src.stem + ".o")
        std = ["-std=gnu++17"] if cc == "g++" else []
        subprocess.run([cc, *std, *flags, *inc, "-c", str(src), "-o", str(obj)], check=True)
        objs.append(str(obj))
    exe = build / "preview"
    subprocess.run(["g++", *objs, "-o", str(exe)], check=True)
    r = subprocess.run([str(exe), a.dashboard, a.states, str(out)], capture_output=True, text=True)
    sys.stderr.write(r.stderr)
    for line in r.stdout.split():
        p = Path(line)
        if p.suffix == ".ppm" and p.exists():
            ppm_to_png(p, p.with_suffix(".png"))
    print(f"preview: {len(list(out.glob('*.png')))} images in {os.path.relpath(out)}")
    return r.returncode


if __name__ == "__main__":
    sys.exit(main())
