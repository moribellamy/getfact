import glob
import shutil
import sys

from scripts.utils import run


def main():
    fix = "--fix" in sys.argv[1:]
    src_files = glob.glob("src/*.cc") + glob.glob("include/*.h")
    status = 0

    # Ensure compile_commands.json exists for clang-tidy.
    _, stderr, rc = run("cmake", "--preset", "debug")
    if rc != 0:
        print(f"cmake configure failed:\n{stderr}")
        sys.exit(1)

    # --- clang-format ---
    print("=== clang-format ===")
    if shutil.which("clang-format"):
        if fix:
            _, stderr, rc = run("clang-format", "-i", *src_files)
            if rc != 0:
                print(stderr)
                sys.exit(1)
        stdout, stderr, rc = run("clang-format", "--dry-run", "--Werror", *src_files)
        if rc == 0:
            print("clang-format: OK")
        else:
            print(stderr)
            print(
                "clang-format: issues found (run 'clang-format -i src/*.cc include/*.h' to fix)"
            )
            status = 1
    else:
        print("clang-format: not found, skipping")

    print()

    # --- clang-tidy ---
    print("=== clang-tidy ===")
    if shutil.which("clang-tidy"):
        build_dir = "build/debug"
        tidy_args = ["-p", build_dir]
        if shutil.which("xcrun"):
            sysroot, _, rc = run("xcrun", "--show-sdk-path")
            if rc == 0:
                tidy_args.append(f"--extra-arg=--sysroot={sysroot.strip()}")

        stdout, stderr, rc = run("clang-tidy", *tidy_args, *glob.glob("src/*.cc"))
        if rc == 0:
            print("clang-tidy: OK")
        else:
            print(stdout)
            print(stderr)
            status = 1
    else:
        print("clang-tidy: not found, skipping")

    sys.exit(status)
