// FIRMWARE ESP32-C3 — cầu nối USB Serial ↔ ESP-NOW cho Presenter.
// Giữ kênh Wi-Fi, magic, checksum và tốc độ Serial khớp với S3/Python.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include "mbedtls/base64.h"

// Địa chỉ Broadcast (hoặc thay bằng MAC thực tế của ESP32-S3)
uint8_t s3PeerMac[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// Kênh ESP-NOW cố định, chiều dài tối đa payload.
#define WIFI_CHANNEL 1
#define MAX_PAYLOAD 180
#define LED_PIN 8  // LED onboard ESP32-C3 SuperMini (Active-LOW: LOW = Sáng, HIGH = Tắt)

// Struct gói dữ liệu C3 -> S3 (188 bytes)
typedef struct __attribute__((packed)) {
  uint16_t magic;      // 0x5A77
  uint8_t type;        // 2: Dashboard ASCII, 3: Ping
  uint16_t param1;     // Offset dashboard (luôn 0)
  uint16_t param2;     // Tổng độ dài dashboard
  uint8_t len;         // Số byte thực tế trong data[]
  uint8_t data[MAX_PAYLOAD];
}
DataPacket;

// Struct gói lệnh S3 -> C3 (4 bytes)
typedef struct __attribute__((packed)) {
  uint16_t magic;      // 0x5A78
  uint8_t cmd;         // 1: NEXT, 2: PREV, 3: PONG (S3 báo đang ở màn hình PPT)
  uint8_t checksum;
}
CmdPacket;

// Bộ đệm ghép dòng USB và giải mã Base64 (dashboard ngắn).
String serialLine = "";
uint8_t decodeBuf[64];
// Bộ đếm chẩn đoán: phân biệt nhận Serial từ PC và chuyển tiếp ESP-NOW sang S3.
volatile uint32_t dbgSerialLines = 0, dbgBase64OK = 0, dbgBase64Fail = 0;
volatile uint32_t dbgEspNowEnqueued = 0, dbgEspNowFailed = 0;
uint32_t dbgLastPrintMs = 0;

// Biến theo dõi trạng thái kết nối để điều khiển LED GPIO 8
volatile unsigned long lastPcActiveMs = 0;     // Lần cuối nhận dữ liệu/Ping từ Python PC
volatile unsigned long lastS3ActiveMs = 0;     // Lần cuối nhận lệnh/Pong từ tay cầm S3
volatile unsigned long lastTrafficFlashMs = 0; // Nháy LED khi có gói tin truyền/nhận

// Điều khiển LED active-low: LOW là sáng.
inline void setLed(bool on) {
  digitalWrite(LED_PIN, on ? LOW : HIGH);
}

// Hiển thị trạng thái kết nối PC/S3 bằng mẫu nháy LED.
void updateStatusLed() {
  unsigned long now = millis();
  bool pcConnected = (lastPcActiveMs > 0) && (now - lastPcActiveMs < 4000);
  bool s3Connected = (lastS3ActiveMs > 0) && (now - lastS3ActiveMs < 4500);

  // 1. Ưu tiên nháy nhanh 40ms khi đang truyền slide hoặc nhận lệnh bấm nút
  if (now - lastTrafficFlashMs < 40) {
// Điều khiển LED active-low: LOW là sáng.
    setLed((now / 20) % 2 == 0);
    return;
  }

  // 2. Cả PC và S3 đều kết nối thông suốt -> Sáng đứng ổn định
  if (pcConnected && s3Connected) {
// Điều khiển LED active-low: LOW là sáng.
    setLed(true);
    return;
  }

  // 3. Đã kết nối PC (Python đang chạy) nhưng S3 chưa vào chế độ PPT -> Chớp đôi mỗi 1.2s
  if (pcConnected && !s3Connected) {
    unsigned long phase = now % 1200;
    bool on = (phase < 90) || (phase >= 210 && phase < 300);
// Điều khiển LED active-low: LOW là sáng.
    setLed(on);
    return;
  }

  // 4. S3 đang mở PPT nhưng PC chưa chạy script Python -> Chớp 3 nhịp nhanh mỗi 1.5s
  if (!pcConnected && s3Connected) {
    unsigned long phase = now % 1500;
    bool on = (phase < 80) || (phase >= 180 && phase < 260) || (phase >= 360 && phase < 440);
// Điều khiển LED active-low: LOW là sáng.
    setLed(on);
    return;
  }

  // 5. Chế độ chờ (chưa kết nối cả PC lẫn S3) -> Chớp 1 nhịp ngắn mỗi 1.5s
  unsigned long phase = now % 1500;
// Điều khiển LED active-low: LOW là sáng.
  setLed(phase < 80);
}

// Kiểm tra gói lệnh từ S3 và chuyển NEXT/PREV qua USB.
void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
  if (len == sizeof(CmdPacket)) {
    CmdPacket pkt;
    memcpy(&pkt, incomingData, sizeof(CmdPacket));
    if (pkt.magic == 0x5A78 && pkt.checksum == (pkt.cmd ^ 0xAA)) {
      lastS3ActiveMs = millis();
      if (pkt.cmd == 1) {
        lastTrafficFlashMs = millis();
        Serial.println("CMD:NEXT");
      } else if (pkt.cmd == 2) {
        lastTrafficFlashMs = millis();
        Serial.println("CMD:PREV");
      }
      // pkt.cmd == 3 là gói PONG từ S3 gửi định kỳ để báo đang online
    }
  }
}

