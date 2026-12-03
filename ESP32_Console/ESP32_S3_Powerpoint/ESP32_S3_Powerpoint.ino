// FIRMWARE ESP32-S3 — bộ điều khiển trung tâm.
// Đọc README.md và docs/HUONG_DAN_MA_NGUON.md trước khi chỉnh sửa.
// Quy ước: millis() = ms, micros() = µs, màu TFT = RGB565, ghế p = 0..3.
// Giữ thứ tự State, chỉ số game, GPIO, API và khóa NVS để tương thích.

#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoOTA.h>
#include "CloudConfig.h"
#include <esp_ota_ops.h>
#include <esp_system.h>
#include "WebGamepad.h"
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>
#include <vector>
#include <math.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <U8g2_for_Adafruit_GFX.h>
#include "VirtualKeyboard.h"
#include "ConsoleTypes.h"

// =========================================================================
// [1. MODULE ĐIỀU KHIỂN] - 5 NÚT ANALOG KEYES / JOYSTICK & NÚT LASER
// =========================================================================
#define USE_BUTTON_PAD 1
#define USE_ADC_5BTN_LADDER 1

constexpr int BTN_SIG_PIN   = 4;   // Chân OUT của Keyes_AD_Key (ADC1)
constexpr int LASER_BTN_PIN = 2;   // Nút nhấn điều khiển Laser (INPUT_PULLUP -> GND)
constexpr int LASER_PIN     = 42;  // Chân điều khiển module Laser
// Cực tính GPIO laser; fallback giữ OK đang tắt.
constexpr bool LASER_ACTIVE_HIGH = true;
constexpr bool LASER_HOLD_OK_FALLBACK = false;

// Chân joystick dự phòng; không dùng khi USE_BUTTON_PAD = 1.
constexpr int JOY_X_PIN  = 4;
constexpr int JOY_Y_PIN  = 5;
constexpr int JOY_SW_PIN = 6;

// Chân nút số dự phòng; không dùng khi USE_ADC_5BTN_LADDER = 1.
constexpr int BTN_UP_PIN    = 4;
constexpr int BTN_DOWN_PIN  = 5;
constexpr int BTN_LEFT_PIN  = 15;
constexpr int BTN_RIGHT_PIN = 16;
constexpr int BTN_OK_PIN    = 6;

// Gói sự kiện đầu vào: moveX/moveY (-1, 0, 1), shortClick/longHold (OK), isPressed (đang giữ), laserActive (công tắc laser).
struct ControlSignal {
  int moveX;
  int moveY;
  bool shortClick;
  bool longHold;
  bool isPressed;
  bool laserActive;
};

class InputControllerModule {
private:
  // Tâm ADC joystick; rawSW/stableSW chống dội OK, longFired tránh phát giữ nhiều lần.
  int centerX = 2048, centerY = 2048;
  bool rawSW = false, stableSW = false, longFired = false;
  // Các mốc millis() theo dõi dội nút và thời điểm bắt đầu giữ.
  uint32_t rawChanged = 0, pressAt = 0;
  // Trạng thái thô/ổn định của công tắc laser.
  bool rawLaserBtn = false, stableLaserBtn = false;
  uint32_t laserRawChanged = 0;
  // Mẫu đầu vào gần nhất; lastPollMs giới hạn chu kỳ quét.
  ControlSignal lastSig = {0, 0, false, false, false, false};
  uint32_t lastPollMs = 0;
  // Mã nút ADC thô/đã chống dội; lastAdcMedian giữ giá trị đo.
  int rawLadderKey = 0, stableLadderKey = 0;
  int lastAdcMedian = 0;
public:
  // Trả về trung vị ADC lần lấy mẫu gần nhất, phục vụ chẩn đoán.
  int adcMedian() const {
    return lastAdcMedian;
  }
  // Trả về mã nút đã ổn định: 0 nhả, 1 LEFT, 2 UP, 3 DOWN, 4 RIGHT, 5 OK.
  int ladderKey() const {
    return stableLadderKey;
  }
private:
  // Mốc đổi nút và lặp hướng; thời gian tính theo ms.
  uint32_t ladderChangedAt = 0, keyRepeatAt = 0;
  static constexpr int DEADZONE = 650;
  static constexpr uint32_t DEBOUNCE_MS = 70;
  static constexpr uint32_t KEY_REPEAT_MS = 350;
  static constexpr uint32_t LONG_PRESS_MS = 1000;

  // Đọc mức điện của công tắc laser; LOW nghĩa là đang nhấn.
  bool readRawLaserSwitch() {
    if (LASER_BTN_PIN < 0) return false;
    return (digitalRead(LASER_BTN_PIN) == LOW);
  }

  // Quy đổi ADC trục joystick dự phòng thành -1, 0, 1 theo vùng chết.
  int readAxis(int pin, int center) {
    int d = analogRead(pin) - center;
    return abs(d) < DEADZONE ? 0 : (d < 0 ? -1 : 1);
  }

  // Phân loại ADC: tâm tham chiếu 0, 455, 1068, 1702, 2536;
  // Khi nhả nút khoảng 4095. Phân loại không thay đổi trạng thái ẩn;
  // poll() lấy mẫu một lần, các hàm phụ không can thiệp phép đo.
  // Trả mã 0=nhả, 1=LEFT, 2=UP, 3=DOWN, 4=RIGHT, 5=OK.
  // Lấy 9 mẫu ADC, sắp xếp rồi trả trung vị để giảm nhiễu.
  int readLadderButton() {
    uint16_t samples[9];
    for (uint8_t i = 0; i < 9; ++i) {
      samples[i] = analogRead(BTN_SIG_PIN);
      delayMicroseconds(180);
    }
    for (uint8_t i = 1; i < 9; ++i) {
      uint16_t x = samples[i];
      uint8_t j = i;
      while (j && samples[j - 1] > x) {
        samples[j] = samples[j - 1];
        --j;
      }
      samples[j] = x;
    }
    return samples[4]; // Giá trị trung vị ADC thô
  }

  // Phân loại ADC theo ngưỡng hiệu chuẩn và vùng trễ 70 để tránh nhảy nút.
  int classifyWithHysteresis(int value, int previous) {
    // Giá trị tâm đã đo: 0, 455, 1068, 1702, 2536.
    // Ngưỡng giữa làm tròn xuống; giữ ngưỡng nhả nút hiện có (chưa đo).
    // Ngưỡng đã hiệu chuẩn trên KEYES; không đổi nếu chưa đo lại phần cứng.
    const int thresholds[] = {227, 761, 1385, 2119, 3507};
    int key = value >= thresholds[4] ? 0 :
              value <= thresholds[0] ? 1 :
              value <= thresholds[1] ? 2 :
              value <= thresholds[2] ? 3 :
              value <= thresholds[3] ? 4 : 5;
    if (key == previous) return key;
    int boundary = -1;
    if ((previous == 0 && key == 5) || (previous == 5 && key == 0)) boundary = thresholds[4];
    else if ((previous == 1 && key == 2) || (previous == 2 && key == 1)) boundary = thresholds[0];
    else if ((previous == 2 && key == 3) || (previous == 3 && key == 2)) boundary = thresholds[1];
    else if ((previous == 3 && key == 4) || (previous == 4 && key == 3)) boundary = thresholds[2];
    else if ((previous == 4 && key == 5) || (previous == 5 && key == 4)) boundary = thresholds[3];
    if (boundary >= 0 && abs(value - boundary) < 70) return previous;
    return key;
  }
public:
  // Khởi tạo các chân đầu vào, độ phân giải ADC và trạng thái chống dội.
  void begin() {
    analogReadResolution(12);
    if (LASER_BTN_PIN >= 0) {
      pinMode(LASER_BTN_PIN, INPUT_PULLUP);
      rawLaserBtn = stableLaserBtn = readRawLaserSwitch();
      laserRawChanged = millis();
    }
#if USE_BUTTON_PAD == 0
    pinMode(JOY_SW_PIN, INPUT_PULLUP);
    analogSetPinAttenuation(JOY_X_PIN, ADC_11db);
    analogSetPinAttenuation(JOY_Y_PIN, ADC_11db);
    calibrateCenter();
#elif USE_ADC_5BTN_LADDER == 1
    pinMode(BTN_SIG_PIN, INPUT);
    analogSetPinAttenuation(BTN_SIG_PIN, ADC_11db);
    stableLadderKey = 0;
    rawLadderKey = 0;
    ladderChangedAt = millis();
    keyRepeatAt = ladderChangedAt;
#else
    pinMode(BTN_UP_PIN, INPUT_PULLUP);
    pinMode(BTN_DOWN_PIN, INPUT_PULLUP);
    pinMode(BTN_LEFT_PIN, INPUT_PULLUP);
    pinMode(BTN_RIGHT_PIN, INPUT_PULLUP);
    pinMode(BTN_OK_PIN, INPUT_PULLUP);
#endif
#if USE_ADC_5BTN_LADDER == 1 && USE_BUTTON_PAD == 1
    rawSW = stableSW = false; // OK chỉ đổi theo trạng thái ADC đã chống dội
#else
    rawSW = stableSW = readRawSelectButton();
#endif
    rawChanged = millis();
    lastPollMs = millis();
  }

  // Lấy trung bình vị trí giữa joystick ở cấu hình dự phòng.
  void calibrateCenter() {
#if USE_BUTTON_PAD == 0
    long sx = 0, sy = 0;
    for (int i = 0; i < 35; i++) {
      sx += analogRead(JOY_X_PIN);
      sy += analogRead(JOY_Y_PIN);
      delay(3);
    }
    centerX = sx / 35;
    centerY = sy / 35;
#endif
  }

  // Đọc trạng thái nút OK theo cấu hình phần cứng đang chọn.
  bool readRawSelectButton() {
#if USE_BUTTON_PAD == 0
    return (digitalRead(JOY_SW_PIN) == LOW);
#elif USE_ADC_5BTN_LADDER == 1
    return (stableLadderKey == 5);
#else
    return (digitalRead(BTN_OK_PIN) == LOW);
#endif
  }

  // Trả giá trị trục X tương đương, dùng cả khi khởi tạo ngẫu nhiên.
  int readRawX() {
#if USE_BUTTON_PAD == 0
    return analogRead(JOY_X_PIN);
#elif USE_ADC_5BTN_LADDER == 1
    if (stableLadderKey == 1) return 0;
    if (stableLadderKey == 4) return 4095;
    return 2048;
#else
    if (digitalRead(BTN_LEFT_PIN) == LOW) return 0;
    if (digitalRead(BTN_RIGHT_PIN) == LOW) return 4095;
    return 2048;
#endif
  }

  // Chống dội công tắc laser và trả trạng thái kích hoạt.
  bool pollLaserButton() {
    uint32_t now = millis();
    bool rl = readRawLaserSwitch();
    if (rl != rawLaserBtn) {
      rawLaserBtn = rl;
      laserRawChanged = now;
    }
    if (rawLaserBtn != stableLaserBtn && (now - laserRawChanged >= DEBOUNCE_MS)) {
      stableLaserBtn = rawLaserBtn;
    }
    bool active = stableLaserBtn;
    if (LASER_HOLD_OK_FALLBACK && stableSW && (now - pressAt >= 650)) {
      active = true;
    }
    return active;
  }

  // Quét đầu vào định kỳ; phát sự kiện hướng, nhấn ngắn và giữ OK.
  ControlSignal poll() {
    uint32_t now = millis();
    if (now - lastPollMs < 20) {
      ControlSignal idle = lastSig;
      idle.moveX = idle.moveY = 0;
      idle.shortClick = idle.longHold = false;
      idle.laserActive = pollLaserButton();
      lastSig = idle;
      return idle;
    }
    lastPollMs = now;
    ControlSignal sig = {0, 0, false, false, false, false};

#if USE_BUTTON_PAD == 0
    sig.moveX = readAxis(JOY_X_PIN, centerX);
    sig.moveY = readAxis(JOY_Y_PIN, centerY);
#elif USE_ADC_5BTN_LADDER == 1
    // Keyes AD Keyboard: một dây OUT tới GPIO4. Lấy mẫu, phân loại,
    // chống dội rồi tạo sự kiện điều hướng từ trạng thái ổn định.
    const int adcMedian = readLadderButton();
    lastAdcMedian = adcMedian;
    const int candidate = classifyWithHysteresis(adcMedian, stableLadderKey);
    if (candidate != rawLadderKey) {
      rawLadderKey = candidate;
      ladderChangedAt = now;
    }
    bool keyChanged = false;
    if (rawLadderKey != stableLadderKey &&
        (now - ladderChangedAt >= DEBOUNCE_MS)) {
      stableLadderKey = rawLadderKey;
      keyChanged = true;
      keyRepeatAt = now;
    }
    const int key = stableLadderKey;

    // Thứ tự nút trên module:
    // SW1=LEFT, SW2=UP, SW3=DOWN, SW4=RIGHT, SW5=OK.
    bool movementEvent = keyChanged ||
        (key >= 1 && key <= 4 && (now - keyRepeatAt >= KEY_REPEAT_MS));
    if (movementEvent) {
      if (key == 1) sig.moveX = -1;
      else if (key == 4) sig.moveX = +1;
      else if (key == 2) sig.moveY = -1;
      else if (key == 3) sig.moveY = +1;
      keyRepeatAt = now;
    }
    bool r = (key == 5);

#else
    if (digitalRead(BTN_LEFT_PIN) == LOW) sig.moveX = -1;
    else if (digitalRead(BTN_RIGHT_PIN) == LOW) sig.moveX = 1;
    if (digitalRead(BTN_UP_PIN) == LOW) sig.moveY = -1;
    else if (digitalRead(BTN_DOWN_PIN) == LOW) sig.moveY = 1;
    bool r = (digitalRead(BTN_OK_PIN) == LOW);
#endif
#if USE_BUTTON_PAD == 0
    bool r = (digitalRead(JOY_SW_PIN) == LOW);
#endif
    if (r != rawSW) {
      rawSW = r;
      rawChanged = now;
    }
    if (rawSW != stableSW && (USE_BUTTON_PAD == 1 && USE_ADC_5BTN_LADDER == 1 || now - rawChanged >= DEBOUNCE_MS)) {
      stableSW = rawSW;
      if (stableSW) {
        pressAt = now;
        longFired = false;
      } else {
        if (!longFired && now - pressAt < LONG_PRESS_MS) {
          sig.shortClick = true;
        }
      }
    }
    if (stableSW && !longFired && now - pressAt >= LONG_PRESS_MS) {
      longFired = true;
      sig.longHold = true;
    }
    sig.isPressed = stableSW;
    sig.laserActive = pollLaserButton();
    lastSig = sig;
    return sig;
  }
};

InputControllerModule hwControl;

// =========================================================================
// [2. CẤU HÌNH PHẦN CỨNG TFT, BUZZER & BẢNG MÀU DEEP NAVY]
// =========================================================================
// Các chân SPI của TFT; CS chọn chip, DC chọn dữ liệu/lệnh, RST reset.
constexpr int TFT_CS_PIN = 10, TFT_DC_PIN = 9, TFT_RST_PIN = 8;
// MOSI truyền dữ liệu, SCLK truyền xung đồng hồ.
constexpr int TFT_MOSI_PIN = 11, TFT_SCLK_PIN = 12;
// GPIO tín hiệu PWM Buzzer.
constexpr int BUZZER_PIN = 7;

// Kích thước vùng vẽ TFT tính bằng pixel.
constexpr int W = 128, H = 160;
// Giữ SPI 27 MHz; chỉ thử 40 MHz sau khi kiểm tra màn hình thực tế.
#ifndef GAME_SPI_CLOCK
#define GAME_SPI_CLOCK 27000000UL
#endif
#ifndef GAME_DEBUG
#define GAME_DEBUG 1
#endif
// Tần số SPI (Hz); SAFE_* là vùng hiển thị an toàn theo pixel.
constexpr uint32_t SPI_CLOCK = GAME_SPI_CLOCK;
constexpr int SAFE_X = 2, SAFE_Y = 2, SAFE_W = 124, SAFE_H = 156;

