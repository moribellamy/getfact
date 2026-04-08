import subprocess
import sys

from scripts.utils import build_binary


def main():
    try:
        binary = build_binary("release")
    except Exception as e:
        print(e)
        sys.exit(1)

    proc = subprocess.run([binary] + sys.argv[1:])
    sys.exit(proc.returncode)
