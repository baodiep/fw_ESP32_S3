from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
from types import SimpleNamespace
from tools import flash


def table(*entries):
    """A partition table at 0x8000 with (type, subtype, offset, size) entries."""
    out = b''.join(b'\xaa\x50' + struct.pack('<BBII', *e) + b'\0' * 20 for e in entries)
    return out.ljust(0xc00, b'\xff')


# v0.4.0 and older: one factory app at 0x10000.
OLD_TABLE = table((1, 2, 0x9000, 0x6000), (1, 1, 0xf000, 0x1000), (0, 0, 0x10000, 1500 * 1024))


def app_offset(image, sub=0x10):
    return next(o for kind, s, o, _ in flash.partitions(image) if (kind, s) == (0, sub))


class Upgrade(unittest.TestCase):
    def setUp(self):
        self.new = flash.verify().read_bytes()
        self.app = self.new[app_offset(self.new):]

    def old_board(self):
        """A board running v0.4.0 with saved settings in NVS."""
        old = bytearray(b'\xff' * flash.SIZE)
        old[:0x8000] = self.new[:0x8000]
        old[0x8000:0x8c00] = OLD_TABLE
        old[0x9000:0x9010] = b'SAVED_NVS_RECORD'
        old[0x10000:0x10000 + len(self.app)] = self.app
        old[0x10000 + 48:0x10000 + 53] = b'0.4.0'
        return old

    def test_migrate_from_single_app(self):
        old = self.old_board()
        board = bytearray(old)
        written, reads = [], []

        def device(cmd, **kwargs):
            failed = False
            if 'read-flash' in cmd:
                offset, size = int(cmd[-3], 16), int(cmd[-2], 16)
                reads.append(offset)
                # The USB link drops the third part once; it must be read again.
                failed = offset == 2 * flash.CHUNK and reads.count(offset) == 1
                if not failed:
                    Path(cmd[-1]).write_bytes(bytes(board[offset:offset + size]))
            for verb in ('write-flash', 'verify-flash'):
                if verb in cmd:
                    args = cmd[cmd.index(verb) + 1:]
                    pairs = [(int(args[i], 16), Path(args[i + 1]).read_bytes())
                             for i in range(0, len(args), 2)]
                    self.assertEqual([o for o, _ in pairs], [0, 0xf000])
                    for offset, data in pairs:
                        if verb == 'write-flash':
                            board[offset:offset + len(data)] = data
                        else:
                            self.assertEqual(bytes(board[offset:offset + len(data)]), data)
                    if verb == 'write-flash':
                        self.assertIn('no-reset', cmd)
                    written.append(verb)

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
        # NVS kept; new table, fresh otadata and the app in ota_0.
        self.assertEqual(bytes(board[0x9000:0xf000]), bytes(old[0x9000:0xf000]))
        self.assertEqual(bytes(board[:0x9000]), self.new[:0x9000])
        self.assertEqual(bytes(board[0xf000:len(self.new)]), self.new[0xf000:])
        self.assertEqual(flash.partitions(board), flash.partitions(self.new))

    def test_compatible(self):
        old = self.old_board()
        self.assertTrue(flash.compatible(old, self.new))
        # A board that already took an update over Wi-Fi runs from ota_1.
        later = bytearray(self.new.ljust(flash.SIZE, b'\xff'))
        start = app_offset(self.new)
        later[start:start + len(self.app)] = b'\xff' * len(self.app)
        second = app_offset(self.new, 0x11)
        later[second:second + len(self.app)] = self.app
        self.assertTrue(flash.compatible(later, self.new))
        moved = bytearray(old)
        moved[0x8000:0x8c00] = table((1, 2, 0x9000, 0x5000), (0, 0, 0x10000, 0x100000))
        self.assertFalse(flash.compatible(moved, self.new))
        old[0x10000 + 80] = 0
        self.assertFalse(flash.compatible(old, self.new))
        self.assertFalse(flash.compatible(bytes(flash.SIZE), self.new))

    def test_old_esptool(self):
        with patch.object(flash, 'esptool_major', return_value=4), \
                patch.object(flash.subprocess, 'run') as run, self.assertRaises(SystemExit):
            flash.flash("COM5")
        run.assert_not_called()

    def test_new_image(self):
        kinds = [(k, s) for k, s, _, _ in flash.partitions(self.new)]
        self.assertEqual(kinds, [(1, 2), (1, 1), (1, 0), (0, 0x10), (0, 0x11)])
        self.assertEqual(flash.nvs(self.new), (0x9000, 0x6000))
        start = app_offset(self.new)
        self.assertEqual(self.new[start + 48:start + 53], b'0.6.0')
        # A fresh otadata (erased) so the board boots ota_0 after a cable flash.
        self.assertEqual(set(self.new[0x10000:0x12000]), {0xff})