// Địa chỉ broadcast ESP-NOW; WIFI_CHANNEL và MAX_PAYLOAD phải khớp C3.
uint8_t c3PeerMac[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
#define WIFI_CHANNEL 1
#define MAX_PAYLOAD 180

// Đối tượng thiết bị: TFT, font U8g2, bàn phím ảo, NVS và HTTP cổng 80.
Adafruit_ST7735 tft(TFT_CS_PIN, TFT_DC_PIN, TFT_RST_PIN);
U8G2_FOR_ADAFRUIT_GFX u8g2;
VirtualKeyboard vkb;
Preferences prefs;
WebServer server(80);
// Cờ dịch vụ HTTP/OTA; webFrameAt là mốc giới hạn gửi ảnh (ms).
bool webServerRunning = false;
bool otaReady = false;
uint32_t webFrameAt = 0;

// Bảng màu Deep Navy (#080C14) tương phản cao
constexpr uint16_t BG_NAVY      = 0x0842; // #080C14
constexpr uint16_t PANEL_NAVY   = 0x10A5; // #101528
constexpr uint16_t BORDER_NAVY  = 0x296A; // #282D50
constexpr uint16_t MUTED_SLATE  = 0x8C71; // #888D88

constexpr uint16_t COLOR_SNAKE      = 0x072F; // #00E676 Xanh ngọc
constexpr uint16_t COLOR_TETRIS     = 0x073F; // #00E5FF Xanh Cyan
constexpr uint16_t COLOR_PACMAN     = 0xFEC0; // #FFD600 Vàng hổ phách
constexpr uint16_t COLOR_BREAKOUT   = 0xFB60; // #FF6D00 Cam san hô
constexpr uint16_t COLOR_POWERPOINT = 0xD01F; // #D500F9 Tím Neon
constexpr uint16_t COLOR_SETTING    = 0xEF7D; // #ECEFF1 Trắng bạc

constexpr uint16_t BLACK   = BG_NAVY;
constexpr uint16_t WHITE   = COLOR_SETTING;
constexpr uint16_t GREEN   = COLOR_SNAKE;
constexpr uint16_t CYAN    = COLOR_TETRIS;
constexpr uint16_t YELLOW  = COLOR_PACMAN;
constexpr uint16_t ORANGE  = COLOR_BREAKOUT;
constexpr uint16_t MAGENTA = COLOR_POWERPOINT;
constexpr uint16_t BLUE    = 0x2C7F;
constexpr uint16_t CORAL   = 0xFA68;
constexpr uint16_t GRAY    = MUTED_SLATE;
constexpr uint16_t NAVY    = PANEL_NAVY;

// =========================================================================
// [3. TRẠNG THÁI HỆ THỐNG & BIẾN TOÀN CỤC]
// =========================================================================
// Máy trạng thái: một màn hình/chế độ hoạt động tại một thời điểm.
enum State {
  MENU, SNAKE, TETRIS, PACMAN, BREAKOUT, TANK, RESULT,
  POWERPOINT,
  SETTING, SET_WIFI, SET_WIFI_SCAN, SET_SOUND
};

// state là chế độ hiện tại, lastGame ghi nhớ game vừa kết thúc.
State state = MENU, lastGame = MENU;

// Chỉ cấp phát một canvas; thiếu heap thì vẽ trực tiếp lên TFT.
// Canvas RGB565 128 × 160 = 40.960 byte; tái sử dụng suốt thời gian chạy.
GFXcanvas16* gameCanvas = nullptr;
bool gameDirty = false; // Có thay đổi pixel cần gửi lên TFT.
// Mốc lịch khung hình và thống kê tính theo micro giây.
uint32_t nextFrameUs = 0, lastFrameUs = 0, statsStartUs = 0;
// Bộ đếm khung, khoảng cách khung lớn nhất, thời gian render/logic lớn nhất và khung bị bỏ.
uint32_t frames = 0, frameMax = 0, frameMinFpsInterval = 0, renderMax = 0, logicMax = 0, missedFrames = 0;
// Tổng thời gian đo (µs), dùng tính trung bình; logicSamples/intervalSamples là số mẫu.
uint64_t frameSum = 0, renderSum = 0, logicSum = 0;
uint32_t logicSamples = 0, intervalSamples = 0;
// Phần dư lịch 33.333 µs để gần đúng 30 FPS.
uint8_t frameFraction = 0;
// Kiểm tra state có thuộc một trong năm trò chơi hay không.
bool isGame() {
  return state == SNAKE || state == TETRIS || state == PACMAN || state == BREAKOUT || state == TANK;
}
// Lấy bề mặt vẽ canvas hoặc TFT trực tiếp, đánh dấu khung hình đã đổi.
Adafruit_GFX& gameDraw() {
  gameDirty = true;
  return gameCanvas && gameCanvas->getBuffer() ? static_cast<Adafruit_GFX&>(*gameCanvas) : static_cast<Adafruit_GFX&>(tft);
}
// Đặt lại bộ lập lịch khung hình và thống kê hiệu năng.
void resetFrameClock() {
  nextFrameUs = micros();
  lastFrameUs = 0;
  frameFraction = 0;
  gameDirty = true;
  statsStartUs = nextFrameUs;
     frames = frameMax = frameMinFpsInterval = renderMax = logicMax = missedFrames = logicSamples = intervalSamples = 0;
  frameSum = renderSum = logicSum = 0;
}
// Đẩy framebuffer khi có thay đổi, theo lịch mục tiêu 30 FPS; bỏ slot trễ thay vì dồn khung.
// Đẩy canvas đã thay đổi lên TFT theo lịch mục tiêu 30 FPS; bỏ khung bị trễ.
void renderGame() {
  if (!isGame()) return;
  uint32_t now = micros();
  if ((int32_t)(now - nextFrameUs) < 0) return;
  // Lịch theo mốc tuyệt đối, bù phần dư micro giây, không vẽ dồn khung trễ.
  uint32_t late = now - nextFrameUs;
  uint32_t slots = late / 33333UL + 1;
  missedFrames += slots - 1;
  uint32_t fraction = frameFraction + slots;
  nextFrameUs += slots * 33333UL + fraction / 3;
  frameFraction = fraction % 3;
  if (!gameDirty) return;
  uint32_t begin = micros();
  if (gameCanvas && gameCanvas->getBuffer()) tft.drawRGBBitmap(0, 0, gameCanvas->getBuffer(), W, H);
  uint32_t cost = micros() - begin;
  gameDirty = false;
  renderSum += cost;
  renderMax = max(renderMax, cost);
  if (lastFrameUs) {
    uint32_t dt = begin - lastFrameUs;
    frameSum += dt;
    intervalSamples++;
    frameMax = max(frameMax, dt);
  }
  lastFrameUs = begin;
  frames++;
}
// Tổng hợp thống kê render/update và heap để đo hiệu năng qua Serial.
// In thống kê tốc độ vẽ, thời gian xử lý và bộ nhớ qua Serial.
void updateFPS() {
#if GAME_DEBUG
  uint32_t elapsed = micros() - statsStartUs;
  if (elapsed < 1000000UL) return;
  Serial.printf("FPS=%.2f avgFrame=%.2fms maxFrame=%.2fms minInstantFPS=%.2f renderAvg=%.2fms renderMax=%.2fms updateAvg=%.3fms updateMax=%.3fms heap=%u psram=%u missed=%u\n",
    frames * 1000000.0 / elapsed, intervalSamples ? frameSum / (1000.0 * intervalSamples) : 0.0,
    frameMax / 1000.0, frameMax ? 1000000.0 / frameMax : 0.0,
    frames ? renderSum / (1000.0 * frames) : 0.0, renderMax / 1000.0,
    logicSamples ? logicSum / (1000.0 * logicSamples) : 0.0, logicMax / 1000.0,
    (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram(), (unsigned)missedFrames);
  statsStartUs = micros();
     frames = frameMax = renderMax = logicMax = missedFrames = logicSamples = intervalSamples = 0;
  frameSum = renderSum = logicSum = 0;
#endif
}

// Tên và màu game theo thứ tự cố định Snake, Tetris, Pac-Man, Breakout, Tank.
const char* gameNames[] = {"SNAKE", "TETRIS", "PAC-MAN", "BREAKOUT", "TANK"};
const uint16_t gameColors[] = {COLOR_SNAKE, COLOR_TETRIS, COLOR_PACMAN, COLOR_BREAKOUT, GREEN};
// Chỉ số dòng chọn menu chính và màn hình kết quả.
int menuIndex = 0, resultChoice = 0;
// Chỉ số dòng được chọn ở từng menu cấu hình.
int settingIndex = 0, wifiMenuIndex = 0, soundMenuIndex = 0;
// Đếm thao tác xác nhận reset; resetPressAt là mốc ms.
int resetPressCount = 0;
uint32_t resetPressAt = 0;
// Kết quả thắng/thua; score là điểm hiện tại, best[] là kỷ lục từng game.
bool gameWon = false;
int score = 0, best[5] = {};
// Giới hạn cấp độ; level[] lưu cấp độ hiện hành, newRecord đánh dấu kỷ lục mới.
constexpr int MAX_LEVEL = 10;
int level[5] = {1, 1, 1, 1, 1};
bool newRecord = false;

// Cấu hình nhạc nền và âm lượng 0–10; các mốc/nốt dùng lập lịch phát âm.
bool bgmEnabled = true;
int soundVolume = 5;
uint32_t lastBgmNoteMs = 0;
int bgmNoteIdx = 0;
uint32_t sfxStopAtMs = 0;
bool sfxActive = false;

// Chế độ Wi-Fi: tắt, kết nối mạng ngoài (STA), phát mạng riêng (AP).
enum WifiSubMode {
  WIFI_OFF_MODE, WIFI_STA_MODE, WIFI_AP_MODE
};
WifiSubMode currentWifiSubMode = WIFI_OFF_MODE;
// SSID và mật khẩu STA đã lưu; không in mật khẩu ra giao diện.
String savedSsid = "";
String savedPass = "";
// Tên và mật khẩu điểm truy cập cục bộ.
const char* apSsid = "MiniGameConsole_V3";
const char* apPass = "12345678";
// Danh sách Wi-Fi tìm được, dòng đang chọn và vị trí cuộn.
std::vector<String> scannedSsids;
int scanSelectedIdx = 0;
constexpr int WIFI_VISIBLE_ROWS = 6;
int wifiScrollOffset = 0;

// Mốc chống lặp thao tác menu; joyX/joyY và shortPress/longPress là đầu vào đã hợp nhất.
uint32_t lastInput = 0;
int joyX = 0, joyY = 0;
bool shortPress = false, longPress = false;
// Trạng thái ngõ ra laser.
bool laserState = false;

// Bốn hồ sơ web; game đơn chỉ nhận điều khiển từ chủ lượt chơi.
constexpr int WEB_PLAYERS = 4;
// Hướng từng ghế; webOkPressed lưu sự kiện OK, webLastSeen/webInputAt lưu mốc ms.
int webJoyX[4] = {}, webJoyY[4] = {};
bool webOkPressed[4] = {};
uint32_t webLastSeen[4] = {}, webInputAt[4]={};
// Tên theo ghế; recordNames lưu tên người lập kỷ lục theo game.
String playerNames[4] = {"P1", "P2", "P3", "P4"};
String recordNames[5];
// Chỉ số màu 0–5 theo ghế; characterColors là bảng RGB565.
uint8_t playerColor[4]={0,1,2,3};
const uint16_t characterColors[]={0x07E0,0x07FF,0xFFE0,0xF81F,0xF800,0xFD20};
// Điểm và yêu cầu bắn riêng từng ghế Tank.
int tankPoints[4]={};
bool tankFire[4]={};
// Tên chốt lúc bắt đầu trận; roundOwner là chủ lượt, requestedOwner là yêu cầu khởi tạo.
String roundNames[4];
int roundOwner = 0;
int requestedOwner = -1;
// Điểm Snake từng ghế, snakeColorDirty đánh dấu cần vẽ lại màu thân.
int snakePoints[4] = {};
bool snakeColorDirty[4]={};
// ID đang sở hữu ghế và ID bị chặn (RAM); adminClient là ID Admin.
String clients[4], blockedClients[4];
String adminClient;
// Cờ đang nhập Wi-Fi bằng bàn phím ảo; ngăn thao tác chẩn đoán xung đột.
bool virtualKeyboardActive=false;
// played tính bằng giây đã lưu; pendingPlay tính ms chưa lưu; playTick/lastPlaySave là mốc ms.
uint32_t played[4]={}, pendingPlay[4]={}, playTick=0, lastPlaySave=0;
// Ghế đã được chốt tham gia trận, không đồng nghĩa còn online.
bool roundMember[4]={};
// Mốc test Buzzer (ms) và cờ đang phát.
uint32_t buzzerTestAt=0;
bool buzzerTesting=false;
// Kết quả gắn LEDC; buzzerActiveMode chọn test xung cho module active-high.
bool buzzerAttached=false;
bool buzzerActiveMode=false;
// Tần số PWM hiện tại (Hz), buzzerDuty là duty 0–255.
uint32_t buzzerHz=0;
uint32_t buzzerDuty=0;
// Chỉ số nốt/bước đang phát; buzzerTestResult là trạng thái chẩn đoán.
int buzzerTestNote=-1;
String buzzerTestResult="idle";
// Test dùng TFT và ADC hiện có, không cấp phát thêm framebuffer.
// 0=không test, 1=TFT, 2=bàn phím. Sau xác nhận, chuyển về MENU trước.
// Chế độ chẩn đoán 0/1/2; hardwareStep là mẫu TFT; hardwareKeys là bitmask nút đã nhận.
uint8_t hardwareTest=0, hardwareLastTest=0, hardwareStep=0, hardwareKeys=0;
// Mốc bắt đầu test (ms).
uint32_t hardwareStarted=0;
// ADC trực tiếp, mã nút hiện tại/đang nhấn, mẫu ADC của từng nút.
int hardwareADC=0, hardwareKey=0, hardwarePressed=0, hardwareKeyADC[5]={};
// Yêu cầu nhả nút trước khi ghi nhận; releaseGuard tránh sự kiện sót khi thoát test.
bool hardwareArmed=false, hardwareReleaseGuard=false;
// Kết quả test gần nhất: idle/running/complete/stopped/timeout.
String hardwareResult="idle";
// Thời lượng TFT 16 giây và bàn phím tối đa 60 giây (ms).
const uint32_t TFT_TEST_MS=16000, KEY_TEST_MS=60000;

// =========================================================================
// [4. CẤU TRÚC GÓI TIN & BỘ ĐỆM POWERPOINT ESP-NOW]
// =========================================================================
typedef struct __attribute__((packed)) {
  uint16_t magic;      // 0x5A77
  uint8_t type;        // 2: Dashboard ASCII, 3: Ping
  uint16_t param1;
  uint16_t param2;
  uint8_t len;
  uint8_t data[MAX_PAYLOAD];
}
DataPacket;

typedef struct __attribute__((packed)) {
  uint16_t magic;      // 0x5A78
  uint8_t cmd;         // 1: NEXT, 2: PREV, 3: PONG
  uint8_t checksum;
}
CmdPacket;

// Hộp thư nhận dashboard: chỉ cần một gói ASCII INDEX/TOTAL.
constexpr size_t DASHBOARD_CAPACITY = 64;
char slideTextBuf[DASHBOARD_CAPACITY];
volatile bool textUpdated = false;

// Presenter gọn: một đồng hồ và số slide hiện tại/tổng số.
int pptSlideIndex = 0; // Slide hiện tại do PC gửi, không tự tăng khi bấm RIGHT.
int pptSlideTotal = 0; // Tổng slide của presentation đang mở.
bool pptTimerRunning = false;
uint32_t pptTimerAccumulatedMs = 0; // Tổng thời gian các đoạn đã chạy trước lần resume.
uint32_t pptTimerStartMs = 0; // Mốc millis() của đoạn đang chạy.
uint32_t pptLastUiTick = 0;
constexpr uint32_t PPT_OK_HOLD_MS = 5000;
static int pptPreviousKey = 0;
static uint32_t pptOkPressedAt = 0;
static bool pptOkArmed = false;
static bool pptWaitRelease = true; // Chặn lặp lệnh cho đến khi thả nút.
static int pptPendingNext = 0; // RIGHT hợp lệ đang chờ thả để gửi NEXT.
static bool pptMenuReleaseGuard = false; // Không dùng lại lần giữ OK để mở menu.

// Mốc nhận gói PPT gần nhất; cờ ESP-NOW và mux đồng bộ callback với loop.
volatile unsigned long lastPacketMs = 0;
bool espNowInitialized = false;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

void drawMenu();
void saveLevels();
void drawSettingMenu();
void drawWifiMenu();
void drawSoundMenu();
void startPowerPoint();
void stopPowerPoint();
void startGame(int idx);
void startWebServer();
void stopWebServer();

// =========================================================================
// [5. ĐIỀU KHIỂN LASER TOÀN CỤC]
// =========================================================================
// Khởi tạo GPIO laser và đặt trạng thái an toàn ban đầu.
void initLaser() {
  if (LASER_PIN >= 0) {
    pinMode(LASER_PIN, OUTPUT);
    digitalWrite(LASER_PIN, LASER_ACTIVE_HIGH ? LOW : HIGH);
  }
  laserState = false;
}

// Bật hoặc tắt chân laser theo cực tính cấu hình.
void setLaser(bool active) {
  laserState = active;
  if (LASER_PIN >= 0) {
    digitalWrite(LASER_PIN, (active == LASER_ACTIVE_HIGH) ? HIGH : LOW);
  }
}

// Đồng bộ trạng thái laser với công tắc vật lý.
void updateGlobalLaser(bool hwLaserActive) {
  setLaser(hwLaserActive);
}

// =========================================================================
// [6. CHUẨN HÓA TÊN WI-FI TIẾNG VIỆT SANG ASCII]
// =========================================================================
// Chuẩn hóa tên Wi-Fi sang ký tự hiển thị được trên TFT.
String sanitizeWifiLabel(const String& src) {
  String s = src;
  const char* combiningMarks[] = {
    "\xCC\x80", "\xCC\x81", "\xCC\x83", "\xCC\x89", "\xCC\xA3",
    "\xCC\x82", "\xCC\x86", "\xCC\x9B"
  };
  for (const char* m : combiningMarks) s.replace(m, "");

  struct MapPair {
    const char* utf8;
    const char* ascii;
  };
  static const MapPair tbl[] = {
    {"á","a"},{"à","a"},{"ả","a"},{"ã","a"},{"ạ","a"},
    {"ă","a"},{"ắ","a"},{"ằ","a"},{"ẳ","a"},{"ẵ","a"},{"ặ","a"},
    {"â","a"},{"ấ","a"},{"ầ","a"},{"ẩ","a"},{"ẫ","a"},{"ậ","a"},
    {"Á","A"},{"À","A"},{"Ả","A"},{"Ã","A"},{"Ạ","A"},
    {"Ă","A"},{"Ắ","A"},{"Ằ","A"},{"Ẳ","A"},{"Ẵ","A"},{"Ặ","A"},
    {"Â","A"},{"Ấ","A"},{"Ầ","A"},{"Ẩ","A"},{"Ẫ","A"},{"Ậ","A"},
    {"đ","d"},{"Đ","D"},
    {"é","e"},{"è","e"},{"ẻ","e"},{"ẽ","e"},{"ẹ","e"},
    {"ê","e"},{"ế","e"},{"ề","e"},{"ể","e"},{"ễ","e"},{"ệ","e"},
    {"É","E"},{"È","E"},{"Ẻ","E"},{"Ẽ","E"},{"Ẹ","E"},
    {"Ê","E"},{"Ế","E"},{"Ề","E"},{"Ể","E"},{"Ễ","E"},{"Ệ","E"},
    {"í","i"},{"ì","i"},{"ỉ","i"},{"ĩ","i"},{"ị","i"},
    {"Í","I"},{"Ì","I"},{"Ỉ","I"},{"Ĩ","I"},{"Ị","I"},
    {"ó","o"},{"ò","o"},{"ỏ","o"},{"õ","o"},{"ọ","o"},
    {"ô","o"},{"ố","o"},{"ồ","o"},{"ổ","o"},{"ỗ","o"},{"ộ","o"},
    {"ơ","o"},{"ớ","o"},{"ờ","o"},{"ở","o"},{"ỡ","o"},{"ợ","o"},
    {"Ó","O"},{"Ò","O"},{"Ỏ","O"},{"Õ","O"},{"Ọ","O"},
    {"Ô","O"},{"Ố","O"},{"Ồ","O"},{"Ổ","O"},{"Ỗ","O"},{"Ộ","O"},
    {"Ơ","O"},{"Ớ","O"},{"Ờ","O"},{"Ở","O"},{"Ỡ","O"},{"Ợ","O"},
    {"ú","u"},{"ù","u"},{"ủ","u"},{"ũ","u"},{"ụ","u"},
    {"ư","u"},{"ứ","u"},{"ừ","u"},{"ử","u"},{"ữ","u"},{"ự","u"},
    {"Ú","U"},{"Ù","U"},{"Ủ","U"},{"Ũ","U"},{"Ụ","U"},
    {"Ư","U"},{"Ứ","U"},{"Ừ","U"},{"Ử","U"},{"Ữ","U"},{"Ự","U"},
    {"ý","y"},{"ỳ","y"},{"ỷ","y"},{"ỹ","y"},{"ỵ","y"},
    {"Ý","Y"},{"Ỳ","Y"},{"Ỷ","Y"},{"Ỹ","Y"},{"Ỵ","Y"}
  };
  for (const auto& item : tbl) {
    s.replace(item.utf8, item.ascii);
  }

  String clean = "";
  for (int i = 0; i < (int)s.length(); i++) {
    uint8_t c = (uint8_t)s[i];
    if (c >= 32 && c <= 126) clean += (char)c;
  }
  if (clean.length() == 0) clean = "WiFi";
  return clean;
}

// =========================================================================
// [7. HỆ THỐNG ÂM THANH BUZZER KHÔNG CHẶN (GPIO 7)]
// =========================================================================
// Khởi tạo PWM 8-bit cho GPIO7 và kiểm tra kết quả gắn LEDC.
void initSound() {
  buzzerAttached=ledcAttach(BUZZER_PIN, 2000, 8);
  if(buzzerAttached) ledcWrite(BUZZER_PIN, 0);
  Serial.printf("[BUZZER] GPIO%d attach=%d\n", BUZZER_PIN, buzzerAttached);
}

// Phát một nốt theo tần số Hz và thời lượng ms mà không chặn vòng lặp.
void triggerNonBlockingTone(uint32_t freq, uint32_t durationMs) {
  if (buzzerTesting || state == POWERPOINT || soundVolume <= 0 || freq == 0) return;
  uint8_t duty = map(soundVolume, 1, 10, 25, 128);
  if(!buzzerAttached || !ledcChangeFrequency(BUZZER_PIN,freq,8) || !ledcWrite(BUZZER_PIN,duty))return;
  sfxActive = true;
  sfxStopAtMs = millis() + durationMs;
}


static const SoundNote eatNotes[] = {{880,22},{1320,30}};
static const SoundNote loseNotes[] = {{440,85},{349,85},{261,160}};
static const SoundNote winNotes[] = {{523,65},{659,65},{784,65},{1046,140}};
// Con trỏ chuỗi hiệu ứng đang phát; soundCount/soundIndex là số nốt và vị trí.
const SoundNote* soundSequence = nullptr;
uint8_t soundCount = 0, soundIndex = 0;
// Đặt danh sách nốt hiệu ứng để bộ cập nhật âm thanh phát lần lượt.
void startSequence(const SoundNote* notes, uint8_t count) {
  if (buzzerTesting || state == POWERPOINT || soundVolume <= 0) return;
  soundSequence = notes;
  soundCount = count;
  soundIndex = 0;
  triggerNonBlockingTone(notes[0].hz, notes[0].ms);
}
// Phát tiếng phản hồi khi chọn menu.
void playClickSfx() {
  if (!soundSequence) triggerNonBlockingTone(1350,25);
}
// Phát hiệu ứng ghi điểm hoặc ăn vật phẩm.
void playEatSfx() {
  startSequence(eatNotes,2);
}
// Phát hiệu ứng thua trận.
void playGameOverSfx() {
  startSequence(loseNotes,3);
}
// Phát hiệu ứng chiến thắng.
void playWinSfx() {
  startSequence(winNotes,4);
}

// Các bảng tần số nhạc nền (Hz), 0 là khoảng nghỉ.
static const uint16_t bgmSnake[16]    = {392, 0, 440, 0, 523, 0, 440, 0, 392, 0, 330, 0, 294, 0, 330, 0};
static const uint16_t bgmTetris[16]   = {659, 0, 494, 523, 587, 0, 523, 494, 440, 0, 440, 523, 659, 0, 587, 523};
static const uint16_t bgmPacman[16]   = {494, 0, 988, 0, 740, 0, 622, 0, 988, 740, 0, 622, 0, 523, 0, 0};
static const uint16_t bgmBreakout[16] = {523, 0, 523, 587, 659, 0, 659, 587, 523, 0, 494, 440, 440, 0, 494, 523};

// Dừng nhạc và hiệu ứng thông thường; không ngắt bài test đang chạy.
void stopBgm() {
  // Chuyển menu/game không được làm mất tiếng khi đang chẩn đoán.
  if(buzzerTesting)return;
  buzzerTestNote=-1;
  buzzerHz=buzzerDuty=0;
  soundSequence = nullptr;
  sfxActive = false;
  if(buzzerAttached)ledcWrite(BUZZER_PIN, 0);
}

// Chẩn đoán được ưu tiên hơn mute, nhạc nền và hiệu ứng game.
// Kết thúc chẩn đoán Buzzer, ghi trạng thái kết quả và tắt âm.
void finishBuzzerTest(const char* result) {
  if(!buzzerTesting)return;
  buzzerTesting=false;
  buzzerTestResult=result;
  stopBgm();
  Serial.printf("[BUZZER TEST] %s\n",result);
}
// Điều phối test ưu tiên, hiệu ứng và nhạc nền theo millis(), không delay dài.
void updateBgm() {
  if(buzzerTesting){
    uint32_t elapsed=millis()-buzzerTestAt;
    if(elapsed>=15000){
      finishBuzzerTest("complete");
    }
    else {
      // Original diagnostic melody, 60 steps of 250 ms (including rests).
      static const uint16_t melody[]={523,659,784,0,784,659,523,0,587,698,880,0,880,698,587,0,659,784,1047,0};
      int note=elapsed/250;
      if(note!=buzzerTestNote){
        buzzerTestNote=note;
        uint16_t hz=melody[note%20];
        // Keep the resolution explicitly at 8 bits; passive buzzer uses 50% PWM.
        // Active buzzer option uses full duty (constant HIGH) in pulses.
        if(buzzerActiveMode) hz=(note%4<2)?2000:0;
        uint32_t duty=hz?(buzzerActiveMode?255:128):0;
        if(hz && !ledcChangeFrequency(BUZZER_PIN,hz,8)){
          finishBuzzerTest("error");
          return;
        }
        if(!ledcWrite(BUZZER_PIN,duty)){
          finishBuzzerTest("error");
          return;
        }
        buzzerHz=hz?ledcReadFreq(BUZZER_PIN):0;
        buzzerDuty=ledcRead(BUZZER_PIN);
      }
      return;
    }
  }
  if (state == POWERPOINT) {
    if (sfxActive) stopBgm();
    return;
  }

  uint32_t now = millis();
  if (sfxActive) {
    if ((int32_t)(now - sfxStopAtMs) >= 0) {
      if (soundSequence && ++soundIndex < soundCount) {
        triggerNonBlockingTone(soundSequence[soundIndex].hz, soundSequence[soundIndex].ms);
        return;
      }
      soundSequence = nullptr;
      sfxActive = false;
      if(buzzerAttached)ledcWrite(BUZZER_PIN, 0);
    } else {
      return;
    }
  }

  if (!bgmEnabled || soundVolume <= 0) return;

  const uint16_t* activeMelody = nullptr;
  uint32_t tempoMs = 210;
  if (state == SNAKE)         {
    activeMelody = bgmSnake;
    tempoMs = 220;
  }
  else if (state == TETRIS)   {
    activeMelody = bgmTetris;
    tempoMs = 210;
  }
  else if (state == PACMAN)   {
    activeMelody = bgmPacman;
    tempoMs = 195;
  }
  else if (state == BREAKOUT) {
    activeMelody = bgmBreakout;
    tempoMs = 230;
  }
  else return;

  if (now - lastBgmNoteMs >= tempoMs) {
    lastBgmNoteMs = now;
    uint16_t freq = activeMelody[bgmNoteIdx];
    bgmNoteIdx = (bgmNoteIdx + 1) % 16;
    if (freq > 0) {
      uint8_t duty = map(soundVolume, 1, 10, 6, 45);
      if(buzzerAttached&&ledcChangeFrequency(BUZZER_PIN,freq,8))ledcWrite(BUZZER_PIN,duty);
    } else {
      if(buzzerAttached)ledcWrite(BUZZER_PIN, 0);
    }
  }
}

// =========================================================================
// [8. TỔNG HỢP INPUT PHẦN CỨNG, LASER & TAY CẦM WEB]
// =========================================================================
// Hợp nhất nút vật lý và Web Gamepad; laser có đường điều khiển riêng.
// Hợp nhất nút vật lý và lệnh Web theo chủ lượt, bỏ lệnh cũ.
void updateInput() {
  static int prevJoyX = 0;
  static int prevJoyY = 0;
  static uint32_t lastJoyBeepMs = 0;
  uint32_t now = millis();

  ControlSignal hw = hwControl.poll();
  if(hardwareReleaseGuard){
    hw.moveX=hw.moveY=0;
    hw.shortClick=hw.longHold=false;
    if(hwControl.ladderKey()==0)hardwareReleaseGuard=false;
  }
  updateGlobalLaser(hw.laserActive);

  // Tự nhả hướng nếu trình duyệt mất kết nối.
  for (int p = 0; p < WEB_PLAYERS; p++) {
    if (now - webInputAt[p] > 900) webJoyX[p] = webJoyY[p] = 0;
  }
  int owner = (state == SNAKE || state == TANK) ? 0 : roundOwner;
  joyX = hw.moveX != 0 ? hw.moveX : webJoyX[owner];
  joyY = hw.moveY != 0 ? hw.moveY : webJoyY[owner];

  if (state != POWERPOINT) {
    bool justMoved = ((joyX != 0 && prevJoyX == 0) || (joyY != 0 && prevJoyY == 0));
    bool stillHolding = ((joyX != 0 || joyY != 0) && (now - lastJoyBeepMs >= 150));
    if (justMoved || stillHolding) {
      lastJoyBeepMs = now;
      playClickSfx();
    }
  }

  prevJoyX = joyX;
  prevJoyY = joyY;

  shortPress = hw.shortClick;
  longPress = hw.longHold;

  for (int p = 0; p < WEB_PLAYERS; p++) {
    if (webOkPressed[p]) {
      webOkPressed[p] = false;
      if (state == TANK) tankFire[p] = true;
      else if (p == owner) shortPress = true;
    }
  }
}

// Màn hình test riêng: giữ state MENU và chặn đầu vào game.
// Xóa lệnh điều khiển tồn đọng trước hoặc sau chẩn đoán.
void clearDiagnosticInputs(){
  for(int p=0;p<WEB_PLAYERS;p++){
    webJoyX[p]=webJoyY[p]=0;
    webOkPressed[p]=tankFire[p]=false;
  }
  joyX=joyY=0;
  shortPress=longPress=false;
}
// Vẽ mẫu kiểm tra TFT tương ứng với chỉ số bước 0–7.
void drawTftDiagnostic(uint8_t step){
  static const uint16_t fills[]={0xF800,0x07E0,0x001F,0xFFFF,0x0000};
  if(step<5){
    tft.fillScreen(fills[step]);
    return;
  }
  tft.fillScreen(0x0000);
  if(step==5){
    for(int x=0;x<W;x+=8)tft.drawFastVLine(x,0,H,0xFFFF);
    for(int y=0;y<H;y+=8)tft.drawFastHLine(0,y,W,0xFFFF);
    tft.drawRect(0,0,W,H,0xFFFF);
  }else if(step==6){
    static const uint16_t bars[]={0xF800,0xFFE0,0x07E0,0x07FF,0x001F,0xF81F,0xFFFF,0x0000};
    for(int i=0;i<8;i++)tft.fillRect(i*W/8,0,W/8,H,bars[i]);
  }else{
    tft.drawRect(0,0,W,H,0xFFFF);
    tft.setTextWrap(false);
      tft.setTextColor(0xFFFF);
      tft.setTextSize(2);
      tft.setCursor(10,28);
      tft.print("TFT TEST");
    tft.setTextSize(1);
    tft.setCursor(20,65);
    tft.print("128 x 160");
    tft.setCursor(8,95);
    tft.print("0123456789 ABC");
    tft.drawLine(0,0,W-1,H-1,0x07E0);
    tft.drawLine(W-1,0,0,H-1,0xF800);
  }
}
// Hiển thị trạng thái các nút và ADC trong chế độ kiểm tra bàn phím.
void drawKeyboardDiagnostic(){
  static const char* labels[]={"LEFT","UP","DOWN","RIGHT","OK"};
  tft.fillScreen(0x0000);
  tft.setTextWrap(false);
  tft.setTextSize(1);
  tft.setTextColor(0xFFFF);
  tft.setCursor(4,5);
  tft.print("AD KEYBOARD TEST");
  tft.setCursor(4,20);
  tft.print("ADC: ");
  tft.print(hardwareADC);
  for(int i=0;i<5;i++){
    int y=38+i*19;
    bool done=hardwareKeys&(1<<i);
    tft.drawRect(4,y,W-8,16,hardwareKey==i+1?0xFFE0:0x7BEF);
    tft.setTextColor(done?0x07E0:0xFFFF);
    tft.setCursor(9,y+4);
    tft.print(labels[i]);
    tft.setCursor(82,y+4);
    tft.print(done?"OK":"--");
  }
  tft.setTextColor(0xFFFF);
  tft.setCursor(4,143);
  tft.print("Press / release");
}
// Kết thúc test TFT hoặc bàn phím, khôi phục giao diện menu.
void finishHardwareTest(const char* result){
  if(!hardwareTest)return;
  hardwareTest=0;
  hardwareResult=result;
  hardwareReleaseGuard=true;
  clearDiagnosticInputs();
  drawMenu();
}
// Chuyển sang chế độ chẩn đoán: 1 TFT, 2 bàn phím; reset dữ liệu đo.
void startHardwareTest(uint8_t mode){
  // User confirmed stopping the game before entering diagnostic mode.
  if(isGame()||state==RESULT)saveLevels();
  drawMenu(); // Admin explicitly confirms interruption, including non-game screens.
  tft.setRotation(0);
  clearDiagnosticInputs();
  hardwareTest=hardwareLastTest=mode;
  hardwareStarted=millis();
  hardwareStep=0;
  hardwareKeys=0;
  hardwarePressed=0;
  hardwareArmed=false;
  for(int i=0;i<5;i++)hardwareKeyADC[i]=-1;
  hardwareADC=hwControl.adcMedian();
  hardwareKey=hwControl.ladderKey();
  hardwareResult="running";
  Serial.printf("[HW TEST] mode=%u\n",mode);
  if(mode==1)drawTftDiagnostic(0);
  else drawKeyboardDiagnostic();
}
// Chạy từng bước TFT hoặc đọc sự kiện ADC; tự kết thúc đúng điều kiện.
void updateHardwareTest(){
  // Poll only the real ADC ladder; discard all game/menu events.
  hwControl.poll();
  uint32_t elapsed=millis()-hardwareStarted;
  if(hardwareTest==1){
    if(elapsed>=TFT_TEST_MS){
      finishHardwareTest("complete");
      return;
    }
    uint8_t step=elapsed/2000;
    if(step!=hardwareStep){
      hardwareStep=step;
      drawTftDiagnostic(step);
    }
  }else if(hardwareTest==2){
    if(elapsed>=KEY_TEST_MS){
      finishHardwareTest("timeout");
      return;
    }
    int key=hwControl.ladderKey(),adc=hwControl.adcMedian();
    bool changed=key!=hardwareKey;
    hardwareKey=key;
    hardwareADC=adc;
    if(!hardwareArmed){
      if(key==0&&adc>=3507)hardwareArmed=true;
    }
    else if(key==0&&adc>=3507){
      if(hardwarePressed>=1&&hardwarePressed<=5){
        hardwareKeys|=1<<(hardwarePressed-1);
      hardwarePressed=0;
      changed=true;
    }
  }
    else if(key>=1&&key<=5){
      if(hardwarePressed==0){
        hardwarePressed=key;
        hardwareKeyADC[key-1]=adc;
      }
      else if(hardwarePressed!=key){
        hardwareArmed=false;
        hardwarePressed=0;
      }
    }
    // Redraw on stable key change, and ADC at most 4 Hz.
    static uint32_t lastDraw=0;
    if(changed||millis()-lastDraw>=250){
      lastDraw=millis();
      drawKeyboardDiagnostic();
    }
    if(hardwareKeys==31){
      finishHardwareTest("complete");
      return;
    }
  }
}

// =========================================================================
// [9. WEB SERVER TAY CẦM 4 NGƯỜI CHƠI]
// =========================================================================
// Lưới Snake và số đốt tối đa.
constexpr int SN = 15, SMAX = 90;
// Dữ liệu mỗi rắn: tọa độ thân, hướng, chiều dài, màu và trạng thái sống.
struct SnakePlayer {
  bool active;
  bool alive;
  int len;
  int dx, dy;
  int x[SMAX], y[SMAX];
  uint16_t color;
};
SnakePlayer snakes[WEB_PLAYERS];
// Tọa độ thức ăn trên lưới Snake.
int fx = 8, fy = 7;

// Phục vụ HTML nhúng trong Flash và yêu cầu trình duyệt không dùng cache.
void handleWebRoot() {
  server.sendHeader("Cache-Control","no-store, no-cache, must-revalidate");
   server.send_P(200, "text/html", INDEX_HTML);
 }

// JSON escape cho tên người chơi (không chèn trực tiếp vào HTML).
// Thoát ký tự đặc biệt khi đưa chuỗi người dùng vào JSON.
String jsonString(const String& value) {
  String out = "\"";
  for (unsigned int i = 0; i < value.length(); i++) {
    char c = value[i];
    if (c == '\\' || c == '"') out += '\\';
    if ((uint8_t)c >= 32) out += c;
  }
  return out + "\"";
}
// Đọc chỉ số ghế p từ HTTP và giới hạn trong 0–3.
int webSlot() {
  return constrain(server.arg("p").toInt(), 0, WEB_PLAYERS - 1);
}
// Kiểm tra ghế còn ID và heartbeat chưa quá 12 giây.
bool onlineSlot(int p){
  return clients[p].length() && millis()-webLastSeen[p]<12000;
}
// Thu hồi ghế và xóa các lệnh điều khiển đang giữ.
void clearClient(int p){
  clients[p]="";
  webLastSeen[p]=0;
  webJoyX[p]=webJoyY[p]=0;
  webOkPressed[p]=tankFire[p]=false;
}
// Kiểm tra ID trình duyệt gồm đúng 32 ký tự hex.
bool validClient(const String& c){
  if(c.length()!=32)return false;
  for(unsigned i=0;i<c.length();i++)if(!isxdigit((unsigned char)c[i]))return false;
  return true;
}
// Cấp ghế theo thứ tự nhận yêu cầu; từ chối ID bị chặn, Admin hoặc phòng đầy.
void handleJoin(){
  String c=server.arg("cid");
  if(!validClient(c)){
    server.send(400,"text/plain","Invalid client");
  return;
}
 if(c==adminClient){
   server.send(403,"text/plain","Admin is not a player");
   return;
 }
 for(int p=0;p<4;p++)if(blockedClients[p]==c){
   server.send(403,"text/plain","Blocked");
   return;
 }
 for(int p=0;p<4;p++)if(clients[p]==c){
   webLastSeen[p]=millis();
   server.send(200,"text/plain",String(p));
   return;
 }
 for(int p=0;p<4;p++)if(!onlineSlot(p)&&!(isGame()&&roundMember[p])){
   clearClient(p);
   clients[p]=c;
   webLastSeen[p]=millis();
   server.send(200,"text/plain",String(p));
   return;
 }
 server.send(409,"text/plain","Full");
}
// Giải phóng ghế khớp ID trình duyệt.
void handleLeave(){
  String c=server.arg("cid");
  for(int p=0;p<4;p++)if(clients[p]==c)clearClient(p);
  server.send(200,"text/plain","OK");
}
// Xác thực ID sở hữu ghế, loại Admin và làm mới heartbeat.
bool requirePlayer(){
  int p=webSlot();
  if(!onlineSlot(p)||server.arg("cid")==adminClient||server.arg("cid")!=clients[p]){
    server.send(403,"text/plain","Join required");
  return false;
}
webLastSeen[p]=millis();
  return true;
}
// Nhận hướng và OK từ người chơi đã xác thực; khóa khi chẩn đoán.
void handleWebInput() {
  if(!requirePlayer())return;
  if(hardwareTest){
    server.send(423,"text/plain","Hardware test");
    return;
  }
  int p = webSlot();
  webInputAt[p]=millis();
  webJoyX[p] = constrain(server.arg("x").toInt(), -1, 1);
  webJoyY[p] = constrain(server.arg("y").toInt(), -1, 1);
  webLastSeen[p] = millis();
  if (server.arg("ok") == "1") webOkPressed[p] = true;
  server.send(200, "text/plain", "OK");
}
// Kiểm tra tên/màu và lưu riêng từng trường vào NVS.
void handleWebProfile() {
  if(!requirePlayer())return;
  int p = webSlot();
  // Tên và màu được cập nhật độc lập; đổi màu không yêu cầu tên.
  String name = server.arg("name");
  name.trim();
  if(server.hasArg("name") && (!name.length() || name.length()>48)){
    server.send(400,"text/plain","Invalid name");
    return;
  }
  String raw=server.arg("color");
  int c=raw.toInt();
  if(server.hasArg("color")&&(raw!=String(c)||c<0||c>5)){
    server.send(400,"text/plain","Invalid color");
    return;
  }
  if(!server.hasArg("name")&&!server.hasArg("color")){
    server.send(400,"text/plain","No change");
    return;
  }
  if(!prefs.begin("minigame",false)){
    server.send(500,"text/plain","NVS unavailable");
    return;
  }
  bool ok=true;
  if(server.hasArg("name") && name!=playerNames[p]){
    if(prefs.putString((String("player")+p).c_str(),name)>0)playerNames[p]=name;
    else ok=false;
  }
  if(server.hasArg("color") && c!=playerColor[p]){
    if(prefs.putUChar((String("color")+p).c_str(),c)==1){
      playerColor[p]=c;
      if(state==SNAKE && snakes[p].active && snakes[p].alive){
        snakes[p].color=characterColors[c];
        // Đánh dấu để vẽ lại ở tick game, không vẽ TFT trong tuyến HTTP.
        snakeColorDirty[p]=true;
      }
    }else ok=false;
  }
  prefs.end();
  if(!ok){
    server.send(500,"text/plain","NVS write failed");
    return;
  }
  webLastSeen[p] = millis();
  server.send(200,"text/plain","OK");
}
// Trả JSON trạng thái game, hồ sơ, kỷ lục cho trang chơi.
void handleWebStatus() {
  if(server.hasArg("cid") && !requirePlayer())return;
  String json = "{\"players\":[";
  for (int p=0;p<4;p++) {
    if(p) json+=',';
    json+=jsonString(playerNames[p]);
  }
  json += "],\"colors\":[";
  for(int p=0;p<4;p++){
    if(p)json+=',';
    json+=String(playerColor[p]);
  }
  json += "],\"records\":[";
  for(int i=0;i<5;i++) {
    if(i) json+=',';
    json += "{\"name\":" + jsonString(recordNames[i]) + ",\"score\":" + String(best[i]) + "}";
  }
  json += "],\"mode\":" + jsonString(state == RESULT ? "result" : (isGame() ? "game" : "idle"));
  int g = gameSlot(state == RESULT ? lastGame : state);
  json += ",\"game\":" + String(g) + ",\"score\":" + String(score) + ",\"best\":" + String(best[g]) + ",\"won\":" + String(gameWon ? "true" : "false") + "}";
  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json",json);
}
// Xử lý yêu cầu bắt đầu, chơi lại hoặc thoát trận từ Web.
void handleWebCmd() {
  if(!requirePlayer())return;
  if(hardwareTest){
    server.send(423,"text/plain","Hardware test");
    return;
  }
  String a = server.arg("a");
  if (a == "start") {
    if(isGame()){
      server.send(409,"text/plain","Game active");
      return;
    }
    requestedOwner = webSlot();
    webLastSeen[requestedOwner] = millis();
    int g=server.arg("v").toInt();
    if(g!=0 && g!=2 && g!=4){
      requestedOwner=-1;
      server.send(400,"text/plain","Unavailable");
      return;
    }
    startGame(g);
  } else if (a == "retry") {
    if(webSlot()!=roundOwner){
      server.send(403,"text/plain","Owner only");
      return;
    }
    if (state != RESULT) {
      server.send(409,"text/plain","No result");
      return;
    }
    int g = gameSlot(lastGame);
    if (g != 0 && g != 2 && g != 4) {
      server.send(400,"text/plain","Unavailable");
      return;
    }
    if (gameWon && level[g] < MAX_LEVEL) level[g]++;
    saveLevels();
    requestedOwner = roundOwner;
    startGame(g);
} else if (a == "menu") {
  if(webSlot()!=roundOwner || state!=RESULT){
    server.send(403,"text/plain","Owner only");
    return;
  }
  if(state == RESULT) saveLevels();
     drawMenu();
   }
  server.send(200, "text/plain", "OK");
}

// Gửi framebuffer hiện có, không cấp phát thêm 40 KiB RAM.
// Gửi RGB565 của canvas hiện có; giới hạn tần suất truyền.
void handleWebFrame() {
  if (!isGame() || !gameCanvas || !gameCanvas->getBuffer()) {
    server.send(409,"text/plain","No active game");
     return;
   }
  if (millis()-webFrameAt < 500) {
    server.send(429,"text/plain","Rate limited");
    return;
  }
  webFrameAt=millis();
  server.sendHeader("Cache-Control","no-store");
  server.setContentLength(W*H*2);
  server.send(200,"application/octet-stream", "");
  server.client().write(reinterpret_cast<const uint8_t*>(gameCanvas->getBuffer()), W*H*2);
}
// Phiên quản trị duy nhất, hết hạn sau 15 phút không hoạt động.
// Token phiên quản trị; adminSeen/adminFailedAt là mốc ms và adminFailed ghi lần sai.
String adminToken;
uint32_t adminSeen=0, adminFailedAt=0;
bool adminFailed=false;
// Kiểm tra token phiên Admin và làm mới thời gian hoạt động.
bool requireAdmin() {
  server.sendHeader("Cache-Control","no-store");
  if(adminToken.length()==0 || millis()-adminSeen>=900000UL || server.arg("token")!=adminToken){
    server.send(401,"text/plain","Unauthorized");
    return false;
  }
  adminSeen=millis();
  return true;
}
// Xác thực mật khẩu, giới hạn thử sai, tạo token và tách ghế chơi.
void handleAdminLogin(){
  server.sendHeader("Cache-Control","no-store");
  if(strlen(ADMIN_PASSWORD)<12){
    server.send(503,"text/plain","Admin password not configured");
    return;
  }
  if(adminFailed && millis()-adminFailedAt<2000UL){
    server.send(429,"text/plain","Try again later");
    return;
  }
  if(server.arg("password")!=ADMIN_PASSWORD){
    adminFailed=true;
    adminFailedAt=millis();
    server.send(403,"text/plain","Wrong password");
    return;
  }
  adminFailed=false;
  finishBuzzerTest("stopped");
  finishHardwareTest("stopped");
  char token[33];
     snprintf(token,sizeof(token),"%08lx%08lx%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random());
  String c=server.arg("cid");
    adminClient=validClient(c)?c:String("");
    for(int p=0;p<4;p++)if(clients[p]==c)clearClient(p);
  adminToken=token;
  adminSeen=millis();
  server.send(200,"text/plain",adminToken);
}
// Hủy phiên Admin và dừng chẩn đoán đang chạy.
void handleAdminLogout(){
  if(!requireAdmin())return;
  finishBuzzerTest("stopped");
  finishHardwareTest("stopped");
  adminToken="";
  adminClient="";
  server.send(200,"text/plain","OK");
}
// Trả thông tin thiết bị, mạng, RAM, Flash và OTA cho Admin.
void handleDeviceStatus() {
  if(!requireAdmin())return;
  String j="{\"heap\":"+String(ESP.getFreeHeap())+",\"uptime\":"+String(millis()/1000)+",\"rssi\":"+String(WiFi.RSSI())+",\"state\":"+String((int)state)+",\"ip\":"+jsonString(WiFi.getMode()==WIFI_AP?WiFi.softAPIP().toString():WiFi.localIP().toString())+",\"ota\":"+String(otaReady?"true":"false")+"}";
  j.remove(j.length()-1);
  j+=",\"build\":\"AUTO-JOIN-HW-2\"";
  j+=",\"flash\":"+String(ESP.getFlashChipSize())+",\"psram\":"+String(ESP.getPsramSize())+",\"freePsram\":"+String(ESP.getFreePsram())+",\"ssid\":"+jsonString(WiFi.getMode()==WIFI_AP?WiFi.softAPSSID():WiFi.SSID())+",\"ap\":"+String(WiFi.getMode()==WIFI_AP?"true":"false")+",\"bridge\":"+String(lastPacketMs && millis()-lastPacketMs<3500?"true":"false")+"}";
  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json",j);
}
// Tổng hợp người chơi, điểm, cấp độ, thời gian và trạng thái chẩn đoán.
void handleAdminStatus() {
  if(!requireAdmin())return;
  String j="{\"players\":[";
  for(int i=0;i<4;i++){
    if(i)j+=',';
    j+=jsonString(playerNames[i]);
  }
  j+="],\"active\":[";
  for(int i=0;i<4;i++){
    if(i)j+=',';
    j+=onlineSlot(i)?"true":"false";
  }
  j+="],\"records\":[";
  for(int i=0;i<5;i++){
    if(i)j+=',';
    j+="{\"name\":"+jsonString(recordNames[i])+",\"score\":"+String(best[i])+"}";
  }
  j+="],\"colors\":[";
  for(int i=0;i<4;i++){
    if(i)j+=',';
    j+=String(playerColor[i]);
  }
  j+="],\"levels\":[";
  for(int i=0;i<5;i++){
    if(i)j+=',';
    j+=String(level[i]);
  }
  j+="],\"liveScores\":[";
    for(int p=0;p<4;p++){
      if(p)j+=',';
    j+=String((isGame()||state==RESULT)&&roundMember[p]?((state==SNAKE||(state==RESULT&&lastGame==SNAKE))?snakePoints[p]:(state==TANK||(state==RESULT&&lastGame==TANK))?tankPoints[p]:p==roundOwner?score:0):0);
  }
  j+="],\"playing\":[";
    for(int p=0;p<4;p++){
      if(p)j+=',';
    j+=(isGame()&&roundMember[p]&&onlineSlot(p))?"true":"false";
  }
  j+="],\"seconds\":[";
  for(int p=0;p<4;p++){
    if(p)j+=',';
    j+=String(played[p]+pendingPlay[p]/1000);
  }
  j+="],\"blocked\":[";
  for(int p=0;p<4;p++){
    if(p)j+=',';
    j+=blockedClients[p].length()?"true":"false";
  }
  j+="],\"testing\":"+String(buzzerTesting?"true":"false");
  uint32_t buzzerElapsed=millis()-buzzerTestAt;
  j+=",\"buzzerRemaining\":"+String(buzzerTesting&&buzzerElapsed<15000?15000-buzzerElapsed:0);
  j+=",\"buzzerResult\":"+jsonString(buzzerTestResult);
  j+=",\"buzzerAttached\":"+String(buzzerAttached?"true":"false")+",\"buzzerHz\":"+String(buzzerHz)+",\"buzzerDuty\":"+String(buzzerDuty);
  j+=",\"hardware\":"+String(hardwareTest)+",\"lastTest\":"+String(hardwareLastTest)+",\"step\":"+String(hardwareStep);
  uint32_t duration=hardwareTest==1?TFT_TEST_MS:KEY_TEST_MS;
  uint32_t elapsed=millis()-hardwareStarted;
  j+=",\"remaining\":"+String(hardwareTest&&elapsed<duration?duration-elapsed:0);
  j+=",\"adc\":"+String(hardwareADC)+",\"key\":"+String(hardwareKey)+",\"keys\":"+String(hardwareKeys)+",\"hardwareResult\":"+jsonString(hardwareResult);
  j+=",\"keyADC\":[";
  for(int i=0;i<5;i++){
    if(i)j+=',';
    j+=String(hardwareKeyADC[i]);
  }
  j+=']';
  j+=",\"volume\":"+String(soundVolume)+",\"bgm\":"+String(bgmEnabled?"true":"false")+"}";
     server.sendHeader("Cache-Control","no-store");
    server.send(200,"application/json",j);
}
// Mọi thao tác cần phiên Admin; âm thanh và chẩn đoán có điều kiện riêng.
// Xác thực và điều phối thao tác quản trị, kiểm tra tham số và trạng thái.
void handleAdminAction(){
  if(!requireAdmin())return;
  String action=server.arg("action");
  if(action=="stop"){
    if(hardwareTest||virtualKeyboardActive){
      server.send(423,"text/plain","Hardware/keyboard busy");
      return;
    }
    for(int i=0;i<4;i++){
      webJoyX[i]=webJoyY[i]=0;
      webOkPressed[i]=false;
    }
    drawMenu();
    server.send(200,"text/plain","OK");
    return;
  }
  if(action=="block"||action=="unblock"||action=="kick"){
    int p=server.arg("index").toInt();
    if(p<0||p>=4){
      server.send(400,"text/plain","Index");
      return;
    }
    if(action=="block"){
      if(!clients[p].length()||blockedClients[p].length()){
        server.send(409,"text/plain","Unavailable");
      return;
    }
    blockedClients[p]=clients[p];
      clearClient(p);
    }
    else if(action=="unblock")blockedClients[p]="";
    else clearClient(p);
    server.send(200,"text/plain","OK");
    return;
  }
  if(action=="testStop"){
    finishBuzzerTest("stopped");
    server.send(200,"text/plain","OK");
    return;
  }
  if(action=="test"){
    finishBuzzerTest("stopped");
    if(!buzzerAttached)initSound();
    if(!buzzerAttached){
      buzzerTestResult="error";
      server.send(503,"text/plain","PWM unavailable");
      return;
    }
    stopBgm();
    buzzerActiveMode=server.arg("mode")=="active";
    buzzerTestAt=millis();
    buzzerTesting=true;
    buzzerTestResult="running";
    updateBgm(); // Start and verify the first PWM note before acknowledging.
    server.send(buzzerTesting?200:503,"text/plain",buzzerTesting?"OK":"PWM start failed");
    return;
  }
  if(action=="hardwareStop"){
    finishHardwareTest("stopped");
    server.send(200,"text/plain","OK");
    return;
  }
  if(action=="tftTest"||action=="keyTest"){
    if(hardwareTest){
      server.send(423,"text/plain","Test already running");
      return;
    }
    if(virtualKeyboardActive){
      server.send(423,"text/plain","Close Wi-Fi password keyboard first");
      return;
    }
    startHardwareTest(action=="tftTest"?1:2);
    server.send(200,"text/plain","OK");
    return;
  }
  if(hardwareTest && action!="audio"){
    server.send(423,"text/plain","Hardware test");
    return;
  }
  if(state!=MENU && action!="audio"){
    server.send(409,"text/plain","Return to menu");
    return;
  }
  String idx=server.arg("index");
  int i=idx.toInt();
  bool validIndex=idx==String(i) && i>=0 && i<5;
  if(action=="record" || action=="records" || action=="level" || action=="levels" || action=="player" || action=="audio"){
    if((action=="record"||action=="level"||action=="player") && (!validIndex || (action=="player"&&i>=4))){
      server.send(400,"text/plain","Invalid index");
      return;
    }
    String vol=server.arg("volume"), music=server.arg("bgm");
    int v=vol.toInt();
    if(action=="audio" && (vol!=String(v)||v<0||v>10||(music!="0"&&music!="1"))){
      server.send(400,"text/plain","Invalid audio");
      return;
    }
    if(!prefs.begin("minigame",false)){
      server.send(500,"text/plain","NVS error");
      return;
    }
    int target=action=="level"?server.arg("value").toInt():1;
       if(target<1||target>10){
         prefs.end();
      server.send(400,"text/plain","Invalid level");
      return;
    }
    bool ok=true;
    const char* keys[]={"snake","tetris","pacman","breakout","tank"};
    const char* lv[]={"snakeLv","tetrisLv","pacmanLv","breakoutLv","tankLv"};
    if(action=="record"||action=="records")for(int k=0;k<5;k++)if(action=="records"||k==i){
      bool saved=prefs.putInt(keys[k],0)==4;
       if(saved)best[k]=0;
       String rk=String("record")+k;
      bool named=!prefs.isKey(rk.c_str())||prefs.remove(rk.c_str());
       if(named)recordNames[k]="";
      ok=ok&&saved&&named;
    }
    if(action=="level"||action=="levels")for(int k=0;k<5;k++)if(action=="levels"||k==i){
      bool saved=prefs.putInt(lv[k],target)==4;
      if(saved)level[k]=target;
      ok=ok&&saved;
    }
    if(action=="player"){
      String name=String("P")+(i+1);
      bool n=prefs.putString((String("player")+i).c_str(),name)>0;
      bool c=prefs.putUChar((String("color")+i).c_str(),i)==1;
      if(n)playerNames[i]=name;
      if(c)playerColor[i]=i;
      ok=n&&c;
    }
    if(action=="audio"){
      bool a=prefs.putInt("vol",v)==4;
      bool b=prefs.putBool("bgm",music=="1")==1;
      if(a)soundVolume=v;
      if(b)bgmEnabled=music=="1";
      ok=a&&b;
    }
    prefs.end();
      if(action!="audio")drawMenu();
      else if(!buzzerTesting && (!bgmEnabled||soundVolume==0))stopBgm();
      server.send(ok?200:500,"text/plain",ok?"OK":"NVS write error; some changes may have saved");
      return;
  }
  server.send(400,"text/plain","Invalid action");
}
// Đăng ký các tuyến HTTP và khởi tạo ArduinoOTA nếu đủ điều kiện.
void startWebServer() {
  if (webServerRunning) return;
  server.on("/", HTTP_GET, handleWebRoot);
  server.on("/admin", HTTP_GET, handleWebRoot);
  server.on("/join",HTTP_POST,handleJoin);
  server.on("/leave",HTTP_POST,handleLeave);
  server.on("/in", HTTP_GET, handleWebInput);
  server.on("/cmd", HTTP_GET, handleWebCmd);
  server.on("/profile", HTTP_POST, handleWebProfile);
  server.on("/status", HTTP_GET, handleWebStatus);
  server.on("/frame", HTTP_GET, handleWebFrame);
  server.on("/device", HTTP_POST, handleDeviceStatus);
  server.on("/admin/login", HTTP_POST, handleAdminLogin);
  server.on("/admin/logout", HTTP_POST, handleAdminLogout);
  server.on("/admin/status", HTTP_POST, handleAdminStatus);
  server.on("/admin/action", HTTP_POST, handleAdminAction);
  server.begin();
  webServerRunning = true;
  // OTA chỉ bật khi có mật khẩu riêng và partition OTA.
  if (strlen(OTA_PASSWORD)>=12 && esp_ota_get_next_update_partition(nullptr)) {
    ArduinoOTA.setHostname("mini-game-console");
    ArduinoOTA.setPassword(OTA_PASSWORD);
    ArduinoOTA.begin();
    otaReady=true;
  }
}

// Dừng WebServer, OTA và các phiên/chẩn đoán liên quan.
void stopWebServer() {
  if (!webServerRunning) return;
  if (otaReady) {
    ArduinoOTA.end();
    otaReady=false;
  }
  finishBuzzerTest("stopped");
  finishHardwareTest("stopped");
  adminToken="";
  adminClient="";
  for(int p=0;p<4;p++)clearClient(p);
  server.stop();
  webServerRunning = false;
}

// =========================================================================
// [10. BÀN PHÍM ẢO VIRTUAL KEYBOARD]
// =========================================================================
// Vùng phím ảo đã vẽ, dùng chọn và tô sáng phím.
struct VkbKeyBox {
  int x, y, w, h;
  String label;
  bool isSpecial;
};

// Danh sách phím ảo đã vẽ và chỉ số phím chọn.
static std::vector<VkbKeyBox> vkbRenderedKeys;
static int vkbSelectedIdx = 0;

// Vẽ một phím ảo và lưu thông tin vùng hiển thị.
void vkbDrawCallback(int x, int y, int w, int h, const char* label, bool isSpecial, bool isPressed) {
  VkbKeyBox box;
  box.x = x;
  box.y = y;
  box.w = w;
  box.h = h;
  box.label = String(label);
  box.isSpecial = isSpecial;
  vkbRenderedKeys.push_back(box);

  bool activeShift = (box.label == "^" && isPressed);
  uint16_t bg = activeShift ? CYAN : (isSpecial ? PANEL_NAVY : BG_NAVY);
  uint16_t fg = activeShift ? BG_NAVY : WHITE;

  tft.fillRoundRect(x, y, w, h, 2, bg);
  tft.drawRoundRect(x, y, w, h, 2, BORDER_NAVY);

  tft.setTextSize(1);
  tft.setTextColor(fg, bg);

  String disp = box.label;
  if (disp == "Laban Key") disp = "SPACE";
  else if (disp == " spaces") disp = ":";

  int16_t x1, y1;
  uint16_t tw, th;
  tft.getTextBounds(disp.c_str(), 0, 0, &x1, &y1, &tw, &th);
  int tx = x + max(1, (w - (int)tw) / 2);
  int ty = y + max(1, (h - (int)th) / 2);
  tft.setCursor(tx, ty);
  tft.print(disp);
}

// Đổi trạng thái tô sáng của phím được chọn.
void vkbHighlightKey(int idx, bool active) {
  if (idx < 0 || idx >= (int)vkbRenderedKeys.size()) return;
  const VkbKeyBox& k = vkbRenderedKeys[idx];
  tft.drawRoundRect(k.x, k.y, k.w, k.h, 2, active ? YELLOW : BORDER_NAVY);
}

// Mở giao diện nhập mật khẩu Wi-Fi bằng phím điều hướng vật lý.
String openVirtualKeyboardWithJoystick(const String& wifiName) {
  virtualKeyboardActive=true;
  tft.setRotation(1);
  tft.fillScreen(BG_NAVY);

  String inputStr = "";
  vkbRenderedKeys.clear();
  vkbSelectedIdx = 0;

  vkb.begin(160, 128, 37, vkbDrawCallback);
  vkb.setMode(MODE_LOWERCASE);
  if (!vkbRenderedKeys.empty()) vkbHighlightKey(vkbSelectedIdx, true);

  String safeHeader = sanitizeWifiLabel(wifiName);
  if (safeHeader.length() > 25) safeHeader = safeHeader.substring(0, 23) + "..";

  auto redrawHeader = [&]() {
    tft.fillRect(0, 0, 160, 36, BG_NAVY);
    tft.setTextSize(1);
    tft.setTextColor(CYAN, BG_NAVY);
    tft.setCursor(3, 4);
    tft.print(safeHeader);

    tft.drawRect(2, 16, 156, 18, WHITE);
    tft.setTextColor(YELLOW, BG_NAVY);
    tft.setCursor(5, 21);
    String shown = inputStr;
    if (shown.length() > 23) shown = shown.substring(shown.length() - 23);
    tft.print(shown + "_");
  };

  redrawHeader();
  uint32_t lastNavMs = 0;

  while (true) {
    if (webServerRunning) server.handleClient();
    updateInput();
    updateBgm();
    uint32_t now = millis();

    int screenMoveX = joyY;
    int screenMoveY = -joyX;

    if ((screenMoveX != 0 || screenMoveY != 0) && now - lastNavMs > 160 && !vkbRenderedKeys.empty()) {
      lastNavMs = now;
      int oldIdx = vkbSelectedIdx;

      if (screenMoveX != 0) {
        vkbSelectedIdx = (vkbSelectedIdx + (screenMoveX > 0 ? 1 : (int)vkbRenderedKeys.size() - 1)) % (int)vkbRenderedKeys.size();
      } else if (screenMoveY != 0) {
        const VkbKeyBox& cur = vkbRenderedKeys[vkbSelectedIdx];
        int curCx = cur.x + cur.w / 2;
        int curCy = cur.y + cur.h / 2;
        int bestIdx = vkbSelectedIdx;
        int bestDist = 999999;

        for (int i = 0; i < (int)vkbRenderedKeys.size(); i++) {
          int ny = vkbRenderedKeys[i].y + vkbRenderedKeys[i].h / 2;
          if ((screenMoveY > 0 && ny > curCy + 8) || (screenMoveY < 0 && ny < curCy - 8)) {
            int nx = vkbRenderedKeys[i].x + vkbRenderedKeys[i].w / 2;
            int scoreDist = abs(ny - curCy) * 10 + abs(nx - curCx);
            if (scoreDist < bestDist) {
              bestDist = scoreDist;
              bestIdx = i;
            }
          }
        }
        vkbSelectedIdx = bestIdx;
      }

      vkbHighlightKey(oldIdx, false);
      vkbHighlightKey(vkbSelectedIdx, true);
    }

    if (shortPress && !vkbRenderedKeys.empty()) {
      playClickSfx();
      const VkbKeyBox& sel = vkbRenderedKeys[vkbSelectedIdx];
      String lbl = sel.label;
      KeyMode curMode = vkb.getMode();

      if (lbl == "^") {
        vkbRenderedKeys.clear();
        vkb.setMode(curMode == MODE_LOWERCASE ? MODE_UPPERCASE : MODE_LOWERCASE);
        if (vkbSelectedIdx >= (int)vkbRenderedKeys.size()) vkbSelectedIdx = 0;
        vkbHighlightKey(vkbSelectedIdx, true);
      } else if (lbl == "123") {
        vkbRenderedKeys.clear();
        vkb.setMode(MODE_NUMBERS);
        if (vkbSelectedIdx >= (int)vkbRenderedKeys.size()) vkbSelectedIdx = 0;
        vkbHighlightKey(vkbSelectedIdx, true);
      } else if (lbl == "#+=") {
        vkbRenderedKeys.clear();
        vkb.setMode(MODE_SYMBOLS);
        if (vkbSelectedIdx >= (int)vkbRenderedKeys.size()) vkbSelectedIdx = 0;
        vkbHighlightKey(vkbSelectedIdx, true);
      } else if (lbl == "ABC") {
        vkbRenderedKeys.clear();
        vkb.setMode(MODE_LOWERCASE);
        if (vkbSelectedIdx >= (int)vkbRenderedKeys.size()) vkbSelectedIdx = 0;
        vkbHighlightKey(vkbSelectedIdx, true);
      } else if (lbl == "OK" || lbl == "Nhap") {
        break;
      } else if (lbl == "<X") {
        if (inputStr.length() > 0) inputStr.remove(inputStr.length() - 1);
        redrawHeader();
      } else if (lbl == "Laban Key") {
        inputStr += " ";
        redrawHeader();
      } else if (lbl == " spaces") {
        inputStr += ":";
        redrawHeader();
      } else {
        inputStr += lbl;
        redrawHeader();
      }
    }

    if (longPress) {
      if (inputStr.length() > 0) {
        inputStr.remove(inputStr.length() - 1);
        redrawHeader();
        playClickSfx();
      } else {
        break;
      }
    }
    yield();
    delay(8);
  }

  tft.setRotation(0);
  virtualKeyboardActive=false;
  return inputStr;
}

// =========================================================================
// [11. LƯU TRỮ PREFERENCES & QUẢN LÝ WI-FI]
// =========================================================================
// Đọc cấu hình NVS; dữ liệu vẫn tồn tại sau khi tắt nguồn.
// Đọc cấu hình, hồ sơ, điểm và thời gian từ NVS.
void loadSettings() {
  prefs.begin("minigame", true);
  for (int i=0;i<4;i++) {
    played[i]=prefs.getUInt((String("time")+i).c_str(),0);
    playerNames[i] = prefs.getString((String("player")+i).c_str(), String("P")+(i+1));
    recordNames[i] = prefs.getString((String("record")+i).c_str(), "");
    playerColor[i]=min(5,(int)prefs.getUChar((String("color")+i).c_str(),i));
  }
  recordNames[4]=prefs.getString("record4", "");
  best[4]=prefs.getInt("tank",0);
  level[4]=constrain(prefs.getInt("tankLv",1),1,MAX_LEVEL);
  best[0] = prefs.getInt("snake", 0);
  best[1] = prefs.getInt("tetris", 0);
  best[2] = prefs.getInt("pacman", 0);
  best[3] = prefs.getInt("breakout", 0);
  level[0] = constrain(prefs.getInt("snakeLv", 1), 1, MAX_LEVEL);
  level[1] = constrain(prefs.getInt("tetrisLv", 1), 1, MAX_LEVEL);
  level[2] = constrain(prefs.getInt("pacmanLv", 1), 1, MAX_LEVEL);
  level[3] = constrain(prefs.getInt("breakoutLv", 1), 1, MAX_LEVEL);
  bgmEnabled = prefs.getBool("bgm", true);
  soundVolume = constrain(prefs.getInt("vol", 5), 0, 10);
  savedSsid = prefs.getString("ssid", "");
  savedPass = prefs.getString("pass", "");
  prefs.end();
}

// Lưu âm lượng và trạng thái nhạc nền vào NVS.
void saveAudioSettings() {
  prefs.begin("minigame", false);
  prefs.putBool("bgm", bgmEnabled);
  prefs.putInt("vol", soundVolume);
  prefs.end();
}

// Lưu SSID và mật khẩu mạng đã chọn.
void saveWifiCredentials(const String& s, const String& p) {
  savedSsid = s;
  savedPass = p;
  prefs.begin("minigame", false);
  prefs.putString("ssid", savedSsid);
  prefs.putString("pass", savedPass);
  prefs.end();
}

// Lưu cấp độ của năm game vào NVS.
void saveLevels() {
  prefs.begin("minigame", false);
  prefs.putInt("snakeLv", level[0]);
  prefs.putInt("tetrisLv", level[1]);
  prefs.putInt("pacmanLv", level[2]);
  prefs.putInt("breakoutLv", level[3]);
  prefs.putInt("tankLv",level[4]);
  prefs.end();
}

// Dừng dịch vụ mạng và tắt Wi-Fi.
void turnOffAllWifi() {
  stopWebServer();
  WiFi.softAPdisconnect(true);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  currentWifiSubMode = WIFI_OFF_MODE;
}

// Bật chế độ STA và kết nối mạng đã lưu.
void enableWifiStaMode() {
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  currentWifiSubMode = WIFI_STA_MODE;
  if (savedSsid.length() > 0) {
    WiFi.begin(savedSsid.c_str(), savedPass.c_str());
  }
  startWebServer();
}

// Bật điểm truy cập cục bộ và WebServer.
void enableWifiApMode() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(apSsid, apPass, WIFI_CHANNEL, 0, 8); // 4 game clients + admin + waiting clients
  currentWifiSubMode = WIFI_AP_MODE;
  startWebServer();
}

// =========================================================================
// [12. GIAO THỨC ESP-NOW TRUYỀN SLIDE POWERPOINT]
// =========================================================================
// Callback chạy trong task Wi-Fi: chỉ kiểm tra và sao chép gói tin nhỏ.
// Không vẽ TFT ở đây; loop() lấy bản sao dưới khóa mux rồi cập nhật giao diện.
// Kiểm tra và nhận gói ESP-NOW; không vẽ TFT trong callback Wi-Fi.
void onDataRecv(const esp_now_recv_info_t* info, const uint8_t* incomingData, int len) {
  if (!incomingData || len < 8 || state != POWERPOINT) return;
  DataPacket pkt = {};
  memcpy(&pkt, incomingData, min((size_t)len, sizeof(pkt)));
  if (pkt.magic != 0x5A77 || pkt.len > MAX_PAYLOAD || len < 8 + pkt.len) return;
  if (pkt.type == 3) {
    lastPacketMs = millis();
    return;
  }
  // Python chỉ gửi một dashboard ngắn; không còn ghép mảnh ảnh/văn bản.
  if (pkt.type != 2 || pkt.param1 != 0 || pkt.param2 != pkt.len ||
      pkt.len == 0 || pkt.len >= DASHBOARD_CAPACITY) return;
  portENTER_CRITICAL(&mux);
  memcpy(slideTextBuf, pkt.data, pkt.len);
  slideTextBuf[pkt.len] = '\0';
  textUpdated = true;
  portEXIT_CRITICAL(&mux);
  lastPacketMs = millis();
}

// Đóng gói lệnh NEXT/PREV/PONG và gửi qua ESP-NOW.
void sendPptCommand(uint8_t cmdCode) {
  if (!espNowInitialized || state != POWERPOINT) return;
  CmdPacket pkt;
  pkt.magic = 0x5A78;
  pkt.cmd = cmdCode;
  pkt.checksum = cmdCode ^ 0xAA;

  if (!esp_now_is_peer_exist(c3PeerMac)) {
    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, c3PeerMac, 6);
    peerInfo.channel = WIFI_CHANNEL;
    peerInfo.ifidx = WIFI_IF_STA;
    peerInfo.encrypt = false;
    esp_now_add_peer(&peerInfo);
  }
  esp_now_send(c3PeerMac, (uint8_t*)&pkt, sizeof(CmdPacket));
}

// =========================================================================
// [13. GIAO DIỆN ĐỒ HỌA CHUNG & MENU CHÍNH]
// =========================================================================
// Vẽ văn bản căn giữa theo tọa độ y, màu và cỡ chữ.
void centered(const char* s, int y, uint16_t c, uint8_t size = 1) {
  tft.setTextSize(size);
  tft.setTextColor(c, BG_NAVY);
  int16_t x1, y1;
  uint16_t tw, th;
  tft.getTextBounds(s, 0, y, &x1, &y1, &tw, &th);
  tft.setCursor((W - tw) / 2, y);
  tft.print(s);
}

// Vẽ một dòng menu chính và trạng thái chọn.
void drawMenuRow(int i, bool selected) {
  const char* names[] = {"SNAKE", "TETRIS", "PAC-MAN", "BREAKOUT", "TANK", "POWERPOINT", "SETTING"};
  const uint16_t rowColors[] = {
    COLOR_SNAKE, COLOR_TETRIS, COLOR_PACMAN,
    COLOR_BREAKOUT, GREEN, COLOR_POWERPOINT, COLOR_SETTING
  };
  int y = 23 + i * 19;
  uint16_t c = rowColors[i];

  if (selected) {
    tft.fillRoundRect(4, y, 120, 17, 4, c);
    tft.setTextColor(BG_NAVY, c);
  } else {
    tft.fillRoundRect(4, y, 120, 17, 4, PANEL_NAVY);
    tft.drawRoundRect(4, y, 120, 17, 4, c);
    tft.setTextColor(c, PANEL_NAVY);
  }

  tft.setTextSize(1);
  tft.setCursor(9, y + 6);
  tft.print(names[i]);

  if (i < 5) {
    tft.setCursor(100, y + 6);
    tft.print("L");
    tft.print(level[i]);
  }
}

// Khôi phục trạng thái menu và vẽ toàn bộ danh sách chức năng.
void drawMenu() {
  stopBgm();
  state = MENU;
  tft.setRotation(0);
  tft.fillScreen(BG_NAVY);
  tft.drawRect(SAFE_X, SAFE_Y, SAFE_W, SAFE_H, BORDER_NAVY);
  centered("MINI GAME", 7, WHITE, 1);
  tft.drawFastHLine(SAFE_X, 20, SAFE_W, BORDER_NAVY);
  for (int i = 0; i < 7; i++) drawMenuRow(i, i == menuIndex);
}

// =========================================================================
// [14. MỤC POWERPOINT REMOTE - TỐI ƯU BỘ NHỚ & THAO TÁC NÚT OK]
// =========================================================================
// Vẽ chỉ báo kết nối PowerPoint.
void drawStatusDot() {
  uint16_t c = (lastPacketMs != 0 && millis() - lastPacketMs < 3500) ? GREEN : CORAL;
  tft.fillRect(124, 1, 3, 3, c);
}

// Tách trường ASCII theo khóa từ dashboard vào bộ đệm giới hạn.
static void getDashboardField(const char* src, const char* key, char* out, size_t outSize) {
  if (!outSize) return;
  out[0] = '\0';
  char needle[32];
  snprintf(needle, sizeof(needle), "%s=", key);
  const char* p = strstr(src, needle);
  if (!p) return;
  p += strlen(needle);
  const char* e = strchr(p, '\n');
  size_t n = e ? (size_t)(e-p) : strlen(p);
  if (n >= outSize) n=outSize-1;
  memcpy(out,p,n);
  out[n]='\0';
}
// Cờ vẽ gộp PPT; các biến pptShown* giữ giá trị đã vẽ để tránh vẽ lại.
static bool pptBatch = false;
static uint32_t pptShownSeconds = UINT32_MAX;
static int pptShownIndex = -1, pptShownTotal = -1, pptShownStatus = -1;
// Chọn bề mặt vẽ cho giao diện PowerPoint.
static Adafruit_GFX& pptSurface() {
  return gameCanvas && gameCanvas->getBuffer() ? static_cast<Adafruit_GFX&>(*gameCanvas) : static_cast<Adafruit_GFX&>(tft);
}
// Đẩy vùng hàng thay đổi từ canvas ra TFT.
static void pptFlushRows(int y, int h) {
  if (!pptBatch && gameCanvas && gameCanvas->getBuffer())
    tft.drawRGBBitmap(0, y, gameCanvas->getBuffer() + y * W, W, h);
}
// Vẽ chữ căn giữa trên bề mặt PowerPoint.
static void drawCenteredText(const char* text, int y, uint8_t size, uint16_t color) {
  pptSurface().setTextSize(size);
  pptSurface().setTextColor(color, BG_NAVY);
  int16_t x1, y1;
  uint16_t w, h;
  pptSurface().getTextBounds(text, 0, y, &x1, &y1, &w, &h);
  int x = ((int)pptSurface().width() - (int)w) / 2 - x1;
  pptSurface().setCursor(x, y);
  pptSurface().print(text);
}

// Tính số giây tích lũy và đoạn timer đang chạy.
static uint32_t pptElapsedSeconds() {
  uint32_t elapsed = pptTimerAccumulatedMs;
  if (pptTimerRunning) elapsed += millis() - pptTimerStartMs;
  return elapsed / 1000UL;
}

// Chỉ vẽ lại khi số giây hiển thị thay đổi để giảm nháy.
// Cập nhật riêng đồng hồ khi số giây thay đổi.
static void drawPptClockOnly() {
  uint32_t seconds = pptElapsedSeconds();
  if (!pptBatch && seconds == pptShownSeconds) return;
  pptShownSeconds = seconds;
  uint32_t hh = seconds / 3600UL;
  uint32_t mm = (seconds / 60UL) % 60UL;
  uint32_t ss = seconds % 60UL;
  char timer[16];
  snprintf(timer, sizeof(timer), "%02lu:%02lu:%02lu", (unsigned long)hh,
           (unsigned long)mm, (unsigned long)ss);
  // Chỉ xóa khu vực clock, không fillScreen, tránh nháy TFT mỗi giây.
  pptSurface().fillRect(0, 34, pptSurface().width(), 28, BG_NAVY);
  drawCenteredText(timer, 39, 2, WHITE);
  pptFlushRows(34, 28);
}

// Vẽ trạng thái chạy/dừng timer khi có thay đổi.
static void drawPptTimerStatus() {
  uint32_t elapsedMs = pptTimerAccumulatedMs;
  if (pptTimerRunning) elapsedMs += millis() - pptTimerStartMs;
  int status = pptTimerRunning ? 2 : (elapsedMs ? 1 : 0);
  if (!pptBatch && status == pptShownStatus) return;
  pptShownStatus = status;
  const char* label = pptTimerRunning ? "RUNNING" : (elapsedMs ? "PAUSED" : "READY");
  pptSurface().fillRect(0, 63, pptSurface().width(), 15, BG_NAVY);
  drawCenteredText(label, 66, 1, pptTimerRunning ? GREEN : YELLOW);
  pptFlushRows(63, 15);
}

// Vẽ số slide và thanh tiến độ trình chiếu, không phải tiến độ tải dữ liệu.
// Hiển thị số slide hiện tại, tổng slide và tiến độ.
static void drawPptSlideArea() {
  if (!pptBatch && pptShownIndex == pptSlideIndex && pptShownTotal == pptSlideTotal) return;
  pptShownIndex = pptSlideIndex;
  pptShownTotal = pptSlideTotal;
  pptSurface().fillRect(0, 82, pptSurface().width(), 78, BG_NAVY);
  char slideLabel[24];
  snprintf(slideLabel, sizeof(slideLabel), "%d / %d", max(0, pptSlideIndex), max(0, pptSlideTotal));
  drawCenteredText(slideLabel, 91, 2, CYAN);
  drawCenteredText("CURRENT SLIDE", 111, 1, MUTED_SLATE);

  const int barW = 112, barH = 9;
  const int barX = (pptSurface().width() - barW) / 2, barY = 127;
  pptSurface().drawRoundRect(barX, barY, barW, barH, 3, MUTED_SLATE);
  int total = max(1, pptSlideTotal);
  int current = constrain(pptSlideIndex, 0, total);
  int fillW = (barW - 4) * current / total;
  if (fillW > 0) pptSurface().fillRoundRect(barX + 2, barY + 2, fillW, barH - 4, 2, CYAN);
  drawCenteredText("< PREV       NEXT >", 139, 1, WHITE);
  drawCenteredText("HOLD OK 5S:BACK", 151, 1, WHITE);
  pptFlushRows(82, 78);
}

// Vẽ toàn bộ màn hình trình chiếu lần đầu.
static void drawPptTimerScreen() {
  // Full draw only on mode entry. Subsequent clock ticks redraw small regions.
  pptBatch = true;
  pptSurface().fillScreen(BG_NAVY);
  pptSurface().setTextWrap(false);
  drawCenteredText("PRESENTATION TIMER", 2, 1, CYAN);
  drawCenteredText("UP:RESET DOWN:RUN", 13, 1, WHITE);
  pptSurface().drawFastHLine(8, 23, pptSurface().width() - 16, BORDER_NAVY);
  drawPptClockOnly();
  drawPptTimerStatus();
  pptSurface().drawFastHLine(8, 80, pptSurface().width() - 16, BORDER_NAVY);
  drawPptSlideArea();
  pptBatch = false;
  pptFlushRows(0, H);
  drawStatusDot();
}

// Gọi hàm vẽ đầy đủ giao diện PowerPoint.
void renderPptFullScreen() {
  drawPptTimerScreen();
}

// Cộng thời gian đã chạy khi pause; khi resume chỉ đặt lại mốc bắt đầu.
// Chuyển chạy/tạm dừng, bảo toàn thời gian tích lũy.
static void pptToggleTimer() {
  const uint32_t now = millis();
  if (pptTimerRunning) {
    pptTimerAccumulatedMs += now - pptTimerStartMs;
    pptTimerRunning = false;
  } else {
    pptTimerStartMs = now;
    pptTimerRunning = true;
  }
  drawPptClockOnly();
  drawPptTimerStatus();
  Serial.printf("[PPT] DOWN -> %s\n", pptTimerRunning ? "RUNNING" : "PAUSED");
}

// Xóa thời gian tích lũy và dừng đồng hồ, không đổi slide.
// Đặt thời gian về 0 và dừng timer, không đổi slide.
static void pptResetTimer() {
  pptTimerRunning = false;
  pptTimerAccumulatedMs = 0;
  pptTimerStartMs = 0;
  drawPptClockOnly();
  drawPptTimerStatus();
}



// Chuyển Wi-Fi sang ESP-NOW, reset đồng hồ và khởi tạo giao diện; chờ thả nút vào menu.
// Dừng Web, khởi tạo ESP-NOW, reset timer và chờ thả OK.
void startPowerPoint() {
  state = POWERPOINT;
  pptPreviousKey = hwControl.ladderKey();
  pptPendingNext = 0;
  pptWaitRelease = true;
  Serial.println("[PPT] Calibrated RIGHT=4 OK=5");
  pptOkArmed = false;
  pptOkPressedAt = 0;
  stopBgm();
  tft.setRotation(0); // Màn hình dọc cố định.
  portENTER_CRITICAL(&mux);
  slideTextBuf[0] = '\0';
  textUpdated = false;
  portEXIT_CRITICAL(&mux);
  lastPacketMs = 0;
  pptSlideIndex = 0;
  pptSlideTotal = 0;
  pptTimerRunning = false;
  pptTimerAccumulatedMs = 0;
  pptTimerStartMs = 0;
  pptLastUiTick = millis();

  stopWebServer();
  WiFi.softAPdisconnect(true);
  WiFi.disconnect(true);
  delay(40);
  WiFi.mode(WIFI_STA);
  delay(40);
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);

  if (espNowInitialized) {
    esp_now_unregister_recv_cb();
    esp_now_deinit();
    espNowInitialized = false;
  }
  if (esp_now_init() == ESP_OK) {
    espNowInitialized = true;
    esp_now_register_recv_cb(onDataRecv);
    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, c3PeerMac, 6);
    peerInfo.channel = WIFI_CHANNEL;
    peerInfo.ifidx = WIFI_IF_STA;
    peerInfo.encrypt = false;
    if (!esp_now_is_peer_exist(c3PeerMac)) esp_now_add_peer(&peerInfo);
    sendPptCommand(3);
  }
  renderPptFullScreen();
}

