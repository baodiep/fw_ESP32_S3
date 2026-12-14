# Máy chủ hỏi đáp

Dùng cho một thiết bị. ESP32 gửi giọng nói đến máy chủ qua HTTPS. Máy chủ chuyển tiếng nói thành chữ, gọi mô hình hội thoại rồi tổng hợp giọng nói. Ba dịch vụ có thể chạy trên các máy khác nhau. Mỗi câu hỏi độc lập.

## Cấu hình

Từ thư mục gốc, dùng Docker trên máy chủ đã có HTTPS hoặc reverse proxy. Sao chép tệp mẫu một lần và thay các giá trị trong `gateway/.env`.

```bash
cp gateway/.env.example gateway/.env
chmod 600 gateway/.env
python3 -c "import secrets; print(secrets.token_urlsafe(32))"
```

| Biến | Cách điền |
| --- | --- |
| DEVICE_TOKEN | Chuỗi ngẫu nhiên vừa tạo, dùng chung với ESP32. Dài 24–128 ký tự ASCII |
| STT_BASE_URL, STT_MODEL, STT_KEY | URL gốc API nhận giọng nói, tên model và khóa. Hỗ trợ POST /audio/transcriptions với file WAV, trả JSON có trường text |
| CHAT_BASE_URL, CHAT_MODEL, CHAT_KEY | URL gốc của 9Router hoặc API tương thích OpenAI, mã model đã cấu hình và khóa. Hỗ trợ POST /chat/completions |
| TTS_BASE_URL, TTS_MODEL, TTS_KEY, TTS_VOICE | URL gốc tổng hợp giọng, tên model, khóa và mã giọng tiếng Việt. Hỗ trợ POST /audio/speech trả dữ liệu âm thanh WAV hoặc MP3 trực tiếp (không nhận JSON/base64) |

URL gốc bao gồm tiền tố phiên bản nếu dịch vụ yêu cầu, ví dụ `https://api.example.org/v1`. Gateway tự nối đường dẫn ở bảng trên. Chỉ dùng HTTP cho đường truyền nội bộ tin cậy. Trong Docker, localhost trỏ vào container. Các trường KEY chỉ để trống nếu dịch vụ nội bộ không yêu cầu xác thực. Khi dùng nhà cung cấp bên ngoài, âm thanh hoặc văn bản tương ứng sẽ được gửi đến nhà cung cấp đó.

Gateway vẫn yêu cầu WAV để tương thích các dịch vụ cũ. Nếu TTS trả MP3 mặc định như 9Router, gateway tự nhận dạng và chuyển sang PCM 16 kHz mono cho ESP32. Không đổi cấu hình thiết bị hay nạp lại firmware cho thay đổi này.

```bash
docker build -t fnk-voice:0.2 gateway
docker run -d --restart unless-stopped --name fnk-voice --env-file gateway/.env -p 127.0.0.1:8088:8080 fnk-voice:0.2
```

Thêm đoạn sau vào khối server HTTPS của Nginx dùng tên miền của anh và chứng chỉ hợp lệ. Chỉ mở cho mạng cần thiết. Thay đổi cổng nếu đang có dịch vụ khác sử dụng.

```nginx
location = /ask {
    client_max_body_size 400k;
    proxy_pass http://127.0.0.1:8088;
    proxy_read_timeout 45s;
    proxy_request_buffering off;
    proxy_buffering off;
    gzip off;
}
```

Nhập URL dạng `https://voice.example.org/ask` vào công cụ USB. Thiết bị cần có giờ chính xác để kiểm tra chứng chỉ. Nếu gateway tự viết, giữ nguyên hợp đồng dưới đây.

## Giao tiếp

- POST /ask với Authorization Bearer và Content-Type application/octet-stream.
- Body là PCM signed 16-bit little endian, mono, 16.000 Hz, không có header WAV. Dài từ 8.000 đến 384.000 byte, luôn chẵn.
- Phản hồi HTTP 200 có cùng định dạng PCM, Content-Type application/octet-stream và Content-Length cụ thể. Giới hạn phát 45 giây. Tránh chunked transfer và redirect.
- Mã 401 báo token sai, 413 vượt giới hạn, 415 sai kiểu dữ liệu, 422 thiếu giọng nói hoặc sai kích thước, 429 đang bận, 502 lỗi dịch vụ, 503 thiếu token, 504 hết thời gian.
- Gateway không ghi âm thanh hay nội dung hội thoại vào tệp. Giữ tệp .env ở máy chủ, tránh bật log nội dung request trên reverse proxy.

Kiểm thử cục bộ cần Python 3.11 trở lên, các gói trong requirements.txt và lệnh ffmpeg. Chạy `python -m unittest discover -s tests -v` từ thư mục gốc sau khi cài các gói. Bộ kiểm thử dùng dịch vụ giả lập.

## Lịch sử văn bản từ v0.2.0

Chỉ khi thiết bị bật tùy chọn và gửi header `X-Desk-History: 1`, gateway trả Content-Type `application/vnd.desk.pcm`. Hai byte đầu là độ dài JSON theo thứ tự big-endian, tiếp theo là tối đa 768 byte JSON UTF-8 với các trường utc, q, a và cuối cùng là PCM như trên. Nội dung được rút gọn trước khi gửi, gateway không ghi lịch sử ra đĩa. Máy khách cũ vẫn nhận PCM thuần. Xem [các lệnh USB](../docs/RECOVERY.md).
