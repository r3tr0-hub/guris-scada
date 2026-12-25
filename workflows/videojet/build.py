"""Cross-build the native x86 bridge with the SCADA Zig toolchain."""
import argparse
import pathlib
import shutil
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
MINIZ = HERE.parents[1] / "vendor" / "miniz"

def build(zig, output):
    output = output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(zig + ["cc", "-target", "x86-windows-gnu", "-std=c11",
        "-Os", "-s", "-Wall", "-Wextra", "-Werror", "-municode",
        "-DMINIZ_NO_STDIO", "-DMINIZ_NO_ZLIB_COMPATIBLE_NAMES", "-I", str(MINIZ),
        "bridge.c", *(str(MINIZ / (name + ".c")) for name in
                      ("miniz", "miniz_tdef", "miniz_tinfl", "miniz_zip")),
        "-lbcrypt", "-lole32", "-loleaut32", "-lshlwapi",
        "-luser32", "-lxmllite", "-lws2_32", "-o", str(output)], cwd=HERE, check=True)

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--zig", type=str, default=shutil.which("zig"))
    p.add_argument("--output", type=pathlib.Path, default=HERE / "Videojet.exe")
    options = p.parse_args()
    build([options.zig] if options.zig else [sys.executable, "-m", "ziglang"], options.output)