// Giải phóng ESP-NOW và khôi phục chế độ Wi-Fi trước khi vẽ menu.
// Dừng ESP-NOW, khôi phục Wi-Fi và trở về menu.
void stopPowerPoint() {
  state = MENU;
  if (espNowInitialized) {
    esp_now_unregister_recv_cb();
    esp_now_deinit();
    espNowInitialized = false;
    delay(20);
  }
  if (currentWifiSubMode == WIFI_STA_MODE) enableWifiStaMode();
  else if (currentWifiSubMode == WIFI_AP_MODE) enableWifiApMode();
  else turnOffAllWifi();
  drawMenu();
}

// Xử lý cạnh nhấn/thả, giữ OK 5 giây và nhận dashboard; RIGHT chỉ gửi khi thả.
// Xử lý phím riêng của Presenter, timer, heartbeat và dashboard nhận được.
void runPowerPoint() {
  static uint32_t lastPongMs = 0, lastDotMs = 0;
  const uint32_t now = millis();

  ControlSignal ctrl = hwControl.poll();
  updateGlobalLaser(ctrl.laserActive);

  if (now - lastPongMs >= 1500) {
    lastPongMs = now;
    sendPptCommand(3);
  }

  // Only the physical ladder dispatcher can send NEXT. Defer NEXT until
  // release; cancel it if the debounced key changes before release.
  const int rawKey = hwControl.ladderKey();
  const uint32_t keyNow = millis();
  const int key = rawKey;
  // Cancel a pending NEXT if ADC leaves the RIGHT band before true release.
  const int adc = hwControl.adcMedian();
  if (pptPendingNext && adc > 2189 && adc < 3507) pptPendingNext = 0;
  static uint32_t lastAdcLog = 0;
  if (key != pptPreviousKey || (key != 0 && keyNow - lastAdcLog >= 500)) {
    Serial.printf("[PPT KEY] ADC=%d RAW=%d LOGICAL=%d\n", hwControl.adcMedian(), rawKey, key);
    lastAdcLog = keyNow;
  }
  if (key == 0) {
    if (pptPendingNext && pptPreviousKey == 4) {
      sendPptCommand(1);
      Serial.println("[PPT] RIGHT release -> NEXT");
    }
    pptPendingNext = 0;
    pptWaitRelease = false;
    pptOkArmed = false;
  } else if (!pptWaitRelease && pptPreviousKey == 0) {
    pptWaitRelease = true;
    switch (key) {
      case 1: sendPptCommand(2);
      break;
      case 2: pptResetTimer();
      break;
      case 3: pptToggleTimer();
      break;
      case 4: pptPendingNext = 1;
      break;
      case 5: pptOkPressedAt = keyNow;
      pptOkArmed = true;
      break;
    }
  }
  if (key != 4) pptPendingNext = 0;
  if (key != 5) pptOkArmed = false;
  if (key == 5 && pptOkArmed && keyNow - pptOkPressedAt >= PPT_OK_HOLD_MS) {
    pptOkArmed = false;
    pptPendingNext = 0;
    pptMenuReleaseGuard = true;
    Serial.println("[PPT] OK HOLD 5S -> MENU");
    setLaser(false);
    stopPowerPoint();
    return;
  }
  pptPreviousKey = key;

  // Lấy snapshot nguyên vẹn để callback không ghi đè khi đang phân tích.
  char snap[DASHBOARD_CAPACITY];
  bool txtDirty;
  portENTER_CRITICAL(&mux);
  txtDirty = textUpdated;
  if (txtDirty) memcpy(snap, slideTextBuf, sizeof(snap));
  textUpdated = false;
  portEXIT_CRITICAL(&mux);
  if (txtDirty) {
    char idx[16], tot[16];
    getDashboardField(snap, "INDEX", idx, sizeof(idx));
    getDashboardField(snap, "TOTAL", tot, sizeof(tot));
    if (idx[0]) pptSlideIndex = atoi(idx);
    if (tot[0]) pptSlideTotal = atoi(tot);
    drawPptSlideArea();
  }
  // Update the stopwatch display once per second without touching slide state.
  if (now - pptLastUiTick >= 100) {
    pptLastUiTick = now;
    drawPptClockOnly();
  }

  if (now - lastDotMs > 200) {
    lastDotMs = now;
    static int lastDotState = -1;
    int connected = lastPacketMs != 0 && now - lastPacketMs < 3500;
    if (connected != lastDotState) {
      lastDotState = connected;
      drawStatusDot();
    }
  }
}

