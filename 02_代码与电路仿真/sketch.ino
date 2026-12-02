/*
 * PetCollar Wokwi 仿真版（无外部库）
 * ESP32 + 双 NTC 温度 + LCD2004 + 蜂鸣器 + 按键 + 电位器
 * 虚拟 GPS：代码生成 NMEA，自己解析 RMC
 *
 * 这样不依赖 TinyGPSPlus / DHTesp / DallasTemperature / Adafruit，
 * Wokwi 的 Library Manager 不可用时也能直接编译运行。
 *
 * 手机看板：ESP32 通过 WiFi 主动 POST JSON 到 ntfy.envs.net，
 * 手机浏览器订阅同一 topic，显示地图/围栏/体温/电量/告警。
 *
 * 按键：O=外出+100m, I=回家, M=静音60s, S=SOS
 * 交互：点两个 NTC 调“体表/环境”温度；拖电位器调电池电压
 */

#include <Arduino.h>
#include <WiFi.h>
#include <math.h>

// ---------------- 云端上报（Wokwi 出站 HTTP → ntfy.envs.net，无外部库） ----------------
#define ENABLE_CLOUD 1
const char* WIFI_SSID = "Wokwi-GUEST";
const char* WIFI_PASS = "";
const char* NTFY_HOST = "ntfy.envs.net";
const char* NTFY_TOPIC = "petcollar-demo-chongwuxiangquan";

// ---------------- 引脚 ----------------
const int PIN_BODY_NTC = 34;  // 体表温度 NTC OUT
const int PIN_AMB_NTC  = 35;  // 环境温度 NTC OUT
const int PIN_BAT      = 39;  // 电位器模拟电池（VN）
const int PIN_BUZZER   = 25;
const int PIN_LED      = 2;

const int PIN_BTN_OUT  = 32;
const int PIN_BTN_IN   = 33;
const int PIN_BTN_MUTE = 26;
const int PIN_BTN_SOS  = 27;

const int LCD_RS = 13;
const int LCD_E  = 12;
const int LCD_D4 = 14;
const int LCD_D5 = 18;
const int LCD_D6 = 19;
const int LCD_D7 = 23;

const int BUZZER_CHANNEL = 0;

// ---------------- 围栏/阈值 ----------------
const double HOME_LAT = 39.908600;
const double HOME_LON = 116.397500;
const float FENCE_R = 100.0f;
const float FENCE_HYST = 10.0f;
const float BODY_HIGH = 39.5f;
const float BODY_CLEAR = 39.0f;
const float AMB_HIGH = 32.0f;
const float BATT_LOW = 3.40f;
const float BATT_CLEAR = 3.55f;

enum AlertType {
  ALERT_NONE = 0,
  ALERT_HEAT,
  ALERT_BATT,
  ALERT_FENCE,
  ALERT_TEMP,
  ALERT_SOS
};

// ---------------- 状态 ----------------
double petLat = HOME_LAT;
double petLon = HOME_LON;
double gpsLat = HOME_LAT;
double gpsLon = HOME_LON;
bool gpsValid = false;

float distanceM = 0.0f;
float bodyC = 38.6f;
float ambC = 26.0f;
float vbat = 4.0f;

bool bodyHigh = false;
bool outside = false;
bool lowBatt = false;
bool sosActive = false;
unsigned long muteUntil = 0;

WiFiClient httpClient;
bool cloudOk = false;
unsigned long lastWifiTry = 0;
unsigned long lastPublish = 0;
unsigned long cloudBackoffUntil = 0;

unsigned long lastGps = 0;
unsigned long lastNmeaPrint = 0;
unsigned long lastNtc = 0;
unsigned long lastBatt = 0;
unsigned long lastDisplay = 0;
unsigned long lastPrint = 0;

unsigned long lastBtnOut = 0;
unsigned long lastBtnIn = 0;
unsigned long lastBtnMute = 0;
unsigned long lastBtnSos = 0;

// ---------------- 蜂鸣器 ----------------
void buzzerOn() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, 2700);
#else
  ledcWriteTone(BUZZER_CHANNEL, 2700);
#endif
}

void buzzerOff() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(PIN_BUZZER, 0);
#else
  ledcWrite(BUZZER_CHANNEL, 0);
