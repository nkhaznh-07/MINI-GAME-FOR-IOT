#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <WebServer.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>
#include <vector>
#include <math.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <U8g2_for_Adafruit_GFX.h>
#include <VirtualKeyboard.h>
#include "ConsoleTypes.h"

// =========================================================================
// [1. MODULE ĐIỀU KHIỂN] - 5 NÚT ANALOG KEYES / JOYSTICK & NÚT LASER
// =========================================================================
#define USE_BUTTON_PAD 1
#define USE_ADC_5BTN_LADDER 1

constexpr int BTN_SIG_PIN   = 4;   // Chân OUT của Keyes_AD_Key (ADC1)
constexpr int LASER_BTN_PIN = 2;   // Nút nhấn điều khiển Laser (INPUT_PULLUP -> GND)
constexpr int LASER_PIN     = 42;  // Chân điều khiển module Laser
constexpr bool LASER_ACTIVE_HIGH = true;
constexpr bool LASER_HOLD_OK_FALLBACK = false;

constexpr int JOY_X_PIN  = 4;
constexpr int JOY_Y_PIN  = 5;
constexpr int JOY_SW_PIN = 6;

constexpr int BTN_UP_PIN    = 4;
constexpr int BTN_DOWN_PIN  = 5;
constexpr int BTN_LEFT_PIN  = 15;
constexpr int BTN_RIGHT_PIN = 16;
constexpr int BTN_OK_PIN    = 6;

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
  int centerX = 2048, centerY = 2048;
  bool rawSW = false, stableSW = false, longFired = false;
  uint32_t rawChanged = 0, pressAt = 0;
  bool rawLaserBtn = false, stableLaserBtn = false;
  uint32_t laserRawChanged = 0;
  ControlSignal lastSig = {0, 0, false, false, false, false};
  uint32_t lastPollMs = 0;
  int rawLadderKey = 0, stableLadderKey = 0;
  int lastAdcMedian = 0;
public:
  int adcMedian() const { return lastAdcMedian; }
  int ladderKey() const { return stableLadderKey; }
private:
  uint32_t ladderChangedAt = 0, keyRepeatAt = 0;
  static constexpr int DEADZONE = 650;
  static constexpr uint32_t DEBOUNCE_MS = 70;
  static constexpr uint32_t KEY_REPEAT_MS = 350;
  static constexpr uint32_t LONG_PRESS_MS = 1000;

  bool readRawLaserSwitch() {
    if (LASER_BTN_PIN < 0) return false;
    return (digitalRead(LASER_BTN_PIN) == LOW);
  }

  int readAxis(int pin, int center) {
    int d = analogRead(pin) - center;
    return abs(d) < DEADZONE ? 0 : (d < 0 ? -1 : 1);
  }

  // ADC ladder classifier: reference centers 0, 455, 1068, 1702, 2536;
  // released key ~=4095. Classification is pure (no hidden state), so the
  // ADC is sampled only once in poll() and auxiliary methods cannot interfere.
  // Return 0=release, 1=LEFT, 2=UP, 3=DOWN, 4=RIGHT, 5=OK.
  int readLadderButton() {
    uint16_t samples[9];
    for (uint8_t i = 0; i < 9; ++i) {
      samples[i] = analogRead(BTN_SIG_PIN);
      delayMicroseconds(180);
    }
    for (uint8_t i = 1; i < 9; ++i) {
      uint16_t x = samples[i]; uint8_t j = i;
      while (j && samples[j - 1] > x) { samples[j] = samples[j - 1]; --j; }
      samples[j] = x;
    }
    return samples[4]; // raw median ADC value
  }

  int classifyWithHysteresis(int value, int previous) {
    // V8: measured centers 0, 455, 1068, 1702, 2536.
    // Midpoints rounded down; release boundary retained (not measured).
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
    rawSW = stableSW = false; // OK state is driven only by debounced ladder transitions
#else
    rawSW = stableSW = readRawSelectButton();
#endif
    rawChanged = millis();
    lastPollMs = millis();
  }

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

  bool readRawSelectButton() {
#if USE_BUTTON_PAD == 0
    return (digitalRead(JOY_SW_PIN) == LOW);
#elif USE_ADC_5BTN_LADDER == 1
    return (stableLadderKey == 5);
#else
    return (digitalRead(BTN_OK_PIN) == LOW);
#endif
  }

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

  int readRawY() {
#if USE_BUTTON_PAD == 0
    return analogRead(JOY_Y_PIN);
#elif USE_ADC_5BTN_LADDER == 1
    if (stableLadderKey == 2) return 0;
    if (stableLadderKey == 3) return 4095;
    return 2048;
#else
    if (digitalRead(BTN_UP_PIN) == LOW) return 0;
    if (digitalRead(BTN_DOWN_PIN) == LOW) return 4095;
    return 2048;
#endif
  }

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
    // Keyes AD Keyboard: one OUT wire to GPIO4. Read once, classify,
    // debounce, then generate navigation events from stable key state.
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

    // Layout on the pictured board:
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
constexpr int TFT_CS_PIN = 10, TFT_DC_PIN = 9, TFT_RST_PIN = 8;
constexpr int TFT_MOSI_PIN = 11, TFT_SCLK_PIN = 12;
constexpr int BUZZER_PIN = 7;

constexpr int W = 128, H = 160;
// 27 MHz is the original known configuration. Test 40 MHz on your panel.
#ifndef GAME_SPI_CLOCK
#define GAME_SPI_CLOCK 27000000UL
#endif
#ifndef GAME_DEBUG
#define GAME_DEBUG 1
#endif
constexpr uint32_t SPI_CLOCK = GAME_SPI_CLOCK;
constexpr int SAFE_X = 2, SAFE_Y = 2, SAFE_W = 124, SAFE_H = 156;

uint8_t c3PeerMac[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
#define WIFI_CHANNEL 1
#define MAX_PAYLOAD 180
#define IMG_W 158
#define IMG_H 126

Adafruit_ST7735 tft(TFT_CS_PIN, TFT_DC_PIN, TFT_RST_PIN);
U8G2_FOR_ADAFRUIT_GFX u8g2;
VirtualKeyboard vkb;
Preferences prefs;
WebServer server(80);
bool webServerRunning = false;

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
enum State {
  MENU, SNAKE, TETRIS, PACMAN, BREAKOUT, RESULT,
  POWERPOINT,
  SETTING, SET_WIFI, SET_WIFI_SCAN, SET_SOUND
};

State state = MENU, lastGame = MENU;

// One canvas, allocated once. Direct drawing remains available on low heap.
GFXcanvas16* gameCanvas = nullptr;
bool gameDirty = false;
uint32_t nextFrameUs = 0, lastFrameUs = 0, statsStartUs = 0;
uint32_t frames = 0, frameMax = 0, frameMinFpsInterval = 0, renderMax = 0, logicMax = 0, missedFrames = 0;
uint64_t frameSum = 0, renderSum = 0, logicSum = 0;
uint32_t logicSamples = 0, intervalSamples = 0;
uint8_t frameFraction = 0;
bool isGame() { return state == SNAKE || state == TETRIS || state == PACMAN || state == BREAKOUT; }
Adafruit_GFX& gameDraw() {
  gameDirty = true;
  return gameCanvas && gameCanvas->getBuffer() ? static_cast<Adafruit_GFX&>(*gameCanvas) : static_cast<Adafruit_GFX&>(tft);
}
void resetFrameClock() {
  nextFrameUs = micros(); lastFrameUs = 0; frameFraction = 0; gameDirty = true;
  statsStartUs = nextFrameUs; frames = frameMax = frameMinFpsInterval = renderMax = logicMax = missedFrames = logicSamples = intervalSamples = 0;
  frameSum = renderSum = logicSum = 0;
}
void renderGame() {
  if (!isGame()) return;
  uint32_t now = micros();
  if ((int32_t)(now - nextFrameUs) < 0) return;
  // Absolute deadlines, fractional microsecond correction, no catch-up rendering.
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
  renderSum += cost; renderMax = max(renderMax, cost);
  if (lastFrameUs) {
    uint32_t dt = begin - lastFrameUs;
    frameSum += dt; intervalSamples++; frameMax = max(frameMax, dt);
  }
  lastFrameUs = begin; frames++;
}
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
  statsStartUs = micros(); frames = frameMax = renderMax = logicMax = missedFrames = logicSamples = intervalSamples = 0;
  frameSum = renderSum = logicSum = 0;
#endif
}

