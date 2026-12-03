# MINI GAME CONSOLE & WIRELESS POWERPOINT PRESENTER

Hệ thống máy chơi game cầm tay đa năng kết hợp thiết bị điều khiển thuyết trình PowerPoint không dây, sử dụng **ESP32-S3** làm tay cầm trung tâm và **ESP32-C3 SuperMini** làm cầu nối USB giữa tay cầm và máy tính qua ESP-NOW.

<<<<<<< HEAD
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
=======
Dự án tích hợp năm trò chơi kinh điển, Web Gamepad tự cấp vị trí tối đa bốn người chơi, Admin Dashboard, bàn phím ảo, âm thanh PWM không chặn, lưu trữ NVS, chẩn đoán phần cứng, bộ điều khiển laser và đồng hồ thuyết trình đồng bộ tiến độ slide với Microsoft PowerPoint.

> README tiếng Việt dành cho người mới: bao gồm giới thiệu, lắp đặt, cài đặt, sử dụng, đọc mã nguồn, bảo trì và kiểm thử. Nội dung cập nhật theo bộ mã nguồn Clean VI, giữ nguyên tên dự án.

## Mục lục

- [Tính năng nổi bật](#tính-năng-nổi-bật)
- [Kiến trúc hệ thống](#kiến-trúc-hệ-thống)
- [Phần cứng và sơ đồ kết nối](#phần-cứng-và-sơ-đồ-kết-nối)
- [Hiệu chuẩn bàn phím ADC](#hiệu-chuẩn-bàn-phím-adc)
- [Cài đặt và nạp chương trình](#cài-đặt-và-nạp-chương-trình)
- [Hướng dẫn sử dụng](#hướng-dẫn-sử-dụng)
- [Admin Dashboard](#admin-dashboard)
- [Kiểm tra phần cứng](#kiểm-tra-phần-cứng)
- [Cập nhật OTA và thêm game](#cập-nhật-ota-và-thêm-game)
- [Luồng mã nguồn và bảo trì](#luồng-mã-nguồn-và-bảo-trì)
- [Tối ưu hiệu năng](#tối-ưu-hiệu-năng)
- [Khắc phục sự cố](#khắc-phục-sự-cố)
- [Kiểm thử và xác nhận kết quả](#kiểm-thử-và-xác-nhận-kết-quả)
- [Giới hạn và an toàn](#giới-hạn-và-an-toàn)
- [Nguồn tham khảo và ghi công](#nguồn-tham-khảo-và-ghi-công)
- [Giấy phép](#giấy-phép)

## Tính năng nổi bật

### 🎮 Mini Game Console

| Trò chơi | Mô tả | Chơi qua Web |
| --- | --- | --- |
| 🐍 Snake | Rắn săn mồi; tối đa 4 người chơi trong cùng trận. | Có |
| 🧩 Tetris | Bảy khối I, O, T, S, Z, J, L; xoay, rơi nhanh, xóa hàng. | Không có nút chọn |
| 🟡 Pac-Man | Ăn chấm trong mê cung, tránh ma truy đuổi; chơi theo một chủ lượt. | Có |
| 🧱 Breakout | Điều khiển thanh đỡ và phá gạch; góc nảy phụ thuộc điểm va chạm. | Không có nút chọn |
| 🎮 Tank Battle | Tối đa 4 xe người chơi, 2 bot; OK để bắn. | Có |

- Mỗi trò chơi có cấp độ 1–10, kỷ lục và cấu hình độ khó riêng.
- Lưu điểm cao, cấp độ, tên/màu theo ghế, thời gian chơi, âm lượng, nhạc nền và Wi-Fi bằng Preferences/NVS.
- Âm thanh PWM không chặn; âm lượng 0–100%, bước 10%.

### 📊 Wireless PowerPoint Presenter

- Điều khiển slide trước/sau qua ESP-NOW và Microsoft PowerPoint COM.
- Đồng hồ đếm thời gian `HH:MM:SS` chạy cục bộ trên tay cầm, hỗ trợ reset, bắt đầu, tạm dừng và tiếp tục.
- Hiển thị slide hiện tại/tổng số slide, thanh tiến độ và chỉ báo kết nối.
- Giao diện dọc 128×160; cập nhật từng vùng thay đổi để hạn chế nháy màn hình.
- Tắt âm thanh trong chế độ thuyết trình.
- Nút laser độc lập với nút OK.

### 🌐 Wi-Fi và Web Gamepad

- AP tạo mạng riêng, STA kết nối mạng sẵn có; bàn phím ảo hỗ trợ chữ thường, hoa, số và ký tự đặc biệt.
- Tự cấp P1–P4 theo thứ tự yêu cầu đến ESP32, không chọn vị trí thủ công; thông báo khi đầy.
- Chọn màu tức thời, lưu màu riêng vào NVS; xem màn hình trò chơi và điểm cao qua trình duyệt.
- Không yêu cầu đăng nhập người chơi, không cần Firebase; Web không có nút Main Menu trong danh sách game.

### 🛡️ Admin Dashboard và kiểm tra phần cứng

- Admin xác thực bằng mật khẩu trong `CloudConfig.h`, truy cập riêng `/admin` không chiếm ghế.
- Giám sát người chơi, điểm hiện tại, thời gian chơi; chặn, bỏ chặn, ngắt kết nối.
- Quản lý kỷ lục, cấp độ 1–10 bằng popup, âm thanh, mạng và OTA; xác nhận thao tác thay đổi dữ liệu.
- Kiểm tra Buzzer 15 giây, TFT 8 mẫu trong 16 giây và bàn phím ADC 5 nút tối đa 60 giây.
- ArduinoOTA qua mạng nội bộ; chưa có tải BIN trực tiếp trên Web, GitHub OTA hay kho cài game độc lập.

## Kiến trúc hệ thống

```mermaid
flowchart LR
    W[Web Gamepad P1–P4] <-->|HTTP AP hoặc STA| S[ESP32-S3]
    A[Web Admin] <-->|HTTP token| S
    K[AD Keyboard 5 nút] -->|ADC GPIO4| S
    S -->|SPI| T[TFT ST7735]
    S -->|PWM GPIO7| B[Buzzer]
    L[Nút laser] --> S
    S --> M[Module laser]
    S <-->|ESP-NOW kênh 1| C[ESP32-C3]
    C <-->|USB Serial 460800| P[Python Bridge Windows]
    P <-->|COM| PPT[PowerPoint]
    S <-->|Preferences| N[NVS]
```

Các kết nối Web và ESP-NOW trong sơ đồ là hai chế độ sử dụng, không ngụ ý chạy đồng thời. Toàn bộ HTML/CSS/JavaScript được nhúng trong Flash của S3 qua `WebGamepad.h`; không cần máy chủ Web ngoài.

### Luồng dữ liệu PowerPoint

1. Tay cầm gửi lệnh NEXT/PREV qua ESP-NOW đến C3.
2. C3 chuyển lệnh `CMD:NEXT` hoặc `CMD:PREV` qua USB Serial.
3. Python Bridge thực thi lệnh bằng PowerPoint COM.
4. Bridge đọc slide hiện tại và tổng số slide, mã hóa Base64 nội dung `INDEX` và `TOTAL`, gửi về C3 theo chu kỳ mục tiêu 250 ms.
5. C3 chuyển dữ liệu về S3; màn hình cập nhật theo phản hồi thực tế của PowerPoint, không tự dự đoán số slide.

Chu kỳ gửi là thông số phần mềm, không phải cam kết độ trễ đầu cuối.

## Phần cứng và sơ đồ kết nối

| Linh kiện | Mô tả |
|---|---|
| ESP32-S3-DevKitC-1 | N16R8 (16 MB Flash, 8 MB PSRAM), bo chính |
| TFT ST7735 | SPI, 128 × 160, RGB565, 1,8 inch |
| AD Keyboard KEYES | 5 nút analog, tín hiệu OUT dùng một ADC |
| Buzzer | Module 3 chân, loại thụ động hoặc active-high tùy linh kiện |
| Laser và nút nhấn | Module 3 chân, công tắc nhấn nhả riêng |
| ESP32-C3 SuperMini | Cầu nối USB tùy chọn, chỉ cần cho Presenter |
| Pin LiPo 603450 và TP4056 | Nguồn di động theo thiết kế phần cứng của dự án |

### Bảng GPIO của ESP32-S3

| Thiết bị | Tín hiệu | GPIO |
|---|---|---:|
| TFT | SCL/SCK | 12 |
| TFT | SDA/MOSI | 11 |
| TFT | CS | 10 |
| TFT | DC/A0 | 9 |
| TFT | RST/RES | 8 |
| AD Keyboard | OUT/SIG | 4 |
| Buzzer | SIG | 7 |
| Nút laser | Một đầu đến GPIO, đầu còn lại GND | 2 |
| Laser | SIG | 42 |

Mọi module phải dùng chung GND. Kiểm tra điện áp VCC từng module theo tài liệu linh kiện; không đưa 5 V trực tiếp vào GPIO hoặc ADC 3,3 V. Nút laser dùng INPUT_PULLUP, nhấn kéo xuống GND; mã nguồn đặt laser kích mức cao. Không nhìn trực tiếp tia laser hoặc chiếu vào người.

**Nguồn:** TP4056 B+/B- nối đúng cực pin LiPo; nếu dùng phiên bản có bảo vệ, OUT+/OUT- là đầu ra tải. Điện áp pin/OUT+ không phải nguồn 5 V ổn định. Không coi kết nối OUT+ → VIN/5V là bảo đảm ESP32 hoạt động ổn định; cần kiểm tra khả năng cấp nguồn của bo và giải pháp điều áp phù hợp, đặc biệt khi Wi-Fi hoạt động. Không cấp điện đồng thời từ nhiều nguồn khi chưa xác minh mạch chống cấp ngược. Sơ đồ này mô tả chân tín hiệu theo mã nguồn, không thay thế sơ đồ điện được kiểm tra thực tế.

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

Khi sửa chương trình, phân biệt ADC đo thực tế và tâm tham chiếu đang dùng trong firmware. Dùng Serial Monitor 115200 hoặc Admin → Kiểm tra phần cứng → AD Keyboard để đọc mẫu. Không tự đổi ngưỡng nếu chưa đo lại.

## Cài đặt và nạp chương trình

### Cấu trúc mã nguồn

```text
README.md
ESP32_Console/
├── README.md
├── ESP32_S3_Powerpoint/
│   ├── ESP32_S3_Powerpoint.ino  # Firmware trung tâm, 24 nhóm logic
│   ├── CloudConfig.h                   # Mật khẩu Admin / OTA
│   ├── ConsoleTypes.h                  # Kiểu dữ liệu nốt nhạc
│   ├── VirtualKeyboard.h               # Khai báo bàn phím ảo
│   ├── VirtualKeyboard.cpp             # Vẽ và xử lý bàn phím
│   └── WebGamepad.h                    # HTML, CSS, JavaScript nhúng
├── ESP32_C3_Bridge/
│   └── ESP32_C3_Bridge.ino     # Cầu nối ESP-NOW / USB
└── ppt_bridge_TimerOnly.py             # GUI, Serial, COM PowerPoint
docs/
├── HUONG_DAN_MA_NGUON.md               # Kiến trúc, biến, API và luồng xử lý
└── KIEM_THU.md                        # Checklist kiểm tra thực tế
```

Trong gói mã nguồn Clean VI gốc, thư mục `docs/` chứa hai tài liệu riêng; nội dung của chúng đã được gộp đầy đủ vào README này. Hai sketch được đặt tên `ESP32_S3_Powerpoint` và `ESP32_C3_Bridge`. Tên thư mục và tên file `.ino` tương ứng phải giống nhau để Arduino IDE nhận diện đúng. Mã nhận diện firmware trên Web/Serial vẫn là `AUTO-JOIN-HW-2` để không thay đổi chương trình chạy.

### ESP32-S3: cài đặt Arduino IDE và thư viện

1. Cài Arduino IDE 2.x từ [Arduino](https://www.arduino.cc/en/software). Vào File → Preferences → Additional Boards Manager URLs, thêm `https://espressif.github.io/arduino-esp32/package_esp32_index.json` nếu chưa có. Vào Tools → Board → Boards Manager, tìm `esp32` và cài **esp32 by Espressif Systems**. Log biên dịch người dùng cung cấp trước đó sử dụng core 4.0.0; bản dọn mã này chưa được biên dịch lại bằng core đó.
2. Vào Sketch → Include Library → Manage Libraries (hoặc biểu tượng Library Manager), tìm và cài lần lượt: `Adafruit GFX Library`, `Adafruit ST7735 and ST7789 Library`, `Adafruit BusIO`, `U8g2_for_Adafruit_GFX`. SPI, WiFi, WebServer, ArduinoOTA, Preferences và ESP-NOW đi kèm core ESP32.
   - Bàn phím ảo: [VirtualKeyboard-FOR-ESP32](https://github.com/nkhaznh-07/VirtualKeyboard-FOR-ESP32) — nguồn dự án của `nkhaznh-07`. Hai file `VirtualKeyboard.h` và `VirtualKeyboard.cpp` đã được tích hợp cùng sketch ESP32-S3, không cần cài thêm bản trùng trong Library Manager.
3. Giải nén trọn bộ; mở sketch `ESP32_S3_Powerpoint.ino`, giữ các file `.h/.cpp` cùng thư mục.
4. Mở `CloudConfig.h`, đặt hai mật khẩu khác nhau, tối thiểu 12 ký tự. Mặc định để trống để không phát hành mật khẩu thật:

```cpp
#define OTA_PASSWORD ""
#define ADMIN_PASSWORD ""
```

5. Chọn board/cổng COM. Cấu hình tham khảo cho N16R8:

| Tools | Giá trị |
|---|---|
| Board | ESP32S3 Dev Module |
| CPU Frequency | 240 MHz |
| Flash Size | 16 MB |
| PSRAM | OPI PSRAM |
| Flash Mode | QIO, 80 MHz nếu bo hỗ trợ |
| Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS), kiểm tra có phân vùng OTA |
| USB CDC On Boot | Enabled nếu nạp/monitor qua native USB |
| Erase All Flash | Disabled nếu muốn giữ NVS |
| Upload Speed | 921600, giảm 115200 nếu lỗi nạp |

6. Nhấn Verify (dấu tích) để biên dịch, sau đó Upload (mũi tên) để nạp. Mở Serial Monitor 115200; xem thông báo khởi tạo, trạng thái Buzzer và menu TFT. Nếu thiếu COM, dùng cáp dữ liệu, chọn Tools → Port; có thể giữ BOOT, nhấn/thả EN rồi thả BOOT để vào bootloader.

### ESP32-C3: nạp cầu nối

Mở sketch `ESP32_C3_Bridge.ino`, chọn board ESP32C3 Dev Module, cổng COM đúng với C3, nạp firmware. Nếu dùng native USB, kiểm tra USB CDC On Boot. LED onboard GPIO8 active-low. C3 và S3 dùng ESP-NOW kênh 1; Serial C3–PC 460800 baud.

Chọn Flash Size theo module thật (4 MB nếu đúng loại), giữ các tùy chọn khác phù hợp board. Không chọn nhầm cổng COM S3 khi nạp C3.

### Python Bridge: cài đặt trên Windows

1. Cài Python 3 từ [python.org](https://www.python.org/downloads/), tích **Add Python to PATH** nếu trình cài đặt có tùy chọn này. Cần Microsoft PowerPoint desktop đã cài đặt.
2. Mở PowerShell trong thư mục `ESP32_Console` (File Explorer: nhập `powershell` vào thanh địa chỉ).
3. Kiểm tra Python và cài phụ thuộc:

```powershell
py --version
py -m pip install pyserial pywin32
```

Nếu `py` không có nhưng `python` hoạt động, thay `py` bằng `python`. Nếu cả hai không hoạt động, sửa cài đặt Python/PATH rồi mở terminal mới. Script có cơ chế tự cài gói thiếu, nhưng cài trước dễ chẩn đoán lỗi hơn. Không cần Pillow cho luồng slide/timer hiện tại.

4. Đóng Serial Monitor C3, cắm C3 vào PC và chạy:

```powershell
py ppt_bridge_TimerOnly.py
```

Bridge tự quét cổng COM, kiểm tra handshake. Chỉ một chương trình nên mở cổng Serial C3 tại một thời điểm.

## Hướng dẫn sử dụng

### Menu chính và chơi game

UP/DOWN chọn mục; OK nhấn ngắn để xác nhận; giữ OK khoảng 1 giây trong game để thoát theo logic hiện hành. Riêng Presenter sử dụng quy tắc giữ 5 giây như phần điều khiển PowerPoint bên dưới.

| Game | TFT | Web | Mô tả |
|---|:---:|:---:|---|
| Snake | Có | Có | Tối đa 4 rắn, ăn thức ăn và tránh va chạm |
| Tetris | Có | Không có nút chọn | Xếp khối và xóa hàng |
| Pac-Man | Có | Có | Một chủ lượt, ăn chấm và tránh ma |
| Breakout | Có | Không có nút chọn | Điều khiển thanh đỡ, phá gạch |
| Tank Battle | Có | Có | Tối đa 4 xe người chơi và 2 bot; OK bắn |

Mỗi game có điểm và level riêng. Web không có nút Main Menu trong danh sách game; màn hình kết quả vẫn có nút về menu. Game nhiều người chốt thành viên khi bắt đầu, P1 cũng là vị trí điều khiển vật lý theo logic gốc. Không hiểu 4 ghế Web là 4 trận độc lập: mọi người dùng chung một ESP32 và một trạng thái trận.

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

### Wi-Fi và Web Gamepad

- Trên TFT chọn `SETTING` → Wi-Fi → AP hoặc STA. Khởi động máy mặc định tắt Wi-Fi.
- AP: kết nối Wi-Fi `MiniGameConsole_V3`, mật khẩu mặc định `12345678`, truy cập `http://192.168.4.1/`. Đổi `apPass` trong sketch nếu triển khai ngoài môi trường thử nghiệm.
- STA: chọn mạng, nhập mật khẩu qua bàn phím ảo; máy truy cập Web phải cùng mạng và dùng IP hiện trên TFT.
- Trang chơi tự xin P1–P4 theo thứ tự ESP32 nhận yêu cầu, không chọn ghế thủ công. Khi đầy, thông báo và thử lại 3 giây/lần. Heartbeat 750 ms, hết hạn sau 12 giây; ghế của trận có thể được giữ đến hết trận.
- Đổi màu áp dụng tức thời trên Web, lưu riêng vào NVS; tên lưu bằng nút lưu. Màu và tên thuộc ghế, không phải tài khoản. Tab nhân bản có thể sao chép sessionStorage; nên thử bằng thiết bị/trình duyệt hoặc tab độc lập.

Web lấy ảnh RGB565 40.960 byte theo chu kỳ 650 ms (server giới hạn tối thiểu 500 ms); đây là ảnh cập nhật định kỳ, không phải video 30 FPS. Mục tiêu render TFT 30 FPS không phải kết quả đo bảo đảm.

**Trình tự sử dụng:**

1. Bật AP hoặc STA trên TFT. Kết nối điện thoại/máy tính cùng mạng.
2. Mở IP hiển thị trên TFT. Chờ trang tự cấp ghế.
3. Nhập tên, bấm lưu tên; chọn màu để đổi ngay, không tải lại trang.
4. Chọn Snake, Pac-Man hoặc Tank Battle; điều khiển bằng D-pad và OK.
5. Khi kết thúc trận, dùng nút chơi lại hoặc về menu ở màn hình kết quả.

### Wireless PowerPoint Presenter

1. Nạp C3 và S3, cắm C3 vào PC và đóng Serial Monitor C3.
2. Mở presentation trong PowerPoint desktop, ưu tiên bắt đầu Slide Show.
3. Chạy Python Bridge, kiểm tra handshake `BRIDGE:C3:ESP32PPT:1` và trạng thái COM.
4. Trên TFT chọn POWERPOINT; kiểm tra số slide và chỉ báo kết nối.
5. Dùng các nút theo bảng dưới. Khi hoàn tất, giữ OK 5 giây rồi đóng Bridge bằng Exit.

#### Bảng điều khiển PowerPoint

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

#### LED trạng thái ESP32-C3
>>>>>>> 54f9d54 (update source WEB)

| Nhịp LED | Ý nghĩa |
| --- | --- |
| Một nhịp mỗi 1,5 giây | Chờ PC và S3 |
| Hai nhịp mỗi 1,2 giây | PC hoạt động, chờ S3 |
| Ba nhịp mỗi 1,5 giây | S3 hoạt động, chờ PC |
| Sáng liên tục | Cả PC và S3 đang hoạt động |
| Nháy nhanh ngắn | Có lưu lượng truyền nhận |

LED phản ánh heartbeat của hai phía, không tự chứng minh PowerPoint COM đã đọc được slide.

<<<<<<< HEAD
## Luồng mã nguồn và bảo trì

- S3: `setup()` khởi tạo; `loop()` phân phối trạng thái; `hwControl.poll()` đọc ADC; `runPowerPoint()` xử lý nút và đồng hồ; `renderGame()` đẩy framebuffer.
- C3: `processSerialLine()` nhận HELLO?, P hoặc T:Base64; `sendPacketSafe()` gửi ESP-NOW; `onDataRecv()` chuyển NEXT/PREV về PC.
- Python: `serial_reader_loop()` nhận lệnh; `sync_loop()` đọc COM và gửi INDEX/TOTAL.
- Dashboard giới hạn 63 byte ASCII, nằm trong một gói ESP-NOW; header và magic giữ nguyên. Không hỗ trợ gói ảnh hoặc văn bản chia mảnh cũ. Nạp cả hai sketch cùng bộ mã này để kiểm thử đồng bộ.
- `mux` bảo vệ snapshot giữa callback Wi-Fi và loop; framebuffer 40 KiB vẫn cần cho game và đồng hồ.
- Chú thích tiếng Việt giải thích các điểm vào chính; tên biến/hàm và ngưỡng ADC đang hoạt động được giữ để dễ đối chiếu.
=======
TFT chỉ đồng bộ INDEX/TOTAL và timer cục bộ, không truyền ảnh slide. Python Bridge dùng COM của Windows, chưa hỗ trợ macOS/Linux/Canva. Khi vào Presenter, Wi-Fi chuyển sang ESP-NOW; khi thoát, chương trình khôi phục chế độ mạng trước đó.

## Admin Dashboard

Truy cập trực tiếp `http://192.168.4.1/admin` (hoặc IP STA + `/admin`) để không chiếm ghế ngay từ đầu. Đăng nhập bằng `ADMIN_PASSWORD`. Nếu mở Admin từ trang game, ghế Web được nhả sau khi xác thực; vị trí trong trận có thể giữ đến khi kết thúc.

| Tab | Chức năng |
|---|---|
| Tổng quan | Trạng thái, bộ nhớ, uptime, mã firmware |
| Người chơi | Online, tên/màu, điểm, thời gian, chặn/bỏ chặn/kick |
| Kỷ lục | Xem và xóa điểm cao |
| Cấp độ | Chọn từng game 1–10, reset cấp độ |
| Âm thanh | Âm lượng, nhạc nền, test Buzzer |
| Kiểm tra phần cứng | Buzzer, TFT, AD Keyboard |
| Mạng & OTA | IP, RSSI, AP/STA, trạng thái OTA |
| Điều khiển | Kết thúc trận, trở về menu TFT |

Các thao tác có popup xác nhận. Đổi level/xóa kỷ lục yêu cầu menu TFT. Admin có một phiên token, hết hạn sau 15 phút không hoạt động; lần thử sai mật khẩu bị giới hạn 2 giây. Thời gian chơi tích lũy theo ghế, ghi NVS mỗi 30 giây; mất điện có thể mất phần chưa ghi. Chặn theo ID trong RAM, có thể bị vượt bằng ID mới, không phải cơ chế tài khoản vĩnh viễn.

**Bảo mật:** HTTP không mã hóa, ESP-NOW broadcast không mã hóa, chỉ dùng mạng tin cậy. Không mở port quản trị ra Internet. AP có cấu hình tối đa 8 kết nối Wi-Fi, nhưng API vẫn giới hạn 4 ghế game. Một số API trạng thái/ảnh game có thể đọc không cần phiên chơi; không xem đây là hệ thống bảo mật sản xuất.

### Cách quản trị từng chức năng

| Nhu cầu | Thao tác |
| --- | --- |
| Theo dõi trận | Mở Người chơi, xem online, điểm và thời gian; dữ liệu được làm mới định kỳ. |
| Chặn người chơi | Chọn ghế đang có người, bấm chặn, xác nhận; bỏ chặn từ danh sách quản trị. |
| Ngắt kết nối | Chọn kick/ngắt kết nối; người không bị chặn có thể tham gia lại. |
| Đặt level | Về menu TFT, chọn Cấp độ game → game → level 1–10 → xác nhận. |
| Xóa kỷ lục | Về menu TFT, mở Kỷ lục, chọn từng game hoặc tất cả, xác nhận. |
| Âm thanh | Chọn âm lượng, bật/tắt nhạc nền và lưu; dùng Test để kiểm tra Buzzer. |
| Thoát quản trị | Bấm khóa Admin hoặc đóng phiên; dùng `/admin` khi chỉ muốn quản trị. |

Không mở nhiều phiên Admin cùng lúc. Một phiên mới thay thế token cũ.

## Kiểm tra phần cứng

- **Buzzer:** Admin → Kiểm tra phần cứng → Test nhạc PWM. Phát 15 giây trên GPIO7, độ phân giải 8-bit, duty 128/255. Nếu dùng module active-high, thử chế độ chủ động (xung mức cao/thấp). Có nút dừng. Không thử chế độ active-high cho loa thụ động. Đọc PWM attach, Hz, duty trên Web; tín hiệu PWM đúng chưa chứng minh loa phát tiếng. Nếu im lặng, kiểm tra VCC, GND, SIG, loại module, cực tính và nghe thực tế.
- **TFT:** xác nhận test; 8 mẫu đỏ, xanh lá, xanh dương, trắng, đen, lưới, dải màu, chữ/đường chéo, 2 giây/mẫu. Sau 16 giây trở lại menu. Quan sát phần cứng để xác nhận màu, sọc và điểm chết.
- **AD Keyboard:** bắt đầu test, nhả tất cả rồi nhấn/thả LEFT, UP, DOWN, RIGHT, OK. Web hiển thị mã nút và ADC. Đủ 5 nút tự kết thúc; timeout 60 giây. Giữ mỗi nút khoảng 0,3–1 giây.

Test TFT/keyboard có thể kết thúc trận sau xác nhận và mất điểm chưa lưu; không chạy đồng thời hai bài này. Thoát bàn phím ảo nhập Wi-Fi trước khi test. Trong Presenter, WebServer tắt nên không dùng Admin để test.

### Thứ tự kiểm tra khuyến nghị

1. Mở `/admin` và xác thực. Vào Kiểm tra phần cứng.
2. Test TFT: xác nhận, quan sát trực tiếp từng mẫu trên màn hình thật; không chỉ xem trạng thái Web.
3. Test AD Keyboard: nhả nút rồi nhấn/thả đủ 5 nút. Ghi giá trị ADC nếu có nút không nhận.
4. Test Buzzer: chọn đúng loại module, quan sát Hz/duty và nghe thực tế. Dùng Dừng nếu cần.
5. Quay về menu, thử chơi game và mở lại Web để kiểm tra hệ thống phục hồi đúng.

Kết quả hoàn thành chỉ xác nhận chương trình chạy hết quy trình hoặc nhận tín hiệu; Buzzer/TFT không có cảm biến tự xác nhận âm thanh, màu hay điểm chết.

## Cập nhật OTA và thêm game

Đặt `OTA_PASSWORD`, có partition OTA, bật Wi-Fi và đưa thiết bị về menu TFT (không chạy bài test). Trên Arduino IDE chọn cổng OTA `mini-game-console` nếu xuất hiện, upload firmware đã biên dịch; lần đầu phải nạp USB để cài hỗ trợ OTA. Nếu mạng không hỗ trợ discovery hoặc OTA thất bại, dùng USB. Không cắt nguồn khi ghi Flash. Để thêm game C++ cần sửa mã, biên dịch và cập nhật toàn bộ firmware; chưa có cơ chế cài game độc lập.



### Thực hiện cập nhật qua Arduino IDE

1. Lần đầu nạp firmware có OTA qua USB; đặt mật khẩu OTA tối thiểu 12 ký tự và chọn partition có hai vùng ứng dụng OTA.
2. Kết nối S3 và PC cùng mạng (AP/STA), đưa S3 về menu, dừng bài kiểm tra phần cứng.
3. Mở sketch đã sửa, Verify; chọn Tools → Port → cổng mạng `mini-game-console` nếu xuất hiện.
4. Upload, nhập mật khẩu OTA nếu được hỏi, giữ nguồn ổn định đến khi thiết bị khởi động lại.
5. Mở lại Web, Ctrl+F5, kiểm tra menu, Admin và dữ liệu NVS.

Không dùng ArduinoOTA nội bộ như dịch vụ cập nhật Internet công khai. Muốn thêm game độc lập hoặc cập nhật qua Internet cần thiết kế thêm Game Engine hoặc dịch vụ OTA có xác thực firmware; chưa được triển khai.

## Luồng mã nguồn và bảo trì

### 1. Quy ước

- `millis()` tính mili giây; `micros()` tính micro giây. So sánh thời gian bằng hiệu unsigned để xử lý tràn bộ đếm.
- `p`, `slot`: ghế nội bộ 0–3, hiển thị P1–P4. `idx`, `gameSlot`: game 0–4 theo thứ tự Snake, Tetris, Pac-Man, Breakout, Tank.
- `x/y`: tọa độ lưới hoặc pixel tùy hàm; `dx/dy`, `joyX/Y`, `webJoyX/Y`: hướng -1/0/1. `RGB565`: màu 16-bit, `canvas`: bộ đệm ảnh.
- `raw`: giá trị chưa lọc; `stable`: đã chống dội; `pending`: đang chờ xử lý; `last...`: giá trị hoặc mốc trước; `...At`: thời điểm sự kiện; `...Ms/Us`: đơn vị thời gian; `...Dirty`: có thay đổi cần vẽ.
- Chú thích giải thích mục đích, đơn vị, ràng buộc và tác động phụ. Biến vòng lặp ngắn như `i`, `p`, `x` được giải thích trong ngữ cảnh thay vì lặp chú thích trên mọi dòng.

### 2. Đọc firmware S3 theo 24 phần

| Phần | Nội dung | Hàm/kiểu tiêu biểu |
|---|---|---|
| 1 | Input ADC và laser | `InputControllerModule`, `ControlSignal`, `poll`, `classifyWithHysteresis` |
| 2 | Pin, thiết bị, bảng màu | `TFT_*`, `BUZZER_PIN`, `tft`, `server`, `prefs` |
| 3 | State, canvas, game, Web, chẩn đoán | `State`, `gameDraw`, `renderGame`, `updateFPS` |
| 4 | Giao thức PPT | `DataPacket`, `CmdPacket`, timer, hộp thư |
| 5 | Laser | `initLaser`, `setLaser`, `updateGlobalLaser` |
| 6 | Tên Wi-Fi | `sanitizeWifiLabel` |
| 7 | Âm thanh | `initSound`, `triggerNonBlockingTone`, `updateBgm` |
| 8 | Hợp nhất input, kiểm tra phần cứng | `updateInput`, `startHardwareTest`, `updateHardwareTest` |
| 9 | HTTP, cấp ghế, Admin | `handleJoin`, `requirePlayer`, `handleAdminAction` |
| 10 | Bàn phím Wi-Fi | `openVirtualKeyboardWithJoystick`, `vkbDrawCallback` |
| 11 | NVS và Wi-Fi | `loadSettings`, `saveLevels`, `enableWifiApMode` |
| 12 | ESP-NOW | `onDataRecv`, `sendPptCommand` |
| 13 | Menu TFT | `drawMenu`, `drawMenuRow` |
| 14 | Presenter | `startPowerPoint`, `runPowerPoint`, `pptToggleTimer` |
| 15–17 | Cài đặt, Wi-Fi, âm thanh | `runSettingMenu`, `runWifiMenu`, `runSoundMenu` |
| 18 | Tiện ích game | `gameSlot`, `saveResult`, `endGame` |
| 19–23 | Năm game | `startSnake/runSnake`, `startTetris/runTetris`, `startPacman/runPacman`, `startBreakout/runBreakout`, `startTank/runTank` |
| 24 | Khởi tạo và vòng lặp | `startGame`, `setup`, `loop` |

Bắt đầu với `setup()` và `loop()`, sau đó tìm module theo chức năng muốn sửa. Dùng Find trong IDE để tìm tên hàm. Thứ tự khai báo được giữ nguyên để tránh lỗi prototype của Arduino.

### 3. Luồng điều phối

```mermaid
flowchart TD
    A[setup: GPIO, TFT, NVS, menu] --> L[loop]
    L --> B[Laser và thống kê thời gian]
    B --> C[HTTP và OTA nếu đủ điều kiện]
    C --> D{Đang test TFT/ADC?}
    D -->|Có| E[updateHardwareTest và updateBgm]
    D -->|Không| F{Presenter?}
    F -->|Có| G[runPowerPoint]
    F -->|Không| H[updateInput và updateBgm]
    H --> I[Menu / Setting / Result / runGame]
    I --> J[renderGame và updateFPS nếu đang chơi]
    J --> L
    E --> L
    G --> L
```

`State` là nguồn trạng thái chính. Chẩn đoán TFT/ADC dùng cờ `hardwareTest`, tạm chặn điều khiển; âm thanh kiểm tra dùng cờ `buzzerTesting` độc lập. `gameDraw()` đánh dấu canvas bẩn, `renderGame()` gửi khung thay đổi theo lịch mục tiêu. `onDataRecv()` chỉ sao chép gói nhỏ dưới khóa `mux`, không vẽ TFT từ callback Wi-Fi.

### 4. Biến quan trọng và thời gian sống

| Biến | Ý nghĩa |
|---|---|
| `state`, `lastGame`, `menuIndex` | Màn hình hiện tại, game trước, mục menu |
| `score`, `best[5]`, `level[5]` | Điểm trận, kỷ lục và cấp độ theo game |
| `gameCanvas`, `gameDirty`, `nextFrameUs` | Bộ đệm RGB565, cờ thay đổi, lịch render |
| `rawLadderKey`, `stableLadderKey`, `lastAdcMedian` | Nút ADC trước/sau lọc và mẫu trung vị |
| `clients[4]`, `blockedClients[4]`, `webLastSeen[4]` | ID theo ghế, ID bị chặn trong RAM, heartbeat ms |
| `roundMember[4]`, `roundOwner`, `roundNames[4]` | Thành viên/chủ lượt/tên chốt lúc bắt đầu trận |
| `playerNames[4]`, `playerColor[4]`, `recordNames[5]` | Hồ sơ ghế và tên kỷ lục |
| `snakePoints[4]`, `tankPoints[4]` | Điểm riêng theo ghế |
| `played[4]`, `pendingPlay[4]` | Giây đã lưu và mili giây chưa lưu |
| `adminToken`, `adminSeen`, `adminClient` | Token duy nhất, thời điểm hoạt động, ID quản trị |
| `buzzerAttached`, `buzzerHz`, `buzzerDuty` | Kết quả LEDC, tần số, duty 8-bit |
| `hardwareKeys`, `hardwareKeyADC[5]` | Bitmask nút đã nhận và ADC từng nút |
| `pptTimerAccumulatedMs`, `pptTimerStartMs`, `pptTimerRunning` | Timer tích lũy, mốc chạy, cờ chạy |
| `slideTextBuf`, `textUpdated`, `lastPacketMs` | Hộp thư dashboard, cờ dữ liệu mới và heartbeat PPT |

### 5. API HTTP

| Tuyến | Phương thức | Mục đích |
|---|---|---|
| `/`, `/admin` | GET | Giao diện game hoặc Admin độc lập |
| `/join`, `/leave` | POST | Xin/nhả ghế bằng `cid` |
| `/in` | GET | Hướng x/y và OK, `p`, `cid` |
| `/cmd` | GET | `a=start/retry/menu`, tham số game `v` khi start |
| `/profile` | POST | `name` và/hoặc `color`, `p`, `cid` |
| `/status` | GET | Trạng thái game, người chơi, màu, kỷ lục; có `cid` thì kiểm tra ghế |
| `/frame` | GET | RGB565 128 × 160, 40.960 byte, little endian |
| `/admin/login` | POST | `password`, `cid`, trả token |
| `/admin/logout` | POST | `token`, kết thúc phiên |
| `/device`, `/admin/status` | POST | `token`, dữ liệu thiết bị và Admin |
| `/admin/action` | POST | `token`, `action`, `index`, tham số riêng |

Mã HTTP: 200 thành công, 400 tham số sai, 401 phiên Admin không hợp lệ, 403 bị từ chối, 409 phòng đầy/trạng thái xung đột, 423 đang chẩn đoán, 429 giới hạn tần suất, 503 dịch vụ chưa sẵn sàng. Xem handler tương ứng để biết mọi trường dữ liệu thực tế. Không dùng API nội bộ này như một API bảo mật Internet.

Web `join()` tự xin ghế. `refresh()` poll 750 ms, `profileQueue` tuần tự hóa lưu tên/màu. `seatEpoch`, `colorRev`, `nameRev` giúp loại phản hồi cũ. `adminRequest()` đính token trong POST; `mutate()` xin xác nhận trước khi gửi. `refreshDiagnostics()` cập nhật kết quả test riêng, không dựng lại form khi đang thao tác.

### 6. NVS

Namespace `minigame`: `snake/tetris/pacman/breakout/tank` là điểm cao; hậu tố `Lv` lưu cấp độ; `record0..4` là tên kỷ lục. `player0..3`, `color0..3`, `time0..3` lưu hồ sơ và tổng giây theo ghế. `vol`, `bgm`, `ssid`, `pass` lưu âm lượng, nhạc nền, Wi-Fi. Không đổi tên khóa nếu cần giữ dữ liệu firmware cũ; không bật Erase All Flash khi nâng cấp thông thường.

### 7. Presenter và C3

Python gửi `HELLO?` để nhận diện C3; `P` heartbeat; `T:<Base64>` chứa dashboard ASCII ngắn. C3 giải mã và gửi DataPacket magic 0x5A77, type 2 dashboard hoặc 3 ping, header 8 byte + payload thật. S3 gửi CmdPacket magic 0x5A78, cmd 1 NEXT, 2 PREV, 3 PONG, checksum `cmd ^ 0xAA`. C3 chuyển NEXT/PREV thành dòng `CMD:NEXT` / `CMD:PREV`. Python nhận lệnh và gọi COM PowerPoint. Không đổi tốc độ 460800, kênh 1 hoặc cấu trúc gói ở riêng một đầu.

### 8. Khi sửa hoặc thêm chức năng

- Thay phần cứng: kiểm tra bảng GPIO, cực tính và ADC; không sửa ngưỡng chỉ theo phỏng đoán.
- Thêm game: cần bổ sung state, gameSlot/keyFor, tên/màu, NVS, khởi tạo, update, render và menu phù hợp; rà soát mọi mảng kích thước 5 và các danh sách Web/JSON. Không chỉ thêm một nút HTML.
- Thêm Admin action: xác thực `requireAdmin()` trước, kiểm tra tham số/trạng thái, trả lỗi rõ ràng và dùng popup xác nhận cho thao tác thay đổi dữ liệu.
- Chẩn đoán: không dùng delay dài trong loop; giữ HTTP/laser hoạt động và tránh ghi đè TFT khi đang test.
- Sau sửa chạy checklist, kiểm tra biên dịch cả S3/C3, thử phần cứng, ghi nhận kết quả thật. Không tự nhận PASS nếu chưa kiểm thử.
>>>>>>> 54f9d54 (update source WEB)

### Dọn dẹp bộ nhớ

Các mảng ảnh (4 × 158 × 126 × 2 byte), ảnh thu nhỏ, dòng ghi chú và ba mảng chữ 2048 byte được thay bằng hộp thư dashboard 64 byte. Tổng dung lượng khai báo giảm **206,120 byte** (chưa tính bitmap và biến trạng thái đã xóa). Đây là phép tính kích thước mảng trong source, không phải mức heap thực tế tăng lên; trình biên dịch có thể đã loại bỏ một số mảng không dùng. C3 giảm bộ đệm giải mã từ 2048 xuống 64 byte. Giữ nguyên bộ đệm Serial và framebuffer đang dùng.

<<<<<<< HEAD
=======
Đây là thay đổi đã mô tả trong README nguồn của luồng Presenter, không phải mức tiết kiệm RAM mới của bản Clean VI.

>>>>>>> 54f9d54 (update source WEB)
## Tối ưu hiệu năng

- Một framebuffer `GFXcanvas16` 128×160 RGB565 dùng chung, dữ liệu pixel 40.960 byte (40 KiB).
- Game có lịch render mục tiêu 30 FPS (~33,33 ms), chỉ đẩy khung hình khi dirty và bỏ qua slot trễ; không bảo đảm FPS thực tế cố định.
- PowerPoint chỉ cập nhật vùng đồng hồ, trạng thái, tiến độ và chỉ báo kết nối khi thay đổi.
- Âm thanh dùng LEDC và lịch phát nốt không chặn; không khẳng định toàn bộ firmware không còn delay.
- Có đường vẽ trực tiếp dự phòng khi bộ đệm canvas không cấp phát được.
- `GAME_SPI_CLOCK` mặc định 27 MHz; chỉ tăng sau khi kiểm thử màn hình thực tế.
- `GAME_DEBUG` bật thống kê FPS, thời gian render/update, heap, PSRAM và số slot bỏ lỡ qua Serial Monitor S3.

<<<<<<< HEAD
Chưa có số liệu benchmark FPS, độ trễ hoặc bộ nhớ đo trên thiết bị được cung cấp; không coi mục tiêu 30 FPS là kết quả đo. Người dùng đã xác nhận các yêu cầu kiểm thử chức năng của firmware sau hiệu chuẩn đạt yêu cầu.
=======
Chưa có số liệu benchmark FPS, độ trễ hoặc bộ nhớ đo trên thiết bị được cung cấp; không coi mục tiêu 30 FPS là kết quả đo. Việc xác nhận hiệu chuẩn ở firmware trước không thay thế kiểm thử bản Clean VI hiện tại.

- Web lấy framebuffer khoảng 650 ms/lần, không phải video 30 FPS.
- Bài kiểm tra phần cứng dùng lịch thời gian, không chặn vòng lặp bằng delay dài.
>>>>>>> 54f9d54 (update source WEB)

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
<<<<<<< HEAD
=======
| Failed uploading: no upload port provided | Chọn Tools → Port → COM đúng; kiểm tra cáp dữ liệu, BOOT/EN. |
| Admin không vào được | Mật khẩu trong CloudConfig.h phải ít nhất 12 ký tự; nạp lại firmware, dùng `/admin`, tránh phiên khác thay token. |
| Web vẫn hiện giao diện cũ | Ctrl+F5; kiểm tra mã `AUTO-JOIN-HW-2` và board vừa nạp. |
| Phòng đầy | Đóng tab không dùng, chờ ghế hết hạn/đợi trận kết thúc; Admin dùng `/admin`. |
| Màu chưa lưu | Kiểm tra ghế còn hợp lệ, mạng ổn định và phản hồi lưu; thử tải lại sau khi lưu xong. |
| Test Buzzer không tiếng | Kiểm tra VCC/GND/SIG GPIO7, đúng passive/active-high, Hz/duty; tín hiệu PWM đúng không bảo đảm module phát âm. |
| Test TFT không chạy | Kiểm tra đã thoát bàn phím Wi-Fi, không có bài test khác, xác nhận kết thúc trận nếu cần; quan sát TFT thật. |
| OTA không hiện cổng | Kiểm tra partition OTA, mật khẩu, AP/STA, cùng mạng; về menu và dừng test; dùng USB dự phòng. |
| PSRAM không nhận | Chọn đúng loại OPI cho N16R8, không khai báo dung lượng vượt phần cứng. |

## Kiểm thử và xác nhận kết quả

Các mục dưới đây là kế hoạch kiểm thử trên phần cứng; chưa đánh dấu PASS khi chưa quan sát thực tế. Kiểm tra tĩnh của bản dọn mã không thay thế bước này.

| ID | Kịch bản | Kết quả kỳ vọng | Thực tế |
|---|---|---|---|
| TC01 | Verify firmware S3 với core 4.0.0 | Biên dịch thành công, có file BIN | Chưa test |
| TC02 | Verify C3 | Biên dịch thành công | Chưa test |
| TC03 | Nạp S3, khởi động | TFT menu, Serial 115200 | Chưa test |
| TC04 | Nhấn từng nút vật lý | Đúng LEFT/UP/DOWN/RIGHT/OK | Chưa test |
| TC05 | Chạy từng game | Điều khiển, điểm, thắng/thua đúng | Chưa test |
| TC06 | Bật AP, mở 4 trình duyệt độc lập | Tự nhận P1–P4 | Chưa test |
| TC07 | Mở người thứ 5 | Báo phòng đầy | Chưa test |
| TC08 | Mở `/admin` khi đủ 4 ghế | Admin không chiếm ghế | Chưa test |
| TC09 | Nhập mật khẩu sai/đúng | Từ chối/cho phép phù hợp | Chưa test |
| TC10 | Đổi màu nhiều lần khi đang poll | Không giật về màu cũ, lưu được | Chưa test |
| TC11 | Chặn/bỏ chặn/kick | Đúng ID và ghế, điều khiển bị từ chối khi chặn | Chưa test |
| TC12 | Theo dõi trận, điểm, thời gian | Admin cập nhật dữ liệu | Chưa test |
| TC13 | Đổi level 1/10 ở menu | Giá trị được lưu và áp dụng | Chưa test |
| TC14 | Test PWM 15 s ở menu và khi chơi | PWM hoạt động, nghe tiếng nếu buzzer thụ động phù hợp | Chưa test |
| TC15 | Test active-high nếu đúng loại module | Xung mức cao/thấp, tự dừng | Chưa test |
| TC16 | Dừng Buzzer giữa chừng | Im tiếng test, không treo loop | Chưa test |
| TC17 | Test TFT từ game sau xác nhận | 8 mẫu/16 s, trở về menu | Chưa test |
| TC18 | Test 5 nút ADC | Nhấn/thả đủ, hiển thị giá trị ADC và tự kết thúc | Chưa test |
| TC19 | Timeout ADC và dừng test | Thoát test, không sót input | Chưa test |
| TC20 | Tắt/bật nguồn | Hồ sơ, màu, điểm và level giữ nếu không xóa NVS | Chưa test |
| TC21 | STA và ArduinoOTA | Kết nối đúng mạng; cập nhật ở menu khi đủ điều kiện | Chưa test |
| TC22 | C3 + Python + PPT | Nhận COM handshake, chuyển slide đúng | Chưa test |
| TC23 | UP/DOWN/OK trong PPT | Reset, toggle timer; OK ngắn không đổi slide, giữ 5 s thoát | Chưa test |
| TC24 | Thoát Presenter | Khôi phục mạng và Web theo chế độ trước | Chưa test |

Ghi thêm board/core/thư viện, ngày chạy, log Serial và ảnh/video nếu có. Nếu test Buzzer/TFT chưa đạt, ghi nhận lỗi thực tế thay vì chỉ dựa vào trạng thái `complete` trên Web.

### Kết quả đã thực hiện cho bản dọn mã

| Kiểm tra | Kết quả |
|---|---|
| Đối chiếu token C++ và chỉ thị tiền xử lý với ZIP nguồn | PASS |
| Đối chiếu AST Python và JavaScript với ZIP nguồn | PASS |
| Kiểm tra cú pháp JavaScript bằng Node.js | PASS |
| Đối chiếu HTML/CSS nguyên bản | PASS |
| Mô phỏng JavaScript: cấp P1, mở dropdown, phản hồi cũ, đổi màu liên tục | PASS |
| Mô phỏng C++ trích hàm chẩn đoán: Buzzer, 8 mẫu TFT, 5 nút ADC, timeout và lỗi PWM | PASS |
| Mô phỏng C++ trích hàm cấp ghế: P1–P4, phòng đầy, Admin, chặn, tái kết nối | PASS |

Các mô phỏng dùng đối tượng GPIO/TFT/HTTP và thời gian giả; không phải biên dịch Arduino toàn bộ hoặc kết quả đo trên thiết bị.

Bản này được chỉnh từ `MINI_GAME_CONSOLE_ADMIN_AUTO_JOIN_FIX.zip`: thêm chú thích tiếng Việt cho hàm, nhóm biến, luồng hoạt động; tách các đoạn dày đặc và chuẩn hóa tài liệu. Giữ tên hàm/biến, cấu hình, logic game, API, giao thức và chuỗi giao diện hiện hành để hạn chế hồi quy. Các nhánh dự phòng joystick/nút số/cảm ứng vẫn giữ nguyên; không xóa chức năng chưa được chứng minh là thừa. HTML/CSS nhúng vẫn giữ nội dung gốc để tránh đổi giao diện.

Kiểm tra tĩnh: đối chiếu token C++ ngoài comment/khoảng trắng, đối chiếu AST Python và JavaScript, kiểm tra cú pháp JavaScript, tính toàn vẹn ZIP. Đây không phải xác nhận biên dịch toàn firmware hay kiểm thử thiết bị thật. Đặc biệt Buzzer, TFT, kết nối 4 người và Presenter cần xác nhận lại theo checklist.
>>>>>>> 54f9d54 (update source WEB)

## Giới hạn và an toàn

- Python Bridge hiện phụ thuộc Windows và Microsoft PowerPoint COM; không công bố hỗ trợ macOS, Linux hoặc PowerPoint Web.
- ESP-NOW broadcast hiện không mã hóa; AP có mật khẩu mặc định và Web Gamepad không nên được công khai ra Internet.
- Không có chức năng xem trước ảnh slide trong luồng đồng bộ hiện tại.
- Khi dùng pin Li-ion, cần mạch bảo vệ, sạc và ổn áp phù hợp; không cấp điện áp pin trực tiếp vào chân 3.3 V nếu vượt thông số board.
<<<<<<< HEAD
=======
- Web Admin chỉ có một phiên; danh sách chặn trong RAM, dựa trên ID trình duyệt, không phải xác thực danh tính. Thời gian chơi lưu theo ghế, không phải lịch sử tài khoản.
- Cấu hình AP tối đa 8 thiết bị nhưng chỉ 4 ghế game, không bảo đảm 8 kết nối đồng thời trong mọi điều kiện mạng.
- Không công bố khả năng Web OTA, Cloud OTA, game store hay ảnh preview slide khi mã nguồn chưa có.
- Không cấp tải laser trực tiếp từ GPIO nếu vượt thông số; sử dụng mạch điều khiển phù hợp.

## Nguồn tham khảo và ghi công

- Bàn phím ảo trên TFT (nhập mật khẩu Wi-Fi): [VirtualKeyboard-FOR-ESP32](https://github.com/nkhaznh-07/VirtualKeyboard-FOR-ESP32) — dự án của `nkhaznh-07`. Cảm ơn tác giả đã chia sẻ mã nguồn. Module được tích hợp trong `ESP32_S3_Powerpoint/VirtualKeyboard.h` và `ESP32_S3_Powerpoint/VirtualKeyboard.cpp`.
- Việc sử dụng và phân phối mã của bên thứ ba cần tuân theo điều khoản giấy phép của dự án gốc; ghi công không thay thế các nghĩa vụ giấy phép.
>>>>>>> 54f9d54 (update source WEB)

## Giấy phép

Dự án phục vụ mục đích học tập, nghiên cứu hệ thống nhúng IoT và phát triển cá nhân. Chưa có giấy phép mã nguồn mở cụ thể được cung cấp; các thư viện bên thứ ba tuân theo giấy phép riêng của chúng.
