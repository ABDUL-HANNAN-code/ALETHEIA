# SPDX-License-Identifier: GPL-3.0-or-later
"""The unauthenticated dashboard must not bind to an external interface."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "gui"))
import server


class ServerTests(unittest.TestCase):
    def test_dashboard_binds_only_to_loopback(self):
        class FakeServer:
            address = None

            def __init__(self, address, handler):
                FakeServer.address = address

            def serve_forever(self):
                pass

            def server_close(self):
                pass

        with tempfile.TemporaryDirectory() as root:
            with patch.object(server, "ThreadingHTTPServer", FakeServer):
                with patch.object(
                    sys, "argv", ["server.py", "--cases-root", root, "--port", "18484"]
                ):
                    self.assertEqual(server.main(), 0)
        self.assertEqual(FakeServer.address, ("127.0.0.1", 18484))

    def test_external_bind_argument_is_rejected(self):
        script = str(Path(server.__file__).resolve())
        result = subprocess.run(
            [sys.executable, script, "--bind", "0.0.0.0"],
            capture_output=True,
            text=True,
            timeout=5,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("unrecognized arguments", result.stderr)


if __name__ == "__main__":
    unittest.main()
