#!/usr/bin/env python3
"""
Wrapper script for meson/ninja to run outside GStreamer dev environment.
This script restores the original environment by looking for _OLD_GST_* variables.
"""

import os
import shutil
import subprocess
import sys
from pathlib import Path

# Get the command name (meson or ninja)
command_name = Path(sys.argv[0]).stem

# Restore all _OLD_GST_* environment variables
for key in list(os.environ.keys()):
    if key.startswith("_OLD_GST_"):
        original_key = key[9:]  # Remove "_OLD_GST_" prefix
        old_value = os.environ[key]
        if old_value == "__NOT__SET__":
            # Variable was not set originally, so unset it
            os.environ.pop(original_key, None)
        else:
            # Restore the original value
            os.environ[original_key] = old_value

        # Remove the _OLD_GST_* variable
        del os.environ[key]

# Use the restored PATH to find the actual command
if "PATH" not in os.environ:
    print("Error: PATH not set after restoration", file=sys.stderr)
    sys.exit(1)

actual_cmd = shutil.which(command_name)

if not actual_cmd:
    print(f"Error: Could not find {command_name} in PATH", file=sys.stderr)
    sys.exit(1)

assert Path(actual_cmd).resolve() != Path(__file__).resolve()

sys.exit(subprocess.call([actual_cmd] + sys.argv[1:]))