#endif
}

void setupBuzzer() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_BUZZER, 2700, 8);
#else
  ledcSetup(BUZZER_CHANNEL, 2700, 8);
  ledcAttachPin(PIN_BUZZER, BUZZER_CHANNEL);
#endif
  buzzerOff();
}

// ---------------- HD44780 LCD2004（4-bit，无库） ----------------
void lcdWrite4(uint8_t nibble) {
  digitalWrite(LCD_D4, (nibble & 0x01) ? HIGH : LOW);
  digitalWrite(LCD_D5, (nibble & 0x02) ? HIGH : LOW);
  digitalWrite(LCD_D6, (nibble & 0x04) ? HIGH : LOW);
  digitalWrite(LCD_D7, (nibble & 0x08) ? HIGH : LOW);
  digitalWrite(LCD_E, HIGH);
  delayMicroseconds(2);
  digitalWrite(LCD_E, LOW);
  delayMicroseconds(50);
}

void lcdSend(uint8_t value, bool isData) {
  digitalWrite(LCD_RS, isData ? HIGH : LOW);
  lcdWrite4(value >> 4);
  lcdWrite4(value & 0x0F);
  delayMicroseconds(50);
}

void lcdCommand(uint8_t cmd) { lcdSend(cmd, false); }
void lcdData(uint8_t data) { lcdSend(data, true); }

void lcdInit() {
  pinMode(LCD_RS, OUTPUT);
  pinMode(LCD_E, OUTPUT);
  pinMode(LCD_D4, OUTPUT);
  pinMode(LCD_D5, OUTPUT);
  pinMode(LCD_D6, OUTPUT);
  pinMode(LCD_D7, OUTPUT);
  digitalWrite(LCD_E, LOW);

  delay(50);
  lcdWrite4(0x03); delay(5);
  lcdWrite4(0x03); delay(1);
  lcdWrite4(0x03); delay(1);
  lcdWrite4(0x02); delay(1);  // 4-bit mode

  lcdCommand(0x28); delay(1);  // 4-bit, 2-line, 5x8
  lcdCommand(0x0C); delay(1);  // display on, cursor off
  lcdCommand(0x06); delay(1);  // entry mode
  lcdCommand(0x01); delay(2);  // clear
}

void lcdClear() {
  lcdCommand(0x01);
  delay(2);
}

void lcdSetCursor(uint8_t col, uint8_t row) {
  static const uint8_t offsets[4] = {0x00, 0x40, 0x14, 0x54};
  lcdCommand(0x80 | (offsets[row & 0x03] + col));
}

void lcdPrint(const char *s) {
  while (*s) lcdData((uint8_t)*s++);
}

// ---------------- 温度：NTC ----------------
float readNTC(int pin) {
  int raw = analogRead(pin);
  if (raw < 1) raw = 1;
  if (raw > 4094) raw = 4094;

  // Wokwi NTC 模块：NTC 接地，10k 上拉到 VCC，Beta=3950
  float r = (float)raw / (4095.0f - (float)raw);
  float kelvin = 1.0f / (log(r) / 3950.0f + 1.0f / 298.15f);
  return kelvin - 273.15f;
}

void updateTemperatures() {
  if (millis() - lastNtc < 1000) return;
  lastNtc = millis();

  float b = readNTC(PIN_BODY_NTC);
  float a = readNTC(PIN_AMB_NTC);
  if (b > 20.0f && b < 50.0f) bodyC = b;
  if (a > -10.0f && a < 60.0f) ambC = a;

  if (bodyC >= BODY_HIGH) bodyHigh = true;
  else if (bodyC <= BODY_CLEAR) bodyHigh = false;
}

// ---------------- 电池：电位器 ----------------
void updateBattery() {
  if (millis() - lastBatt < 500) return;
  lastBatt = millis();

  int raw = analogRead(PIN_BAT);
  vbat = 3.2f + (raw / 4095.0f) * 1.0f;

  if (vbat < BATT_LOW) lowBatt = true;
  else if (vbat > BATT_CLEAR) lowBatt = false;
}

