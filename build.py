#!/usr/bin/env python3
# -----------------------------------------------------------------------------
# build.py - PlatformIO post-action: merge bootloader + partitions + app into a
# single flashable image (same pattern Bruce uses), so the field kit only needs
# one esptool write.  Invoked automatically via extra_scripts, or run manually
# after `pio run`.
# -----------------------------------------------------------------------------
import os
import sys
import subprocess

try:
    Import("env")  # noqa: F821  (PlatformIO injects this when run as extra_script)
    PIO = True
except Exception:
    PIO = False


def merge(env_name: str):
    build_dir = os.path.join(".pio", "build", env_name)
    boot = os.path.join(build_dir, "bootloader.bin")
    part = os.path.join(build_dir, "partitions.bin")
    app = os.path.join(build_dir, "firmware.bin")
    out = f"CardOps-{env_name}.bin"

    for f in (boot, part, app):
        if not os.path.isfile(f):
            print(f"[build.py] missing {f} - run `pio run -e {env_name}` first")
            return 1

    cmd = [
        sys.executable, "-m", "esptool", "--chip", "esp32s3",
        "merge_bin", "-o", out,
        "--flash_mode", "qio", "--flash_size", "8MB",
        "0x0", boot,
        "0x8000", part,
        "0x10000", app,
    ]
    print("[build.py]", " ".join(cmd))
    rc = subprocess.call(cmd)
    if rc == 0:
        print(f"[build.py] wrote {out}  ->  flash with:")
        print(f"    esptool.py --chip esp32s3 -p <PORT> -b 1500000 write_flash 0x0 {out}")
    return rc


if PIO:
    def _after(source, target, env):   # noqa: ANN001
        merge(env["PIOENV"])
    env.AddPostAction("$BUILD_DIR/firmware.bin", _after)  # noqa: F821
else:
    sys.exit(merge(sys.argv[1] if len(sys.argv) > 1 else "cardputer_adv"))