// =========================================================================
// [15. MỤC SETTING] - WIFI / SOUND / RESET / BACK
// =========================================================================
// Đặt lại dữ liệu cài đặt/kỷ lục theo chức năng Reset của TFT.
void resetEverything() {
  prefs.begin("minigame", false);
  prefs.clear();
  prefs.end();

  for (int i = 0; i < 4; i++) {
    best[i] = 0;
     level[i] = 1;
     recordNames[i] = "";
     playerNames[i] = String("P")+(i+1);
   }
  best[4]=0;
  level[4]=1;
  recordNames[4]="";
  for(int p=0;p<4;p++)playerColor[p]=p;
  bgmEnabled = true;
  soundVolume = 5;
  savedSsid = "";
  savedPass = "";
  score = 0;
  resetPressCount = 0;
  settingIndex = 0;
  gameWon = false;
  playWinSfx();
  drawSettingMenu();
}

// Vẽ một mục trong menu cài đặt.
void drawSettingRow(int i, bool selected) {
  const char* labels[] = {"WIFI", "SOUND", "RESET", "BACK"};
  const uint16_t colors[] = {CYAN, GREEN, ORANGE, WHITE};
  int y = 30 + i * 28;
  uint16_t c = colors[i];

  if (selected) {
    tft.fillRoundRect(4, y, 120, 23, 4, c);
    tft.setTextColor(BG_NAVY, c);
  } else {
    tft.fillRoundRect(4, y, 120, 23, 4, PANEL_NAVY);
    tft.drawRoundRect(4, y, 120, 23, 4, c);
    tft.setTextColor(c, PANEL_NAVY);
  }

  tft.setTextSize(1);
  tft.setCursor(9, y + 8);
  tft.print(labels[i]);

  if (i == 2) {
    tft.setCursor(98, y + 8);
    tft.print(resetPressCount);
    tft.print("/5");
  }
}

