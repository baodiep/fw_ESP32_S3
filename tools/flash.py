"""Flash the Freenove FNK0104N from an extracted checkout with esptool 4.x."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
SIZE = 16 * 1024 * 1024
NAME = 'FNK0104N-ST77922-v0.1.0.bin'


def verify():
    image = ROOT / 'dist' / NAME
    digest, name = (ROOT / 'dist' / 'SHA256SUMS').read_text().strip().split()
    data = image.read_bytes()
    if name != NAME or hashlib.sha256(data).hexdigest() != digest:
        sys.exit("Sai mã SHA-256. Hãy tải lại bản phát hành.")
    if len(data) <= 65536 or data[0] != 0xe9 or data[65536] != 0xe9:
        sys.exit("Thiếu bootloader hoặc chương trình.")
    return image


def flash(port):
    image = verify()
    def run(*args):
        result = subprocess.run([sys.executable, '-m', 'esptool', '--chip', 'esp32s3',
                                 '--port', port, '--baud', '460800', *map(str, args)],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        print(result.stdout)
        result.check_returncode()
        time.sleep(1.5)
        return result.stdout

    if 'Detected flash size: 16MB' not in run('flash_id'):
        sys.exit("Chưa xác nhận Flash 16 MB. Đã dừng trước khi ghi.")
    backup = ROOT / 'backups' / (time.strftime('%Y%m%d-%H%M%S') + '.backup.bin')
    backup.parent.mkdir(exist_ok=True)
    if backup.exists():
        sys.exit("Tệp sao lưu đã tồn tại.")
    run('read_flash', '0x0', '0x1000000', backup)
    if backup.stat().st_size != SIZE:
        sys.exit("Sao lưu chưa đủ 16 MB. Đã dừng trước khi ghi.")
    print('Bản sao cục bộ', backup)
    if input('Xác nhận đúng FNK0104N ST77922. Gõ NAP để thay firmware hiện có: ').strip() != 'NAP':
        sys.exit("Đã hủy. Firmware cũ vẫn còn.")
    run('write_flash', '0x0', image)
    run('verify_flash', '0x0', image)
    print("Đã xác minh dữ liệu sau khi nạp. Thả BOOT rồi bấm RESET.")


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('port', help='COM5 hoặc /dev/ttyACM0')
    flash(parser.parse_args().port)
