# PlatformIO pre-build script: sets BRIDGE_VERSION from `git describe` and makes the build
# reproducible.
import os
import subprocess

Import("env")  # noqa: F821  (provided by PlatformIO)

try:
    version = subprocess.run(
        ["git", "describe", "--tags", "--always", "--dirty"],
        capture_output=True, text=True, check=True, cwd=env["PROJECT_DIR"],  # noqa: F821
    ).stdout.strip()
except (OSError, subprocess.CalledProcessError):
    version = "unknown"

env.Append(CPPDEFINES=[("BRIDGE_VERSION", env.StringifyMacro(version))])  # noqa: F821

# GCC reads SOURCE_DATE_EPOCH to set __DATE__ and __TIME__. The -ffile-prefix-map flags rewrite the
# checkout and PlatformIO package paths, so the ELF is the same in any directory.
# If the caller already set SOURCE_DATE_EPOCH, use the caller's value, as the convention asks.
epoch = os.environ.get("SOURCE_DATE_EPOCH")
if not epoch:
    try:
        epoch = subprocess.run(
            ["git", "log", "-1", "--format=%ct"],
            capture_output=True, text=True, check=True, cwd=env["PROJECT_DIR"],  # noqa: F821
        ).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        epoch = "0"
env["ENV"]["SOURCE_DATE_EPOCH"] = epoch  # noqa: F821
env.Append(CCFLAGS=[  # noqa: F821
    "-ffile-prefix-map=" + env["PROJECT_DIR"] + "=.",  # noqa: F821
    "-ffile-prefix-map=" + env["PROJECT_PACKAGES_DIR"] + "=/pio",  # noqa: F821
])