// Vẽ màn hình cài đặt chính.
void drawSettingMenu() {
  state = SETTING;
  tft.setRotation(0);
  tft.fillScreen(BG_NAVY);
  tft.drawRect(SAFE_X, SAFE_Y, SAFE_W, SAFE_H, BORDER_NAVY);
  centered("SETTING", 7, WHITE, 1);
  tft.drawFastHLine(SAFE_X, 20, SAFE_W, BORDER_NAVY);
  for (int i = 0; i < 4; i++) drawSettingRow(i, i == settingIndex);
}

// Xử lý điều hướng và lựa chọn trong menu cài đặt.
void runSettingMenu() {
  if (joyY && millis() - lastInput > 170) {
    lastInput = millis();
    int old = settingIndex;
    settingIndex = (settingIndex + (joyY > 0 ? 1 : 3)) % 4;
    drawSettingRow(old, false);
    drawSettingRow(settingIndex, true);
  }

  if (shortPress) {
    playClickSfx();
    if (settingIndex == 0) {
      wifiMenuIndex = 0;
      drawWifiMenu();
    }
    else if (settingIndex == 1) {
      soundMenuIndex = 0;
      drawSoundMenu();
    }
    else if (settingIndex == 2) {
      uint32_t now = millis();
      if (now - resetPressAt > 3000) resetPressCount = 0;
      resetPressAt = now;
      resetPressCount++;
      drawSettingRow(2, true);
      if (resetPressCount >= 5) resetEverything();
    } else if (settingIndex == 3) {
      resetPressCount = 0;
      drawMenu();
    }
  }
  if (longPress) {
    resetPressCount = 0;
    drawMenu();
  }
}

