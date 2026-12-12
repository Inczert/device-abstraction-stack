# SPDX-License-Identifier: Apache-2.0
"""Exercise the actual host transport using a synthetic PTY peer, not an MCU."""
import importlib.util
import os
from pathlib import Path
import pty
import threading
import unittest
from unittest.mock import patch

path = Path(__file__).resolve().parents[2] / "scripts/host/stm32h755_uart_external.py"
spec = importlib.util.spec_from_file_location("transport", path)
transport = importlib.util.module_from_spec(spec)
spec.loader.exec_module(transport)


class HostProtocol(unittest.TestCase):
    def setUp(self):
        self.master, self.slave = pty.openpty()
        for fd in (self.master, self.slave):
            os.set_blocking(fd, False)
        transport.configure(self.slave)

    def tearDown(self):
        os.close(self.master)
        os.close(self.slave)

    def test_patterns_and_complete_exchange(self):
        released = threading.Event()
        peer_errors = []
        calls = []

        def fake_ioctl(fd, request, arg):
            calls.append(request)
            if len(calls) == 2:
                released.set()
            return 0

        def peer():
            try:
                for incoming, outgoing in (
                    (b"\xa1", b"\xa1"),
                    (transport.pattern(32768, 0x31), b"\xa2"),
                    (transport.pattern(384, 0x52), b"\xa3"),
                    (transport.pattern(512, 0x63), b"\xa4"),
                ):
                    transport.expect(self.master, incoming)
                    transport.write_all(self.master, outgoing)
                if not released.wait(2):
                    raise TimeoutError("BREAK not released")
                transport.write_all(self.master, b"\xa5")
                transport.expect(self.master, transport.pattern(512, 0x74))
                transport.write_all(self.master, b"\xa6" + transport.pattern(4096, 0x85))
            except Exception as exc:
                peer_errors.append(exc)

        thread = threading.Thread(target=peer, daemon=True)
        thread.start()
        with patch.object(transport.fcntl, "ioctl", side_effect=fake_ioctl):
            transport.run(self.slave)
        thread.join(2)
        self.assertFalse(thread.is_alive())
        self.assertEqual(peer_errors, [])
        self.assertEqual(calls, [0x5427, 0x5428])

    def test_corruption_rejected(self):
        os.write(self.master, b"\x00")
        with self.assertRaisesRegex(ValueError, "mismatch at 0"):
            transport.expect(self.slave, b"\xa1")

    def test_missing_response_times_out(self):
        with patch.object(transport, "TIMEOUT", 0.05):
            with self.assertRaises(TimeoutError):
                transport.read_exact(self.slave, 1)


if __name__ == "__main__":
    unittest.main()
