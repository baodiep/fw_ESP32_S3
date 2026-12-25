# Khôi phục sau khi mất điện

## Trạng thái tự nạp khi khởi động

Firmware dùng bộ nhớ Flash trên FNK0104N. Mục `desk/config` của v0.1.0 vẫn giữ nguyên. Mục `desk/schedule_v2` lưu thời điểm kết thúc hẹn giờ, số phút đã dùng, ba báo thức, trạng thái đã lỡ hẹn, âm lượng, độ sáng và giao diện. Máy chỉ ghi khi có thay đổi. Khi đọc gặp lỗi, firmware giữ nguyên bản ghi và báo lỗi trên màn hình.

| Trường hợp | Phản hồi |
| --- | --- |
| Bật lại, đang chờ đồng bộ | Khôi phục tùy chỉnh ngay. Hẹn có giờ kết thúc sẽ chờ Wi-Fi hoặc USB. Anh có thể hủy hẹn đang chờ |
| Đặt 30 phút lúc 08:00, đồng bộ lại lúc 08:20 | Tiếp tục đếm 10 phút, báo lúc 08:30 |
| Đồng bộ lại lúc 08:40 | Báo **Hẹn đã lỡ** và chờ xác nhận. Không phát chuông bù |
| Mất điện khi chuông đang kêu | Báo lỡ hẹn khi bật lại, không phát lặp |
| Bắt đầu đếm trước lần đồng bộ đầu tiên | Dùng bộ đếm tại chỗ. Nếu có giờ trước khi tắt máy, firmware ghi thời điểm kết thúc. Nếu mất nguồn trước đó, máy báo hẹn bị ngắt |
| Mất Wi-Fi nhưng vẫn còn nguồn sau khi đã có giờ | Đồng hồ, lịch và hẹn giờ tiếp tục chạy |
| Báo thức lặp | Đồng bộ lại ngay trong phút hẹn sẽ đổ chuông. Nếu đã qua phút hẹn, báo lỡ và tính lần kế tiếp. Nhiều lần lỡ của cùng một báo thức được gộp |

![Thông báo lỡ hẹn](missed.png)

Không có RTC rời hoặc nguồn dự phòng. Máy tắt hoàn toàn sẽ không phát chuông và không tự đo được thời gian mất điện. Bản này không tự bật nguồn để báo thức.

## Cài trên màn hình

- Mở app **Báo thức**, chạm một trong ba mốc. Dùng dấu cộng và trừ ở hai bên giờ, phút. Chọn ngày lặp rồi bấm **Lưu**, báo thức tự bật. Công tắc trong danh sách để bật tắt. Mặc định cả ba đều tắt. **T2** là thứ Hai, **CN** là Chủ nhật.
- Vuốt từ cạnh trên xuống, hoặc vào **Cài đặt → Sáng và âm lượng**, để đổi âm lượng 0–100%, độ sáng 10–100% hoặc giao diện sáng/tối. Thay đổi có hiệu lực và được lưu ngay. Mức 0% tắt âm thanh, màn hình vẫn hiện thông báo.
- Hẹn đếm ngược và báo thức lặp chạy độc lập. Khi chuông kêu, chạm màn hình hoặc BOOT. Sau 60 giây chưa xác nhận, màn hình chuyển thành thông báo lỡ hẹn.

![Cài báo thức](alarm.png)
![Độ sáng và âm lượng](display.png)

## Đặt giờ bằng máy tính khi thiếu Internet

Máy tự lấy giờ từ pool.ntp.org khi có mạng. Nếu mạng không cho đồng bộ NTP hoặc chưa cài Wi-Fi, kiểm tra giờ của máy tính, cắm cáp dữ liệu rồi chạy lệnh dưới đây từ thư mục gốc. Đổi COM5 thành cổng USB thực tế.

```powershell
.\.venv\Scripts\python.exe tools\clock.py COM5
```

Công cụ gửi thời gian hiện tại qua USB, không sửa cấu hình mạng. Nếu vẫn không có mạng sau lần mất nguồn tiếp theo thì cần đồng bộ lại qua USB.

## Lịch sử hỏi đáp tùy chọn

Mặc định tắt. Nếu bật, thiết bị yêu cầu gateway v0.2.0 gửi kèm trích đoạn văn bản và chỉ lưu ba lượt gần nhất trên Flash. Không lưu tệp âm thanh. Gateway v0.1.0 vẫn phát giọng nói nhưng không có trích đoạn để lưu. Việc bật lịch sử không làm mô hình tự nhớ ngữ cảnh. API riêng từ v0.7.1 nhớ hội thoại theo cách khác, chỉ trong RAM.

Bộ nhớ NVS chưa mã hóa. Ai có quyền truy cập USB hoặc bản sao Flash có thể đọc dữ liệu. Chỉ bật khi phù hợp. Dùng các lệnh theo nhu cầu, từng lệnh riêng biệt.

```powershell
# Bật
.\.venv\Scripts\python.exe tools\history.py COM5 on
# Xem các đoạn đã lưu
.\.venv\Scripts\python.exe tools\history.py COM5 show
# Ngừng lưu thêm
.\.venv\Scripts\python.exe tools\history.py COM5 off
# Xóa các đoạn cũ khỏi danh sách, vẫn giữ trạng thái bật hoặc tắt
.\.venv\Scripts\python.exe tools\history.py COM5 clear
```

## Kiểm tra sau khi nhận bo

1. Sau khi đồng hồ hiển thị đúng, đặt hẹn 3 phút và ghi lại phút kết thúc. Rút nguồn 30 giây, bật lại, chờ đồng bộ và kiểm tra thời gian còn lại.
2. Đặt hẹn 1 phút, ngắt điện trên 1 phút. Sau khi lấy lại giờ, kiểm tra thông báo lỡ hẹn. Bấm Đã xem và khởi động lại để xác nhận thông báo không lặp.
3. Bật báo thức lặp cho hôm nay ở phút kế tiếp. Đổi âm lượng, độ sáng và giao diện, bấm Lưu, ngắt nguồn rồi kiểm tra lại từng tùy chỉnh.
4. Thử khởi động khi không có Wi-Fi. Xem hẹn đang chờ và dùng lệnh đồng bộ USB. Kiểm tra cả trường hợp hủy trong lúc chờ.