// Gửi độ dài thực của gói, thử lại lỗi hàng đợi tạm thời.
void sendPacketSafe(DataPacket &pkt) {
  // Chỉ gửi header và payload thực, không gửi phần đuôi 180 byte không dùng.
  // Thử lại lỗi hàng đợi đầy tạm thời; không thêm delay dài cho mỗi gói.
  const size_t wireLen = 8U + pkt.len;
  esp_err_t result = ESP_FAIL;
  for (uint8_t attempt = 0; attempt < 5; ++attempt) {
    result = esp_now_send(s3PeerMac, (const uint8_t*)&pkt, wireLen);
    if (result == ESP_OK) break;
    if (result != ESP_ERR_ESPNOW_NO_MEM && result != ESP_ERR_ESPNOW_INTERNAL) break;
    delay(1);
    yield();
  }
  if (result != ESP_OK) {
    ++dbgEspNowFailed;
    // Chờ ngắn khi gửi lỗi; bỏ gói sau số lần thử.
    delay(1);
  } else {
    ++dbgEspNowEnqueued;
    // Nghỉ ngắn để tránh tràn hàng đợi truyền ESP-NOW.
    delay(1);
    yield();
  }
}

// Phân tích HELLO?, P hoặc T:Base64 từ chương trình Python.
void processSerialLine(const String& line) {
  if (line.length() == 0) return;
  ++dbgSerialLines;

  // Bất kỳ dòng hợp lệ nào từ PC đều đánh dấu PC đang hoạt động
  lastPcActiveMs = millis();

  // Handshake tự nhận diện C3 trên máy tính, phản hồi qua USB/Serial;
  // Python dùng phản hồi này để xác định đúng thiết bị.
  if (line == "HELLO?") {
    Serial.println("BRIDGE:C3:ESP32PPT:1");
    return;
  }

  if (line == "P") {
    DataPacket pkt = {};
    pkt.magic = 0x5A77;
    pkt.type = 3;
// Gửi độ dài thực của gói, thử lại lỗi hàng đợi tạm thời.
    sendPacketSafe(pkt);
    return;
  }

  // Dashboard ASCII ngắn, mã hóa Base64 trên USB để không chứa newline.
  if (!line.startsWith("T:")) return;
  String b64 = line.substring(2);
  size_t outLen = 0;
  int ret = mbedtls_base64_decode(decodeBuf, sizeof(decodeBuf), &outLen,
                                  (const unsigned char*)b64.c_str(), b64.length());
  if (ret != 0 || outLen == 0 || outLen >= sizeof(decodeBuf)) {
    ++dbgBase64Fail;
    return;
  }
  ++dbgBase64OK;
  lastTrafficFlashMs = millis();
  DataPacket pkt = {};
  pkt.magic = 0x5A77;
  pkt.type = 2;
  pkt.param1 = 0; // Dashboard luôn nằm trong một gói.
  pkt.param2 = (uint16_t)outLen;
  pkt.len = (uint8_t)outLen;
  memcpy(pkt.data, decodeBuf, outLen);
// Gửi độ dài thực của gói, thử lại lỗi hàng đợi tạm thời.
  sendPacketSafe(pkt);
}

// Khởi tạo Serial 460800, LED và ESP-NOW kênh 1.
void setup() {
  pinMode(LED_PIN, OUTPUT);
// Điều khiển LED active-low: LOW là sáng.
  setLed(true); // Sáng nhẹ 150ms báo khởi động

  Serial.begin(460800);
  Serial.setRxBufferSize(8192); // Giữ bộ đệm USB đang hoạt động ổn định.
  serialLine.reserve(512);

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);

  if (esp_now_init() == ESP_OK) {
    esp_now_register_recv_cb(onDataRecv);

    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, s3PeerMac, 6);
    peerInfo.channel = WIFI_CHANNEL;
    peerInfo.encrypt = false;
    esp_now_add_peer(&peerInfo);
  }

  delay(150);
// Điều khiển LED active-low: LOW là sáng.
  setLed(false);
}

// Đọc từng dòng Serial, in thống kê và cập nhật LED.
void loop() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n') {
      serialLine.trim();
// Phân tích HELLO?, P hoặc T:Base64 từ chương trình Python.
      processSerialLine(serialLine);
      serialLine = "";
    } else if (c != '\r') {
      // Giới hạn dòng quá dài để tránh String tăng vô hạn.
      if (serialLine.length() < 500) serialLine += c;
      else serialLine = "";
    }
  }
  if (millis() - dbgLastPrintMs >= 2500) {
    dbgLastPrintMs = millis();
    Serial.printf("DBG:C3 lines=%lu b64ok=%lu b64err=%lu nowOK=%lu nowErr=%lu\n",
      (unsigned long)dbgSerialLines,
      (unsigned long)dbgBase64OK, (unsigned long)dbgBase64Fail,
      (unsigned long)dbgEspNowEnqueued, (unsigned long)dbgEspNowFailed);
  }
// Hiển thị trạng thái kết nối PC/S3 bằng mẫu nháy LED.
  updateStatusLed();
}
