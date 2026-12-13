# fw_ESP32_S3 · Freenove FNK0104N

Trợ lý để bàn bằng tiếng Việt cho **ESP32-S3 3,5 inch ST77922 Touch**. Phiên bản 0.1.0 dùng ESP-IDF 5.5.2 và C++.

> Đã biên dịch cho ESP32-S3 và kiểm tra tệp nạp. Chưa nạp trên bo vật lý hoặc gọi dịch vụ AI thật. Chỉ sử dụng sau khi xác nhận đúng mã FNK0104N, ST77922 và Flash 16 MB.

![Giao diện mô phỏng 480×320 khi đã cấu hình API](docs/screen.png)

## Sử dụng

| Tính năng | Thao tác |
| --- | --- |
| Giờ và lịch | Đồng bộ SNTP qua Wi-Fi 2,4 GHz, giờ Việt Nam UTC+7. Hiển thị thứ, ngày dương và ngày âm, kể cả tháng nhuận, từ 2024 đến 2099 |
| Hẹn giờ | Chạm − hoặc + để đặt 1–120 phút, chạm Hẹn giờ để bắt đầu. Có thể hủy. Khi hết giờ chạm nút trên màn hình hoặc BOOT để tắt chuông, tự tắt sau 60 giây |
| Thử mic và loa | Khi chưa có URL API, giữ nút trên màn hình hoặc BOOT rồi nói và thả để nghe lại. Xử lý tại chỗ, không cần Wi-Fi |
| Hỏi AI | Khi đã cấu hình, giữ nút Giữ để hỏi AI hoặc BOOT, đợi báo đang nghe rồi nói. Thả để gửi. Tự kết thúc sau 12 giây, phát câu trả lời tối đa 45 giây |

Giờ và lịch cần đồng bộ lại sau khi mất nguồn. Hẹn giờ là bộ đếm lùi một lần trong RAM, độc lập với thay đổi giờ hệ thống. Bản này chưa có báo thức lặp, OTA hay kích hoạt bằng từ khóa.

## Nạp trên Windows 11

1. Tải [ZIP của kho](https://github.com/baodiep/fw_ESP32_S3/archive/refs/heads/main.zip), giải nén. Kiểm tra [mã bo và sơ đồ chân](docs/HARDWARE.md). Dùng cáp USB truyền dữ liệu, đóng Serial Monitor. Mở PowerShell tại thư mục có README.md.
2. Cài Python 3.11 hoặc 3.12 nếu máy chưa có. Chạy các lệnh bên dưới. Thay COM5 bằng cổng của bo. Nếu không kết nối được, giữ BOOT, nhấn thả RESET, thả BOOT và kiểm tra lại tên cổng.

```powershell
py -m venv .venv
.\.venv\Scripts\python.exe -m pip install "esptool>=4.8,<5" pyserial
.\.venv\Scripts\python.exe -m serial.tools.list_ports
.\.venv\Scripts\python.exe tools\flash.py COM5
```

3. Công cụ kiểm tra SHA-256, dung lượng Flash và sao lưu 16 MB vào `backups` trước khi đề nghị nhập `NAP`. Thao tác ghi thay firmware và cấu hình hiện có. Không ngắt USB. Công cụ kiểm tra lại dữ liệu đã ghi. Nếu bo dùng Secure Boot hoặc Flash Encryption, dừng và đối chiếu với nhà sản xuất. Giữ bản sao ngoài Git vì có thể chứa dữ liệu riêng.
4. Sau khi nạp, bấm RESET, thử mic và loa. Đặt hẹn một phút để kiểm tra âm báo. Nếu cảm ứng không đúng vị trí, ghi lại vị trí đã chạm và phản hồi thực tế.
5. Cấu hình Wi-Fi, nhập URL và token thiết bị nếu có. Có thể để URL trống để dùng đồng hồ và thử mic trước. Kiểm tra lại số COM sau khi khởi động.

```powershell
.\.venv\Scripts\python.exe tools\setup.py COM5
```

Thiết bị lưu thông tin vào NVS rồi tự khởi động lại. NVS bản thử nghiệm chưa mã hóa. Chỉ cắm vào máy tin cậy, không chia sẻ bản sao Flash. Chạy lại lệnh để thay cấu hình. Để dùng AI, làm theo [hướng dẫn máy chủ giọng nói và 9Router](gateway/README.md). Khóa của nhà cung cấp để trên máy chủ.

## Tệp nạp và khôi phục

- [FNK0104N-ST77922-v0.1.0.bin](dist/FNK0104N-ST77922-v0.1.0.bin) là ảnh gộp gồm bootloader, bảng phân vùng và ứng dụng, dùng địa chỉ **0x0**. [Đối chiếu SHA-256](dist/SHA256SUMS).
- Nếu muốn khôi phục, dùng đúng tệp sao lưu của chính bo đó, thay tên tệp và COM thực tế. Lệnh sau ghi lại toàn bộ Flash.

```powershell
.\.venv\Scripts\python.exe -m esptool --chip esp32s3 --port COM5 write_flash 0x0 .\backups\TEN_TEP.backup.bin
```

## Biên dịch và kiểm thử

Trong ESP-IDF 5.5.2 đã kích hoạt, chạy `idf.py build`. ESP-IDF sẽ tải esp_codec_dev theo dependencies.lock. Trên Linux, chạy `bash tools/build.sh` để tạo lại tệp gộp và SHA-256. Thư mục main có driver phần cứng, lịch, giao diện và giao tiếp HTTPS. Có thể tạo lại bảng lịch bằng ephem 4.2.1 và tools/calendar_vn.py. Phông chữ đóng gói từ DejaVu Sans Bold bằng Pillow và tools/font.py.

```bash
g++ -std=c++17 -I main tests/desk.cpp -o /tmp/test-desk && /tmp/test-desk
g++ -std=c++17 -I main tests/screen.cpp main/ui.cpp -o /tmp/screen && /tmp/screen
ffmpeg -v error -y -f rawvideo -pix_fmt rgb565be -s 480x320 -i screen.raw preview.png
python -m pip install -r gateway/requirements.txt
python -m unittest discover -s tests -v
```

Đã kiểm tra các mốc Tết, Trung thu, tháng nhuận, khoảng cách giữa các ngày đầu tháng, bộ đếm, biến đổi tọa độ 480×320, kết xuất giao diện và luồng giọng nói mô phỏng. Cần kiểm tra độ sáng, màu, độ nhạy cảm ứng, mức âm mic và loa trên bo thật. Xem [thông số và nguồn tham chiếu](docs/HARDWARE.md).
