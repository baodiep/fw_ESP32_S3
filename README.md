# fw_ESP32_S3 · Freenove FNK0104N

Trợ lý để bàn bằng tiếng Việt cho **ESP32-S3 3,5 inch ST77922 Touch**. Phiên bản 0.8.0 dùng ESP-IDF 5.5.2 và C++.

> Đã biên dịch cho ESP32-S3 và kiểm tra tệp nạp. Chưa nạp trên bo vật lý hoặc gọi dịch vụ AI thật. Chỉ sử dụng sau khi xác nhận đúng mã FNK0104N, ST77922 và Flash 16 MB.

![Thao tác trên giao diện mô phỏng](docs/demo.gif)

## Có gì mới trong v0.8.0?

**Ba app mới: Thời tiết, Tỷ giá, Máy tính. Trò chơi Shikaku thay Sudoku; "Gộp số" đổi tên thành "2048".**

![Thời tiết](docs/weather.png) ![Tỷ giá](docs/money.png)

- **Thời tiết:** hiện tại, 12 giờ tới và 5 ngày. Chạm tên thành phố ở góc phải để đổi nơi (18 thành phố). Dữ liệu từ [Open-Meteo](https://open-meteo.com).
- **Tỷ giá:** mặc định có vàng SJC, bitcoin, VND, USD, Euro, yên Nhật, nhân dân tệ và bảng Anh. **Chọn loại** để thêm bớt trong 18 loại (tối đa 10). Chạm một dòng để lấy loại đó làm gốc. **Đổi tiền** quy đổi một số tiền sang các loại còn lại, **× 10** tăng số tiền.
- **Máy tính:** nhân chia trước, cộng trừ sau, có ngoặc và phần trăm (`200 + 10%` là 220).
- Thời tiết và tỷ giá chỉ tải khi đang mở app, tự làm mới sau 15 phút. Tỷ giá ngoại tệ là giá tham khảo cập nhật mỗi ngày, không phải giá mua bán của ngân hàng. Giá vàng (lượng) là giá bán ra của SJC, đọc từ trang của họ; đây không phải API chính thức nên có thể ngừng chạy.

Nguồn: [ExchangeRate-API](https://www.exchangerate-api.com) (ngoại tệ), sjc.com.vn (vàng SJC), [Gold-API](https://gold-api.com) (vàng thế giới, bitcoin).

- **Shikaku:** kéo ngón tay để chia bảng thành các hình chữ nhật, mỗi hình chứa đúng một số và có số ô bằng số đó. Ba mức 6×6, 8×8, 10×10; đề tạo ngay trên máy và luôn có đúng một lời giải.

![Shikaku](docs/shikaku.png) ![Máy tính](docs/calc.png)

## Có gì trong v0.7.4?

**Trợ lý Custom tìm được thông tin trên web.** Vào **Cài đặt → Trợ lý AI**, bật **Tìm web khi cần**. AI tự quyết định khi nào phải tìm. Câu phải tìm sẽ chậm hơn và tốn thêm hạn mức.

- Dùng cho 9router với model `cx/...`: máy gửi kèm công cụ `web_search`, Codex tự tìm rồi trả lời. Nơi khác có thể từ chối công cụ này; khi đó máy hỏi lại không kèm tìm kiếm và ghi lý do ở trang cài đặt.
- Mặc định tắt. Nguồn trích dẫn và đường link không được đọc lên.

**Chọn giọng đọc từ danh sách.** Chạm **Giọng đọc**, chọn một giọng rồi bấm **Nghe thử**. Tên giọng viết theo 9router:

| Giọng | Cần thêm trong 9router |
| --- | --- |
| Hoài My, Nam Minh (Edge), Google Dịch | không |
| Ngọt Ngào, Tưởng Vy, Đăng Quân (VieNeu Cloud) | nhà cung cấp Self-hosted TTS, địa chỉ `https://api.vieneu.io/api`, key VieNeu |
| Leda, Puck (Gemini) | key Gemini |

Giọng khác hoặc nhà cung cấp khác: chạm **Model đọc** và **Tên giọng** để gõ tay.

![Chọn giọng đọc](docs/voices.png)

## Có gì trong v0.7.3?

**Đọc được câu trả lời dài qua Edge TTS.** Bing từ chối đoạn chữ dài (lỗi 413), nên máy cắt câu trả lời ở cuối câu hoặc dấu phẩy rồi đọc lần lượt. Dịch vụ nào vẫn báo quá dài thì máy tự cắt nhỏ hơn và thử lại.

## Có gì trong v0.7.2?

**Trợ lý Custom chạy được với 9router chỉ có tài khoản OpenAI Codex.**

- **Đọc được MP3:** máy tự nhận ra WAV hay MP3 theo dữ liệu trả về, nên dùng được Edge TTS, Google TTS và các dịch vụ chỉ trả MP3.
- **Nghe qua Codex:** với `cx/transcribe`, máy không gửi kèm ngôn ngữ vì 9router từ chối tham số này.

| Ô | Giá trị cho 9router dùng Codex |
| --- | --- |
| URL API | `https://<tên miền 9router>/v1` |
| Key | key tạo trong Dashboard của 9router |
| Model trò chuyện | một model `cx/...` có trong 9router, ví dụ `cx/gpt-6-luna` |
| Model nhận giọng nói | `cx/transcribe` (9router v0.5.109 trở lên, máy chủ cần `ffmpeg`) |
| Model đọc | `edge-tts/vi-VN-HoaiMyNeural` |
| Tên giọng, URL giọng, Key giọng | giữ nguyên hoặc để trống |

`cx/transcribe` và Edge TTS là dịch vụ không chính thức, có thể ngừng chạy mà không báo trước.

## Có gì trong v0.7.1?

**Trợ lý AI dùng API riêng kiểu OpenAI, có nhớ hội thoại.** Vào **Cài đặt → Trợ lý AI**, chọn **Custom**, điền URL và key rồi chạm **Thử API**.

![Cài đặt API](docs/api.png)

- **Điền bằng điện thoại:** khi trang này mở, màn hình hiện địa chỉ như `http://192.168.1.23` và mã 6 số. Mở địa chỉ đó trên điện thoại cùng Wi-Fi, dán URL và key, nhập mã rồi lưu. Cũng có thể chạm từng dòng để gõ trên màn hình.
- **URL** là địa chỉ gốc, ví dụ `https://api.openai.com/v1`. Máy tự bỏ phần `/chat/completions` nếu dán cả đường dẫn. `http://` chỉ dùng được với địa chỉ trong mạng nhà như `http://192.168.1.10:20128/v1`.
- Mỗi câu hỏi gọi ba dịch vụ: `/audio/transcriptions` (nghe), `/chat/completions` (trả lời), `/audio/speech` (đọc, WAV hoặc MP3). Nhà cung cấp chỉ có phần trò chuyện thì điền thêm **URL giọng** và **Key giọng** của nơi khác. Không có phần đọc thì câu trả lời vẫn hiện bằng chữ; không có phần nghe thì không hỏi được. Tên model điền sẵn chỉ là gợi ý, sửa theo nhà cung cấp.
- **Nhớ hội thoại:** máy gửi kèm tối đa 10 lượt gần nhất (khoảng 8 KB chữ), bỏ lượt cũ trước. Chạm **Chat mới** để quên. Trí nhớ chỉ nằm trong RAM: mất khi tắt nguồn, và xóa khi đổi URL. Không áp dụng cho Xiaozhi (máy chủ Xiaozhi tự quản lý) và Voice Gateway cũ.
- **Bảo mật:** key lưu trên Flash chưa mã hóa. Trang trên điện thoại dùng HTTP trong mạng nội bộ, chỉ mở khi mạch đang ở trang cài đặt này và không bao giờ trả lại key. Nên tạo key riêng có giới hạn chi tiêu.
- Đã cài Voice Gateway qua USB thì vẫn dùng được khi chưa điền API riêng.

## Có gì trong v0.7.0?

**Giao diện kiểu điện thoại.** Máy đang chạy v0.5.0 trở lên cập nhật bằng **Cài đặt → Cập nhật**, không cần cáp. Wi-Fi, báo thức và liên kết Xiaozhi giữ nguyên.

![Màn hình chính](docs/home.png) ![Các app](docs/apps.png)

![Trung tâm điều khiển](docs/centre.png) ![Lịch](docs/calendar.png)

| Thao tác | Kết quả |
| --- | --- |
| Vuốt ngang ở màn hình chính | Chuyển giữa đồng hồ và danh sách app |
| Chạm biểu tượng | Mở app |
| Vuốt từ cạnh dưới lên, hoặc chạm nút quay lại | Về màn hình chính |
| Vuốt từ cạnh trên xuống | Mở trung tâm điều khiển: Wi-Fi, Radio, Xoay, Sáng/Tối, Nghỉ, Cài đặt, thanh độ sáng và âm lượng, thông báo |
| Vuốt lên trong trung tâm điều khiển | Đóng lại |
| Giữ nút + hoặc − | Tăng, giảm liên tục |
| Giữ BOOT ở bất kỳ trang nào | Mở Trợ lý AI và nghe câu hỏi |

- **Xoay màn hình** theo bốn hướng bằng nút **Xoay**. Mọi trang có bố cục riêng cho ngang và dọc. Mạch không có cảm biến nghiêng nên không tự xoay.
- **App Lịch** mới: xem cả tháng kèm ngày âm, vuốt ngang để đổi tháng.
- **App Hẹn giờ** có nút chọn nhanh; **Báo thức** bật tắt ngay trong danh sách.
- Thiết lập có hiệu lực ngay khi chạm, không còn nút Lưu (trừ khi sửa báo thức).
- **Thông tin máy** hiện RAM trống và tốc độ hiệu ứng đo trên mạch.

Vẽ trang và nhận chạm dùng chung một đoạn mã trong `main/ui.cpp`. Cử chỉ và hiệu ứng ở `main/shell.h` và `main/stage.h`, không phụ thuộc phần cứng nên kiểm thử được trên máy tính.

## Có gì trong v0.6.0?

Radio, hai trò chơi và màn hình nghỉ.

- **Radio Việt Nam:** VOV1–VOV5, VOV Giao thông (Hà Nội, TP.HCM, Mê Kông), Hà Nội 90 và 96, Hải Phòng, Đồng Tháp. Chạm kênh để nghe, chạm lại hoặc **Dừng** để tắt; vẫn phát khi sang trang khác. Radio tạm ngưng khi hỏi AI, báo thức reo hoặc cập nhật, rồi tự phát lại. Âm thanh được đổi về 16 kHz mono để dùng chung đường loa với mic. Danh sách kênh ở `main/stations.h`; đài đổi địa chỉ thì sửa ở đó.
- **2048:** vuốt trên bảng 5×4 để dồn ô, hai ô bằng nhau gộp thành số gấp đôi. Hoàn tác được một nước. Máy lưu điểm kỷ lục.
- **Màn hình nghỉ:** đồng hồ lớn trên nền đen, giảm độ sáng, tự bật sau 1, 5 (mặc định), 10 hoặc 30 phút không chạm, hoặc tắt hẳn. Chạm để trở lại đúng trang đang xem. Báo thức vẫn hiện và reo như thường.

![Radio](docs/radio.png) ![Màn hình nghỉ](docs/rest.png)

![2048](docs/merge.png)

## Có gì trong v0.5.0?

**Cập nhật firmware qua Wi-Fi.** Vào **Cài đặt → Cập nhật** (hoặc app **Cập nhật**). Có hai cách, đều giữ nguyên Wi-Fi, báo thức và liên kết Xiaozhi:

- **Tự tải:** máy đọc `update.json` trong release `ota` của repo này, báo **Có bản mới vX** rồi chạm **Cài bản vX**. Release phải công khai để máy đọc được.
- **Tải tệp từ điện thoại:** màn hình Cập nhật hiện địa chỉ như `http://192.168.1.23`. Mở địa chỉ đó trên điện thoại hoặc máy tính cùng mạng Wi-Fi, chọn tệp `.bin` tải từ GitHub Releases (bản đầy đủ `FNK0104N-ST77922-…bin` hoặc `fw_ESP32_S3.bin`) rồi chạm **Tải lên mạch**. Máy chỉ nghe khi đang mở trang Cập nhật.

Máy ghi bản mới vào vùng còn lại, kiểm tra mã băm, rồi khởi động lại. Nếu bản mới không chạy được 20 giây sau khi khởi động, bootloader tự quay về bản cũ. Tệp không phải firmware của máy này bị từ chối.

**Lần đầu lên v0.5.0 phải nạp qua cáp** vì bảng phân vùng đổi sang 2 vùng OTA (NVS giữ nguyên vị trí). Dùng `tools/flash.py COMx --upgrade` như phần dưới: công cụ ghi bootloader, bảng phân vùng và ứng dụng, chừa lại NVS.

## Có gì trong v0.4.0?

**Trò chuyện với trợ lý Xiaozhi.** Máy dùng server xiaozhi.me (`api.tenclass.net`) theo giao thức WebSocket của Xiaozhi: giọng nói mã hóa Opus 16 kHz, câu trả lời phát ngay khi về, câu bạn hỏi và câu trợ lý đang nói hiện trên màn hình. Giữ nút **Giữ để hỏi AI** hoặc BOOT, nói rồi thả.

- **Chọn giao thức** trong **Cài đặt → Trợ lý AI**: **Xiaozhi** (mặc định) hoặc **Custom** (API kiểu OpenAI, hoặc Voice Gateway cài qua USB như các bản trước).
- **Kích hoạt:** máy nhận diện theo địa chỉ MAC. Thiết bị đã thêm trên xiaozhi.me dùng được ngay. Thiết bị mới hiện **Mã kích hoạt** 6 số trên màn hình chính và trong app Trợ lý; vào xiaozhi.me → Thêm thiết bị, nhập mã, máy tự kiểm tra lại mỗi 10 giây.
- Trợ lý, giọng nói và mô hình chọn trên bảng điều khiển xiaozhi.me. Máy chưa cung cấp công cụ MCP (chỉnh âm lượng, hẹn giờ bằng giọng nói).
- Font có đủ chữ cái tiếng Việt để hiện câu trả lời; biểu tượng cảm xúc được bỏ qua.

## Có gì trong v0.3.0?

**Chọn Wi-Fi ngay trên màn hình.** Vào **Cài đặt → Wi-Fi**, máy quét các mạng 2,4 GHz, hiện cường độ sóng và mạng đang dùng. Chạm tên mạng, nhập mật khẩu bằng bàn phím trên màn hình rồi chạm **Kết nối**. Mật khẩu hiện rõ để dễ kiểm tra, chạm **Ẩn** nếu cần che. Bàn phím có chữ hoa, chữ thường, số và đủ ký hiệu ASCII. Mạng ẩn nhập bằng nút **Nhập mạng ẩn**. Máy chỉ lưu mạng mới khi kết nối thành công. Nếu sai mật khẩu hoặc không thấy mạng, máy báo lỗi và quay lại mạng cũ. URL API và token giữ nguyên.

Màn hình chính nói rõ lý do chưa có giờ: chưa cài Wi-Fi, đang kết nối hoặc đang lấy giờ. Máy lấy giờ từ pool.ntp.org, time.google.com và vn.pool.ntp.org. Không có Wi-Fi thì vẫn đặt giờ qua USB bằng `tools/clock.py`.

## Có gì trong v0.2.0?

**Hẹn giờ tự tiếp tục sau khi bật lại và đồng bộ giờ.** Máy lưu thời điểm kết thúc trên Flash. Nếu đã quá hạn, màn hình báo lỡ hẹn. Có thể lấy giờ từ máy tính qua USB khi không có mạng. Máy không thể báo khi mất nguồn hoàn toàn.

[Hướng dẫn khôi phục, cài báo thức và đồng bộ USB](docs/RECOVERY.md)

![Danh sách báo thức](docs/alarms.png)

## Sử dụng

| Tính năng | Thao tác |
| --- | --- |
| Giờ và lịch | Đồng bộ SNTP qua Wi-Fi 2,4 GHz, giờ Việt Nam UTC+7. Hiển thị thứ, ngày dương và ngày âm, kể cả tháng nhuận, từ 2024 đến 2099 |
| Hẹn giờ | Mở app Hẹn giờ, chọn nhanh hoặc dùng − và + để đặt 1–120 phút, chạm Bắt đầu. Có thể hủy. Khi hết giờ chạm nút trên màn hình hoặc BOOT để tắt chuông, tự tắt sau 60 giây |
| Thử mic và loa | Khi chọn Custom mà chưa có URL API, giữ nút trên màn hình hoặc BOOT rồi nói và thả để nghe lại. Xử lý tại chỗ, không cần Wi-Fi |
| Hỏi AI | Mặc định dùng Xiaozhi, cần Wi-Fi. Với Custom, khi đã cấu hình API, giữ nút Giữ để hỏi AI hoặc BOOT, đợi báo đang nghe rồi nói. Thả để gửi. Tự kết thúc sau 12 giây, phát câu trả lời tối đa 45 giây |

App **Báo thức** có ba báo thức lặp theo ngày trong tuần. Độ sáng, âm lượng và giao diện sáng/tối nằm trong trung tâm điều khiển và **Cài đặt**. Lịch sử hỏi đáp tùy chọn mặc định tắt. Chưa hỗ trợ kích hoạt bằng từ khóa.

## Nâng cấp qua cáp từ v0.1.0–v0.4.0 hoặc cài lại v0.8.0

Tải và giải nén kho mới. Dùng Python và esptool 5.x như phần dưới, thay COM5 theo máy. Lệnh này chỉ cho phép nâng cấp khi bản sao Flash cho thấy đúng ứng dụng (ở bất kỳ vùng nào) và vùng NVS ở cùng vị trí trong bảng phân vùng mới. Công cụ sao lưu rồi ghi mọi thứ trừ NVS, bao gồm Wi-Fi và API. Sau khi nạp, máy chạy từ vùng ota_0. Không thể khôi phục hẹn đếm ngược vốn chỉ có trong RAM ở v0.1.0.

```powershell
.\.venv\Scripts\python.exe tools\flash.py COM5 --upgrade
```

Không nạp trực tiếp ảnh gộp ở 0x0 nếu cần giữ cấu hình cũ.

## Nạp trên Windows 11

1. Tải [ZIP của kho](https://github.com/baodiep/fw_ESP32_S3/archive/refs/heads/main.zip), giải nén. Kiểm tra [mã bo và sơ đồ chân](docs/HARDWARE.md). Dùng cáp USB truyền dữ liệu, đóng Serial Monitor. Mở PowerShell tại thư mục có README.md.
2. Cài Python 3.11 hoặc 3.12 nếu máy chưa có. Chạy các lệnh bên dưới. Thay COM5 bằng cổng của bo. Nếu không kết nối được, giữ BOOT, nhấn thả RESET, thả BOOT và kiểm tra lại tên cổng.

```powershell
py -m venv .venv
.\.venv\Scripts\python.exe -m pip install "esptool>=5,<6" pyserial
.\.venv\Scripts\python.exe -m serial.tools.list_ports
.\.venv\Scripts\python.exe tools\flash.py COM5
```

3. Công cụ kiểm tra SHA-256, dung lượng Flash và sao lưu 16 MB vào `backups`, đọc từng phần 1 MB và tự đọc lại phần lỗi trước khi đề nghị nhập `NAP`. Khi cài mới, thao tác ghi thay firmware và cấu hình hiện có. Nếu phát hiện bản fw_ESP32_S3 cùng bảng phân vùng, công cụ tự chuyển sang chế độ nâng cấp giữ NVS. Không ngắt USB. Công cụ kiểm tra lại dữ liệu đã ghi. Nếu bo dùng Secure Boot hoặc Flash Encryption, dừng và đối chiếu với nhà sản xuất. Giữ bản sao ngoài Git vì có thể chứa dữ liệu riêng.
4. Sau khi nạp, bấm RESET, thử mic và loa. Đặt hẹn một phút để kiểm tra âm báo. Nếu cảm ứng không đúng vị trí, ghi lại vị trí đã chạm và phản hồi thực tế.
5. Chọn Wi-Fi trên màn hình (Cài đặt → Wi-Fi) hoặc qua USB. Nhập URL và token thiết bị qua USB nếu có. Có thể để URL trống để dùng đồng hồ và thử mic trước. Kiểm tra lại số COM sau khi khởi động.

```powershell
.\.venv\Scripts\python.exe tools\setup.py COM5
```

Thiết bị lưu thông tin vào NVS rồi tự khởi động lại. NVS bản thử nghiệm chưa mã hóa. Chỉ cắm vào máy tin cậy, không chia sẻ bản sao Flash. Chạy lại lệnh để thay cấu hình. Để dùng AI, làm theo [hướng dẫn máy chủ giọng nói và 9Router](gateway/README.md). Khóa của nhà cung cấp để trên máy chủ.

## Tệp nạp và khôi phục

- [FNK0104N-ST77922-v0.8.0.bin](dist/FNK0104N-ST77922-v0.8.0.bin) là ảnh gộp gồm bootloader, bảng phân vùng và ứng dụng, dùng địa chỉ **0x0**. [Đối chiếu SHA-256](dist/SHA256SUMS).
- Nếu muốn khôi phục, dùng đúng tệp sao lưu của chính bo đó, thay tên tệp và COM thực tế. Lệnh sau ghi lại toàn bộ Flash.

```powershell
.\.venv\Scripts\python.exe -m esptool --chip esp32s3 --port COM5 write-flash 0x0 .\backups\TEN_TEP.backup.bin
```

## Biên dịch và kiểm thử

Trong ESP-IDF 5.5.2 đã kích hoạt, chạy `idf.py build`. ESP-IDF sẽ tải esp_codec_dev theo dependencies.lock. Trên Linux, chạy `bash tools/build.sh` để tạo lại tệp gộp và SHA-256. Thư mục main có driver phần cứng, lịch, giao diện và giao tiếp HTTPS. Có thể tạo lại bảng lịch bằng ephem 4.2.1 và tools/calendar_vn.py. Phông chữ đóng gói từ DejaVu Sans Bold bằng Pillow và tools/font.py.

```bash
for t in schedule games stream; do g++ -std=c++17 -I main tests/$t.cpp -o /tmp/test-$t && /tmp/test-$t; done
for t in desk ai shell screen; do g++ -std=c++17 -O1 -I main tests/$t.cpp main/ui.cpp -o /tmp/test-$t && /tmp/test-$t; done
ffmpeg -v error -y -f rawvideo -pix_fmt rgb565be -s 480x320 -i home.raw preview.png
python -m pip install -r gateway/requirements.txt
python -m unittest discover -s tests -v
```

Đã kiểm tra các mốc Tết, Trung thu, tháng nhuận, khoảng cách giữa các ngày đầu tháng, mô phỏng khởi động lại, báo thức lặp, hẹn bị lỡ, nâng cấp giữ NVS, biến đổi tọa độ 480×320, kết xuất giao diện và luồng giọng nói mô phỏng. Cần kiểm tra độ sáng, màu, độ nhạy cảm ứng, mức âm mic và loa trên bo thật. Xem [thông số và nguồn tham chiếu](docs/HARDWARE.md).