// ---------------- 虚拟 GPS / NMEA ----------------
String nmeaCoord(double value, bool isLat) {
  char hemi = isLat ? (value >= 0 ? 'N' : 'S') : (value >= 0 ? 'E' : 'W');
  value = fabs(value);
  int deg = (int)value;
  double minutes = (value - deg) * 60.0;
  char buf[24];
  snprintf(buf, sizeof(buf), "%02d%07.4f,%c", deg, minutes, hemi);
  return String(buf);
}

String nmeaWithChecksum(const String &s) {
  uint8_t cs = 0;
  for (unsigned int i = 1; i < s.length(); i++) cs ^= (uint8_t)s[i];
  char buf[5];
  snprintf(buf, sizeof(buf), "*%02X", cs);
  return s + buf;
}

String makeRMC() {
  String s = "$GPRMC,120000.00,A,";
  s += nmeaCoord(petLat, true);
  s += ",";
  s += nmeaCoord(petLon, false);
  s += ",0.0,0.0,120126,,,A";
  return nmeaWithChecksum(s);
}

double nmeaToDeg(const String &v, const String &hemi, bool isLat) {
  if (v.length() < 4) return NAN;
  int digits = isLat ? 2 : 3;
  double deg = v.substring(0, digits).toDouble();
  double minutes = v.substring(digits).toDouble();
  double dec = deg + minutes / 60.0;
  if (hemi == "S" || hemi == "W") dec = -dec;
  return dec;
}

bool parseRMC(const String &s) {
  String f[12];
  int start = 0;
  for (int i = 0; i < 12; i++) {
    int p = s.indexOf(',', start);
    if (p < 0) {
      f[i] = s.substring(start);
      break;
    }
    f[i] = s.substring(start, p);
    start = p + 1;
  }

  if (f[0] != "$GPRMC" || f[2] != "A") return false;

  double lat = nmeaToDeg(f[3], f[4], true);
  double lon = nmeaToDeg(f[5], f[6], false);
  if (isnan(lat) || isnan(lon)) return false;

  gpsLat = lat;
  gpsLon = lon;
  gpsValid = true;
  return true;
}

void updateGps() {
  if (millis() - lastGps < 1000) return;
  lastGps = millis();

  String rmc = makeRMC();
  parseRMC(rmc);

  if (millis() - lastNmeaPrint > 5000) {
    lastNmeaPrint = millis();
    Serial.print("NMEA ");
    Serial.println(rmc);
  }
}

// ---------------- 围栏 ----------------
double distanceMeters(double lat1, double lon1, double lat2, double lon2);

void updateFence() {
  if (!gpsValid) return;

  distanceM = (float)distanceMeters(gpsLat, gpsLon, HOME_LAT, HOME_LON);

  if (!outside && distanceM > FENCE_R + FENCE_HYST) outside = true;
  else if (outside && distanceM < FENCE_R - FENCE_HYST) outside = false;
}

// 球面距离（Haversine），不依赖外部库
double distanceMeters(double lat1, double lon1, double lat2, double lon2) {
  const double R = 6371000.0;
  double p1 = lat1 * PI / 180.0;
  double p2 = lat2 * PI / 180.0;
  double dp = (lat2 - lat1) * PI / 180.0;
  double dl = (lon2 - lon1) * PI / 180.0;
  double a = sin(dp / 2) * sin(dp / 2) +
             cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
  return 2 * R * asin(sqrt(a));
}

// ---------------- 告警 ----------------
AlertType pickAlert() {
  if (sosActive) return ALERT_SOS;
  if (bodyHigh) return ALERT_TEMP;
  if (outside) return ALERT_FENCE;
  if (lowBatt) return ALERT_BATT;
  if (ambC >= AMB_HIGH) return ALERT_HEAT;
  return ALERT_NONE;
}

const char *alertName(AlertType a) {
  switch (a) {
    case ALERT_HEAT:  return "HEAT";
    case ALERT_BATT:  return "BATT";
    case ALERT_FENCE: return "FENCE";
    case ALERT_TEMP:  return "TEMP";
    case ALERT_SOS:   return "SOS";
    default:          return "OK";
  }
}

