# Phần cứng Freenove FNK0104N

Mục tiêu là **3,5 inch ST77922 Touch**, ESP32-S3, Flash 16 MB, PSRAM Octal 8 MB. Màn hình gốc 320×480 được xoay ngang bằng phần mềm. Kiểm tra tem trên bo, tên chip và thông tin Flash trước khi nạp. Không dùng bản này trên các biến thể FNK0104A, B hoặc S.

| Chức năng | GPIO | Ghi chú |
| --- | --- | --- |
| ST77922 QSPI | CLK 12, CS 10, D0 11, D1 13, D2 14, D3 9 | SPI2, mode 0, 80 MHz (như thư viện của Freenove) |
| Đèn nền | 41 | PWM 5 kHz, mức cao bật |
| I²C chung | SDA 38, SCL 39 | Cảm ứng 0x55, ES8311 0x18 theo địa chỉ 7 bit |
| Cảm ứng ST77922 | RESET 48, INT 47 | Đọc trạng thái bằng I²C, xoay tọa độ đồng bộ với LCD |
| ES8311 | MCLK 17, BCLK 18, WS 21 | PCM mono 16 bit, 16 kHz |
| Âm thanh | DIN 16, DOUT 15 | Tên chân theo hướng của ESP32-S3 |
| Khuếch đại loa | 1 | Mức thấp cho phép phát |
| BOOT | 0 | Giữ khi máy đã khởi động để nói |
| USB | D− 19, D+ 20 | Nạp và cấu hình qua USB Serial/JTAG |

Chưa thấy RTC rời trong sơ đồ 3,5 inch. Sau khi mất nguồn, cần lấy lại giờ qua SNTP hoặc USB. Khi mất mạng nhưng vẫn có điện, đồng hồ hệ thống và hẹn giờ tiếp tục chạy. Firmware không điều khiển thẻ SD, LED RGB hay pin.

## Nguồn đối chiếu

- [Freenove ESP32-S3 Display](https://github.com/Freenove/Freenove_ESP32_S3_Display/tree/90004f874ed567b3c09d534d021172cb716e61a1) và [sơ đồ mạch 3,5 inch](https://github.com/Freenove/Freenove_ESP32_S3_Display/blob/90004f874ed567b3c09d534d021172cb716e61a1/Schematic/3.5inch_ESP32-S3_Display_Schematic.pdf).
- [Demo thu và phát của Freenove](https://github.com/Freenove/Freenove_ESP32_S3_Display/blob/90004f874ed567b3c09d534d021172cb716e61a1/Tutorial_With_Touch/Sketches/Sketch_07.2_Echo/Sketch_07.2_Echo.ino). Chọn nhóm chân FNK0104N trong mã ví dụ.
- [Thư viện màn hình của Freenove](https://github.com/Freenove/Freenove_ESP32_S3_Display/tree/90004f874ed567b3c09d534d021172cb716e61a1/Libraries/FNK0104N). Bảng thông số khởi tạo trong `main/panel_init.inc` chuyển từ ST77922.cpp trong TFT_eSPI_v2.5.43.zip sang định dạng thanh ghi, độ dài, thời gian chờ và dữ liệu. Driver ESP-IDF dùng dải 8 hàng và bộ đệm DMA cố định.
- Xem [thông báo bản quyền thư viện](TFT_eSPI-license.txt), [giấy phép CC BY-NC-SA 3.0 của kho Freenove](https://github.com/Freenove/Freenove_ESP32_S3_Display/blob/90004f874ed567b3c09d534d021172cb716e61a1/LICENSE.txt) và [giấy phép phông chữ DejaVu](../FONT-LICENSE.txt). Giữ ghi công Freenove và CC BY-NC-SA 3.0 cho phần bảng khởi tạo chuyển đổi từ tài liệu của hãng.
