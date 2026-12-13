"""Control optional local text history over USB."""
import argparse
from datetime import datetime, timedelta, timezone
import json
import serial
import time

parser = argparse.ArgumentParser()
parser.add_argument('port')
parser.add_argument('operation', choices=['on', 'off', 'show', 'clear'])
args = parser.parse_args()
with serial.Serial(args.port, 115200, timeout=0.4, write_timeout=3) as port:
    time.sleep(1.5)
    port.reset_input_buffer()
    port.write(f'\nHISTORY {args.operation.upper()}\n'.encode())
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        line = port.readline().strip()
        if line == b'HISTORY_OK':
            print('Hoàn tất.')
            break
        if line == b'HISTORY_ERROR':
            raise SystemExit('Bo chưa xử lý được lệnh.')
        if line in (b'HISTORY_ON', b'HISTORY_OFF'):
            print('Lưu lịch sử đang bật' if line == b'HISTORY_ON' else 'Lưu lịch sử đang tắt')
        if line.startswith(b'ENTRY '):
            entry = json.loads(line[6:])
            print(datetime.fromtimestamp(entry['utc'], timezone(timedelta(hours=7))))
            for name in ('q', 'a'):
                print(''.join(c for c in entry[name] if c.isprintable()))
    else:
        raise SystemExit('Chưa nhận xác nhận từ bo.')