// =========================================================================
// [16. MỤC SETTING -> WIFI]
// =========================================================================
// Hiển thị trạng thái mạng, địa chỉ IP và thông tin kết nối.
void drawWifiStatusBox() {
  tft.fillRect(4, 92, 120, 64, BG_NAVY);
  tft.drawFastHLine(4, 91, 120, BORDER_NAVY);

  u8g2.setFontMode(1);
  u8g2.setFontDirection(0);
  u8g2.setFont(u8g2_font_5x8_tf);

  auto fitLine = [](String s) -> String {
    if (s.length() > 22) s = s.substring(0, 20) + "..";
    return s;
  };

  String stText = "ST: ";
  String nameText = "ID: ";
  String passText = "PW: ";
  String ipText = "IP: ";

  if (currentWifiSubMode == WIFI_STA_MODE) {
    if (WiFi.status() == WL_CONNECTED) {
      stText += "CONNECTED";
      nameText += sanitizeWifiLabel(WiFi.SSID());
      passText += (savedPass.length() > 0 ? savedPass : "-");
      ipText += WiFi.localIP().toString();
    } else {
      stText += "CONNECTING";
      nameText += (savedSsid.length() > 0 ? sanitizeWifiLabel(savedSsid) : "-");
      passText += (savedPass.length() > 0 ? savedPass : "-");
      ipText += "0.0.0.0";
    }
  } else if (currentWifiSubMode == WIFI_AP_MODE) {
    stText += "AP ACTIVE";
    nameText += String(apSsid);
    passText += String(apPass);
    ipText += WiFi.softAPIP().toString();
  } else {
    stText += "OFF";
    nameText += "-";
    passText += "-";
    ipText += "-";
  }

  u8g2.setForegroundColor(GREEN);
  u8g2.drawUTF8(6, 103, fitLine(stText).c_str());

  u8g2.setForegroundColor(CYAN);
  u8g2.drawUTF8(6, 117, fitLine(nameText).c_str());

  u8g2.setForegroundColor(YELLOW);
  u8g2.drawUTF8(6, 131, fitLine(passText).c_str());

  u8g2.setForegroundColor(WHITE);
  u8g2.drawUTF8(6, 145, fitLine(ipText).c_str());
}

// Vẽ một mục thao tác Wi-Fi.
void drawWifiRow(int i, bool selected) {
  const char* opts[] = {"SCAN WIFI", "ACCESS POINT", "BACK"};
  const uint16_t cols[] = {CYAN, YELLOW, WHITE};
  int y = 22 + i * 22;
  uint16_t c = cols[i];

  if (selected) {
    tft.fillRoundRect(4, y, 120, 20, 4, c);
    tft.setTextColor(BG_NAVY, c);
  } else {
    tft.fillRoundRect(4, y, 120, 20, 4, PANEL_NAVY);
    tft.drawRoundRect(4, y, 120, 20, 4, c);
    tft.setTextColor(c, PANEL_NAVY);
  }
  tft.setTextSize(1);
  tft.setCursor(8, y + 6);
  tft.print(opts[i]);
}

// Vẽ danh sách cấu hình Wi-Fi.
void drawWifiMenu() {
  state = SET_WIFI;
  tft.setRotation(0);
  tft.fillScreen(BG_NAVY);
  tft.drawRect(SAFE_X, SAFE_Y, SAFE_W, SAFE_H, BORDER_NAVY);
  centered("WIFI", 6, CYAN, 1);
  tft.drawFastHLine(SAFE_X, 18, SAFE_W, BORDER_NAVY);
  for (int i = 0; i < 3; i++) drawWifiRow(i, i == wifiMenuIndex);
  drawWifiStatusBox();
}

// Vẽ một SSID trong vùng danh sách quét.
void drawScanListItem(int itemIdx, int visibleRow, bool sel) {
  int totalItems = (int)scannedSsids.size() + 1;
  int y = 22 + visibleRow * 21;
  bool isBackRow = (itemIdx == totalItems - 1);

  uint16_t borderCol = isBackRow ? YELLOW : BORDER_NAVY;
  uint16_t fillCol = sel ? (isBackRow ? YELLOW : CYAN) : PANEL_NAVY;

  tft.fillRoundRect(4, y, 120, 19, 3, fillCol);
  if (!sel) tft.drawRoundRect(4, y, 120, 19, 3, borderCol);

  tft.setTextSize(1);
  if (isBackRow) {
    tft.setTextColor(sel ? BG_NAVY : YELLOW, fillCol);
    tft.setCursor(8, y + 6);
    tft.print("< BACK");
  } else {
    tft.setTextColor(sel ? BG_NAVY : WHITE, fillCol);
    tft.setCursor(8, y + 6);
    String label = sanitizeWifiLabel(scannedSsids[itemIdx]);
    if (label.length() > 18) label = label.substring(0, 16) + "..";
    tft.print(label);
  }
}

// Vẽ trang danh sách Wi-Fi theo vị trí cuộn.
void renderWifiScanPage() {
  int totalItems = (int)scannedSsids.size() + 1;
  tft.fillRect(3, 21, 122, 134, BG_NAVY);

  int endIdx = min(totalItems, wifiScrollOffset + WIFI_VISIBLE_ROWS);
  for (int i = wifiScrollOffset; i < endIdx; i++) {
    drawScanListItem(i, i - wifiScrollOffset, i == scanSelectedIdx);
  }
}

// Quét mạng và chuẩn bị danh sách SSID để chọn.
void startWifiScanAndConnect() {
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  currentWifiSubMode = WIFI_STA_MODE;

  tft.fillScreen(BG_NAVY);
  tft.drawRect(SAFE_X, SAFE_Y, SAFE_W, SAFE_H, BORDER_NAVY);
  centered("SCANNING...", 70, CYAN, 1);

  int n = WiFi.scanNetworks();
  scannedSsids.clear();
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (s.length() > 0) {
      bool exists = false;
      for (const auto& existing : scannedSsids) {
        if (existing == s) {
          exists = true;
          break;
        }
      }
      if (!exists) scannedSsids.push_back(s);
    }
    yield();
  }
  WiFi.scanDelete();

  scanSelectedIdx = 0;
  wifiScrollOffset = 0;

  state = SET_WIFI_SCAN;
  tft.fillScreen(BG_NAVY);
  tft.drawRect(SAFE_X, SAFE_Y, SAFE_W, SAFE_H, BORDER_NAVY);
  centered("SELECT WIFI", 6, CYAN, 1);
  tft.drawFastHLine(SAFE_X, 18, SAFE_W, BORDER_NAVY);

  renderWifiScanPage();
}

// Điều hướng SSID, nhập mật khẩu và thử kết nối.
void runWifiScanSelect() {
  int totalItems = (int)scannedSsids.size() + 1;
  if (joyY && millis() - lastInput > 170) {
    lastInput = millis();
    int oldIdx = scanSelectedIdx;
    int oldOffset = wifiScrollOffset;

    scanSelectedIdx = (scanSelectedIdx + (joyY > 0 ? 1 : totalItems - 1)) % totalItems;

    if (scanSelectedIdx < wifiScrollOffset) {
      wifiScrollOffset = scanSelectedIdx;
    } else if (scanSelectedIdx >= wifiScrollOffset + WIFI_VISIBLE_ROWS) {
      wifiScrollOffset = scanSelectedIdx - WIFI_VISIBLE_ROWS + 1;
    }

    if (wifiScrollOffset != oldOffset) {
      renderWifiScanPage();
    } else {
      drawScanListItem(oldIdx, oldIdx - wifiScrollOffset, false);
      drawScanListItem(scanSelectedIdx, scanSelectedIdx - wifiScrollOffset, true);
    }
  }

  if (shortPress) {
    playClickSfx();
    if (scanSelectedIdx == totalItems - 1) {
      drawWifiMenu();
      return;
    }

    String chosenSsid = scannedSsids[scanSelectedIdx];
    String enteredPass = openVirtualKeyboardWithJoystick(chosenSsid);

    saveWifiCredentials(chosenSsid, enteredPass);
    enableWifiStaMode();

    tft.fillScreen(BG_NAVY);
    centered("CONNECTING...", 65, YELLOW, 1);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 5000) {
      updateGlobalLaser(hwControl.poll().laserActive);
      yield();
      delay(40);
    }
    drawWifiMenu();
  }

  if (longPress) {
    playClickSfx();
    drawWifiMenu();
  }
}

// Điều phối các lựa chọn STA/AP/tắt mạng và quay lại.
void runWifiMenu() {
  static uint32_t lastStatusRefresh = 0;
  if (millis() - lastStatusRefresh > 1000) {
    lastStatusRefresh = millis();
    drawWifiStatusBox();
  }

  if (joyY && millis() - lastInput > 170) {
    lastInput = millis();
    int old = wifiMenuIndex;
    wifiMenuIndex = (wifiMenuIndex + (joyY > 0 ? 1 : 2)) % 3;
    drawWifiRow(old, false);
    drawWifiRow(wifiMenuIndex, true);
  }

  if (shortPress) {
    playClickSfx();
    if (wifiMenuIndex == 0) {
      startWifiScanAndConnect();
    } else if (wifiMenuIndex == 1) {
      enableWifiApMode();
      drawWifiStatusBox();
    } else if (wifiMenuIndex == 2) {
      drawSettingMenu();
    }
  }

  if (longPress) {
    playClickSfx();
    drawSettingMenu();
  }
}

// =========================================================================
// [17. MỤC SETTING -> SOUND]
// =========================================================================
// Vẽ từng mục cấu hình âm thanh.
void drawSoundRow(int i, bool selected) {
  int y = 30 + i * 28;
  uint16_t c = (i == 0) ? GREEN : (i == 1 ? CYAN : WHITE);

  if (selected) {
    tft.fillRoundRect(4, y, 120, 23, 4, c);
    tft.setTextColor(BG_NAVY, c);
  } else {
    tft.fillRoundRect(4, y, 120, 23, 4, PANEL_NAVY);
    tft.drawRoundRect(4, y, 120, 23, 4, c);
    tft.setTextColor(c, PANEL_NAVY);
  }

  tft.setTextSize(1);
  tft.setCursor(9, y + 8);
  if (i == 0) {
    tft.print("BGM: ");
    tft.print(bgmEnabled ? "ON" : "OFF");
  } else if (i == 1) {
    tft.print("VOL: ");
    tft.print(soundVolume * 10);
    tft.print("%");
  } else {
    tft.print("BACK");
  }
}

// Vẽ thanh mức âm lượng hiện tại.
void drawSoundVolumeBar() {
  tft.fillRect(6, 118, 116, 16, BG_NAVY);
  tft.drawRect(6, 118, 116, 16, BORDER_NAVY);
  for (int lv = 1; lv <= 10; lv++) {
    uint16_t barCol = (lv <= soundVolume) ? GREEN : PANEL_NAVY;
    tft.fillRect(9 + (lv - 1) * 11, 121, 9, 10, barCol);
  }
}

// Vẽ màn hình cấu hình âm thanh.
void drawSoundMenu() {
  state = SET_SOUND;
  tft.setRotation(0);
  tft.fillScreen(BG_NAVY);
  tft.drawRect(SAFE_X, SAFE_Y, SAFE_W, SAFE_H, BORDER_NAVY);
  centered("SOUND", 7, GREEN, 1);
  tft.drawFastHLine(SAFE_X, 20, SAFE_W, BORDER_NAVY);
  for (int i = 0; i < 3; i++) drawSoundRow(i, i == soundMenuIndex);
  drawSoundVolumeBar();
}

// Xử lý chỉnh âm lượng, nhạc nền và quay lại.
void runSoundMenu() {
  if (joyY && millis() - lastInput > 170) {
    lastInput = millis();
    int old = soundMenuIndex;
    soundMenuIndex = (soundMenuIndex + (joyY > 0 ? 1 : 2)) % 3;
    drawSoundRow(old, false);
    drawSoundRow(soundMenuIndex, true);
  }

  if (soundMenuIndex == 1 && joyX != 0 && millis() - lastInput > 140) {
    lastInput = millis();
    soundVolume = constrain(soundVolume + joyX, 0, 10);
    saveAudioSettings();
    drawSoundRow(1, true);
    drawSoundVolumeBar();
  }

  if (shortPress) {
    if (soundMenuIndex == 0) {
      bgmEnabled = !bgmEnabled;
      saveAudioSettings();
      drawSoundRow(0, true);
      playClickSfx();
    } else if (soundMenuIndex == 1) {
      soundVolume = (soundVolume + 1) % 11;
      saveAudioSettings();
      drawSoundRow(1, true);
      drawSoundVolumeBar();
      playClickSfx();
    } else if (soundMenuIndex == 2) {
      playClickSfx();
      drawSettingMenu();
    }
  }

  if (longPress) {
    playClickSfx();
    drawSettingMenu();
  }
}

// =========================================================================
// [18. TIỆN ÍCH CHUNG CHO 5 TỰA GAME]
// =========================================================================
// Tính hệ số tốc độ theo cấp độ.
float tocDoGame(int lv) {
  return 0.5f + (constrain(lv, 1, MAX_LEVEL) - 1) * 0.25f;
}

// Chọn màu biểu thị cấp độ.
uint16_t levelColor(int lv) {
  const uint16_t palette[10] = {
    GREEN, CYAN, YELLOW, ORANGE, MAGENTA,
    BLUE, CORAL, WHITE, 0x07F5, 0xFE60
  };
  return palette[(constrain(lv, 1, MAX_LEVEL) - 1) % 10];
}

// Ánh xạ trạng thái game thành chỉ số 0–4.
int gameSlot(State s) {
  switch (s) {
    case SNAKE: return 0;
    case TETRIS: return 1;
    case PACMAN: return 2;
    case TANK: return 4;
    default: return 3;
  }
}

// Lấy khóa NVS lưu kỷ lục theo game.
const char* keyFor(State s) {
  switch (s) {
    case SNAKE: return "snake";
    case TETRIS: return "tetris";
    case PACMAN: return "pacman";
    case TANK: return "tank";
    default: return "breakout";
  }
}

// Vẽ thông tin level trên giao diện game.
void drawLevelDecor(int lv) {
  gameDraw().drawRect(2, 2, 124, 156, levelColor(lv));
}

