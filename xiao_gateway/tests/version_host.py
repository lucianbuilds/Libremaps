"""Regression: API metadata's 18-byte char array needs a terminator."""
import configparser
import os
from pathlib import Path
import runpy
import unittest
from unittest.mock import patch


class GatewayVersion(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        roots = list((Path(__file__).resolve().parents[1] / ".build/source").glob("meshtastic-firmware-*"))
        if len(roots) != 1:
            raise RuntimeError("Run prepare.ps1 before testing the patched version helper")
        cls.helper = runpy.run_path(str(roots[0] / "bin/readprops.py"))

    def version(self, major, minor, build):
        config = configparser.RawConfigParser()
        config["VERSION"] = dict(major=str(major), minor=str(minor), build=str(build))
        with patch.object(config, "read", return_value=[]), \
                patch.object(configparser, "RawConfigParser", return_value=config), \
                patch.dict(os.environ, {"OFFLINEMAPS_XIAO_GATEWAY_COMMIT": "54e0d8d0ab2ff56b3a9ce967e53f79e49af560fb"}):
            return self.helper["readProps"]("unused-test-path")

    def test_current_custom_version_fits_and_keeps_upstream_id(self):
        version = self.version(2, 7, 26)
        self.assertEqual(version["short"], "2.7.26")
        self.assertEqual(version["long"], "2.7.26.54e0d8d-g1")
        self.assertLessEqual(len(version["long"].encode("ascii")) + 1, 18)

    def test_future_overlong_labels_stop_the_build(self):
        with self.assertRaisesRegex(ValueError, "17-character limit"):
            self.version(2, 100, 9999)


if __name__ == "__main__":
    unittest.main()