const char* gameNames[] = {"SNAKE", "TETRIS", "PAC-MAN", "BREAKOUT"};
const uint16_t gameColors[] = {COLOR_SNAKE, COLOR_TETRIS, COLOR_PACMAN, COLOR_BREAKOUT};
int menuIndex = 0, resultChoice = 0;
int settingIndex = 0, wifiMenuIndex = 0, soundMenuIndex = 0;
int resetPressCount = 0;
uint32_t resetPressAt = 0;
bool gameWon = false;
int score = 0, best[4] = {0, 0, 0, 0};
constexpr int MAX_LEVEL = 10;
int level[4] = {1, 1, 1, 1};
bool newRecord = false;

bool bgmEnabled = true;
int soundVolume = 5;
uint32_t lastBgmNoteMs = 0;
int bgmNoteIdx = 0;
uint32_t sfxStopAtMs = 0;
bool sfxActive = false;

enum WifiSubMode { WIFI_OFF_MODE, WIFI_STA_MODE, WIFI_AP_MODE };
WifiSubMode currentWifiSubMode = WIFI_OFF_MODE;
String savedSsid = "";
String savedPass = "";
const char* apSsid = "MiniGameConsole_V3";
const char* apPass = "12345678";
std::vector<String> scannedSsids;
int scanSelectedIdx = 0;
constexpr int WIFI_VISIBLE_ROWS = 6;
int wifiScrollOffset = 0;

uint32_t lastInput = 0;
int joyX = 0, joyY = 0;
bool shortPress = false, longPress = false;
bool laserState = false;

int webJoyX[2] = {0, 0};
int webJoyY[2] = {0, 0};
bool webOkPressed[2] = {false, false};
uint32_t webLastSeen[2] = {0, 0};

// =========================================================================
// [4. CẤU TRÚC GÓI TIN & BỘ ĐỆM POWERPOINT ESP-NOW]
// =========================================================================
typedef struct __attribute__((packed)) {
  uint16_t magic;      // 0x5A77
  uint8_t type;        // 1: Slide hiện tại, 2: Văn bản UTF-8, 3: Ping, 4: Slide kế tiếp
  uint16_t param1;
  uint16_t param2;
  uint8_t len;
  uint8_t data[MAX_PAYLOAD];
} DataPacket;

typedef struct __attribute__((packed)) {
  uint16_t magic;      // 0x5A78
  uint8_t cmd;         // 1: NEXT, 2: PREV, 3: PONG
  uint8_t checksum;
} CmdPacket;

uint16_t currImgBuffer[IMG_W * IMG_H];
uint16_t nextImgBuffer[IMG_W * IMG_H];
uint16_t prevImgBuffer[IMG_W * IMG_H];
uint16_t portScaledBuf[126 * 78];
char slideTextBuf[2048];
char rxTextBuf[2048];
uint16_t rxExpectedLen = 0;
uint16_t rxReceivedBytes = 0;
volatile bool textUpdated = false;
volatile bool currImgDirty = false;
volatile bool nextImgDirty = false;
volatile bool currFrameReady = false;
volatile bool nextFrameReady = false;
volatile bool prevFrameReady = false;
volatile bool prevImgDirty = false;

enum OrientationMode { ORIENT_LANDSCAPE, ORIENT_PORTRAIT };

// Minimal PPT mode: one timer + current slide / total.
int pptSlideIndex = 0;
int pptSlideTotal = 0;
bool pptTimerRunning = false;
uint32_t pptTimerAccumulatedMs = 0;
uint32_t pptTimerStartMs = 0;
uint32_t pptLastUiTick = 0;
constexpr uint32_t PPT_OK_HOLD_MS = 5000;
static int pptPreviousKey = 0;
static uint32_t pptOkPressedAt = 0;
static bool pptOkArmed = false;
static bool pptWaitRelease = true;
// V8 uses calibrated physical codes directly; ignore obsolete V6 NVS mapping.
static int pptPendingNext = 0;
static bool pptMenuReleaseGuard = false;
OrientationMode orientMode = ORIENT_LANDSCAPE;
ContentMode contentMode = CONTENT_CURR_SLIDE;

volatile unsigned long lastPacketMs = 0;
int textScrollLine = 0;
int totalWrappedLines = 0;
bool espNowInitialized = false;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

void drawMenu();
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
void initLaser() {
  if (LASER_PIN >= 0) {
    pinMode(LASER_PIN, OUTPUT);
    digitalWrite(LASER_PIN, LASER_ACTIVE_HIGH ? LOW : HIGH);
  }
  laserState = false;
}

void setLaser(bool active) {
  laserState = active;
  if (LASER_PIN >= 0) {
    digitalWrite(LASER_PIN, (active == LASER_ACTIVE_HIGH) ? HIGH : LOW);
  }
}

void updateGlobalLaser(bool hwLaserActive) {
  setLaser(hwLaserActive);
}

// =========================================================================
// [6. CHUẨN HÓA TÊN WI-FI TIẾNG VIỆT SANG ASCII]
// =========================================================================
String sanitizeWifiLabel(const String& src) {
  String s = src;
  const char* combiningMarks[] = {
    "\xCC\x80", "\xCC\x81", "\xCC\x83", "\xCC\x89", "\xCC\xA3",
    "\xCC\x82", "\xCC\x86", "\xCC\x9B"
  };
  for (const char* m : combiningMarks) s.replace(m, "");

  struct MapPair { const char* utf8; const char* ascii; };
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
void initSound() {
  ledcAttach(BUZZER_PIN, 2000, 8);
  ledcWrite(BUZZER_PIN, 0);
}

void triggerNonBlockingTone(uint32_t freq, uint32_t durationMs) {
  if (state == POWERPOINT || soundVolume <= 0 || freq == 0) return;
  uint8_t duty = map(soundVolume, 1, 10, 25, 128);
  ledcWriteTone(BUZZER_PIN, freq);
  ledcWrite(BUZZER_PIN, duty);
  sfxActive = true;
  sfxStopAtMs = millis() + durationMs;
}


static const SoundNote eatNotes[] = {{880,22},{1320,30}};
static const SoundNote loseNotes[] = {{440,85},{349,85},{261,160}};
static const SoundNote winNotes[] = {{523,65},{659,65},{784,65},{1046,140}};
const SoundNote* soundSequence = nullptr;
uint8_t soundCount = 0, soundIndex = 0;
void startSequence(const SoundNote* notes, uint8_t count) {
  if (state == POWERPOINT || soundVolume <= 0) return;
  soundSequence = notes; soundCount = count; soundIndex = 0;
  triggerNonBlockingTone(notes[0].hz, notes[0].ms);
}
void playClickSfx() { if (!soundSequence) triggerNonBlockingTone(1350,25); }
void playEatSfx() { startSequence(eatNotes,2); }
void playGameOverSfx() { startSequence(loseNotes,3); }
void playWinSfx() { startSequence(winNotes,4); }

static const uint16_t bgmSnake[16]    = {392, 0, 440, 0, 523, 0, 440, 0, 392, 0, 330, 0, 294, 0, 330, 0};
static const uint16_t bgmTetris[16]   = {659, 0, 494, 523, 587, 0, 523, 494, 440, 0, 440, 523, 659, 0, 587, 523};
static const uint16_t bgmPacman[16]   = {494, 0, 988, 0, 740, 0, 622, 0, 988, 740, 0, 622, 0, 523, 0, 0};
static const uint16_t bgmBreakout[16] = {523, 0, 523, 587, 659, 0, 659, 587, 523, 0, 494, 440, 440, 0, 494, 523};

void stopBgm() {
  soundSequence = nullptr;
  sfxActive = false;
  ledcWriteTone(BUZZER_PIN, 0);
  ledcWrite(BUZZER_PIN, 0);
}

void updateBgm() {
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
      ledcWriteTone(BUZZER_PIN, 0);
      ledcWrite(BUZZER_PIN, 0);
    } else {
      return;
    }
  }

  if (!bgmEnabled || soundVolume <= 0) return;

  const uint16_t* activeMelody = nullptr;
  uint32_t tempoMs = 210;
  if (state == SNAKE)         { activeMelody = bgmSnake;    tempoMs = 220; }
  else if (state == TETRIS)   { activeMelody = bgmTetris;   tempoMs = 210; }
  else if (state == PACMAN)   { activeMelody = bgmPacman;   tempoMs = 195; }
  else if (state == BREAKOUT) { activeMelody = bgmBreakout; tempoMs = 230; }
  else return;

  if (now - lastBgmNoteMs >= tempoMs) {
    lastBgmNoteMs = now;
    uint16_t freq = activeMelody[bgmNoteIdx];
    bgmNoteIdx = (bgmNoteIdx + 1) % 16;
    if (freq > 0) {
      uint8_t duty = map(soundVolume, 1, 10, 6, 45);
      ledcWriteTone(BUZZER_PIN, freq);
      ledcWrite(BUZZER_PIN, duty);
    } else {
      ledcWriteTone(BUZZER_PIN, 0);
      ledcWrite(BUZZER_PIN, 0);
    }
  }
}