// Vẽ tiêu đề chung của trò chơi.
void header(const char* s, uint16_t c) {
  gameDraw().fillRect(SAFE_X, SAFE_Y, SAFE_W, 17, BG_NAVY);
  gameDraw().drawFastHLine(SAFE_X, 20, SAFE_W, levelColor(level[gameSlot(state)]));
  gameDraw().setTextSize(1);
  gameDraw().setTextColor(c, BG_NAVY);
  gameDraw().setCursor(6, 8);
  gameDraw().print(s);
  gameDraw().setTextColor(YELLOW, BG_NAVY);
  gameDraw().setCursor(83, 8);
  gameDraw().print("S:");
  gameDraw().print(score);
}

// Vẽ điểm hiện tại và thông tin liên quan.
void scoreDraw() {
  gameDraw().fillRect(80, 5, 43, 12, BG_NAVY);
  gameDraw().setTextSize(1);
  gameDraw().setTextColor(YELLOW, BG_NAVY);
  gameDraw().setCursor(83, 8);
  gameDraw().print("S:");
  gameDraw().print(score);
}

// Vẽ lựa chọn chơi tiếp/chơi lại hoặc về menu.
void drawResultChoice() {
  const char* opts[] = {
    gameWon ? "NEXT LEVEL" : "PLAY AGAIN", "MENU"
  };
  uint16_t activeCol = gameColors[gameSlot(lastGame)];
  for (int i = 0; i < 2; i++) {
    int y = 104 + i * 24;
    uint16_t edge = (i == resultChoice) ? activeCol : BORDER_NAVY;
    uint16_t fill = (i == resultChoice) ? activeCol : PANEL_NAVY;
    tft.fillRoundRect(4, y, 120, 20, 4, fill);
    tft.drawRoundRect(4, y, 120, 20, 4, edge);
    tft.setTextSize(1);
    tft.setTextColor((i == resultChoice) ? BG_NAVY : WHITE, fill);
    int16_t x1, y1;
    uint16_t tw, th;
    tft.getTextBounds(opts[i], 0, y, &x1, &y1, &tw, &th);
    tft.setCursor((W - tw) / 2, y + 6);
    tft.print(opts[i]);
  }
}

// Lưu kết quả và cấp độ game theo quy tắc hiện hành.
// Lưu kết quả và tên người lập kỷ lục theo luật game.
void saveResult() {
  stopBgm();
  int slot = gameSlot(lastGame);
  // Snake lưu điểm cá nhân cao nhất, không gán tổng điểm cả nhóm cho một tên.
  int winner = roundOwner;
  int recordScore = score;
  if (lastGame == SNAKE) {
    winner = 0;
    for(int p=1;p<4;p++) if(snakePoints[p]>snakePoints[winner]) winner=p;
    recordScore = snakePoints[winner];
  }
  if(lastGame==TANK){
    winner=0;
    for(int p=1;p<4;p++)if(tankPoints[p]>tankPoints[winner])winner=p;
    recordScore=tankPoints[winner];
  }
  newRecord = recordScore > best[slot];
  if (newRecord) {
    best[slot] = recordScore;
    recordNames[slot] = roundNames[winner];
    prefs.begin("minigame", false);
    prefs.putInt(keyFor(lastGame), recordScore);
    prefs.putString((String("record")+slot).c_str(), recordNames[slot]);
    prefs.end();
  }
  state = RESULT;
  resultChoice = 0;
  tft.fillScreen(BG_NAVY);
  tft.drawRect(SAFE_X, SAFE_Y, SAFE_W, SAFE_H, BORDER_NAVY);
  centered(gameWon ? "VICTORY" : "GAME OVER", 14, gameWon ? GREEN : CORAL, 1);
  centered(gameNames[slot], 30, gameColors[slot], 2);

  char buf[24];
  snprintf(buf, sizeof(buf), "LV %d/%d", level[slot], MAX_LEVEL);
  centered(buf, 54, CYAN, 1);

  snprintf(buf, sizeof(buf), "SCORE %d", score);
  centered(buf, 70, YELLOW, 1);

  snprintf(buf, sizeof(buf), "BEST %d", best[slot]);
  centered(buf, 84, WHITE, 1);

  drawResultChoice();
}

// Chuyển trận sang màn hình kết quả và xử lý lưu điểm.
void endGame() {
  lastGame = state;
  saveResult();
  if (gameWon) playWinSfx();
  else playGameOverSfx();
}

// Đánh dấu thua và kết thúc trận.
void gameOver() {
  gameWon = false;
  endGame();
}
// Đánh dấu thắng và kết thúc trận.
void winGame() {
  gameWon = true;
  endGame();
}

// =========================================================================
// [19. GAME 1: SNAKE (4 NGƯỜI CHƠI)]
// =========================================================================
// Kích thước ô Snake và tọa độ gốc vùng game theo pixel.
constexpr int SC = 8, SX = 4, SY = 28;
// Mốc di chuyển Snake (ms); snakeDelay là thời gian giữa các bước.
uint32_t snakeTick = 0;
int snakeDelay = 155;

// Vẽ một ô lưới Snake theo tọa độ và màu.
void snakeCell(int x, int y, uint16_t c) {
  gameDraw().fillRect(SX + x * SC, SY + y * SC, SC - 1, SC - 1, c);
}

// Kiểm tra một ô có bị thân rắn đang chơi chiếm hay không.
bool snakeAnyHas(int x, int y) {
  for (int p = 0; p < WEB_PLAYERS; p++) {
    if (!snakes[p].active || !snakes[p].alive) continue;
    for (int i = 0; i < snakes[p].len; i++) {
      if (snakes[p].x[i] == x && snakes[p].y[i] == y) return true;
    }
  }
  return false;
}

// Tìm ô trống để đặt thức ăn.
void foodSpawn() {
  for (int n = 0; n < 250; n++) {
    int x = random(SN), y = random(SN);
    if (!snakeAnyHas(x, y)) {
      fx = x;
      fy = y;
      snakeCell(fx, fy, CORAL);
      return;
    }
  }
}

// Khởi tạo rắn, điểm, tốc độ và thức ăn cho các ghế tham gia.
void startSnake() {
  state = SNAKE;
  bgmNoteIdx = 0;
  score = 0;
  snakeDelay = (int)(165.0f / tocDoGame(level[0]));

  const int xs[4]={4,10,4,10}, ys[4]={3,11,11,3};
  for (int p=0;p<WEB_PLAYERS;p++) {
    snakePoints[p]=0;
    snakes[p].color=characterColors[playerColor[p]];
    snakeColorDirty[p]=false;
    bool online=p==0 || onlineSlot(p);
    snakes[p].active=snakes[p].alive=online;
    snakes[p].len=3;
    snakes[p].dx=(p%2==0)?1:-1;
    snakes[p].dy=0;
    for(int i=0;i<3;i++) {
      snakes[p].x[i]=xs[p]-i*snakes[p].dx;
      snakes[p].y[i]=ys[p];
    }
  }

  gameDraw().fillScreen(BG_NAVY);
  header("SNAKE", COLOR_SNAKE);
  drawLevelDecor(level[0]);
  gameDraw().drawRect(SX - 1, SY - 1, SN * SC + 1, SN * SC + 1, levelColor(level[0]));

  for (int p = 0; p < WEB_PLAYERS; p++) {
    if (!snakes[p].active) continue;
    for (int i = 0; i < snakes[p].len; i++) {
      snakeCell(snakes[p].x[i], snakes[p].y[i], i == 0 ? WHITE : snakes[p].color);
    }
  }
  foodSpawn();
  snakeTick = millis();
}

// Cập nhật hướng, di chuyển, va chạm và thức ăn cho tối đa bốn người chơi.
// Xử lý hướng, di chuyển, ăn mồi, va chạm và điều kiện kết thúc.
void runSnake() {
  if (longPress) {
    saveLevels();
    drawMenu();
    return;
  }

  for (int p = 0; p < WEB_PLAYERS; p++) {
    if (!snakes[p].active || !snakes[p].alive) continue;
    if(snakeColorDirty[p]){
      for(int i=1;i<snakes[p].len;i++)snakeCell(snakes[p].x[i],snakes[p].y[i],snakes[p].color);
      snakeColorDirty[p]=false;
    }
    int ix = (p == 0) ? joyX : webJoyX[p];
    int iy = (p == 0) ? joyY : webJoyY[p];

    if (ix < 0 && snakes[p].dx != 1) {
      snakes[p].dx = -1;
      snakes[p].dy = 0;
    }
    else if (ix > 0 && snakes[p].dx != -1) {
      snakes[p].dx = 1;
      snakes[p].dy = 0;
    }
    else if (iy < 0 && snakes[p].dy != 1) {
      snakes[p].dx = 0;
      snakes[p].dy = -1;
    }
    else if (iy > 0 && snakes[p].dy != -1) {
      snakes[p].dx = 0;
      snakes[p].dy = 1;
    }
  }

  uint32_t now = millis();
  if (now - snakeTick < (uint32_t)snakeDelay) return;
  snakeTick = now;

  int aliveCount = 0;
  bool anyAte = false;

  for (int p = 0; p < WEB_PLAYERS; p++) {
    if (!snakes[p].active || !snakes[p].alive) continue;

    int nx = snakes[p].x[0] + snakes[p].dx;
    int ny = snakes[p].y[0] + snakes[p].dy;

    bool hitWall = (nx < 0 || nx >= SN || ny < 0 || ny >= SN);
    bool willEat = (!hitWall && nx == fx && ny == fy);

    bool hitSnake = false;
    for (int q = 0; q < WEB_PLAYERS && !hitSnake; q++) {
      if (!snakes[q].active || !snakes[q].alive) continue;
      int checkLen = snakes[q].len - ((q == p && !willEat) ? 1 : 0);
      for (int i = 0; i < checkLen; i++) {
        if (snakes[q].x[i] == nx && snakes[q].y[i] == ny) {
          hitSnake = true;
          break;
        }
      }
    }

    if (hitWall || hitSnake) {
      snakes[p].alive = false;
      for (int i = 0; i < snakes[p].len; i++) snakeCell(snakes[p].x[i], snakes[p].y[i], BG_NAVY);
      playGameOverSfx();
      continue;
    }

    aliveCount++;
    if (willEat) {
      if (snakes[p].len < SMAX) {
        int tail = snakes[p].len-1;
        snakes[p].x[tail+1]=snakes[p].x[tail];
        snakes[p].y[tail+1]=snakes[p].y[tail];
        snakes[p].len++;
      }
      snakePoints[p] += 10;
      score += 10;
      scoreDraw();
      playEatSfx();
      anyAte = true;
    } else {
      snakeCell(snakes[p].x[snakes[p].len - 1], snakes[p].y[snakes[p].len - 1], BG_NAVY);
    }

    for (int i = snakes[p].len - 1; i > 0; i--) {
      snakes[p].x[i] = snakes[p].x[i - 1];
      snakes[p].y[i] = snakes[p].y[i - 1];
    }
    snakes[p].x[0] = nx;
    snakes[p].y[0] = ny;

    if (snakes[p].len > 1) {
      snakeCell(snakes[p].x[1], snakes[p].y[1], snakes[p].color);
    }
    snakeCell(nx, ny, WHITE);
  }

  if (anyAte) foodSpawn();
  if (aliveCount == 0) {
    gameOver();
    return;
  }
}

// =========================================================================
// [20. GAME 2: TETRIS]
// =========================================================================
// Số cột/hàng, kích thước ô và tọa độ gốc Tetris.
constexpr int TC = 10, TR = 16, TETRIS_CELL = 8, TETRIS_X0 = 24, TETRIS_Y0 = 25;
// Bảng ô đã khóa; pieceColor lưu màu khối, shapes mã hóa 7 khối × 4 góc xoay.
uint8_t board[TR][TC];
const uint16_t pieceColor[] = {CYAN, YELLOW, MAGENTA, GREEN, CORAL, BLUE, ORANGE};
const uint16_t shapes[7][4] = {
  {0x0F00, 0x2222, 0x00F0, 0x4444},
  {0x0660, 0x0660, 0x0660, 0x0660},
  {0x0E40, 0x4C40, 0x4E00, 0x4640},
  {0x06C0, 0x8C40, 0x06C0, 0x8C40},
  {0x0C60, 0x4C80, 0x0C60, 0x4C80},
  {0x08E0, 0x6440, 0x0E20, 0x44C0},
  {0x02E0, 0x4460, 0x0E80, 0xC440}
};
// Mã khối, góc xoay, tọa độ cột/hàng hiện tại.
int piece = 0, rot = 0, px = 3, py = 0;
// Mốc trọng lực Tetris (ms).
uint32_t tetrisTick = 0;

// Kiểm tra bit của khối Tetris tại một tọa độ cục bộ.
bool blockAt(int p, int r, int x, int y) {
  uint16_t b = shapes[p][r & 3];
  int bit = 15 - (y * 4 + x);
  return (b >> bit) & 1;
}

// Kiểm tra vị trí và góc xoay khối có va chạm bảng hay không.
bool collide(int x, int y, int r) {
  for (int by = 0; by < 4; by++)
    for (int bx = 0; bx < 4; bx++)
      if (blockAt(piece, rot + r, bx, by)) {
        int xx = x + bx, yy = y + by;
        if (xx < 0 || xx >= TC || yy >= TR) return true;
        if (yy >= 0 && board[yy][xx]) return true;
      }
  return false;
}

// Vẽ một ô của bảng Tetris.
void drawTCell(int x, int y, uint16_t c) {
  int sx0 = TETRIS_X0 + x * TETRIS_CELL, sy0 = TETRIS_Y0 + y * TETRIS_CELL;
  gameDraw().fillRect(sx0, sy0, TETRIS_CELL - 1, TETRIS_CELL - 1, c);
}

// Vẽ các ô đã khóa trên bảng Tetris.
void drawTetrisBoard() {
  for (int y = 0; y < TR; y++)
    for (int x = 0; x < TC; x++)
      drawTCell(x, y, board[y][x] ? pieceColor[board[y][x] - 1] : BG_NAVY);
}

// Vẽ khối đang rơi tại tọa độ và góc xoay chỉ định.
void drawPieceAt(int x, int y, uint16_t c, int p, int r) {
  for (int by = 0; by < 4; by++)
    for (int bx = 0; bx < 4; bx++)
      if (blockAt(p, r, bx, by) && y + by >= 0) drawTCell(x + bx, y + by, c);
}

// Sinh khối mới và đặt lại tọa độ/góc xoay.
void spawnPiece() {
  piece = random(7);
  rot = 0;
  px = 3;
  py = 0;
  if (collide(px, py, 0)) {
    gameOver();
    return;
  }
}

// Khóa khối vào bảng, xử lý xóa hàng và sinh khối tiếp.
void lockPiece() {
  for (int by = 0; by < 4; by++)
    for (int bx = 0; bx < 4; bx++)
      if (blockAt(piece, rot, bx, by)) {
        int yy = py + by, xx = px + bx;
        if (yy >= 0 && yy < TR && xx >= 0 && xx < TC) board[yy][xx] = piece + 1;
      }
  int cleared = 0;
  for (int y = TR - 1; y >= 0;) {
    bool full = true;
    for (int x = 0; x < TC; x++) if (!board[y][x]) {
      full = false;
      break;
    }
    if (full) {
      cleared++;
      for (int yy = y; yy > 0; yy--)
        for (int x = 0; x < TC; x++) board[yy][x] = board[yy - 1][x];
      for (int x = 0; x < TC; x++) board[0][x] = 0;
    } else y--;
  }
  if (cleared) {
    score += cleared == 1 ? 100 : cleared == 2 ? 300 : cleared == 3 ? 500 : 800;
    scoreDraw();
    playEatSfx();
  }
  drawTetrisBoard();
  spawnPiece();
  if (state == TETRIS) drawPieceAt(px, py, pieceColor[piece], piece, rot);
}

// Khởi tạo bảng, điểm và khối đầu tiên.
void startTetris() {
  state = TETRIS;
  bgmNoteIdx = 0;
  score = 0;
  memset(board, 0, sizeof(board));
  gameDraw().fillScreen(BG_NAVY);
  header("TETRIS", COLOR_TETRIS);
  drawLevelDecor(level[1]);
  gameDraw().drawRect(TETRIS_X0 - 1, TETRIS_Y0 - 1, TC * TETRIS_CELL + 1, TR * TETRIS_CELL + 1, levelColor(level[1]));
  drawTetrisBoard();
  spawnPiece();
  drawPieceAt(px, py, pieceColor[piece], piece, rot);
  tetrisTick = millis();
}

// Xử lý dịch/xoay khối, trọng lực, khóa khối và xóa hàng.
// Điều khiển khối, xoay, rơi theo thời gian và kiểm tra va chạm.
void runTetris() {
  if (longPress) {
    saveLevels();
    drawMenu();
    return;
  }
  int ox = px, oy = py, orot = rot;
  if (joyX && millis() - lastInput > 105) {
    lastInput = millis();
    if (!collide(px + joyX, py, 0)) px += joyX;
  }
  if (joyY < 0 && millis() - lastInput > 130) {
    lastInput = millis();
    if (!collide(px, py, 1)) rot = (rot + 1) & 3;
  }
  uint32_t now = millis();
  float tocDo = tocDoGame(level[1]);
  uint32_t interval = joyY > 0 ? (uint32_t)(65.0f / tocDo) : (uint32_t)(480.0f / tocDo);
  interval = max((uint32_t)35, interval);
  if (now - tetrisTick >= interval) {
    tetrisTick = now;
    if (!collide(px, py + 1, 0)) py++;
    else {
      lockPiece();
      return;
    }
  }
  if (ox != px || oy != py || orot != rot) {
    drawPieceAt(ox, oy, BG_NAVY, piece, orot);
    drawPieceAt(px, py, pieceColor[piece], piece, rot);
  }
}

// =========================================================================
// [21. GAME 3: PAC-MAN]
// =========================================================================
// Kích thước mê cung Pac-Man, kích thước ô và gốc vùng vẽ.
constexpr int PC = 15, PR = 14, PAC_CELL = 8, PAC_X0 = 4, PAC_Y0 = 29;
// Mê cung mẫu: # là tường, dấu chấm là thức ăn.
const char mazeSeed[PR][PC + 1] = {
  "###############",
  "#.............#",
  "#.###.###.###.#",
  "#.............#",
  "#.###.#.#.###.#",
  "#.....#.#.....#",
  "###.#.....#.###",
  "#...#.....#...#",
  "#.###.#.#.###.#",
  "#.............#",
  "#.###.###.###.#",
  "#.............#",
  "#.............#",
  "###############"
};
// Mê cung đang chơi, thay đổi khi ăn chấm.
char maze[PR][PC + 1];
// Tọa độ Pac-Man và ma trên lưới.
int pacX = 1, pacY = 1, ghostX = 13, ghostY = 12;
// Mốc bước của nhân vật và ma; pendingPacX/Y là hướng chờ.
uint32_t pacTick = 0, ghostTick = 0;
int pendingPacX = 0, pendingPacY = 0;

// Vẽ một ô mê cung, tường hoặc chấm thức ăn.
void drawMazeCell(int x, int y) {
  int xx = PAC_X0 + x * PAC_CELL, yy = PAC_Y0 + y * PAC_CELL;
  if (maze[y][x] == '#') {
    gameDraw().fillRect(xx, yy, PAC_CELL, PAC_CELL, PANEL_NAVY);
    gameDraw().drawRect(xx, yy, PAC_CELL, PAC_CELL, BLUE);
  } else {
    gameDraw().fillRect(xx, yy, PAC_CELL, PAC_CELL, BG_NAVY);
    if (maze[y][x] == '.') gameDraw().fillCircle(xx + 4, yy + 4, 1, YELLOW);
  }
}

// Vẽ nhân vật Pac-Man theo vị trí hiện tại.
void drawPac() {
  int xx = PAC_X0 + pacX * PAC_CELL, yy = PAC_Y0 + pacY * PAC_CELL;
  gameDraw().fillCircle(xx + 4, yy + 4, 3, characterColors[playerColor[roundOwner]]);
  gameDraw().fillCircle(xx + 5, yy + 2, 1, BG_NAVY);
}

// Vẽ ma đuổi theo Pac-Man.
void drawGhost() {
  int xx = PAC_X0 + ghostX * PAC_CELL, yy = PAC_Y0 + ghostY * PAC_CELL;
  gameDraw().fillCircle(xx + 4, yy + 4, 3, CORAL);
  gameDraw().fillCircle(xx + 3, yy + 3, 1, WHITE);
  gameDraw().fillCircle(xx + 6, yy + 3, 1, WHITE);
}

// Kiểm tra ô mê cung có thể đi vào hay không.
bool oTrong(int x, int y) {
  return x >= 0 && x < PC && y >= 0 && y < PR && maze[y][x] != '#';
}

