"""Give the device the current UTC timestamp over USB without rebooting."""
import sys
import time
import serial

if len(sys.argv) != 2:
    sys.exit("python tools/clock.py COM5")
with serial.Serial(sys.argv[1], 115200, timeout=0.4, write_timeout=3) as port:
    time.sleep(1.5)
    port.reset_input_buffer()
    port.write(f"\nCLOCK {int(time.time())}\n".encode("ascii"))
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        reply = port.readline()
        if b"CLOCK_OK" in reply:
            print("Đã đồng bộ giờ qua USB.")
            break
        if b"DESK_ERROR" in reply:
            sys.exit("Kiểm tra đồng hồ máy tính và phiên bản firmware.")
    else:
        sys.exit("Thiết bị chưa xác nhận. Kiểm tra cổng USB và đóng Serial Monitor.")
