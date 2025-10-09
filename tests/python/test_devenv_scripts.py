#!/usr/bin/env python3
"""Tests for GStreamer developement environment sourceable scripts across different shells."""

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


class TestGstEnvScripts(unittest.TestCase):
    """Test GStreamer development environment scripts for various shells."""

    @classmethod
    def setUpClass(cls):
        """Set up test environment."""
        cls.project_root = Path(__file__).parents[2]
        cls.builddir = os.environ.get('MESON_BUILD_ROOT', cls.project_root / 'macbuild')
        cls.gstvenv_dir = Path(cls.builddir) / 'gstvenv'

        # Wrapper scripts are in builddir
        cls.builddir = Path(cls.builddir).resolve()

        # Convert to absolute path
        cls.gstvenv_dir = cls.gstvenv_dir.resolve()

        # Ensure gstvenv directory will be created by wrappers
        # No need to check if it exists - wrappers will create it

    def _check_shell_available(self, shell_name):
        """Check if a shell is available on the system."""
        return shutil.which(shell_name) is not None

    def _run_shell_command(self, shell, args, script_content):
        """Run a command in a shell with the given script content."""
        with tempfile.NamedTemporaryFile(mode='w', suffix='.sh', delete=False) as f:
            f.write(script_content)
            f.flush()
            temp_script = f.name

        try:
            result = subprocess.run(
                [shell] + args + [temp_script],
                capture_output=True,
                text=True,
                timeout=10
            )
            return result
        finally:
            os.unlink(temp_script)

    def test_bash_gstenv(self):
        """Test bash gstenv script."""
        if not self._check_shell_available('bash'):
            self.skipTest("bash not available")

        script = f"""
source {self.builddir}/gstenv
if [ -z "$GST_ENV_ACTIVE" ]; then
    echo "ERROR: GST_ENV_ACTIVE not set"
    exit 1
fi
if ! echo "$PATH" | grep -q "{self.gstvenv_dir}/bin"; then
    echo "ERROR: wrapper bin directory not in PATH"
    exit 1
fi
if ! which meson >/dev/null 2>&1; then
    echo "ERROR: meson not found in PATH"
    exit 1
fi
meson_path=$(which meson)
expected_path="{str(self.gstvenv_dir)}/bin/meson"
if [ "$meson_path" != "$expected_path" ]; then
    echo "ERROR: meson not pointing to wrapper:"
    echo "  Expected: $expected_path"
    echo "  Got: $meson_path"
    exit 1
fi
echo "SUCCESS"
"""
        result = self._run_shell_command('bash', [], script)
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_zsh_gstenv(self):
        """Test zsh gstenv script (uses same script as bash)."""
        if not self._check_shell_available('zsh'):
            self.skipTest("zsh not available")

        script = f"""
source {self.builddir}/gstenv
if [ -z "$GST_ENV_ACTIVE" ]; then
    echo "ERROR: GST_ENV_ACTIVE not set"
    exit 1
fi
if ! echo "$PATH" | grep -q "{self.gstvenv_dir}/bin"; then
    echo "ERROR: wrapper bin directory not in PATH"
    exit 1
fi
echo "SUCCESS"
"""
        result = self._run_shell_command('zsh', [], script)
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_csh_gstenv(self):
        """Test csh gstenv script."""
        if not self._check_shell_available('csh'):
            self.skipTest("csh not available")

        script = f"""
source {self.builddir}/gstenv.csh && \
test -n "$GST_ENV_ACTIVE" && \
echo "$PATH" | grep -q "{self.gstvenv_dir}/bin" && \
echo "SUCCESS"
"""
        result = subprocess.run(
            ['csh', '-c', script],
            capture_output=True,
            text=True,
            timeout=10
        )
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_tcsh_gstenv(self):
        """Test tcsh gstenv script (uses same script as csh)."""
        if not self._check_shell_available('tcsh'):
            self.skipTest("tcsh not available")

        script = f"""
source {self.builddir}/gstenv.csh && \
test -n "$GST_ENV_ACTIVE" && \
echo "$PATH" | grep -q "{self.gstvenv_dir}/bin" && \
echo "SUCCESS"
"""
        result = subprocess.run(
            ['tcsh', '-c', script],
            capture_output=True,
            text=True,
            timeout=10
        )
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_fish_gstenv(self):
        """Test fish gstenv script."""
        if not self._check_shell_available('fish'):
            self.skipTest("fish not available")

        script = f"""
source {self.builddir}/gstenv.fish && \
test -n "$GST_ENV_ACTIVE"; and \
echo "$PATH" | grep -q "{self.gstvenv_dir}/bin"; and \
echo "SUCCESS"
"""
        result = subprocess.run(
            ['fish', '-c', script],
            capture_output=True,
            text=True,
            timeout=10
        )
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_nushell_gstenv(self):
        """Test nushell gstenv script."""
        if not self._check_shell_available('nu'):
            self.skipTest("nushell not available")

        script = f"""
overlay use {self.builddir}/gstenv.nu
if ($env.GST_ENV_ACTIVE? == null) {{ exit 1 }}
if (not ($env.PATH | str contains "{self.gstvenv_dir}/bin")) {{ exit 2 }}
"SUCCESS"
"""
        result = subprocess.run(
            ['nu', '-c', script],
            capture_output=True,
            text=True,
            timeout=10
        )
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_powershell_gstenv(self):
        """Test PowerShell gstenv script."""
        if not self._check_shell_available('pwsh') and not self._check_shell_available('powershell'):
            self.skipTest("PowerShell not available")

        pwsh = 'pwsh' if self._check_shell_available('pwsh') else 'powershell'

        # Use forward slashes for PowerShell path (it accepts both)
        ps1_path = str(self.builddir / "gstenv.ps1").replace('\\', '/')
        # For PATH check, normalize to match what Windows uses (backslashes)
        gstvenv_bin_normalized = str(self.gstvenv_dir / "bin")

        script = f"""
. {ps1_path}
if (-not $env:GST_ENV_ACTIVE) {{ exit 1 }}
if (-not ($env:PATH -like "*{gstvenv_bin_normalized}*")) {{ exit 2 }}
Write-Output "SUCCESS"
"""
        result = subprocess.run(
            [pwsh, '-NoProfile', '-Command', script],
            capture_output=True,
            text=True,
            timeout=10
        )
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_exit_bash(self):
        """Test gstenvexit in bash."""
        if not self._check_shell_available('bash'):
            self.skipTest("bash not available")

        script = f"""
# Save original PATH
OLD_PATH="$PATH"

# Enter environment
source {self.builddir}/gstenv

# Check environment is active
if [ -z "$GST_ENV_ACTIVE" ]; then
    echo "ERROR: GST_ENV_ACTIVE not set after sourcing gstenv"
    exit 1
fi

# Exit environment
gstenvexit

# Check environment exited
if [ -n "$GST_ENV_ACTIVE" ]; then
    echo "ERROR: GST_ENV_ACTIVE still set after gstenvexit"
    exit 1
fi

echo "SUCCESS"
"""
        result = self._run_shell_command('bash', [], script)
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_exit_fish(self):
        """Test gstenvexit in fish."""
        if not self._check_shell_available('fish'):
            self.skipTest("fish not available")

        script = f"""
source {self.builddir}/gstenv.fish && \
test -n "$GST_ENV_ACTIVE"; and \
gstenvexit; and \
test -z "$GST_ENV_ACTIVE"; and \
echo "SUCCESS"
"""
        result = subprocess.run(
            ['fish', '-c', script],
            capture_output=True,
            text=True,
            timeout=10
        )
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_wrapper_script_bash(self):
        """Test that wrapper scripts restore environment in bash."""
        if not self._check_shell_available('bash'):
            self.skipTest("bash not available")

        # This test verifies that meson/ninja wrappers can be called
        # The wrapper script should execute successfully
        script = f"""
source {self.builddir}/gstenv
# Just check that the wrapper exists and is executable
if [ ! -x "{self.gstvenv_dir}/bin/meson" ]; then
    echo "ERROR: meson wrapper not executable"
    exit 1
fi
if [ ! -x "{self.gstvenv_dir}/bin/ninja" ]; then
    echo "ERROR: ninja wrapper not executable"
    exit 1
fi
echo "SUCCESS"
"""
        result = self._run_shell_command('bash', [], script)
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_double_source_bash(self):
        """Test that gstenv script can be sourced multiple times (bash)."""
        if not self._check_shell_available('bash'):
            self.skipTest("bash not available")

        gstenv_script = Path(self.builddir) / "gstenv"

        script = f"""
# First source should succeed
source {gstenv_script}
if [ -z "$GST_ENV_ACTIVE" ]; then
    echo "ERROR: First source failed"
    exit 1
fi

# Second source should also work (idempotent)
source {gstenv_script}
if [ -z "$GST_ENV_ACTIVE" ]; then
    echo "ERROR: Second source cleared GST_ENV_ACTIVE"
    exit 1
fi

echo "SUCCESS"
"""
        result = self._run_shell_command('bash', [], script)
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_double_source_fish(self):
        """Test that gstenv script can be sourced multiple times (fish)."""
        if not self._check_shell_available('fish'):
            self.skipTest("fish not available")

        gstenv_script = Path(self.builddir) / "gstenv.fish"

        script = f"""
source {gstenv_script}
test -n "$GST_ENV_ACTIVE"; or exit 1
source {gstenv_script}
test -n "$GST_ENV_ACTIVE"; and echo "SUCCESS"
"""
        result = subprocess.run(
            ['fish', '-c', script],
            capture_output=True,
            text=True,
            timeout=10
        )
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)

    def test_nushell_path_handling(self):
        """Test that nushell correctly converts PATH list to string for wrappers."""
        if not self._check_shell_available('nu'):
            self.skipTest("nushell not available")

        # This test verifies that _OLD_GST_PATH is stored as a pathsep-separated string
        # (not a nushell list) so that Python wrapper scripts can correctly restore PATH
        script = f"""
overlay use {self.builddir}/gstenv.nu
# Check that _OLD_GST_PATH is set and is a string (not a list)
if ($env._OLD_GST_PATH? == null) {{ exit 1 }}
if (($env._OLD_GST_PATH | describe) != "string") {{ exit 2 }}
# Verify it contains the path separator
if (not ($env._OLD_GST_PATH | str contains "{os.pathsep}")) {{ exit 3 }}
# Verify wrapper scripts are executable
if (not ("{self.gstvenv_dir}/bin/meson" | path exists)) {{ exit 4 }}
if (not ("{self.gstvenv_dir}/bin/ninja" | path exists)) {{ exit 5 }}
"SUCCESS"
"""
        result = subprocess.run(
            ['nu', '-c', script],
            capture_output=True,
            text=True,
            timeout=10
        )
        self.assertEqual(result.returncode, 0, f"stdout: {result.stdout}\nstderr: {result.stderr}")
        self.assertIn("SUCCESS", result.stdout)


if __name__ == "__main__":
    unittest.main()
