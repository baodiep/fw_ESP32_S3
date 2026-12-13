"""Provision over USB Serial/JTAG. No secrets in arguments, files or history."""
import getpass
import json
import sys
import time
from urllib.parse import urlparse
import serial

if len(sys.argv) != 2:
    sys.exit("python tools/setup.py COM5")
ssid = input("Tên Wi-Fi 2.4 GHz: ")
password = getpass.getpass("Mật khẩu Wi-Fi: ")
url = input("URL HTTPS kết thúc bằng /ask (Enter để chỉ dùng đồng hồ): ").strip()
token = getpass.getpass("Token thiết bị: ") if url else ""
if not 1 <= len(ssid.encode()) <= 32 or (password and not 8 <= len(password.encode()) <= 63):
    sys.exit("Kiểm tra độ dài tên Wi-Fi và mật khẩu.")
if url:
    u = urlparse(url)
    if (u.scheme != "https" or not u.hostname or u.username or u.path != "/ask"
            or u.query or u.fragment or len(url.encode()) > 255 or not token.isascii()
            or not 24 <= len(token) <= 128):
        sys.exit("URL phải là https://ten-mien/ask và token ASCII dài 24–128 ký tự.")
payload = json.dumps(dict(ssid=ssid, password=password, url=url, token=token),
                     ensure_ascii=False).encode()
with serial.Serial(sys.argv[1],115200,timeout=0.4,write_timeout=3) as port:
    time.sleep(1.5)
    port.reset_input_buffer()
    port.write(b'\n'+payload+b'\n')
    deadline = time.monotonic()+8
    while time.monotonic()<deadline:
        reply = port.readline()
        if b'DESK_OK' in reply:
            print("Đã lưu. Bo sẽ tự khởi động lại.")
            break
        if b'DESK_ERROR' in reply:
            sys.exit("Thiết bị từ chối cấu hình.")
    else:
        sys.exit("Chưa nhận xác nhận. Kiểm tra cổng USB và đóng Serial Monitor.")