// Tìm đường BFS trên mê cung để ma đuổi Pac-Man.
// Tìm đường BFS và cập nhật bước di chuyển của ma.
void diChuyenGhost() {
  const int SO_O = PC * PR;
  int hangDoi[SO_O], cha[SO_O];
  bool daTham[SO_O] = {false};
  int dau = 0, cuoi = 0;
  int batDau = ghostY * PC + ghostX;
  int dich = pacY * PC + pacX;
  hangDoi[cuoi++] = batDau;
  daTham[batDau] = true;
  cha[batDau] = -1;

  const int dx[4] = {1, -1, 0, 0};
  const int dy[4] = {0, 0, 1, -1};
  while (dau < cuoi && !daTham[dich]) {
    int o = hangDoi[dau++];
    int x = o % PC, y = o / PC;
    for (int i = 0; i < 4; i++) {
      int nx = x + dx[i], ny = y + dy[i];
      if (!oTrong(nx, ny)) continue;
      int ke = ny * PC + nx;
      if (daTham[ke]) continue;
      daTham[ke] = true;
      cha[ke] = o;
      hangDoi[cuoi++] = ke;
    }
  }
  if (!daTham[dich]) return;
  int buoc = dich;
  while (cha[buoc] != batDau && cha[buoc] != -1) buoc = cha[buoc];
  if (cha[buoc] == -1) return;

  drawMazeCell(ghostX, ghostY);
  ghostX = buoc % PC;
  ghostY = buoc / PC;
  drawGhost();
}

// Sao chép mê cung mẫu và khởi tạo vị trí, điểm.
void startPacman() {
  state = PACMAN;
  bgmNoteIdx = 0;
  score = 0;
  memcpy(maze, mazeSeed, sizeof(mazeSeed));
  pacX = 1;
  pacY = 1;
  ghostX = 13;
  ghostY = 12;
  gameDraw().fillScreen(BG_NAVY);
  header("PAC-MAN", COLOR_PACMAN);
  drawLevelDecor(level[2]);
  for (int y = 0; y < PR; y++)
    for (int x = 0; x < PC; x++) drawMazeCell(x, y);
  drawPac();
  drawGhost();
  pendingPacX = pendingPacY = 0;
  pacTick = millis();
  ghostTick = millis();
}

// Cập nhật nhân vật, ma, điểm và điều kiện thắng/thua.
// Di chuyển nhân vật/ma, ăn chấm và kiểm tra thắng thua.
void runPacman() {
  if (longPress) {
    saveLevels();
    drawMenu();
    return;
  }
  uint32_t now = millis();
  float tocDo = tocDoGame(level[2]);
  uint32_t khoangCachBuoc = max((uint32_t)18, (uint32_t)(125.0f / tocDo));

  if (joyX || joyY) {
    pendingPacX = joyX;
    pendingPacY = joyY;
  }
  if ((pendingPacX || pendingPacY) && now - pacTick >= khoangCachBuoc) {
    pacTick = now;
    int dx = pendingPacX;
    int dy = pendingPacX ? 0 : pendingPacY;
    pendingPacX = pendingPacY = 0;
    int nx = pacX + dx, ny = pacY + dy;
    if (oTrong(nx, ny)) {
      drawMazeCell(pacX, pacY);
      pacX = nx;
      pacY = ny;
      if (maze[pacY][pacX] == '.') {
        maze[pacY][pacX] = ' ';
        score += 10;
        scoreDraw();
      }
      drawPac();
    }
  }
  uint32_t tocDoDuoi = max((uint32_t)120, (uint32_t)(500.0f / tocDo));
  if (now - ghostTick >= tocDoDuoi) {
    ghostTick = now;
    diChuyenGhost();
  }
  if (pacX == ghostX && pacY == ghostY) {
    gameOver();
    return;
  }

  bool conCham = false;
  for (int y = 0; y < PR && !conCham; y++)
    for (int x = 0; x < PC; x++)
      if (maze[y][x] == '.') {
        conCham = true;
        break;
      }
  if (!conCham) winGame();
}

// =========================================================================
// [22. GAME 4: BREAKOUT]
// =========================================================================
// Hình học gạch, thanh đỡ Breakout theo pixel.
constexpr int BRICK_ROWS = 5, BC = 8, BW = 14, BH = 6, BX0 = 3, BY0 = 25, PADY = 145, PADW = 30;
// Ma trận gạch còn tồn tại.
bool bricks[BRICK_ROWS][BC];
// Vị trí thanh đỡ hiện tại và lần vẽ trước.
int paddle = 49, oldPaddle = 49;
// Tọa độ và vận tốc bóng theo bước cập nhật.
float ballx = 64, bally = 120, bvx = 1.5f, bvy = -2.0f;
// Tọa độ bóng lần vẽ trước, dùng xóa vùng cũ.
int oldBallX = 64, oldBallY = 120;
// Mốc cập nhật Breakout (ms), pendingPaddle là hướng chờ.
uint32_t breakTick = 0;
int pendingPaddle = 0;

// Trả màu viên gạch theo hàng.
uint16_t brickCol(int r) {
  const uint16_t c[] = {MAGENTA, ORANGE, YELLOW, GREEN, CYAN};
  return c[r];
}

// Vẽ hoặc xóa một viên gạch theo trạng thái.
void drawBrick(int r, int c) {
  int x = BX0 + c * 15, y = BY0 + r * 7;
  gameDraw().fillRect(x, y, BW, BH, bricks[r][c] ? brickCol(r) : BG_NAVY);
}

// Khởi tạo gạch, thanh đỡ, bóng và điểm.
void startBreakout() {
  state = BREAKOUT;
  bgmNoteIdx = 0;
  score = 0;
  paddle = oldPaddle = 49;
  ballx = 64;
  bally = 120;
  float k = tocDoGame(level[3]);
  bvx = 1.5f * k;
  bvy = -2.0f * k;
  for (int r = 0; r < BRICK_ROWS; r++)
    for (int c = 0; c < BC; c++)
      bricks[r][c] = ((r + c + level[3]) % (1 + (level[3] % 3)) != 0) || (r == 0);
  oldBallX = 64;
  oldBallY = 120;
  gameDraw().fillScreen(BG_NAVY);
  header("BREAKOUT", COLOR_BREAKOUT);
  drawLevelDecor(level[3]);
  for (int r = 0; r < BRICK_ROWS; r++)
    for (int c = 0; c < BC; c++) drawBrick(r, c);
  gameDraw().fillRoundRect(paddle, PADY, PADW, 5, 2, CYAN);
  gameDraw().fillCircle((int)ballx, (int)bally, 2, YELLOW);
  pendingPaddle = 0;
  breakTick = millis();
}

// Cập nhật thanh đỡ, bóng và va chạm gạch theo tick game.
// Cập nhật bóng, thanh đỡ và va chạm theo tick.
void runBreakout() {
  if (longPress) {
    saveLevels();
    drawMenu();
    return;
  }
  uint32_t now = millis();
  if (joyX) pendingPaddle = joyX;
  if (now - breakTick < 16) return;
  breakTick += 16;
  if (now - breakTick >= 64) breakTick = now;

  gameDraw().fillCircle(oldBallX, oldBallY, 3, BG_NAVY);
  gameDraw().fillRect(oldPaddle, PADY - 1, PADW, 7, BG_NAVY);


  paddle = constrain(paddle + pendingPaddle * 4, 4, 124 - PADW);
  pendingPaddle = 0;
  ballx += bvx;
  bally += bvy;

  if (ballx < 4) {
    ballx = 4;
    bvx = fabsf(bvx);
  }
  if (ballx > 122) {
    ballx = 122;
    bvx = -fabsf(bvx);
  }
  if (bally < 22) {
    bally = 22;
    bvy = fabsf(bvy);
  }

  if (bvy > 0 && bally + 2 >= PADY && ballx >= paddle && ballx <= paddle + PADW) {
    bally = PADY - 3;
    bvy = -fabsf(bvy);
    float hit = (ballx - (paddle + PADW / 2.0f)) / (PADW / 2.0f);
    float tocDo = tocDoGame(level[3]);
    bvx = hit * 2.3f * tocDo;
    if (fabsf(bvx) < 0.3f * tocDo) bvx = bvx < 0 ? -0.3f * tocDo : 0.3f * tocDo;
    playClickSfx();
  }

  bool hit = false;
  for (int r = 0; r < BRICK_ROWS && !hit; r++)
    for (int c = 0; c < BC; c++)
      if (bricks[r][c]) {
        int x = BX0 + c * 15, y = BY0 + r * 7;
        if (ballx + 2 >= x && ballx - 2 <= x + BW && bally + 2 >= y && bally - 2 <= y + BH) {
          bricks[r][c] = false;
          drawBrick(r, c);
          score += (BRICK_ROWS - r) * 10;
          scoreDraw();
          bvy = -bvy;
          hit = true;
          playEatSfx();
          break;
        }
      }

  int remain = 0;
  for (int r = 0; r < BRICK_ROWS; r++)
    for (int c = 0; c < BC; c++) remain += bricks[r][c];
  if (!remain) {
    winGame();
    return;
  }
  if (bally > H) {
    gameOver();
    return;
  }

  gameDraw().fillRoundRect(paddle, PADY, PADW, 5, 2, CYAN);
  gameDraw().fillCircle((int)ballx, (int)bally, 2, YELLOW);
  oldPaddle = paddle;
  oldBallX = (int)ballx;
  oldBallY = (int)bally;
}

// =========================================================================
// [23. GAME 5: TANK BATTLE]
// =========================================================================
// Tank Battle: lưới mê cung 15x15, tối đa 4 xe người chơi và 2 bot.
// Mỗi tick di chuyển một ô; đạn có pool cố định, không cấp phát động.
// Xe tăng: tọa độ, hướng, còn sống và mốc bắn (ms).
struct TankUnit {
  int x,y,dx,dy;
  bool alive;
  uint32_t shot;
};
// Viên đạn: tọa độ, hướng, xe sở hữu và cờ đang sử dụng.
struct TankBullet {
  int x,y,dx,dy,owner;
  bool active;
};
// Pool cố định 6 xe (4 người + 2 bot) và 16 viên đạn.
TankUnit tanks[6];
TankBullet bullets[16];
// Mốc bước Tank (ms), bộ đếm bước bot và hướng chờ.
uint32_t tankTick=0;
int tankSteps=0;
int tankPendingX=0,tankPendingY=0;
// Bản đồ tường Tank 15 × 15; # là tường.
const char* tankMaze[15]={
"###############","#.............#","#..###...###..#","#.............#","#.#..#.#..#.#.#","#.#.........#.#","#...###.###...#","#.............#","#...###.###...#","#.#.........#.#","#.#..#.#..#.#.#","#.............#","#..###...###..#","#.............#","###############"};
// Kiểm tra ô ngoài biên hoặc chứa tường.
bool tankWall(int x,int y){
  return x<0||x>=15||y<0||y>=15||tankMaze[y][x]=='#';
}
// Đổi hướng và di chuyển xe nếu không gặp tường/xe khác.
void tankMove(int p,int dx,int dy){
 if(!dx&&!dy)return;
 if(dx)dy=0;
 tanks[p].dx=dx;
 tanks[p].dy=dy;
 int x=tanks[p].x+dx,y=tanks[p].y+dy;
 if(tankWall(x,y))return;
 for(int i=0;i<6;i++)if(tanks[i].alive&&tanks[i].x==x&&tanks[i].y==y)return;
 tanks[p].x=x;
 tanks[p].y=y;
}
// Tạo đạn trong pool cố định nếu xe còn sống và hết cooldown.
void tankShoot(int p){
 if(!tanks[p].alive||millis()-tanks[p].shot<300)return;
 for(auto &b:bullets)if(!b.active){
   b={tanks[p].x,tanks[p].y,tanks[p].dx,tanks[p].dy,p,true};
   tanks[p].shot=millis();
   break;
 }
}
// Vẽ mê cung, xe người chơi, bot và đạn.
void drawTank(){
 auto &g=gameDraw();
 g.fillScreen(BG_NAVY);
 header("TANK",GREEN);
 drawLevelDecor(level[4]);
 for(int y=0;y<15;y++)for(int x=0;x<15;x++)if(tankWall(x,y))g.fillRect(4+x*8,28+y*8,8,8,0x8410);
 for(int p=0;p<6;p++)if(tanks[p].alive){
   auto &t=tanks[p];
   int x=4+t.x*8,y=28+t.y*8;
   uint16_t c=p<4?characterColors[playerColor[p]]:WHITE;
   g.fillRect(x+1,y+1,6,6,c);
   g.drawLine(x+4,y+4,x+4+t.dx*4,y+4+t.dy*4,YELLOW);
 }
 for(auto &b:bullets)if(b.active)g.fillCircle(8+b.x*8,32+b.y*8,2,YELLOW);
}
// Khởi tạo tối đa bốn xe người chơi, hai bot và pool đạn.
void startTank(){
 state=TANK;
 score=0;
 tankSteps=0;
 tankPendingX=tankPendingY=0;
 tankTick=millis();
 const int xs[]={1,13,1,13,7,7},ys[]={1,13,13,1,3,11};
 for(int p=0;p<6;p++){
   bool active=p>=4||p==0||onlineSlot(p);
   tanks[p]={xs[p],ys[p],p%2?-1:1,0,active,0};
   if(p<4){
     tankPoints[p]=0;
   tankFire[p]=false;
 }
}
 for(auto &b:bullets)b.active=false;
 drawTank();
}
// Điều phối hướng, bắn, bot, va chạm đạn, điểm và kết quả trận.
void runTank(){
 if(longPress){
   saveLevels();
   drawMenu();
   return;
 }
 if(shortPress)tankFire[0]=true;
 if(joyX||joyY){
   tankPendingX=joyX;
   tankPendingY=joyY;
 }
 for(int p=0;p<4;p++)if(tankFire[p]){
   tankShoot(p);
   tankFire[p]=false;
 }
 if(millis()-tankTick<(uint32_t)(90/tocDoGame(level[4])))return;
 tankTick=millis();
 tankSteps++;
 for(int p=0;p<4;p++)if(tanks[p].alive){
   int dx=p?webJoyX[p]:tankPendingX,dy=p?webJoyY[p]:tankPendingY;
   tankMove(p,dx,dy);
 }
 tankPendingX=tankPendingY=0;
 for(int p=4;p<6;p++)if(tanks[p].alive){
   if(tankSteps%3==0){
     int d=random(4);
   tankMove(p,d==0?1:d==1?-1:0,d==2?1:d==3?-1:0);
 }
 if(tankSteps%9==0)tankShoot(p);
}
 for(auto &b:bullets)if(b.active){
   b.x+=b.dx;
   b.y+=b.dy;
   if(tankWall(b.x,b.y)){
     b.active=false;
   continue;
 }
 for(int p=0;p<6;p++)if(p!=b.owner&&tanks[p].alive&&tanks[p].x==b.x&&tanks[p].y==b.y){
   tanks[p].alive=false;
   b.active=false;
   if(b.owner<4){
     tankPoints[b.owner]+=100;
   score+=100;
   playEatSfx();
 }
 break;
}
}
 bool alive=false;
 for(int p=0;p<4;p++)alive|=tanks[p].alive;
 if(!alive){
   gameOver();
   return;
 }
 if(!tanks[4].alive&&!tanks[5].alive){
   winGame();
   return;
 }
 drawTank();
}

// =========================================================================
// [24. ĐIỀU PHỐI GAME, SETUP VÀ LOOP]
// =========================================================================
// Chọn chủ lượt, chốt thành viên trận và gọi khởi tạo game tương ứng.
void startGame(int idx) {
  if (requestedOwner >= 0) roundOwner = requestedOwner;
  else if (state != RESULT) roundOwner = 0;
  requestedOwner = -1;
  for(int p=0;p<4;p++)roundMember[p]=(idx==0||idx==4)?(p==0||onlineSlot(p)):p==roundOwner;
  for(int p=0;p<4;p++) {
    roundNames[p]=playerNames[p];
    webJoyX[p]=webJoyY[p]=0;
    webOkPressed[p]=false;
  }
  resetFrameClock();
  switch (idx) {
    case 0: startSnake();
    break;
    case 1: startTetris();
    break;
    case 2: startPacman();
    break;
    case 3: startBreakout();
    break;
    case 4: startTank();
    break;
  }
}

// Khởi tạo phần cứng, cấu hình lưu trữ và giao diện trước vòng lặp.
// Khởi tạo Serial, GPIO, TFT, canvas và NVS trước khi vào menu.
void setup() {
  Serial.begin(115200);
  Serial.println("ESP32 CONSOLE ADC | AUTO-JOIN-HW-2");
  initLaser();
  hwControl.begin();
  initSound();

  SPI.begin(TFT_SCLK_PIN, -1, TFT_MOSI_PIN, TFT_CS_PIN);
  tft.initR(INITR_BLACKTAB);
  tft.setRotation(0);
  tft.setSPISpeed(SPI_CLOCK);
  u8g2.begin(tft);
  gameCanvas = new GFXcanvas16(W, H);
  if (!gameCanvas->getBuffer()) {
    delete gameCanvas;
     gameCanvas = nullptr;
     Serial.println("Canvas allocation failed; direct drawing fallback");
   }

  randomSeed((uint32_t)hwControl.readRawX() ^ micros());
  loadSettings();
  turnOffAllWifi();

  drawMenu();
  playWinSfx();
}

// Điều phối theo trạng thái hiện tại; không chạy logic game khi ở menu.
// Điều phối mạng, thống kê thời gian, laser, chẩn đoán, âm thanh và state machine.
void loop() {
  if(adminToken.length() && millis()-adminSeen>=900000UL){
    adminClient="";
    adminToken="";
  }
  updateGlobalLaser(hwControl.pollLaserButton());
  uint32_t now=millis(), dt=now-playTick;
  playTick=now;
  for(int p=0;p<4;p++)if(isGame()&&roundMember[p]&&onlineSlot(p))pendingPlay[p]+=(dt>1000?1000:dt);
  if(now-lastPlaySave>=30000){
    lastPlaySave=now;
    if(prefs.begin("minigame",false)){
      for(int p=0;p<4;p++){
        uint32_t sec=pendingPlay[p]/1000;
    if(sec&&prefs.putUInt((String("time")+p).c_str(),played[p]+sec)==4){
      played[p]+=sec;
    pendingPlay[p]-=sec*1000;
  }
}
prefs.end();
}
}

  if (webServerRunning) {
    server.handleClient();
    if (otaReady && state == MENU && !hardwareTest && !buzzerTesting) ArduinoOTA.handle();
  }

  if(hardwareTest){
    updateHardwareTest();
    updateBgm();
    yield();
    return;
  }
  if (state == POWERPOINT) {
    if(buzzerTesting)updateBgm();
    runPowerPoint();
    yield();
    return;
  }

  updateInput();
  updateBgm();
  if (pptMenuReleaseGuard) {
    if (hwControl.ladderKey() == 0) pptMenuReleaseGuard = false;
    return;
  }

  if (state == MENU) {
    if (joyY && millis() - lastInput > 170) {
      lastInput = millis();
      int old = menuIndex;
      menuIndex = (menuIndex + (joyY > 0 ? 1 : 6)) % 7;
      drawMenuRow(old, false);
      drawMenuRow(menuIndex, true);
    }
    if (shortPress) {
      playClickSfx();
      if (menuIndex < 5) startGame(menuIndex);
      else if (menuIndex == 5) startPowerPoint();
      else if (menuIndex == 6) {
        settingIndex = 0;
        drawSettingMenu();
      }
    }
  } else if (state == RESULT) {
    if (joyY && millis() - lastInput > 170) {
      lastInput = millis();
      resultChoice = 1 - resultChoice;
      drawResultChoice();
    }
    if (shortPress) {
      playClickSfx();
      if (resultChoice == 0) {
        int slot = gameSlot(lastGame);
        if (gameWon && level[slot] < MAX_LEVEL) level[slot]++;
        saveLevels();
        startGame(slot);
      } else {
        saveLevels();
        drawMenu();
      }
    }
    if (longPress) {
      saveLevels();
      drawMenu();
    }
  } else if (state == SETTING) {
    runSettingMenu();
  } else if (state == SET_WIFI) {
    runWifiMenu();
  } else if (state == SET_WIFI_SCAN) {
    runWifiScanSelect();
  } else if (state == SET_SOUND) {
    runSoundMenu();
  } else {
    uint32_t updateStart = micros();
    switch (state) {
      case SNAKE: runSnake();
      break;
      case TETRIS: runTetris();
      break;
      case PACMAN: runPacman();
      break;
      case BREAKOUT: runBreakout();
      break;
      case TANK: runTank();
      break;
      default: break;
    }
    if (isGame()) {
      uint32_t cost = micros() - updateStart;
      logicSum += cost;
      logicSamples++;
      logicMax = max(logicMax, cost);
    }
  }
  if (isGame()) {
    renderGame();
    updateFPS();
  }

  yield();
}

