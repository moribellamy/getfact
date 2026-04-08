import subprocess


def run(*args):
    result = subprocess.run(args, capture_output=True, text=True)
    return result.stdout, result.stderr, result.returncode


class BuildError(Exception):
    def __init__(self, cmd, stdout, stderr, returncode):
        self.cmd = cmd
        self.stdout = stdout
        self.stderr = stderr
        self.returncode = returncode
        super().__init__(
            f"Command {cmd!r} failed (rc={returncode})\n"
            f"stdout:\n{stdout}\nstderr:\n{stderr}"
        )


def build_binary(preset):
    """Configure and build a preset, returning the path to the binary.

    Raises BuildError if either step fails.
    """
    if preset not in ("debug", "release", "tsan"):
        raise ValueError(f"Unknown preset: {preset!r}")

    for cmd in [
        ["cmake", "--preset", preset],
        ["cmake", "--build", "--preset", preset],
    ]:
        result = subprocess.run(cmd, capture_output=True, text=True)
        if result.returncode != 0:
            raise BuildError(cmd, result.stdout, result.stderr, result.returncode)

    return f"build/{preset}/getfact"
