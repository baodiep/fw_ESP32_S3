from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from types import SimpleNamespace
from tools import flash


class Upgrade(unittest.TestCase):
    def test_preserve(self):
        new = flash.verify().read_bytes()
        old = bytearray(new.ljust(flash.SIZE, b'\xff'))
        old[0x9000:0x9010] = b'SAVED_NVS_RECORD'
        old[flash.APP + 48:flash.APP + 53] = b'0.1.0'
        written = []

        def device(cmd, **kwargs):
            if 'read_flash' in cmd:
                Path(cmd[-1]).write_bytes(old)
            if 'write_flash' in cmd or 'verify_flash' in cmd:
                self.assertEqual(cmd[-2], '0x10000')
                self.assertEqual(Path(cmd[-1]).read_bytes(), new[flash.APP:])
                written.append(cmd[-3])
            return SimpleNamespace(stdout='Detected flash size: 16MB', check_returncode=lambda: None)

        with tempfile.TemporaryDirectory() as tmp, patch.object(flash, 'ROOT', Path(tmp)), \
                patch.object(flash.subprocess, 'run', device), patch('time.sleep'), \
                patch('builtins.input', return_value='NAP'), patch('builtins.print'):
            (Path(tmp)/'dist').mkdir()
            for f in Path('dist').iterdir():
                (Path(tmp)/'dist'/f.name).write_bytes(f.read_bytes())
            flash.flash("COM5", upgrade=True)
            self.assertEqual(written, ['write_flash', 'verify_flash'])
        old[0x8000] ^= 1
        self.assertFalse(flash.compatible(old, new))
        old[0x8000] ^= 1
        old[flash.APP+80] = 0
        self.assertFalse(flash.compatible(old, new))

    def test_new_image(self):
        new=flash.verify().read_bytes()
        self.assertEqual(new[flash.APP+48:flash.APP+53], b'0.2.0')
        self.assertFalse(flash.compatible(bytes(flash.SIZE),new))