// ---------------- 云端上报：HTTP POST 到 ntfy.envs.net ----------------
bool httpPublish(const char *payload) {
  httpClient.stop();
  httpClient.setTimeout(5000);
  if (!httpClient.connect(NTFY_HOST, 80)) return false;

  String body(payload);
  httpClient.print("POST /");
  httpClient.print(NTFY_TOPIC);
  httpClient.print(" HTTP/1.1\r\nHost: ");
  httpClient.print(NTFY_HOST);
  httpClient.print("\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: ");
  httpClient.print(body.length());
  httpClient.print("\r\nConnection: close\r\n\r\n");
  httpClient.print(body);

  unsigned long t = millis();
  while (!httpClient.available() && millis() - t < 5000) delay(10);
  bool ok = false;
  if (httpClient.available()) {
    String line = httpClient.readStringUntil('\n');
    Serial.print("[HTTP] ");
    Serial.println(line);
    if (line.indexOf("429") >= 0) {
      cloudBackoffUntil = millis() + 30000;
      Serial.println("[HTTP] 429 backoff 30s");
    }
    ok = line.indexOf("200") >= 0 || line.indexOf("202") >= 0;
  }
  httpClient.stop();
  return ok;
}

void publishTelemetry(AlertType alert) {
  char payload[260];
  snprintf(payload, sizeof(payload),
           "{\"lat\":%.6f,\"lon\":%.6f,\"homeLat\":%.6f,\"homeLon\":%.6f,"
           "\"dist\":%.0f,\"body\":%.1f,\"amb\":%.1f,\"batt\":%.2f,"
           "\"alert\":\"%s\",\"sos\":%s,\"muted\":%s}",
           gpsValid ? gpsLat : petLat,
           gpsValid ? gpsLon : petLon,
           HOME_LAT, HOME_LON, distanceM, bodyC, ambC, vbat,
           alertName(alert),
           sosActive ? "true" : "false",
           (millis() < muteUntil) ? "true" : "false");

  cloudOk = httpPublish(payload);
  if (cloudOk) {
    Serial.print("[CLOUD] ");
    Serial.println(payload);
  }
}

void setupCloud() {
#if ENABLE_CLOUD
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS, 6);
  Serial.print("[WiFi] connecting Wokwi-GUEST");

  unsigned long t = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t < 10000) {
    delay(100);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("[WiFi] OK ");
    Serial.println(WiFi.localIP());
    lastWifiTry = millis();
    lastPublish = 0;
  } else {
    Serial.println("[WiFi] failed, local-only mode");
  }
#endif
}

void updateCloud(AlertType alert) {
#if ENABLE_CLOUD
  if (WiFi.status() != WL_CONNECTED) {
    cloudOk = false;
    if (millis() - lastWifiTry > 10000) {
      lastWifiTry = millis();
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASS, 6);
    }
    return;
  }

  if (millis() < cloudBackoffUntil) return;

  // ntfy 公共实例有速率限制；8 秒一次足够演示，也避免 429
  if (millis() - lastPublish > 8000) {
    lastPublish = millis();
    publishTelemetry(alert);
  }
#endif
}

void updateBuzzer(AlertType alert) {
  static AlertType lastAlert = ALERT_NONE;
  static bool on = false;
  static unsigned long lastToggle = 0;

  if (alert != lastAlert) {
    lastAlert = alert;
    on = false;
    buzzerOff();
    lastToggle = millis();
  }

  if (alert == ALERT_NONE || alert == ALERT_HEAT || millis() < muteUntil) {
    if (on) {
      on = false;
      buzzerOff();
    }
    return;
  }

  if (alert == ALERT_SOS) {
    if (!on) {
      on = true;
      buzzerOn();
    }
    return;
  }

  unsigned long onMs = 200, offMs = 800;
  if (alert == ALERT_TEMP) {
    onMs = 150;
    offMs = 150;
  } else if (alert == ALERT_BATT) {
    onMs = 100;
    offMs = 3000;
  }

  if (millis() - lastToggle >= (on ? onMs : offMs)) {
    lastToggle = millis();
    on = !on;
    if (on) buzzerOn();
    else buzzerOff();
  }
}

