"""Flash the Freenove FNK0104N from an extracted checkout with esptool 5.x.

esptool 4.x often drops packets when reading 16 MB over the board's native
USB-Serial/JTAG port, so the backup is read in 1 MB parts with retries.
"""
import argparse
import hashlib
from importlib import metadata
from pathlib import Path
import subprocess
import sys
import time
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SIZE = 16 * 1024 * 1024
NAME = 'FNK0104N-ST77922-v0.3.0.bin'


def verify():
    image = ROOT / 'dist' / NAME
    digest, name = (ROOT / 'dist' / 'SHA256SUMS').read_text().strip().split()
    data = image.read_bytes()
    if name != NAME or hashlib.sha256(data).hexdigest() != digest:
        sys.exit("Sai mã SHA-256. Hãy tải lại bản phát hành.")
    if len(data) <= 65536 or data[0] != 0xe9 or data[65536] != 0xe9:
        sys.exit("Thiếu bootloader hoặc chương trình.")
    return image


APP = 0x10000


def compatible(backup, new):
    # ESP-IDF app descriptor follows the image and first segment headers.
    name = APP + 80
    return (len(backup) == SIZE and backup[APP] == 0xe9
            and backup[name:name+32].split(b'\0')[0] == b'fw_ESP32_S3'
            and backup[0x8000:0x9000] == new[0x8000:0x9000])


CHUNK = 0x100000
TRIES = 3


def esptool_major():
    try:
        return int(metadata.version('esptool').split('.')[0])
    except (metadata.PackageNotFoundError, ValueError):
        return 0


def backup_flash(run, path):
    """Read the whole flash in parts; retry a part that fails on the USB link."""
    with open(path, 'wb') as out:
        for offset in range(0, SIZE, CHUNK):
            part = path.with_name(f'{path.name}.{offset:07x}.part')
            for attempt in range(1, TRIES + 1):
                try:
                    run('read-flash', hex(offset), hex(CHUNK), part)
                    data = part.read_bytes()
                    if len(data) == CHUNK:
                        break
                except (subprocess.CalledProcessError, OSError):
                    pass
                if attempt == TRIES:
                    part.unlink(missing_ok=True)
                    sys.exit(f"Không đọc được Flash tại {offset:#x} sau {TRIES} lần. "
                             "Đổi cáp hoặc cổng USB rồi thử lại. Chưa ghi gì vào bo.")
                print(f"Đọc lại phần {offset:#x} (lần {attempt + 1})")
                time.sleep(2)
            part.unlink()
            out.write(data)
            print(f"Đã sao lưu {(offset + CHUNK) * 100 // SIZE}%")


def flash(port, upgrade=False):
    image = verify()
    if esptool_major() < 5:
        sys.exit('Cần esptool 5: python -m pip install "esptool>=5,<6" pyserial')
    def run(*args):
        result = subprocess.run([sys.executable, '-m', 'esptool', '--chip', 'esp32s3',
                                 '--port', port, '--baud', '460800', *map(str, args)],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        print(result.stdout)
        result.check_returncode()
        time.sleep(1.5)
        return result.stdout

    if 'Detected flash size: 16MB' not in run('flash-id'):
        sys.exit("Chưa xác nhận Flash 16 MB. Đã dừng trước khi ghi.")
    backup = ROOT / 'backups' / (time.strftime('%Y%m%d-%H%M%S') + '.backup.bin')
    backup.parent.mkdir(exist_ok=True)
    if backup.exists():
        sys.exit("Tệp sao lưu đã tồn tại.")
    backup_flash(run, backup)
    if backup.stat().st_size != SIZE:
        sys.exit("Sao lưu chưa đủ 16 MB. Đã dừng trước khi ghi.")
    print('Bản sao cục bộ', backup)
    data = image.read_bytes()
    is_ours = compatible(backup.read_bytes(), data)
    if upgrade and not is_ours:
        sys.exit("Chưa xác nhận được firmware và bảng phân vùng tương thích. Không ghi Flash.")
    if is_ours:
        print("Nâng cấp ứng dụng. Giữ cấu hình và lịch hẹn trên Flash.")
    else:
        print("Cài mới. Cấu hình và dữ liệu cũ trong vùng được nạp sẽ bị thay thế.")
    if input('Xác nhận đúng FNK0104N ST77922. Gõ NAP để thay firmware hiện có: ').strip() != 'NAP':
        sys.exit("Đã hủy. Firmware cũ vẫn còn.")
    with tempfile.TemporaryDirectory() as tmp:
        offset = '0x0'
        if is_ours:
            image = Path(tmp) / 'app.bin'
            image.write_bytes(data[APP:])
            offset = hex(APP)
        # Stay in the bootloader until verified: once the app runs it writes
        # NVS, and verifying a merged image at 0x0 would then report a mismatch.
        run('--after', 'no-reset', 'write-flash', offset, image)
        run('verify-flash', offset, image)
    print("Đã xác minh dữ liệu sau khi nạp. Bo tự khởi động lại; nếu màn hình chưa sáng, bấm RESET.")


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('port', help='COM5 hoặc /dev/ttyACM0')
    parser.add_argument('--upgrade', action='store_true', help='Chỉ cho phép cập nhật giữ NVS')
    args = parser.parse_args()
    flash(args.port, args.upgrade)
