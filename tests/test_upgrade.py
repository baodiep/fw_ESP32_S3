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
        reads = []

        def device(cmd, **kwargs):
            failed = False
            if 'read-flash' in cmd:
                offset, size = int(cmd[-3], 16), int(cmd[-2], 16)
                reads.append(offset)
                # The USB link drops the third part once; it must be read again.
                failed = offset == 2 * flash.CHUNK and reads.count(offset) == 1
                if not failed:
                    Path(cmd[-1]).write_bytes(old[offset:offset + size])
            if 'write-flash' in cmd or 'verify-flash' in cmd:
                self.assertEqual(cmd[-2], '0x10000')
                self.assertEqual(Path(cmd[-1]).read_bytes(), new[flash.APP:])
                written.append(cmd[-3])
                if 'write-flash' in cmd:
                    self.assertIn('no-reset', cmd)

            def check():
                if failed:
                    raise flash.subprocess.CalledProcessError(2, cmd)
            return SimpleNamespace(stdout='Detected flash size: 16MB', check_returncode=check)

        with tempfile.TemporaryDirectory() as tmp, patch.object(flash, 'ROOT', Path(tmp)), \
                patch.object(flash.subprocess, 'run', device), patch('time.sleep'), \
                patch.object(flash, 'esptool_major', return_value=5), \
                patch('builtins.input', return_value='NAP'), patch('builtins.print'):
            (Path(tmp)/'dist').mkdir()
            for f in Path('dist').iterdir():
                (Path(tmp)/'dist'/f.name).write_bytes(f.read_bytes())
            flash.flash("COM5", upgrade=True)
            self.assertEqual(written, ['write-flash', 'verify-flash'])
            self.assertEqual(len(reads), flash.SIZE // flash.CHUNK + 1)
            backups = list((Path(tmp)/'backups').glob('*.backup.bin'))
            self.assertEqual([b.read_bytes() == bytes(old) for b in backups], [True])
            self.assertEqual(list((Path(tmp)/'backups').glob('*.part')), [])
        old[0x8000] ^= 1
        self.assertFalse(flash.compatible(old, new))
        old[0x8000] ^= 1
        old[flash.APP+80] = 0
        self.assertFalse(flash.compatible(old, new))

    def test_old_esptool(self):
        with patch.object(flash, 'esptool_major', return_value=4), \
                patch.object(flash.subprocess, 'run') as run, self.assertRaises(SystemExit):
            flash.flash("COM5")
        run.assert_not_called()

    def test_new_image(self):
        new=flash.verify().read_bytes()
        self.assertEqual(new[flash.APP+48:flash.APP+53], b'0.3.0')
        self.assertFalse(flash.compatible(bytes(flash.SIZE),new))
