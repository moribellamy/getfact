import argparse
import shutil
import sys
from pathlib import Path

from scripts.utils import build_binary

PRESETS = {
    "debug": "getfact-debug",
    "release": "getfact",
    "tsan": "getfact-tsan",
}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "-i",
        "--install",
        action="store_true",
        help="Copy binaries to ~/bin after building.",
    )
    args = parser.parse_args()

    for preset in PRESETS:
        try:
            build_binary(preset)
        except Exception as e:
            print(e)
            sys.exit(1)

    if args.install:
        dest_dir = Path.home() / "bin"
        dest_dir.mkdir(exist_ok=True)
        for preset, name in PRESETS.items():
            src = Path("build") / preset / "getfact"
            dest = dest_dir / name
            shutil.copy2(src, dest)
            print(f"{src} -> {dest}")
