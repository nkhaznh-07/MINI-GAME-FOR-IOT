# MINI GAME CONSOLE & WIRELESS POWERPOINT PRESENTER

Hệ thống máy chơi game cầm tay đa năng kết hợp thiết bị điều khiển thuyết trình PowerPoint không dây, sử dụng **ESP32-S3** làm tay cầm trung tâm và **ESP32-C3 SuperMini** làm cầu nối USB giữa tay cầm và máy tính qua ESP-NOW.

Dự án tích hợp bốn trò chơi kinh điển, Web Gamepad, bàn phím ảo, âm thanh PWM không chặn, lưu trữ NVS, bộ điều khiển laser và đồng hồ thuyết trình đồng bộ tiến độ slide với Microsoft PowerPoint.

## Mục lục

- [Tính năng nổi bật](#tính-năng-nổi-bật)
- [Kiến trúc hệ thống](#kiến-trúc-hệ-thống)
- [Phần cứng và sơ đồ kết nối](#phần-cứng-và-sơ-đồ-kết-nối)
- [Hiệu chuẩn bàn phím ADC](#hiệu-chuẩn-bàn-phím-adc)
- [Cài đặt và nạp chương trình](#cài-đặt-và-nạp-chương-trình)
- [Hướng dẫn sử dụng](#hướng-dẫn-sử-dụng)
- [Tối ưu hiệu năng](#tối-ưu-hiệu-năng)
- [Khắc phục sự cố](#khắc-phục-sự-cố)

## Tính năng nổi bật

### 🎮 Mini Game Console

| Trò chơi | Mô tả |
| --- | --- |
| 🐍 SNAKE | Rắn săn mồi, hỗ trợ hai người chơi trên cùng màn hình thông qua điều khiển vật lý và Web Gamepad. |
| 🧩 TETRIS | Bảy khối gạch I, O, T, S, Z, J, L; xoay khối, rơi nhanh và xóa hàng. |
| 🟡 PAC-MAN | Thu thập điểm trong mê cung, tránh ma truy đuổi bằng thuật toán BFS. |
| 🧱 BREAKOUT | Điều khiển thanh đỡ, phá gạch; hướng nảy bóng phụ thuộc vị trí va chạm. |

- 10 cấp độ cho mỗi trò chơi; tốc độ và màu viền thay đổi theo cấp độ.
- Lưu điểm cao, cấp độ, âm lượng, trạng thái nhạc nền và cấu hình Wi-Fi bằng Preferences/NVS.
- Nhạc nền riêng cho từng trò chơi; hiệu ứng chọn, ăn điểm, thắng và thua.
- Âm lượng từ 0 đến 100%, bước 10%.

### 📊 Wireless PowerPoint Presenter

- Điều khiển slide trước/sau qua ESP-NOW và Microsoft PowerPoint COM.
- Đồng hồ đếm thời gian `HH:MM:SS` chạy cục bộ trên tay cầm, hỗ trợ reset, bắt đầu, tạm dừng và tiếp tục.
- Hiển thị slide hiện tại/tổng số slide, thanh tiến độ và chỉ báo kết nối.
- Giao diện dọc 128×160; cập nhật từng vùng thay đổi để hạn chế nháy màn hình.
- Tắt âm thanh trong chế độ thuyết trình.
- Nút laser độc lập với nút OK.

> Chế độ thuyết trình hiện hành chỉ đồng bộ chỉ số slide và tổng số slide. Không truyền ảnh RGB565 của slide, ghi chú, bản xem trước slide kế tiếp hoặc chuyển hướng màn hình trong chế độ này. Các bộ đệm và hàm truyền ảnh/ghi chú cũ đã được loại bỏ.

### 🌐 Wi-Fi và Web Gamepad

- Wi-Fi Station (STA): quét mạng, nhập mật khẩu bằng bàn phím ảo trên TFT.
- Access Point (AP): tạo mạng riêng để điện thoại/máy tính kết nối.
- Web Gamepad chạy trên trình duyệt, không cần cài ứng dụng; chọn Player 1 hoặc Player 2 để chơi Snake hai người.
- Bàn phím ảo hỗ trợ chữ thường, chữ hoa, số và ký tự đặc biệt.

## Kiến trúc hệ thống

```mermaid
flowchart LR
    K[KEYES AD Keyboard] --> S[ESP32-S3]
    S --> T[ST7735 TFT]
    S --> B[Buzzer]
    L[Nút laser] --> S
    S --> O[Module laser]
    W[Web Gamepad] <-->|Wi-Fi HTTP| S
    S <-->|ESP-NOW kênh 1| C[ESP32-C3 SuperMini]
    C <-->|USB Serial 460800| P[Python Bridge trên Windows]
    P <-->|COM| M[Microsoft PowerPoint]
```

Web Gamepad và PowerPoint là hai chế độ sử dụng khác nhau: khi vào PowerPoint, firmware dừng WebServer, ngắt kết nối Wi-Fi AP/STA thông thường và thiết lập ESP-NOW trên kênh 1. Khi thoát, cấu hình chế độ Wi-Fi trước đó được khôi phục. Web Gamepad không điều khiển PowerPoint.

### Luồng dữ liệu PowerPoint

1. Tay cầm gửi lệnh NEXT/PREV qua ESP-NOW đến C3.
2. C3 chuyển lệnh `CMD:NEXT` hoặc `CMD:PREV` qua USB Serial.
3. Python Bridge thực thi lệnh bằng PowerPoint COM.
4. Bridge đọc slide hiện tại và tổng số slide, mã hóa Base64 nội dung `INDEX` và `TOTAL`, gửi về C3 theo chu kỳ mục tiêu 250 ms.
5. C3 chuyển dữ liệu về S3; màn hình cập nhật theo phản hồi thực tế của PowerPoint, không tự dự đoán số slide.

Chu kỳ gửi là thông số phần mềm, không phải cam kết độ trễ đầu cuối.

## Phần cứng và sơ đồ kết nối

### Linh kiện

| Linh kiện | Thông số |
| --- | --- |
| Tay cầm | ESP32-S3 Dev Module / DevKit tương đương |
| Cầu nối PC | ESP32-C3 SuperMini |
| Màn hình | ST7735 TFT 1.8 inch, 128×160, SPI, RGB565 |
| Bàn phím mặc định | KEYES AD Keyboard 5 nút, một ngõ ra analog |
| Điều khiển tùy chọn | Joystick PS2 hoặc 5 nút rời (cần cấu hình và kiểm thử lại) |
| Âm thanh | Passive Buzzer, mạch điều khiển phù hợp |
| Laser | Module laser có ngõ điều khiển tương thích 3.3 V, nút nhấn riêng |
| Phụ kiện | Dây Dupont, breadboard, cáp USB dữ liệu, nguồn ổn định |

### 1. ST7735 ↔ ESP32-S3

| ST7735 | ESP32-S3 | Chức năng |
| --- | --- | --- |
| CS | GPIO 10 | Chip Select |
| DC / RS | GPIO 9 | Data/Command |
| RST / RES | GPIO 8 | Reset |
| SDA / MOSI | GPIO 11 | SPI Data |
| SCL / SCK | GPIO 12 | SPI Clock, mặc định 27 MHz |
| VCC / LED | 3.3 V | Nguồn/đèn nền, theo thông số module |
| GND | GND | Mass chung |

Firmware dùng `INITR_BLACKTAB`, rotation 0 cho game và PowerPoint. Bàn phím ảo sử dụng màn hình ngang 160×128.

### 2. KEYES AD Keyboard ↔ ESP32-S3

| KEYES | ESP32-S3 |
| --- | --- |
| OUT / SIG | GPIO 4 (ADC) |
| VCC | 3.3 V |
| GND | GND |

Không cấp tín hiệu analog 5 V trực tiếp vào GPIO ESP32-S3.

### 3. Buzzer và laser ↔ ESP32-S3

| Linh kiện | Chân | Chức năng |
| --- | --- | --- |
| Passive Buzzer | GPIO 7 | PWM LEDC |
| Nút laser | GPIO 2 | INPUT_PULLUP, nhấn nối GND |
| Tín hiệu laser | GPIO 42 | Active HIGH |
| GND | GND | Mass chung |

GPIO 42 là tín hiệu điều khiển, không mặc định là nguồn cấp laser. Dùng mạch driver phù hợp nếu tải vượt khả năng GPIO. Chỉ dùng laser công suất thấp phù hợp quy định; không chiếu vào mắt, người, phương tiện hoặc bề mặt phản xạ.

### 4. Điều khiển tùy chọn

```cpp
#define USE_BUTTON_PAD 1
#define USE_ADC_5BTN_LADDER 1
```

| Chế độ | Cấu hình | Chân |
| --- | --- | --- |
| KEYES (mặc định) | 1 / 1 | OUT: GPIO 4 |
| Joystick | USE_BUTTON_PAD = 0 | VRx: 4, VRy: 5, SW: 6 |
| Nút rời | USE_BUTTON_PAD = 1, USE_ADC_5BTN_LADDER = 0 | UP: 4, DOWN: 5, LEFT: 15, RIGHT: 16, OK: 6 |

**Lưu ý:** Các cấu hình tùy chọn tồn tại trong module input, nhưng dispatcher PowerPoint hiện đọc trực tiếp `ladderKey()`. Vì vậy không bảo đảm PowerPoint hoạt động với joystick/nút rời nếu chưa bổ sung dispatcher tương ứng. Cấu hình được xác nhận hoạt động là KEYES.

### 5. ESP32-C3 SuperMini

- Cắm USB-C vào máy tính bằng cáp truyền dữ liệu.
- USB Serial: 460800 baud.
- LED onboard: GPIO 8, Active LOW.
- ESP-NOW: kênh 1, broadcast, không mã hóa ở tầng ESP-NOW trong cấu hình hiện tại.

## Hiệu chuẩn bàn phím ADC

Các ngưỡng dưới đây được hiệu chỉnh theo hai lần đo thực tế trên thiết bị.

| Nút | ADC tham chiếu | Khoảng phân loại cơ sở | Mã |
| --- | ---: | --- | ---: |
| LEFT / SW1 | 0 | 0–227 | 1 |
| UP / SW2 | 455 | 228–761 | 2 |
| DOWN / SW3 | 1068 | 762–1385 | 3 |
| RIGHT / SW4 | 1702 | 1386–2119 | 4 |
| OK / SW5 | 2536 | 2120–3506 | 5 |
| Không nhấn | Chưa đo riêng | 3507–4095 | 0 |

- ADC 12-bit, attenuation `ADC_11db`.
- Lọc trung vị 9 mẫu, hysteresis 70 đơn vị ADC.
- Debounce 70 ms, chu kỳ poll 20 ms, lặp hướng 350 ms.
- Các khoảng trên là ngưỡng cơ sở; hysteresis có thể giữ trạng thái trước ở gần ranh giới.
- Ngưỡng không nhấn được giữ từ cấu hình trước. Nếu thay module, nguồn hoặc board, cần đo lại trước khi đổi ngưỡng.

## Cài đặt và nạp chương trình

### Cấu trúc mã nguồn

Các sketch và Python Bridge nằm trong thư mục `ESP32_Console/`.

```text
ESP32_Console/
├── README.md
├── ESP32S3_PowerPoint_TimerOnly/
│   ├── ESP32S3_PowerPoint_TimerOnly.ino
│   ├── ConsoleTypes.h
│   ├── VirtualKeyboard.cpp
│   └── VirtualKeyboard.h
├── ESP32_C3_Bridge_TimerOnly/
│   └── ESP32_C3_Bridge_TimerOnly.ino
└── ppt_bridge_TimerOnly.py
```

Giữ file `ConsoleTypes.h` cùng thư mục sketch S3 để tránh lỗi kiểu dữ liệu khi Arduino tạo prototype tự động.

### Thư viện Arduino

- Adafruit GFX Library
- Adafruit ST7735 and ST7789 Library
- Adafruit BusIO (phụ thuộc)
- U8g2_for_Adafruit_GFX
- [VirtualKeyboard-FOR-ESP32](https://github.com/nkhaznh-07/VirtualKeyboard-FOR-ESP32)
- Các thư viện thuộc ESP32 Arduino core: SPI, WiFi, WebServer, esp_now, esp_wifi, Preferences và mbedtls/base64 (phía cầu nối).

Cài các thư viện qua Library Manager. VirtualKeyboard đã đi kèm sketch S3; không cần cài thêm bản trùng. Firmware sử dụng `vkb.begin(160, 128, 37, vkbDrawCallback)`.

### Cấu hình Arduino IDE

| Thông số | ESP32-S3 | ESP32-C3 |
| --- | --- | --- |
| Board | ESP32S3 Dev Module | ESP32C3 Dev Module |
| USB CDC On Boot | Enabled | Enabled |
| Flash Size | Theo board thực tế (4 MB hoặc 16 MB) | 4 MB nếu đúng module |
| Partition Scheme | Huge APP nếu cần và phù hợp flash | Theo board |
| PSRAM | Disabled nếu không có; chọn đúng loại nếu có | Theo board |
| Serial | 115200 | 460800 |

Chọn ESP32 Arduino core tương thích API LEDC và callback ESP-NOW hiện hành. Không chọn dung lượng flash hoặc PSRAM lớn hơn phần cứng thực tế.

### Python Bridge trên Windows

Yêu cầu Windows, Python 3, Microsoft PowerPoint desktop có COM và cáp USB dữ liệu. Cài phụ thuộc:

```bash
python -m pip install pyserial pywin32
```

Script cũng có cơ chế tự cài hai gói nếu thiếu. Không cần Pillow để vận hành đồng hồ/tiến độ slide hiện tại.

### Trình tự khởi động

1. Nạp sketch C3 vào ESP32-C3 SuperMini.
2. Nạp sketch S3 vào ESP32-S3.
3. Kết nối C3 với PC, đóng Serial Monitor của C3.
4. Mở file PowerPoint, ưu tiên bắt đầu Slide Show.
5. Mở terminal tại thư mục dự án và chạy:

   ```bash
   python ppt_bridge_TimerOnly.py
   ```

6. Bridge tự quét COM và xác nhận handshake `BRIDGE:C3:ESP32PPT:1`.
7. Chọn POWERPOINT trên tay cầm, kiểm tra chỉ báo kết nối và số slide.
8. Nhấn DOWN để bắt đầu tính giờ. Dừng script bằng Ctrl+C khi kết thúc.

## Hướng dẫn sử dụng

### Menu chính

UP/DOWN di chuyển giữa SNAKE, TETRIS, PAC-MAN, BREAKOUT, POWERPOINT, SETTING. Nhấn ngắn OK để chọn.

### Chơi game

| Nút | Chức năng |
| --- | --- |
| UP/DOWN/LEFT/RIGHT | Điều khiển theo trò chơi |
| UP trong Tetris | Xoay khối |
| DOWN trong Tetris | Rơi nhanh |
| Giữ OK khoảng 1 giây | Thoát game về menu, lưu tiến độ theo logic game |

### Wi-Fi và Web Gamepad

Vào SETTING → WIFI, chọn STA để kết nối mạng sẵn có hoặc AP để tạo mạng riêng. SSID AP mặc định trong firmware là `MiniGameConsole_V3`, mật khẩu `12345678`. Đây là chuỗi cấu hình thực tế, không phải tên phiên bản dự án; đổi mật khẩu trong source nếu triển khai ngoài môi trường thử nghiệm.

Kết nối điện thoại vào cùng mạng, mở địa chỉ IP hiển thị trên TFT bằng trình duyệt. Chọn Player 1 hoặc Player 2 và sử dụng D-pad cảm ứng. Chế độ hai người chơi đồng thời áp dụng cho Snake, không phải cả bốn game.

### Bàn phím ảo

- Bốn phím hướng di chuyển vùng chọn; OK nhập ký tự.
- `^` chuyển chữ hoa/thường; `123`, `#+=`, `ABC` chuyển nhóm ký tự.
- `<X` xóa ký tự; `Nhap` xác nhận mật khẩu.
- Giữ OK khoảng 1 giây để xóa nhanh hoặc thoát khi ô nhập trống.

### SETTING

- WIFI: cấu hình kết nối.
- SOUND: bật/tắt nhạc nền và điều chỉnh âm lượng 0–100%.
- RESET: nhấn OK năm lần liên tiếp theo cơ chế timeout 3 giây giữa các lần nhấn để xóa dữ liệu NVS của dự án.
- BACK: quay về menu.

### Điều khiển PowerPoint

| Nút | Thao tác |
| --- | --- |
| LEFT | Slide trước |
| RIGHT | Slide kế tiếp khi thả nút |
| UP | Reset về 00:00:00 và dừng đồng hồ |
| DOWN | Bắt đầu / tạm dừng / tiếp tục |
| OK nhấn ngắn | Không thực hiện lệnh |
| OK giữ dưới 5 giây | Không thực hiện lệnh |
| OK giữ đủ 5 giây | Quay về menu chính |
| Nút laser riêng | Bật laser khi giữ nút |

Khi vào PowerPoint, đồng hồ được reset và ở trạng thái READY. DOWN chuyển sang RUNNING; nhấn lại để PAUSED (nếu đã có thời gian tích lũy). Đồng hồ không phụ thuộc vào thời điểm đổi slide. Giữ OK không gửi NEXT và có cơ chế chờ thả nút để tránh mở lại menu vừa thoát.

### LED trạng thái ESP32-C3

| Nhịp LED | Ý nghĩa |
| --- | --- |
| Một nhịp mỗi 1,5 giây | Chờ PC và S3 |
| Hai nhịp mỗi 1,2 giây | PC hoạt động, chờ S3 |
| Ba nhịp mỗi 1,5 giây | S3 hoạt động, chờ PC |
| Sáng liên tục | Cả PC và S3 đang hoạt động |
| Nháy nhanh ngắn | Có lưu lượng truyền nhận |

LED phản ánh heartbeat của hai phía, không tự chứng minh PowerPoint COM đã đọc được slide.

## Luồng mã nguồn và bảo trì

- S3: `setup()` khởi tạo; `loop()` phân phối trạng thái; `hwControl.poll()` đọc ADC; `runPowerPoint()` xử lý nút và đồng hồ; `renderGame()` đẩy framebuffer.
- C3: `processSerialLine()` nhận HELLO?, P hoặc T:Base64; `sendPacketSafe()` gửi ESP-NOW; `onDataRecv()` chuyển NEXT/PREV về PC.
- Python: `serial_reader_loop()` nhận lệnh; `sync_loop()` đọc COM và gửi INDEX/TOTAL.
- Dashboard giới hạn 63 byte ASCII, nằm trong một gói ESP-NOW; header và magic giữ nguyên. Không hỗ trợ gói ảnh hoặc văn bản chia mảnh cũ. Nạp cả hai sketch cùng bộ mã này để kiểm thử đồng bộ.
- `mux` bảo vệ snapshot giữa callback Wi-Fi và loop; framebuffer 40 KiB vẫn cần cho game và đồng hồ.
- Chú thích tiếng Việt giải thích các điểm vào chính; tên biến/hàm và ngưỡng ADC đang hoạt động được giữ để dễ đối chiếu.

### Dọn dẹp bộ nhớ

Các mảng ảnh (4 × 158 × 126 × 2 byte), ảnh thu nhỏ, dòng ghi chú và ba mảng chữ 2048 byte được thay bằng hộp thư dashboard 64 byte. Tổng dung lượng khai báo giảm **206,120 byte** (chưa tính bitmap và biến trạng thái đã xóa). Đây là phép tính kích thước mảng trong source, không phải mức heap thực tế tăng lên; trình biên dịch có thể đã loại bỏ một số mảng không dùng. C3 giảm bộ đệm giải mã từ 2048 xuống 64 byte. Giữ nguyên bộ đệm Serial và framebuffer đang dùng.

## Tối ưu hiệu năng

- Một framebuffer `GFXcanvas16` 128×160 RGB565 dùng chung, dữ liệu pixel 40.960 byte (40 KiB).
- Game có lịch render mục tiêu 30 FPS (~33,33 ms), chỉ đẩy khung hình khi dirty và bỏ qua slot trễ; không bảo đảm FPS thực tế cố định.
- PowerPoint chỉ cập nhật vùng đồng hồ, trạng thái, tiến độ và chỉ báo kết nối khi thay đổi.
- Âm thanh dùng LEDC và lịch phát nốt không chặn; không khẳng định toàn bộ firmware không còn delay.
- Có đường vẽ trực tiếp dự phòng khi bộ đệm canvas không cấp phát được.
- `GAME_SPI_CLOCK` mặc định 27 MHz; chỉ tăng sau khi kiểm thử màn hình thực tế.
- `GAME_DEBUG` bật thống kê FPS, thời gian render/update, heap, PSRAM và số slot bỏ lỡ qua Serial Monitor S3.

Chưa có số liệu benchmark FPS, độ trễ hoặc bộ nhớ đo trên thiết bị được cung cấp; không coi mục tiêu 30 FPS là kết quả đo. Người dùng đã xác nhận các yêu cầu kiểm thử chức năng của firmware sau hiệu chuẩn đạt yêu cầu.

## Khắc phục sự cố

| Hiện tượng | Kiểm tra |
| --- | --- |
| OK hoặc RIGHT nhận sai | Kiểm tra GPIO 4, nguồn 3.3 V, mass chung; xem log ADC/RAW/LOGICAL ở Serial 115200 và đo lại từng nút nếu thay phần cứng. |
| Không tìm thấy C3 | Kiểm tra USB CDC On Boot, cáp dữ liệu, driver, firmware C3 và đóng Serial Monitor. |
| Không đọc được slide | Mở PowerPoint desktop và presentation, thử Slide Show, chạy bridge cùng mức quyền với PowerPoint. |
| Web Gamepad không truy cập được | Kiểm tra IP và mạng Wi-Fi; thoát PowerPoint trước khi dùng Web Gamepad. |
| TFT sai màu hoặc nháy | Kiểm tra dây SPI, nguồn, loại tab ST7735 và giữ SPI mặc định 27 MHz. |
| Lỗi SoundNote | Giữ ConsoleTypes.h cùng sketch S3. |
| cc1plus.exe báo out of memory | Đóng ứng dụng nặng, kiểm tra RAM/pagefile Windows và thử biên dịch lại. |

## Giới hạn và an toàn

- Python Bridge hiện phụ thuộc Windows và Microsoft PowerPoint COM; không công bố hỗ trợ macOS, Linux hoặc PowerPoint Web.
- ESP-NOW broadcast hiện không mã hóa; AP có mật khẩu mặc định và Web Gamepad không nên được công khai ra Internet.
- Không có chức năng xem trước ảnh slide trong luồng đồng bộ hiện tại.
- Khi dùng pin Li-ion, cần mạch bảo vệ, sạc và ổn áp phù hợp; không cấp điện áp pin trực tiếp vào chân 3.3 V nếu vượt thông số board.

## Giấy phép

Dự án phục vụ mục đích học tập, nghiên cứu hệ thống nhúng IoT và phát triển cá nhân. Chưa có giấy phép mã nguồn mở cụ thể được cung cấp; các thư viện bên thứ ba tuân theo giấy phép riêng của chúng.