// =========================================================================
// [8. TỔNG HỢP INPUT PHẦN CỨNG, LASER & TAY CẦM WEB]
// =========================================================================
void updateInput() {
  static int prevJoyX = 0;
  static int prevJoyY = 0;
  static uint32_t lastJoyBeepMs = 0;
  uint32_t now = millis();

  ControlSignal hw = hwControl.poll();
  updateGlobalLaser(hw.laserActive);

  joyX = (hw.moveX != 0) ? hw.moveX : webJoyX[0];
  joyY = (hw.moveY != 0) ? hw.moveY : webJoyY[0];

  if (state != SNAKE) {
    if (webJoyX[1] != 0) joyX = webJoyX[1];
    if (webJoyY[1] != 0) joyY = webJoyY[1];
  }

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

  for (int p = 0; p < 2; p++) {
    if (webOkPressed[p]) {
      webOkPressed[p] = false;
      shortPress = true;
    }
  }
}

// =========================================================================
// [9. WEB SERVER TAY CẦM 2 NGƯỜI CHƠI]
// =========================================================================
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="vi">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no">
<title>Mini Game 2P Pad</title>
<style>
  * { box-sizing: border-box; user-select: none; -webkit-user-select: none; touch-action: manipulation; }
  body {
    margin: 0; background: #080c14; color: #eceff1; font-family: sans-serif;
    display: flex; flex-direction: column; justify-content: space-between;
    align-items: center; height: 100vh; padding: 14px; overflow: hidden;
  }
  .top-bar { display: flex; gap: 6px; flex-wrap: wrap; justify-content: center; width: 100%; }
  select, button.gbtn {
    background: #101528; color: #eceff1; border: 1px solid #282d50;
    padding: 8px 11px; border-radius: 10px; font-size: 13px; font-weight: bold;
  }
  button.gbtn:active { background: #00e5ff; color: #080c14; }
  .pad-container {
    display: flex; justify-content: space-between; align-items: center;
    width: 100%; max-width: 440px; flex: 1; padding: 10px 12px;
  }
  .ok-btn {
    width: 96px; height: 96px; border-radius: 50%;
    background: #09261b; border: 3px solid #00e676;
    box-shadow: 0 0 18px rgba(0, 230, 118, 0.25);
    cursor: pointer;
  }
  .ok-btn:active { background: #00e676; transform: scale(0.93); }
  .dpad {
    display: grid;
    grid-template-columns: 64px 64px 64px;
    grid-template-rows: 64px 64px 64px;
    gap: 6px;
  }
  .btn {
    background: #101528; border: 2px solid #00e5ff; color: #eceff1;
    font-size: 22px; font-weight: bold; border-radius: 16px;
    display: flex; align-items: center; justify-content: center; cursor: pointer;
  }
  .btn:active, .btn.active { background: #00e5ff; color: #080c14; transform: scale(0.94); }
</style>
</head>
<body>
  <div class="top-bar">
    <select id="playerSel">
      <option value="0">P1</option>
      <option value="1">P2</option>
    </select>
    <button class="gbtn" onclick="cmd('start',0)">Snake</button>
    <button class="gbtn" onclick="cmd('start',1)">Tetris</button>
    <button class="gbtn" onclick="cmd('start',2)">Pac-Man</button>
    <button class="gbtn" onclick="cmd('start',3)">Breakout</button>
    <button class="gbtn" onclick="cmd('menu',0)">Menu</button>
  </div>

  <div class="pad-container">
    <div class="ok-btn" id="bOK" aria-label="Select"></div>
    <div class="dpad">
      <div></div>
      <div class="btn" id="bU">▲</div>
      <div></div>
      <div class="btn" id="bL">◄</div>
      <div></div>
      <div class="btn" id="bR">►</div>
      <div></div>
      <div class="btn" id="bD">▼</div>
      <div></div>
    </div>
  </div>

<script>
const pSel = document.getElementById('playerSel');
function sendInput(dx, dy, ok) {
  fetch(`/in?p=${pSel.value}&x=${dx}&y=${dy}&ok=${ok}`).catch(()=>{});
}
function cmd(act, val) {
  fetch(`/cmd?a=${act}&v=${val}`).catch(()=>{});
}
function bindDir(id, dx, dy) {
  const el = document.getElementById(id);
  const down = (e) => { e.preventDefault(); el.classList.add('active'); sendInput(dx, dy, 0); };
  const up = (e) => { e.preventDefault(); el.classList.remove('active'); sendInput(0, 0, 0); };
  el.addEventListener('touchstart', down, {passive: false});
  el.addEventListener('touchend', up, {passive: false});
  el.addEventListener('touchcancel', up, {passive: false});
  el.addEventListener('mousedown', down);
  el.addEventListener('mouseup', up);
  el.addEventListener('mouseleave', up);
}
bindDir('bU', 0, -1);
bindDir('bD', 0, 1);
bindDir('bL', -1, 0);
bindDir('bR', 1, 0);

const bOK = document.getElementById('bOK');
bOK.addEventListener('touchstart', (e)=>{ e.preventDefault(); sendInput(0, 0, 1); }, {passive: false});
bOK.addEventListener('mousedown', (e)=>{ e.preventDefault(); sendInput(0, 0, 1); });
</script>
</body>
</html>
)rawliteral";

constexpr int SN = 15, SMAX = 90;
struct SnakePlayer {
  bool active;
  bool alive;
  int len;
  int dx, dy;
  int x[SMAX], y[SMAX];
  uint16_t color;
};
SnakePlayer snakes[2];
int fx = 8, fy = 7;

void handleWebRoot() { server.send_P(200, "text/html", INDEX_HTML); }

void handleWebInput() {
  int p = constrain(server.arg("p").toInt(), 0, 1);
  int x = constrain(server.arg("x").toInt(), -1, 1);
  int y = constrain(server.arg("y").toInt(), -1, 1);
  int ok = server.arg("ok").toInt();

  webJoyX[p] = x;
  webJoyY[p] = y;
  webLastSeen[p] = millis();
  if (ok == 1) webOkPressed[p] = true;

  if (state == SNAKE && p == 1 && !snakes[1].active) {
    snakes[1].active = true;
    snakes[1].alive = true;
    snakes[1].len = 3;
    snakes[1].dx = -1;
    snakes[1].dy = 0;
    for (int i = 0; i < 3; i++) {
      snakes[1].x[i] = 10 + i;
      snakes[1].y[i] = 10;
    }
  }
  server.send(200, "text/plain", "OK");
}

void handleWebCmd() {
  String a = server.arg("a");
  int v = server.arg("v").toInt();
  if (a == "start") startGame(constrain(v, 0, 3));
  else if (a == "menu") drawMenu();
  server.send(200, "text/plain", "OK");
}

void startWebServer() {
  if (webServerRunning) return;
  server.on("/", HTTP_GET, handleWebRoot);
  server.on("/in", HTTP_GET, handleWebInput);
  server.on("/cmd", HTTP_GET, handleWebCmd);
  server.begin();
  webServerRunning = true;
}

void stopWebServer() {
  if (!webServerRunning) return;
  server.stop();
  webServerRunning = false;
}

// =========================================================================
// [10. BÀN PHÍM ẢO VIRTUAL KEYBOARD]
// =========================================================================
struct VkbKeyBox {
  int x, y, w, h;
  String label;
  bool isSpecial;
};

static std::vector<VkbKeyBox> vkbRenderedKeys;
static int vkbSelectedIdx = 0;

void vkbDrawCallback(int x, int y, int w, int h, const char* label, bool isSpecial, bool isPressed) {
  VkbKeyBox box;
  box.x = x; box.y = y; box.w = w; box.h = h;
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

void vkbHighlightKey(int idx, bool active) {
  if (idx < 0 || idx >= (int)vkbRenderedKeys.size()) return;
  const VkbKeyBox& k = vkbRenderedKeys[idx];
  tft.drawRoundRect(k.x, k.y, k.w, k.h, 2, active ? YELLOW : BORDER_NAVY);
}

String openVirtualKeyboardWithJoystick(const String& wifiName) {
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
  return inputStr;
}

// =========================================================================
// [11. LƯU TRỮ PREFERENCES & QUẢN LÝ WI-FI]
// =========================================================================
void loadSettings() {
  prefs.begin("minigame", true);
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

void saveAudioSettings() {
  prefs.begin("minigame", false);
  prefs.putBool("bgm", bgmEnabled);
  prefs.putInt("vol", soundVolume);
  prefs.end();
}

void saveWifiCredentials(const String& s, const String& p) {
  savedSsid = s;
  savedPass = p;
  prefs.begin("minigame", false);
  prefs.putString("ssid", savedSsid);
  prefs.putString("pass", savedPass);
  prefs.end();
}

void saveLevels() {
  prefs.begin("minigame", false);
  prefs.putInt("snakeLv", level[0]);
  prefs.putInt("tetrisLv", level[1]);
  prefs.putInt("pacmanLv", level[2]);
  prefs.putInt("breakoutLv", level[3]);
  prefs.end();
}

void turnOffAllWifi() {
  stopWebServer();
  WiFi.softAPdisconnect(true);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  currentWifiSubMode = WIFI_OFF_MODE;
}

void enableWifiStaMode() {
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  currentWifiSubMode = WIFI_STA_MODE;
  if (savedSsid.length() > 0) {
    WiFi.begin(savedSsid.c_str(), savedPass.c_str());
  }
  startWebServer();
}

void enableWifiApMode() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(apSsid, apPass, WIFI_CHANNEL);
  currentWifiSubMode = WIFI_AP_MODE;
  startWebServer();
}

// =========================================================================
// [12. GIAO THỨC ESP-NOW TRUYỀN SLIDE POWERPOINT]
// =========================================================================
// RX callback: validate packet, bounded copy only, no TFT drawing.
static uint8_t currRxMap[(IMG_H * 2 + 7) / 8]; // 2 chunks per row
static uint8_t nextRxMap[(IMG_H * 2 + 7) / 8];
static uint8_t prevRxMap[(IMG_H * 2 + 7) / 8];
static uint8_t textRxMap[(sizeof(rxTextBuf) + 7) / 8];
static uint32_t currRxCount = 0, nextRxCount = 0, prevRxCount = 0, textRxCount = 0;
static uint32_t currFrameGeneration = 0, nextFrameGeneration = 0, prevFrameGeneration = 0;
static uint16_t textRxTotal = 0;
static uint16_t textRxLastTotal = 0;
static bool displayNextCache = false;
bool displayPrevCache = false; // RIGHT can show cached next slide immediately

static inline bool rxBitSet(uint8_t* map, uint32_t idx) {
  uint8_t mask = (uint8_t)(1U << (idx & 7));
  uint8_t& cell = map[idx >> 3];
  bool wasSet = (cell & mask) != 0;
  cell |= mask;
  return !wasSet;
}

void onDataRecv(const esp_now_recv_info_t* info, const uint8_t* incomingData, int len) {
  if (!incomingData || len < 8 || state != POWERPOINT) return;
  DataPacket pkt = {};
  // Accept either fixed-size packets or compact header+payload packets.
  memcpy(&pkt, incomingData, min((size_t)len, sizeof(pkt)));
  if (pkt.magic != 0x5A77 || pkt.len > MAX_PAYLOAD || len < (int)(8U + pkt.len)) return;
  // Heartbeat confirms radio link only. It updates the status dot, but never
  // increments image/text progress.
  if (pkt.type == 3) {
    lastPacketMs = millis();
    return;
  }

  if (pkt.type == 1 || pkt.type == 4 || pkt.type == 5) {
    lastPacketMs = millis();
    const uint16_t row = pkt.param1;
    const uint16_t offset = pkt.param2;
    const uint32_t rowBytes = IMG_W * 2U;
    // Protocol image row is exactly 316 bytes, sent as 158-byte halves.
    // Require these exact chunk boundaries to avoid ambiguous coverage.
    if (row >= IMG_H || (offset != 0 && offset != 158) || pkt.len != 158) return;
    const uint32_t base = (uint32_t)row * rowBytes + offset;
    const uint16_t chunkId = row * 2U + (offset == 158 ? 1U : 0U);
    portENTER_CRITICAL(&mux);
    uint8_t* map = (pkt.type == 1) ? currRxMap : ((pkt.type == 4) ? nextRxMap : prevRxMap);
    uint32_t* count = (pkt.type == 1) ? &currRxCount : ((pkt.type == 4) ? &nextRxCount : &prevRxCount);
    const uint32_t total = (uint32_t)IMG_W * IMG_H * 2U;
    const uint8_t mask = (uint8_t)(1U << (chunkId & 7U));
    // First chunk of row 0 starts a new frame. Reset only the tiny 32-byte
    // chunk map, rather than clearing a ~5KB byte-coverage bitmap in a lock.
    if (chunkId == 0 && offset == 0 && *count > 0) {
      memset(map, 0, (IMG_H * 2U + 7U) / 8U);
      *count = 0;
      if (pkt.type == 1) { currImgDirty = false; currFrameReady = false; ++currFrameGeneration; }
      else if (pkt.type == 4) { nextImgDirty = false; nextFrameReady = false; ++nextFrameGeneration; }
      else { prevImgDirty = false; prevFrameReady = false; ++prevFrameGeneration; }
    }
    bool fresh = (map[chunkId >> 3] & mask) == 0;
    map[chunkId >> 3] |= mask;
    uint8_t* dst = (uint8_t*)((pkt.type == 1) ? currImgBuffer : ((pkt.type == 4) ? nextImgBuffer : prevImgBuffer)) + base;
    memcpy(dst, pkt.data, pkt.len);
    if (fresh) *count += pkt.len;
    if (*count >= total) {
      if (pkt.type == 1) { currImgDirty = true; currFrameReady = true; }
      else if (pkt.type == 4) { nextImgDirty = true; nextFrameReady = true; }
      else { prevImgDirty = true; prevFrameReady = true; }
    }
    portEXIT_CRITICAL(&mux);
  } else if (pkt.type == 2) {
    lastPacketMs = millis();
    const uint16_t offset = pkt.param1;
    const uint16_t totalLen = pkt.param2;
    if (totalLen >= sizeof(rxTextBuf) || (uint32_t)offset + pkt.len > totalLen || pkt.len == 0) return;
    portENTER_CRITICAL(&mux);
    if (offset == 0 && totalLen != textRxTotal) {
      memset(rxTextBuf, 0, sizeof(rxTextBuf));
      memset(textRxMap, 0, sizeof(textRxMap));
      textRxCount = 0;
      textRxTotal = totalLen;
    } else if (offset == 0 && textRxCount > 0) {
      // A new transmission of same-sized text begins at offset zero.
      memset(rxTextBuf, 0, sizeof(rxTextBuf));
      memset(textRxMap, 0, sizeof(textRxMap));
      textRxCount = 0;
      textRxTotal = totalLen;
    }
    memcpy(rxTextBuf + offset, pkt.data, pkt.len);
    for (uint32_t i = 0; i < pkt.len; i++) if (rxBitSet(textRxMap, offset + i)) textRxCount++;
    if (textRxCount >= totalLen) {
      rxTextBuf[totalLen] = '\0';
      memcpy(slideTextBuf, rxTextBuf, totalLen + 1);
      textUpdated = true;
    }
    portEXIT_CRITICAL(&mux);
  }
}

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
void centered(const char* s, int y, uint16_t c, uint8_t size = 1) {
  tft.setTextSize(size);
  tft.setTextColor(c, BG_NAVY);
  int16_t x1, y1;
  uint16_t tw, th;
  tft.getTextBounds(s, 0, y, &x1, &y1, &tw, &th);
  tft.setCursor((W - tw) / 2, y);
  tft.print(s);
}

void drawMenuRow(int i, bool selected) {
  const char* names[] = {"SNAKE", "TETRIS", "PAC-MAN", "BREAKOUT", "POWERPOINT", "SETTING"};
  const uint16_t rowColors[] = {
    COLOR_SNAKE, COLOR_TETRIS, COLOR_PACMAN,
    COLOR_BREAKOUT, COLOR_POWERPOINT, COLOR_SETTING
  };
  int y = 26 + i * 21;
  uint16_t c = rowColors[i];

  if (selected) {
    tft.fillRoundRect(4, y, 120, 19, 4, c);
    tft.setTextColor(BG_NAVY, c);
  } else {
    tft.fillRoundRect(4, y, 120, 19, 4, PANEL_NAVY);
    tft.drawRoundRect(4, y, 120, 19, 4, c);
    tft.setTextColor(c, PANEL_NAVY);
  }

  tft.setTextSize(1);
  tft.setCursor(9, y + 6);
  tft.print(names[i]);

  if (i < 4) {
    tft.setCursor(100, y + 6);
    tft.print("L");
    tft.print(level[i]);
  }
}

void drawMenu() {
  stopBgm();
  state = MENU;
  tft.setRotation(0);
  tft.fillScreen(BG_NAVY);
  tft.drawRect(SAFE_X, SAFE_Y, SAFE_W, SAFE_H, BORDER_NAVY);
  centered("MINI GAME", 7, WHITE, 1);
  tft.drawFastHLine(SAFE_X, 20, SAFE_W, BORDER_NAVY);
  for (int i = 0; i < 6; i++) drawMenuRow(i, i == menuIndex);
}

// =========================================================================
// [14. MỤC POWERPOINT REMOTE - TỐI ƯU BỘ NHỚ & THAO TÁC NÚT OK]
// =========================================================================
void drawStatusDot() {
  uint16_t c = (lastPacketMs != 0 && millis() - lastPacketMs < 3500) ? GREEN : CORAL;
  tft.fillRect(124, 1, 3, 3, c);
}

// Vietnamese-capable text renderer for U8g2_for_Adafruit_GFX.
// Unifont's Vietnamese subsets cover the accented glyphs. Lines are wrapped
// by rendered pixel width, not byte count.
static const uint8_t* pptFontVi1 = u8g2_font_unifont_t_vietnamese1;
static const uint8_t* pptFontVi2 = u8g2_font_unifont_t_vietnamese2;
static const uint8_t* pptFontAscii = u8g2_font_5x8_tf;
static char pptTextLines[220][96];
static char pptTextSnapshot[2048];
static uint16_t pptTextLineCount = 0;
static uint16_t pptTextVisibleLines = 6;
static const int PPT_TEXT_LINE_H = 18;

static int pptGlyphWidth(const char* glyph, const uint8_t** chosenFont) {
  u8g2.setFont(pptFontVi1);
  int width = u8g2.getUTF8Width(glyph);
  if (width > 0) {
    if (chosenFont) *chosenFont = pptFontVi1;
    return width;
  }
  u8g2.setFont(pptFontVi2);
  width = u8g2.getUTF8Width(glyph);
  if (width > 0) {
    if (chosenFont) *chosenFont = pptFontVi2;
    return width;
  }
  u8g2.setFont(pptFontAscii);
  width = u8g2.getUTF8Width(glyph);
  if (width <= 0) width = 6;
  if (chosenFont) *chosenFont = pptFontAscii;
  return width;
}

static uint8_t pptUtf8CharLen(uint8_t c) {
  if (c < 0x80) return 1;
  if ((c & 0xE0) == 0xC0) return 2;
  if ((c & 0xF0) == 0xE0) return 3;
  if ((c & 0xF8) == 0xF0) return 4;
  return 1;
}

static void buildPptTextLines(int maxWidth) {
  memset(pptTextLines, 0, sizeof(pptTextLines));
  pptTextLineCount = 1;
  int lineBytes = 0;
  int lineWidth = 0;
  const char* p = pptTextSnapshot;
  while (*p && pptTextLineCount < 219) {
    if (*p == '\r') { ++p; continue; }
    if (*p == '\n') {
      pptTextLineCount++;
      lineBytes = 0;
      lineWidth = 0;
      ++p;
      continue;
    }

    uint8_t n = pptUtf8CharLen((uint8_t)*p);
    if (n > 4) n = 1;
    char glyph[5] = {0,0,0,0,0};
    for (uint8_t i = 0; i < n && p[i]; i++) glyph[i] = p[i];
    const uint8_t* f = nullptr;
    int gw = pptGlyphWidth(glyph, &f);
    if (lineBytes > 0 && lineWidth + gw > maxWidth) {
      pptTextLineCount++;
      lineBytes = 0;
      lineWidth = 0;
    }
    if (lineBytes + n >= sizeof(pptTextLines[0])) {
      pptTextLineCount++;
      lineBytes = 0;
      lineWidth = 0;
    }
    if (pptTextLineCount >= 219) break;
    memcpy(&pptTextLines[pptTextLineCount - 1][lineBytes], glyph, n);
    lineBytes += n;
    pptTextLines[pptTextLineCount - 1][lineBytes] = '\0';
    lineWidth += gw;
    p += n;
  }
  // Keep empty lines for explicit paragraph breaks; ensure the buffer ends
  // with a valid visible line even when the source text is empty.
}

static void drawPptUtf8Line(const char* line, int x, int baseline, uint16_t color) {
  u8g2.setForegroundColor(color);
  const char* p = line;
  while (*p) {
    uint8_t n = pptUtf8CharLen((uint8_t)*p);
    char glyph[5] = {0,0,0,0,0};
    for (uint8_t i = 0; i < n && p[i]; i++) glyph[i] = p[i];
    const uint8_t* f = nullptr;
    int gw = pptGlyphWidth(glyph, &f);
    u8g2.setFont(f);
    u8g2.drawUTF8(x, baseline, glyph);
    x += gw;
    p += n;
  }
}

static void getDashboardField(const char* src, const char* key, char* out, size_t outSize) {
  out[0] = '\0'; if (!outSize) return;
  char needle[32]; snprintf(needle, sizeof(needle), "%s=", key);
  const char* p = strstr(src, needle); if (!p) return;
  p += strlen(needle); const char* e = strchr(p, '\n');
  size_t n = e ? (size_t)(e-p) : strlen(p); if (n >= outSize) n=outSize-1;
  memcpy(out,p,n); out[n]='\0';
}
static void drawDashboardText(const char* txt, int x, int baseline, int maxPixels, uint16_t color) {
  // Truncate by actual glyph pixels (not UTF-8 bytes) so Vietnamese accents
  // never get cut in half and text cannot run into the screen edge.
  char safe[160]; size_t out=0; int used=0;
  const char* p=txt;
  while (*p && out < sizeof(safe)-5) {
    uint8_t n=pptUtf8CharLen((uint8_t)*p); if(n>4) n=1;
    char glyph[5]={0,0,0,0,0};
    for(uint8_t i=0;i<n && p[i];i++) glyph[i]=p[i];
    int gw=pptGlyphWidth(glyph,nullptr);
    if(used+gw>maxPixels) break;
    memcpy(safe+out,glyph,n); out+=n; used+=gw; p+=n;
  }
  safe[out]='\0';
  drawPptUtf8Line(safe,x,baseline,color);
}
static bool pptBatch = false;
static uint32_t pptShownSeconds = UINT32_MAX;
static int pptShownIndex = -1, pptShownTotal = -1, pptShownStatus = -1;
static Adafruit_GFX& pptSurface() {
  return gameCanvas && gameCanvas->getBuffer() ? static_cast<Adafruit_GFX&>(*gameCanvas) : static_cast<Adafruit_GFX&>(tft);
}
static void pptFlushRows(int y, int h) {
  if (!pptBatch && gameCanvas && gameCanvas->getBuffer())
    tft.drawRGBBitmap(0, y, gameCanvas->getBuffer() + y * W, W, h);
}
static void drawCenteredText(const char* text, int y, uint8_t size, uint16_t color) {
  pptSurface().setTextSize(size);
  pptSurface().setTextColor(color, BG_NAVY);
  int16_t x1, y1; uint16_t w, h;
  pptSurface().getTextBounds(text, 0, y, &x1, &y1, &w, &h);
  int x = ((int)pptSurface().width() - (int)w) / 2 - x1;
  pptSurface().setCursor(x, y);
  pptSurface().print(text);
}

static uint32_t pptElapsedSeconds() {
  uint32_t elapsed = pptTimerAccumulatedMs;
  if (pptTimerRunning) elapsed += millis() - pptTimerStartMs;
  return elapsed / 1000UL;
}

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

static void drawPptSlideArea() {
  if (!pptBatch && pptShownIndex == pptSlideIndex && pptShownTotal == pptSlideTotal) return;
  pptShownIndex = pptSlideIndex; pptShownTotal = pptSlideTotal;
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

void renderPptFullScreen() { drawPptTimerScreen(); }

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
  Serial.printf("[PPT V8] DOWN -> %s\n", pptTimerRunning ? "RUNNING" : "PAUSED");
}

static void pptResetTimer() {
  pptTimerRunning = false;
  pptTimerAccumulatedMs = 0;
  pptTimerStartMs = 0;
  drawPptClockOnly();
  drawPptTimerStatus();
}



void pptToggleOrientation1s() { /* Presenter is portrait-locked */ }

// Image snapshot: lock only one row at a time so ESP-NOW callbacks are not
// blocked for a 39.7 KB copy. If a new frame begins during the copy, generation
// changes and the snapshot is discarded instead of drawing mixed/striped data.
static uint16_t pptDrawImage[IMG_W * IMG_H];
static bool copyImageSnapshot(uint8_t slot, uint32_t &received) {
  uint32_t generation = 0;
  bool ready = false;
  portENTER_CRITICAL(&mux);
  ready = (slot == 1) ? nextFrameReady : ((slot == 2) ? prevFrameReady : currFrameReady);
  received = (slot == 1) ? nextRxCount : ((slot == 2) ? prevRxCount : currRxCount);
  generation = (slot == 1) ? nextFrameGeneration : ((slot == 2) ? prevFrameGeneration : currFrameGeneration);
  portEXIT_CRITICAL(&mux);
  if (!ready) return false;
  uint16_t *src = (slot == 1) ? nextImgBuffer : ((slot == 2) ? prevImgBuffer : currImgBuffer);
  for (uint16_t y = 0; y < IMG_H; ++y) {
    portENTER_CRITICAL(&mux);
    memcpy(pptDrawImage + (uint32_t)y * IMG_W, src + (uint32_t)y * IMG_W, IMG_W * sizeof(uint16_t));
    portEXIT_CRITICAL(&mux);
  }
  portENTER_CRITICAL(&mux);
  bool stillValid = ((slot == 1) ? nextFrameReady : ((slot == 2) ? prevFrameReady : currFrameReady)) &&
                    (generation == ((slot == 1) ? nextFrameGeneration : ((slot == 2) ? prevFrameGeneration : currFrameGeneration)));
  portEXIT_CRITICAL(&mux);
  return stillValid;
}

static void updatePptProgress(ContentMode mode, uint32_t received, uint32_t total, bool clearScreen) {
  const int bx = 8, by = 46, bw = 144, bh = 14;
  uint32_t pct = total ? (received * 100UL / total) : 0;
  if (pct > 100) pct = 100;
  if (clearScreen) {
    tft.fillScreen(BG_NAVY);
    tft.setTextWrap(false);
    tft.setTextColor(WHITE, BG_NAVY);
    tft.setTextSize(1);
    tft.setCursor(8, 18);
    tft.print(mode == CONTENT_NEXT_SLIDE ? "NEXT SLIDE" : (mode == CONTENT_TEXT ? "TEXT DATA" : "POWERPOINT"));
    tft.drawRoundRect(bx, by, bw, bh, 3, CYAN);
  }
  tft.fillRect(bx + 1, by + 1, bw - 2, bh - 2, BG_NAVY);
  int fillW = (bw - 4) * pct / 100UL;
  if (fillW > 0) tft.fillRoundRect(bx + 2, by + 2, fillW, bh - 4, 2, CYAN);
  tft.fillRect(8, 70, 144, 30, BG_NAVY);
  tft.setTextColor(WHITE, BG_NAVY);
  tft.setTextSize(1);
  tft.setCursor(8, 76);
  tft.print(pct); tft.print("%");
  tft.setCursor(8, 92);
  tft.print(received / 1024UL); tft.print(" / "); tft.print(total / 1024UL); tft.print(" KB");
  tft.setTextWrap(true);
}

static void drawPptProgress(ContentMode mode, uint32_t received, uint32_t total) {
  updatePptProgress(mode, received, total, true);
}

void startPowerPoint() {
  state = POWERPOINT;
  pptPreviousKey = hwControl.ladderKey();
  pptPendingNext = 0;
  pptWaitRelease = true;
  Serial.println("[PPT V8] Calibrated RIGHT=4 OK=5; legacy mapping ignored");
  pptOkArmed = false;
  pptOkPressedAt = 0;
  stopBgm();
  orientMode = ORIENT_PORTRAIT;
  contentMode = CONTENT_TEXT; // Minimal timer + slide count, portrait
  tft.setRotation(0); // Portrait, like the mini-games

  portENTER_CRITICAL(&mux);
  memset(currImgBuffer, 0, sizeof(currImgBuffer));
  memset(nextImgBuffer, 0, sizeof(nextImgBuffer));
  memset(prevImgBuffer, 0, sizeof(prevImgBuffer));
  memset(slideTextBuf, 0, sizeof(slideTextBuf));
  strcpy(slideTextBuf, "Waiting for slide...");
  currImgDirty = nextImgDirty = textUpdated = false;
  currFrameReady = nextFrameReady = prevFrameReady = false;
  memset(currRxMap, 0, sizeof(currRxMap));
  memset(nextRxMap, 0, sizeof(nextRxMap));
  memset(prevRxMap, 0, sizeof(prevRxMap));
  memset(textRxMap, 0, sizeof(textRxMap));
  currRxCount = nextRxCount = prevRxCount = textRxCount = 0;
  currFrameGeneration = nextFrameGeneration = prevFrameGeneration = 0;
  displayNextCache = false; displayPrevCache = false;
  textRxTotal = 0;
  portEXIT_CRITICAL(&mux);
  lastPacketMs = 0;
  textScrollLine = 0;
  totalWrappedLines = 0;
  pptTextVisibleLines = 6;
  pptSlideIndex = 0; pptSlideTotal = 0;
  pptTimerRunning = false; pptTimerAccumulatedMs = 0; pptTimerStartMs = 0; pptLastUiTick = millis();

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

void runPowerPoint() {
  static uint32_t lastPongMs = 0, lastDotMs = 0;
  static uint32_t lastProgressDraw = 0;
  static uint32_t lastProgressCount = 0;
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
    Serial.printf("[PPT V8 KEY] ADC=%d RAW=%d LOGICAL=%d\n", hwControl.adcMedian(), rawKey, key);
    lastAdcLog = keyNow;
  }
  if (key == 0) {
    if (pptPendingNext && pptPreviousKey == 4) {
      sendPptCommand(1);
      Serial.println("[PPT V8] RIGHT release -> NEXT");
    }
    pptPendingNext = 0;
    pptWaitRelease = false;
    pptOkArmed = false;
  } else if (!pptWaitRelease && pptPreviousKey == 0) {
    pptWaitRelease = true;
    switch (key) {
      case 1: sendPptCommand(2); break;
      case 2: pptResetTimer(); break;
      case 3: pptToggleTimer(); break;
      case 4: pptPendingNext = 1; break;
      case 5: pptOkPressedAt = keyNow; pptOkArmed = true; break;
    }
  }
  if (key != 4) pptPendingNext = 0;
  if (key != 5) pptOkArmed = false;
  if (key == 5 && pptOkArmed && keyNow - pptOkPressedAt >= PPT_OK_HOLD_MS) {
    pptOkArmed = false;
    pptPendingNext = 0;
    pptMenuReleaseGuard = true;
    Serial.println("[PPT V8] OK HOLD 5S -> MENU");
    setLaser(false); stopPowerPoint(); return;
  }
  pptPreviousKey = key;

  bool currDirty, nextDirty, txtDirty;
  portENTER_CRITICAL(&mux);
  currDirty = currImgDirty; currImgDirty = false;
  nextDirty = nextImgDirty; nextImgDirty = false;
  txtDirty = textUpdated; textUpdated = false;
  portEXIT_CRITICAL(&mux);

  if (txtDirty) {
    char snap[2048], idx[16], tot[16];
    portENTER_CRITICAL(&mux); memcpy(snap, slideTextBuf, sizeof(snap)); snap[sizeof(snap)-1]='\0'; portEXIT_CRITICAL(&mux);
    getDashboardField(snap, "INDEX", idx, sizeof(idx));
    getDashboardField(snap, "TOTAL", tot, sizeof(tot));
    if (idx[0]) pptSlideIndex = atoi(idx);
    if (tot[0]) pptSlideTotal = atoi(tot);
    drawPptSlideArea();
  }
  // Update the stopwatch display once per second without touching slide state.
  if (now - pptLastUiTick >= 100) { pptLastUiTick = now; drawPptClockOnly(); }

  // Throttled progress refresh; never redraw the whole screen for each packet.
  uint32_t progressCount, progressTotal;
  bool frameReady = false;
  portENTER_CRITICAL(&mux);
  if (contentMode == CONTENT_TEXT) {
    progressCount = textRxCount;
    progressTotal = textRxTotal ? textRxTotal : 1;
  } else {
    bool progressUsesNext = (contentMode == CONTENT_NEXT_SLIDE) || displayNextCache;
    progressCount = progressUsesNext ? nextRxCount : currRxCount;
    progressTotal = (uint32_t)IMG_W * IMG_H * 2U;
    frameReady = progressUsesNext ? nextFrameReady : currFrameReady;
  }
  portEXIT_CRITICAL(&mux);
  if (false && contentMode != CONTENT_TEXT && !frameReady &&
      progressCount != lastProgressCount && now - lastProgressDraw >= 180) {
    lastProgressCount = progressCount;
    lastProgressDraw = now;
    updatePptProgress(contentMode, progressCount, progressTotal, false);
    drawStatusDot();
  }

  if (now - lastDotMs > 200) {
    lastDotMs = now;
    static int lastDotState = -1;
    int connected = lastPacketMs != 0 && now - lastPacketMs < 3500;
    if (connected != lastDotState) { lastDotState = connected; drawStatusDot(); }
  }
}

// =========================================================================
// [15. MỤC SETTING] - WIFI / SOUND / RESET / BACK
// =========================================================================
void resetEverything() {
  prefs.begin("minigame", false);
  prefs.clear();
  prefs.end();

  for (int i = 0; i < 4; i++) { best[i] = 0; level[i] = 1; }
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

void drawSettingMenu() {
  state = SETTING;
  tft.setRotation(0);
  tft.fillScreen(BG_NAVY);
  tft.drawRect(SAFE_X, SAFE_Y, SAFE_W, SAFE_H, BORDER_NAVY);
  centered("SETTING", 7, WHITE, 1);
  tft.drawFastHLine(SAFE_X, 20, SAFE_W, BORDER_NAVY);
  for (int i = 0; i < 4; i++) drawSettingRow(i, i == settingIndex);
}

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
    if (settingIndex == 0) { wifiMenuIndex = 0; drawWifiMenu(); }
    else if (settingIndex == 1) { soundMenuIndex = 0; drawSoundMenu(); }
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

void renderWifiScanPage() {
  int totalItems = (int)scannedSsids.size() + 1;
  tft.fillRect(3, 21, 122, 134, BG_NAVY);

  int endIdx = min(totalItems, wifiScrollOffset + WIFI_VISIBLE_ROWS);
  for (int i = wifiScrollOffset; i < endIdx; i++) {
    drawScanListItem(i, i - wifiScrollOffset, i == scanSelectedIdx);
  }
}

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
        if (existing == s) { exists = true; break; }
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

void drawSoundVolumeBar() {
  tft.fillRect(6, 118, 116, 16, BG_NAVY);
  tft.drawRect(6, 118, 116, 16, BORDER_NAVY);
  for (int lv = 1; lv <= 10; lv++) {
    uint16_t barCol = (lv <= soundVolume) ? GREEN : PANEL_NAVY;
    tft.fillRect(9 + (lv - 1) * 11, 121, 9, 10, barCol);
  }
}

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
// [18. TIỆN ÍCH CHUNG CHO 4 TỰA GAME]
// =========================================================================
float tocDoGame(int lv) {
  return 0.5f + (constrain(lv, 1, MAX_LEVEL) - 1) * 0.25f;
}

uint16_t levelColor(int lv) {
  const uint16_t palette[10] = {
    GREEN, CYAN, YELLOW, ORANGE, MAGENTA,
    BLUE, CORAL, WHITE, 0x07F5, 0xFE60
  };
  return palette[(constrain(lv, 1, MAX_LEVEL) - 1) % 10];
}

int gameSlot(State s) {
  switch (s) {
    case SNAKE: return 0;
    case TETRIS: return 1;
    case PACMAN: return 2;
    default: return 3;
  }
}

const char* keyFor(State s) {
  switch (s) {
    case SNAKE: return "snake";
    case TETRIS: return "tetris";
    case PACMAN: return "pacman";
    default: return "breakout";
  }
}

void drawLevelDecor(int lv) {
  gameDraw().drawRect(2, 2, 124, 156, levelColor(lv));
}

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

void scoreDraw() {
  gameDraw().fillRect(80, 5, 43, 12, BG_NAVY);
  gameDraw().setTextSize(1);
  gameDraw().setTextColor(YELLOW, BG_NAVY);
  gameDraw().setCursor(83, 8);
  gameDraw().print("S:");
  gameDraw().print(score);
}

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

void saveResult() {
  stopBgm();
  int slot = gameSlot(lastGame);
  newRecord = score > best[slot];
  if (newRecord) {
    best[slot] = score;
    prefs.begin("minigame", false);
    prefs.putInt(keyFor(lastGame), score);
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

void endGame() {
  lastGame = state;
  saveResult();
  if (gameWon) playWinSfx();
  else playGameOverSfx();
}

void gameOver() { gameWon = false; endGame(); }
void winGame() { gameWon = true; endGame(); }

// =========================================================================
// [19. GAME 1: SNAKE (2 NGƯỜI CHƠI)]
// =========================================================================
constexpr int SC = 8, SX = 4, SY = 28;
uint32_t snakeTick = 0;
int snakeDelay = 155;

void snakeCell(int x, int y, uint16_t c) {
  gameDraw().fillRect(SX + x * SC, SY + y * SC, SC - 1, SC - 1, c);
}

bool snakeAnyHas(int x, int y) {
  for (int p = 0; p < 2; p++) {
    if (!snakes[p].active || !snakes[p].alive) continue;
    for (int i = 0; i < snakes[p].len; i++) {
      if (snakes[p].x[i] == x && snakes[p].y[i] == y) return true;
    }
  }
  return false;
}

void foodSpawn() {
  for (int n = 0; n < 250; n++) {
    int x = random(SN), y = random(SN);
    if (!snakeAnyHas(x, y)) {
      fx = x; fy = y;
      snakeCell(fx, fy, CORAL);
      return;
    }
  }
}

void startSnake() {
  state = SNAKE;
  bgmNoteIdx = 0;
  score = 0;
  snakeDelay = (int)(165.0f / tocDoGame(level[0]));

  const uint16_t pCols[2] = {COLOR_SNAKE, COLOR_TETRIS};
  for (int p = 0; p < 2; p++) {
    snakes[p].color = pCols[p];
    bool isOnline = (p == 0) || (webLastSeen[1] > 0 && millis() - webLastSeen[1] < 15000);
    snakes[p].active = isOnline;
    snakes[p].alive = isOnline;
    snakes[p].len = 3;
    snakes[p].dx = (p == 0) ? 1 : -1;
    snakes[p].dy = 0;
    int sy0 = (p == 0) ? 4 : 10;
    int sx0 = (p == 0) ? 4 : 10;
    for (int i = 0; i < 3; i++) {
      snakes[p].x[i] = sx0 - i * snakes[p].dx;
      snakes[p].y[i] = sy0;
    }
  }

  gameDraw().fillScreen(BG_NAVY);
  header("SNAKE", COLOR_SNAKE);
  drawLevelDecor(level[0]);
  gameDraw().drawRect(SX - 1, SY - 1, SN * SC + 1, SN * SC + 1, levelColor(level[0]));

  for (int p = 0; p < 2; p++) {
    if (!snakes[p].active) continue;
    for (int i = 0; i < snakes[p].len; i++) {
      snakeCell(snakes[p].x[i], snakes[p].y[i], i == 0 ? WHITE : snakes[p].color);
    }
  }
  foodSpawn();
  snakeTick = millis();
}

void runSnake() {
  if (longPress) { saveLevels(); drawMenu(); return; }

  for (int p = 0; p < 2; p++) {
    if (!snakes[p].active || !snakes[p].alive) continue;
    int ix = (p == 0) ? joyX : webJoyX[1];
    int iy = (p == 0) ? joyY : webJoyY[1];

    if (ix < 0 && snakes[p].dx != 1) { snakes[p].dx = -1; snakes[p].dy = 0; }
    else if (ix > 0 && snakes[p].dx != -1) { snakes[p].dx = 1; snakes[p].dy = 0; }
    else if (iy < 0 && snakes[p].dy != 1) { snakes[p].dx = 0; snakes[p].dy = -1; }
    else if (iy > 0 && snakes[p].dy != -1) { snakes[p].dx = 0; snakes[p].dy = 1; }
  }

  uint32_t now = millis();
  if (now - snakeTick < (uint32_t)snakeDelay) return;
  snakeTick = now;

  int aliveCount = 0;
  bool anyAte = false;

  for (int p = 0; p < 2; p++) {
    if (!snakes[p].active || !snakes[p].alive) continue;

    int nx = snakes[p].x[0] + snakes[p].dx;
    int ny = snakes[p].y[0] + snakes[p].dy;

    bool hitWall = (nx < 0 || nx >= SN || ny < 0 || ny >= SN);
    bool willEat = (!hitWall && nx == fx && ny == fy);

    bool hitSnake = false;
    for (int q = 0; q < 2 && !hitSnake; q++) {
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
      if (snakes[p].len < SMAX) snakes[p].len++;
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
  if (aliveCount == 0) { gameOver(); return; }
}

// =========================================================================
// [20. GAME 2: TETRIS]
// =========================================================================
constexpr int TC = 10, TR = 16, TETRIS_CELL = 8, TETRIS_X0 = 24, TETRIS_Y0 = 25;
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
int piece = 0, rot = 0, px = 3, py = 0;
uint32_t tetrisTick = 0;

bool blockAt(int p, int r, int x, int y) {
  uint16_t b = shapes[p][r & 3];
  int bit = 15 - (y * 4 + x);
  return (b >> bit) & 1;
}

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

void drawTCell(int x, int y, uint16_t c) {
  int sx0 = TETRIS_X0 + x * TETRIS_CELL, sy0 = TETRIS_Y0 + y * TETRIS_CELL;
  gameDraw().fillRect(sx0, sy0, TETRIS_CELL - 1, TETRIS_CELL - 1, c);
}

void drawTetrisBoard() {
  for (int y = 0; y < TR; y++)
    for (int x = 0; x < TC; x++)
      drawTCell(x, y, board[y][x] ? pieceColor[board[y][x] - 1] : BG_NAVY);
}

void drawPieceAt(int x, int y, uint16_t c, int p, int r) {
  for (int by = 0; by < 4; by++)
    for (int bx = 0; bx < 4; bx++)
      if (blockAt(p, r, bx, by) && y + by >= 0) drawTCell(x + bx, y + by, c);
}

void spawnPiece() {
  piece = random(7); rot = 0; px = 3; py = 0;
  if (collide(px, py, 0)) { gameOver(); return; }
}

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
    for (int x = 0; x < TC; x++) if (!board[y][x]) { full = false; break; }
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

void runTetris() {
  if (longPress) { saveLevels(); drawMenu(); return; }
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
    else { lockPiece(); return; }
  }
  if (ox != px || oy != py || orot != rot) {
    drawPieceAt(ox, oy, BG_NAVY, piece, orot);
    drawPieceAt(px, py, pieceColor[piece], piece, rot);
  }
}

// =========================================================================
// [21. GAME 3: PAC-MAN]
// =========================================================================
constexpr int PC = 15, PR = 14, PAC_CELL = 8, PAC_X0 = 4, PAC_Y0 = 29;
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
char maze[PR][PC + 1];
int pacX = 1, pacY = 1, ghostX = 13, ghostY = 12;
uint32_t pacTick = 0, ghostTick = 0;
int pendingPacX = 0, pendingPacY = 0;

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

void drawPac() {
  int xx = PAC_X0 + pacX * PAC_CELL, yy = PAC_Y0 + pacY * PAC_CELL;
  gameDraw().fillCircle(xx + 4, yy + 4, 3, COLOR_PACMAN);
  gameDraw().fillCircle(xx + 5, yy + 2, 1, BG_NAVY);
}

void drawGhost() {
  int xx = PAC_X0 + ghostX * PAC_CELL, yy = PAC_Y0 + ghostY * PAC_CELL;
  gameDraw().fillCircle(xx + 4, yy + 4, 3, CORAL);
  gameDraw().fillCircle(xx + 3, yy + 3, 1, WHITE);
  gameDraw().fillCircle(xx + 6, yy + 3, 1, WHITE);
}

bool oTrong(int x, int y) {
  return x >= 0 && x < PC && y >= 0 && y < PR && maze[y][x] != '#';
}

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

void startPacman() {
  state = PACMAN;
  bgmNoteIdx = 0;
  score = 0;
  memcpy(maze, mazeSeed, sizeof(mazeSeed));
  pacX = 1; pacY = 1; ghostX = 13; ghostY = 12;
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

void runPacman() {
  if (longPress) { saveLevels(); drawMenu(); return; }
  uint32_t now = millis();
  float tocDo = tocDoGame(level[2]);
  uint32_t khoangCachBuoc = max((uint32_t)18, (uint32_t)(125.0f / tocDo));

  if (joyX || joyY) { pendingPacX = joyX; pendingPacY = joyY; }
  if ((pendingPacX || pendingPacY) && now - pacTick >= khoangCachBuoc) {
    pacTick = now;
    int dx = pendingPacX;
    int dy = pendingPacX ? 0 : pendingPacY;
    pendingPacX = pendingPacY = 0;
    int nx = pacX + dx, ny = pacY + dy;
    if (oTrong(nx, ny)) {
      drawMazeCell(pacX, pacY);
      pacX = nx; pacY = ny;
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
  if (pacX == ghostX && pacY == ghostY) { gameOver(); return; }

  bool conCham = false;
  for (int y = 0; y < PR && !conCham; y++)
    for (int x = 0; x < PC; x++)
      if (maze[y][x] == '.') { conCham = true; break; }
  if (!conCham) winGame();
}

// =========================================================================
// [22. GAME 4: BREAKOUT & KHỞI TẠO / VÒNG LẶP CHÍNH]
// =========================================================================
constexpr int BRICK_ROWS = 5, BC = 8, BW = 14, BH = 6, BX0 = 3, BY0 = 25, PADY = 145, PADW = 30;
bool bricks[BRICK_ROWS][BC];
int paddle = 49, oldPaddle = 49;
float ballx = 64, bally = 120, bvx = 1.5f, bvy = -2.0f;
int oldBallX = 64, oldBallY = 120;
uint32_t breakTick = 0;
int pendingPaddle = 0;

uint16_t brickCol(int r) {
  const uint16_t c[] = {MAGENTA, ORANGE, YELLOW, GREEN, CYAN};
  return c[r];
}

void drawBrick(int r, int c) {
  int x = BX0 + c * 15, y = BY0 + r * 7;
  gameDraw().fillRect(x, y, BW, BH, bricks[r][c] ? brickCol(r) : BG_NAVY);
}

void startBreakout() {
  state = BREAKOUT;
  bgmNoteIdx = 0;
  score = 0;
  paddle = oldPaddle = 49;
  ballx = 64; bally = 120;
  float k = tocDoGame(level[3]);
  bvx = 1.5f * k; bvy = -2.0f * k;
  for (int r = 0; r < BRICK_ROWS; r++)
    for (int c = 0; c < BC; c++)
      bricks[r][c] = ((r + c + level[3]) % (1 + (level[3] % 3)) != 0) || (r == 0);
  oldBallX = 64; oldBallY = 120;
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

void runBreakout() {
  if (longPress) { saveLevels(); drawMenu(); return; }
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

  if (ballx < 4) { ballx = 4; bvx = fabsf(bvx); }
  if (ballx > 122) { ballx = 122; bvx = -fabsf(bvx); }
  if (bally < 22) { bally = 22; bvy = fabsf(bvy); }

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
  if (!remain) { winGame(); return; }
  if (bally > H) { gameOver(); return; }

  gameDraw().fillRoundRect(paddle, PADY, PADW, 5, 2, CYAN);
  gameDraw().fillCircle((int)ballx, (int)bally, 2, YELLOW);
  oldPaddle = paddle; oldBallX = (int)ballx; oldBallY = (int)bally;
}

void startGame(int idx) {
  resetFrameClock();
  switch (idx) {
    case 0: startSnake(); break;
    case 1: startTetris(); break;
    case 2: startPacman(); break;
    default: startBreakout(); break;
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println("ESP32 CONSOLE V8 ADC");
  initLaser();
  hwControl.begin();
  initSound();

  SPI.begin(TFT_SCLK_PIN, -1, TFT_MOSI_PIN, TFT_CS_PIN);
  tft.initR(INITR_BLACKTAB);
  tft.setRotation(0);
  tft.setSPISpeed(SPI_CLOCK);
  u8g2.begin(tft);
  gameCanvas = new GFXcanvas16(W, H);
  if (!gameCanvas->getBuffer()) { delete gameCanvas; gameCanvas = nullptr; Serial.println("Canvas allocation failed; direct drawing fallback"); }

  randomSeed((uint32_t)hwControl.readRawX() ^ micros());
  loadSettings();
  turnOffAllWifi();

  drawMenu();
  playWinSfx();
}

void loop() {
  updateGlobalLaser(hwControl.pollLaserButton());

  if (webServerRunning) {
    server.handleClient();
  }

  if (state == POWERPOINT) {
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
      menuIndex = (menuIndex + (joyY > 0 ? 1 : 5)) % 6;
      drawMenuRow(old, false);
      drawMenuRow(menuIndex, true);
    }
    if (shortPress) {
      playClickSfx();
      if (menuIndex < 4) startGame(menuIndex);
      else if (menuIndex == 4) startPowerPoint();
      else if (menuIndex == 5) { settingIndex = 0; drawSettingMenu(); }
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
      case SNAKE: runSnake(); break;
      case TETRIS: runTetris(); break;
      case PACMAN: runPacman(); break;
      case BREAKOUT: runBreakout(); break;
      default: break;
    }
    if (isGame()) {
      uint32_t cost = micros() - updateStart;
      logicSum += cost; logicSamples++; logicMax = max(logicMax, cost);
    }
  }
  if (isGame()) { renderGame(); updateFPS(); }

  yield();
}