// ---------------- 按键 ----------------
void handleButtons() {
  if (digitalRead(PIN_BTN_OUT) == LOW && millis() - lastBtnOut > 300) {
    lastBtnOut = millis();
    petLat += 0.0009;
    if (petLat > 40.0) petLat = 40.0;
    Serial.println("[BTN] OUT +100m");
  }

  if (digitalRead(PIN_BTN_IN) == LOW && millis() - lastBtnIn > 300) {
    lastBtnIn = millis();
    petLat = HOME_LAT;
    petLon = HOME_LON;
    outside = false;
    sosActive = false;
    muteUntil = 0;
    buzzerOff();
    Serial.println("[BTN] HOME");
  }

  if (digitalRead(PIN_BTN_MUTE) == LOW && millis() - lastBtnMute > 300) {
    lastBtnMute = millis();
    muteUntil = millis() + 60000;
    buzzerOff();
    Serial.println("[BTN] MUTE 60s");
  }

  if (digitalRead(PIN_BTN_SOS) == LOW && millis() - lastBtnSos > 300) {
    lastBtnSos = millis();
    sosActive = !sosActive;
    if (sosActive) {
      muteUntil = 0;
      Serial.println("[BTN] SOS ON");
    } else {
      buzzerOff();
      Serial.println("[BTN] SOS OFF");
    }
  }
}

// ---------------- 显示 ----------------
void updateDisplay(AlertType alert) {
  if (millis() - lastDisplay < 500) return;
  lastDisplay = millis();

  char line[21];
  const char *status = (millis() < muteUntil) ? "MUTE" : alertName(alert);

  lcdSetCursor(0, 0);
  lcdPrint("PET COLLAR  WOKWI ");

  lcdSetCursor(0, 1);
  snprintf(line, sizeof(line), "POS %.4f,%.4f", gpsValid ? gpsLat : petLat,
           gpsValid ? gpsLon : petLon);
  lcdPrint(line);

  lcdSetCursor(0, 2);
  snprintf(line, sizeof(line), "D %.0fm BODY %.1fC", distanceM, bodyC);
  lcdPrint(line);

  lcdSetCursor(0, 3);
  snprintf(line, sizeof(line), "A%.0fC B%.1fV %s", ambC, vbat, status);
  lcdPrint("                    ");  // 清行
  lcdSetCursor(0, 3);
  lcdPrint(line);
}

void updateLed(AlertType alert) {
  bool on = (alert != ALERT_NONE);
  if (millis() < muteUntil) on = false;
  digitalWrite(PIN_LED, on ? HIGH : LOW);
}

// ---------------- 串口 ----------------
void printStatus(AlertType alert) {
  if (millis() - lastPrint < 2000) return;
  lastPrint = millis();

  Serial.printf("POS=%.6f,%.6f D=%.0fm BODY=%.1fC AMB=%.1fC BAT=%.2fV ALERT=%s%s\n",
                gpsValid ? gpsLat : petLat,
                gpsValid ? gpsLon : petLon,
                distanceM, bodyC, ambC, vbat,
                alertName(alert),
                (millis() < muteUntil) ? " MUTED" : "");
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== PetCollar Wokwi (no external libs) ===");
  Serial.println("O=OUT+100m I=HOME M=MUTE S=SOS");
  Serial.println("Click NTC sensors to change body/ambient temperature; pot = battery");

  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_BTN_OUT, INPUT_PULLUP);
  pinMode(PIN_BTN_IN, INPUT_PULLUP);
  pinMode(PIN_BTN_MUTE, INPUT_PULLUP);
  pinMode(PIN_BTN_SOS, INPUT_PULLUP);
  pinMode(PIN_BAT, INPUT);

  analogReadResolution(12);

  setupBuzzer();

  lcdInit();
  lcdClear();
  lcdSetCursor(0, 0);
  lcdPrint("PET COLLAR  WOKWI");

  // 上电自检
  buzzerOn();
  delay(120);
  buzzerOff();

  setupCloud();
}

void loop() {
  handleButtons();
  updateGps();
  updateTemperatures();
  updateBattery();
  updateFence();

  AlertType alert = pickAlert();
  updateBuzzer(alert);
  updateLed(alert);
  updateDisplay(alert);
  updateCloud(alert);
  printStatus(alert);
}
