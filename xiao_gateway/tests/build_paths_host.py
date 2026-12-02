"""Check the actual SCons include expression without running a full build."""
import ctypes
import os
from pathlib import Path
import runpy
import tempfile
import unittest
from SCons.Environment import Environment


@unittest.skipUnless(os.name == "nt", "Windows-specific build workaround")
class WindowsIncludes(unittest.TestCase):
    def test_expansion_and_clone_isolation(self):
        with tempfile.TemporaryDirectory(prefix="omx includes ") as directory:
            first = Path(directory) / "first include"
            second = Path(directory) / "second include"
            first.mkdir()
            second.mkdir()
            env = Environment(tools=[], INCPREFIX="-I", INCSUFFIX="", CPPPATH=[str(first)])
            def import_env(name):
                self.assertEqual(name, "env")
            hook = Path(__file__).resolve().parents[1] / "overlay/extra_scripts/offlinemaps_windows_paths.py"
            runpy.run_path(str(hook), init_globals={"env": env, "Import": import_env})
            def short(path):
                output = ctypes.create_unicode_buffer(32768)
                self.assertGreater(ctypes.windll.kernel32.GetShortPathNameW(str(path), output, len(output)), 0)
                return output.value.replace("\\", "/")
            def expanded(environment):
                return environment.subst("$_CPPINCFLAGS").replace("\\", "/")
            self.assertIn(short(first), expanded(env))
            clone = env.Clone(CPPPATH=[str(second)])
            self.assertIn(short(second), expanded(clone))
            self.assertNotIn(short(first), expanded(clone))
            self.assertIn(short(first), expanded(env))
            env["INCLUDE_ALIAS"] = str(first)
            env["CPPPATH"] = ["$INCLUDE_ALIAS"]
            self.assertIn(short(first), expanded(env))


if __name__ == "__main__":
    unittest.main()
