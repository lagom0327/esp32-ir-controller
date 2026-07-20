#ifdef PANASONIC_WEB

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <IRremoteESP8266.h>
#include <ir_Panasonic.h>
#include <DHT.h>
#include <time.h>
#include "config.h"

const uint16_t kIrLedPin = 4;
const uint16_t kPirPin   = 13;

Preferences prefs;

WiFiClient   espClient;
PubSubClient mqttClient(espClient);

const panasonic_ac_remote_model_t AC_MODEL = kPanasonicDke;

IRPanasonicAc ac(kIrLedPin);
WebServer server(80);

const uint16_t kDhtPin = 14;
DHT dht(kDhtPin, DHT11);
float roomTemp     = 0;
float roomHumidity = 0;
unsigned long lastDhtRead = 0;
unsigned long lastDhtLog  = 0;

bool    acPower = false;
uint8_t acTemp  = 16;
uint8_t acMode  = kPanasonicAcCool;
uint8_t acFan    = 4;                       // 遙控器最強風實際數值
uint8_t acSwingV = kPanasonicAcSwingVHigh;  // 2 = 第2高；10點後改5

bool autoTempTriggered  = false;
bool auto830Triggered   = false;
bool autoSwingTriggered = false;

unsigned long lastMotionTime = 0;
const unsigned long kNoMotionOffMs  = 2UL * 3600 * 1000;  // 2 小時無人關機
unsigned long pirHighSince = 0;
const unsigned long kPirMinDurationMs = 3000;   // PIR 需持續 HIGH 3 秒才算有人

unsigned long lastWifiCheck = 0;
const unsigned long kWifiCheckMs = 30UL * 1000;  // 每 30 秒檢查 WiFi

// 國定假日（寫死，每年年底更新）
// ⚠️ 不含颱風假——颱風假需手動關閉電源或拔插頭
// ⚠️ 軍人節(0903)為特定節日，視公司規定決定是否加入
// ⚠️ 每年更新：查 https://data.gov.tw/dataset/123662
const char* HOLIDAYS[] = {
  "20260925",  // 中秋節 (五)
  "20260928",  // 教師節 (一)
  "20261009",  // 國慶補假 (五)
  "20261026",  // 光復節補假 (一)
  "20261225",  // 行憲紀念日 (五)
};
const int HOLIDAYS_COUNT = sizeof(HOLIDAYS) / sizeof(HOLIDAYS[0]);

bool isHoliday(struct tm* t) {
  char date[9];
  sprintf(date, "%04d%02d%02d", 1900 + t->tm_year, 1 + t->tm_mon, t->tm_mday);
  for (int i = 0; i < HOLIDAYS_COUNT; i++) {
    if (strcmp(date, HOLIDAYS[i]) == 0) return true;
  }
  return false;
}

// 所有 log 統一加時間前綴
String ts() {
  struct tm t;
  if (!getLocalTime(&t)) return "[--:--:--] ";
  char buf[12];
  sprintf(buf, "[%02d:%02d:%02d] ", t.tm_hour, t.tm_min, t.tm_sec);
  return String(buf);
}

void mqttReconnect() {
  if (mqttClient.connected()) return;
  if (!mqttClient.connect("ESP32_Panasonic")) return;
  mqttClient.publish(
    "homeassistant/sensor/panasonic_temp/config",
    "{\"name\":\"辦公室溫度\",\"unique_id\":\"panasonic_temp_01\","
    "\"state_topic\":\"panasonic/sensor/temp\",\"unit_of_measurement\":\"°C\","
    "\"device_class\":\"temperature\"}", true);
  mqttClient.publish(
    "homeassistant/sensor/panasonic_humidity/config",
    "{\"name\":\"辦公室濕度\",\"unique_id\":\"panasonic_humidity_01\","
    "\"state_topic\":\"panasonic/sensor/humidity\",\"unit_of_measurement\":\"%\","
    "\"device_class\":\"humidity\"}", true);
  mqttClient.publish(
    "homeassistant/sensor/panasonic_ac_log/config",
    "{\"name\":\"冷氣操作記錄\",\"unique_id\":\"panasonic_ac_log_01\","
    "\"state_topic\":\"panasonic/ac/log\"}", true);
  Serial.printf("%s[MQTT] 已連線，Discovery 已發送\n", ts().c_str());
}

void sendAC() {
  ac.setModel(AC_MODEL);
  ac.setPower(acPower);
  ac.setMode(acMode);
  ac.setTemp(acTemp);
  ac.setFan(acFan);
  ac.setSwingVertical(acSwingV);
  ac.setSwingHorizontal(kPanasonicAcSwingHMiddle);
  ac.send();
  Serial.printf("%s[IR] 送出 Power:%s Temp:%d Mode:%d Fan:%d\n",
    ts().c_str(), acPower ? "ON" : "OFF", acTemp, acMode, acFan);
  mqttReconnect();
  if (mqttClient.connected()) {
    char logBuf[48];
    snprintf(logBuf, sizeof(logBuf), "%s Power:%s Temp:%d",
      ts().c_str(), acPower ? "ON" : "OFF", acTemp);
    mqttClient.publish("panasonic/ac/log", logBuf, true);
  }
  prefs.begin("ac", false);
  prefs.putBool("power", acPower);
  prefs.end();
}

String modeLabel() {
  switch (acMode) {
    case kPanasonicAcCool: return "冷氣";
    case kPanasonicAcHeat: return "暖氣";
    case kPanasonicAcDry:  return "除濕";
    case kPanasonicAcFan:  return "送風";
    default:               return "自動";
  }
}

String currentTimeStr() {
  struct tm t;
  if (!getLocalTime(&t)) return "--:--";
  char buf[6];
  sprintf(buf, "%02d:%02d", t.tm_hour, t.tm_min);
  return String(buf);
}

void checkAutoAC() {
  if (roomTemp <= 0) return;
  struct tm t;
  if (!getLocalTime(&t)) return;

  int totalMin = t.tm_hour * 60 + t.tm_min;

  bool workday  = (t.tm_wday >= 1 && t.tm_wday <= 5) && !isHoliday(&t);

  // 規則一：上班日 07:30～10:00 室溫超過 25°C 自動開機（週一提早至 06:30）
  int windowStart = (t.tm_wday == 1) ? (6 * 60 + 30) : (7 * 60 + 30);
  bool inWindow = workday && (totalMin >= windowStart) && (totalMin < 10 * 60);
  if (inWindow && roomTemp > 25.0 && !autoTempTriggered) {
    Serial.printf("%s[自動-溫度] 室溫 %.1f°C > 25°C，自動開機\n", ts().c_str(), roomTemp);
    acFan   = 4;
    acSwingV = kPanasonicAcSwingVHigh;
    acTemp  = 16;
    acPower = true;
    sendAC();
    autoTempTriggered = true;
  }
  if (!inWindow) autoTempTriggered = false;

  // 規則二：上班日 08:30 固定開機
  bool at830 = workday && (totalMin == 8 * 60 + 30);
  if (at830 && !auto830Triggered) {
    Serial.printf("%s[自動-定時] 上班日 08:30 固定開機\n", ts().c_str());
    acFan   = 4;
    acSwingV = kPanasonicAcSwingVHigh;
    acTemp  = 16;
    acPower = true;
    sendAC();
    auto830Triggered = true;
  }
  if (!at830) auto830Triggered = false;

  // 規則三：上班日 10:00 後改風向至 5（避免直吹同事，早上冷房效率優先）
  bool after10 = workday && (totalMin >= 10 * 60);
  if (after10 && !autoSwingTriggered) {
    acSwingV = 5;
    if (acPower) {
      Serial.printf("%s[自動-風向] 10:00 後改風向至 5\n", ts().c_str());
      sendAC();
    }
    autoSwingTriggered = true;
  }
  if (!after10) {
    autoSwingTriggered = false;
    acSwingV = kPanasonicAcSwingVHigh;  // 隔天早上重置回 2
  }
}

String statusJson() {
  unsigned long noMotionSec = (millis() - lastMotionTime) / 1000;
  String j = "{";
  j += "\"time\":\"" + currentTimeStr() + "\",";
  j += "\"power\":" + String(acPower ? "true" : "false") + ",";
  j += "\"temp\":" + String(acTemp) + ",";
  j += "\"mode\":\"" + modeLabel() + "\",";
  j += "\"roomTemp\":" + (roomTemp > 0 ? String(roomTemp, 1) : "0") + ",";
  j += "\"roomHumidity\":" + (roomHumidity > 0 ? String(roomHumidity, 0) : "0") + ",";
  j += "\"swingV\":" + String(acSwingV) + ",";
  j += "\"fan\":" + String(acFan) + ",";
  j += "\"pir\":" + String(digitalRead(kPirPin) ? "true" : "false") + ",";
  j += "\"noMotionSec\":" + String(noMotionSec);
  j += "}";
  return j;
}

String htmlPage() {
  String h = "<!DOCTYPE html><html><head>";
  h += "<meta charset=\"UTF-8\">";
  h += "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";
  h += "<title>Panasonic</title>";
  h += "<style>";
  h += "body{font-family:sans-serif;text-align:center;background:#f0f4f8;padding:20px;margin:0}";
  h += "h1{color:#333}";
  h += ".card{background:white;border-radius:12px;padding:20px;margin:16px auto;max-width:360px;box-shadow:0 2px 8px rgba(0,0,0,.1)}";
  h += ".status{font-size:22px;margin:8px 0}";
  h += ".auto{font-size:13px;color:#888;margin:3px 0;text-align:left;padding-left:8px}";
  h += "button{padding:12px 20px;margin:6px;font-size:16px;border:none;border-radius:8px;cursor:pointer;min-width:80px}";
  h += ".green{background:#4CAF50;color:white}.red{background:#f44336;color:white}";
  h += ".blue{background:#2196F3;color:white}.gray{background:#9E9E9E;color:white}";
  h += "</style></head><body>";
  h += "<h1>Panasonic \xe5\x86\xb7\xe6\xb0\xa3\xe6\x8e\xa7\xe5\x88\xb6</h1>";
  h += "<div class=\"card\">";
  h += "<div class=\"status\">\xe7\x8f\xbe\xe5\x9c\xa8\xe6\x99\x82\xe9\x96\x93\xef\xbc\x9a<span id=\"s-time\">" + currentTimeStr() + "</span></div>";
  h += "<div class=\"status\">\xe9\x9b\xbb\xe6\xba\x90\xef\xbc\x9a<span id=\"s-power\">" + String(acPower ? "ON" : "OFF") + "</span></div>";
  h += "<div class=\"status\">\xe8\xa8\xad\xe5\xae\x9a\xe6\xba\xab\xe5\xba\xa6\xef\xbc\x9a<span id=\"s-temp\">" + String(acTemp) + "</span> C</div>";
  h += "<div class=\"status\">\xe6\xa8\xa1\xe5\xbc\x8f\xef\xbc\x9a<span id=\"s-mode\">" + modeLabel() + "</span></div>";
  h += "<div class=\"status\">\xe5\xae\xa4\xe6\xba\xab\xef\xbc\x9a<span id=\"s-rt\">" + (roomTemp > 0 ? String(roomTemp, 1) + " C" : "--") + "</span></div>";
  h += "<div class=\"status\">\xe6\xbf\x95\xe5\xba\xa6\xef\xbc\x9a<span id=\"s-rh\">" + (roomHumidity > 0 ? String(roomHumidity, 0) + " %" : "--") + "</span></div>";
  // 人體感應：有人 / 無人 + 無人經過時間
  h += "<div class=\"status\">\xe4\xba\xba\xe5\x93\xa1\xef\xbc\x9a<span id=\"s-pir\">--</span></div>";   // 人員：
  h += "<div class=\"status\">\xe4\xb8\x8a\xe4\xb8\x8b\xe9\xa2\xa8\xe5\x90\x91\xef\xbc\x9a<span id=\"s-sv\">" + String(acSwingV) + "</span></div>";  // 上下風向：
  h += "<div class=\"status\">\xe9\xa2\xa8\xe5\x8a\x9b\xef\xbc\x9a<span id=\"s-fan\">" + String(acFan) + "</span></div>";  // 風力：
  h += "<div class=\"auto\">&#9654; \xe4\xb8\x8a\xe7\x8f\xad\xe6\x97\xa5 07:30~10:00 \xe5\xae\xa4\xe6\xba\xab &gt; 25&deg;C \xe8\x87\xaa\xe5\x8b\x95\xe9\x96\x8b\xe6\xa9\x9f</div>";
  h += "<div class=\"auto\">&#9654; \xe4\xb8\x8a\xe7\x8f\xad\xe6\x97\xa5 08:30 \xe5\x9b\xba\xe5\xae\x9a\xe9\x96\x8b\xe6\xa9\x9f</div>";
  h += "<div class=\"auto\">&#9654; 2 \xe5\xb0\x8f\xe6\x99\x82\xe7\x84\xa1\xe4\xba\xba\xe8\x87\xaa\xe5\x8b\x95\xe9\x97\x9c\xe6\xa9\x9f</div>";   // 2 小時無人自動關機
  h += "</div><div class=\"card\"><div>";
  h += "<button class=\"green\" onclick=\"go('/power/on')\">\xe9\x96\x8b\xe6\xa9\x9f</button>";
  h += "<button class=\"red\" onclick=\"go('/power/off')\">\xe9\x97\x9c\xe6\xa9\x9f</button>";
  h += "</div><div>";
  h += "<button class=\"blue\" onclick=\"go('/temp/up')\">\xe6\xba\xab\xe5\xba\xa6 +</button>";
  h += "<button class=\"blue\" onclick=\"go('/temp/down')\">\xe6\xba\xab\xe5\xba\xa6 -</button>";
  h += "</div><div>";
  h += "<button class=\"blue\" onclick=\"go('/mode/cool')\">\xe5\x86\xb7\xe6\xb0\xa3</button>";
  h += "<button class=\"blue\" onclick=\"go('/mode/heat')\">\xe6\x9a\x96\xe6\xb0\xa3</button>";
  h += "<button class=\"blue\" onclick=\"go('/mode/dry')\">\xe9\x99\xa4\xe6\xbf\x95</button>";
  h += "<button class=\"gray\" onclick=\"go('/mode/fan')\">\xe9\x80\x81\xe9\xa2\xa8</button>";
  h += "</div><div>";
  h += "<span style=\"font-size:14px;line-height:2.5\">\xe4\xb8\x8a\xe4\xb8\x8b\xe9\xa2\xa8\xe5\x90\x91\xef\xbc\x9a</span>";  // 上下風向：
  h += "<button class=\"blue\" onclick=\"go('/swingv/1')\">1</button>";
  h += "<button class=\"blue\" onclick=\"go('/swingv/2')\">2</button>";
  h += "<button class=\"blue\" onclick=\"go('/swingv/3')\">3</button>";
  h += "<button class=\"blue\" onclick=\"go('/swingv/4')\">4</button>";
  h += "<button class=\"blue\" onclick=\"go('/swingv/5')\">5</button>";
  h += "</div><div>";
  h += "<span style=\"font-size:14px;line-height:2.5\">\xe9\xa2\xa8\xe5\x8a\x9b\xef\xbc\x9a</span>";  // 風力：
  h += "<button class=\"blue\" onclick=\"go('/fan/1')\">1</button>";
  h += "<button class=\"blue\" onclick=\"go('/fan/2')\">2</button>";
  h += "<button class=\"blue\" onclick=\"go('/fan/3')\">3</button>";
  h += "<button class=\"blue\" onclick=\"go('/fan/4')\">4</button>";
  h += "</div></div>";
  h += "<script>";
  h += "function go(p){fetch(p).then(()=>location.reload())}";
  h += "function upd(){fetch('/status').then(r=>r.json()).then(d=>{";
  h += "document.getElementById('s-time').textContent=d.time;";
  h += "document.getElementById('s-power').textContent=d.power?'ON':'OFF';";
  h += "document.getElementById('s-temp').textContent=d.temp;";
  h += "document.getElementById('s-mode').textContent=d.mode;";
  h += "document.getElementById('s-rt').textContent=d.roomTemp>0?d.roomTemp.toFixed(1)+' C':'--';";
  h += "document.getElementById('s-rh').textContent=d.roomHumidity>0?d.roomHumidity.toFixed(0)+' %':'--';";
  // PIR：有人顯示「有人」，無人顯示「無人 Xm」
  h += "var nm=d.noMotionSec;var ms=d.pir?'\xe6\x9c\x89\xe4\xba\xba':'\xe7\x84\xa1\xe4\xba\xba '+";   // 有人 / 無人
  h += "(nm<60?nm+'s':Math.floor(nm/60)+'m');";
  h += "document.getElementById('s-pir').textContent=ms;";
  h += "document.getElementById('s-sv').textContent=d.swingV;";
  h += "document.getElementById('s-fan').textContent=d.fan;";
  h += "})}";
  h += "setInterval(upd,5000);upd();";
  h += "</script>";
  h += "</body></html>";
  return h;
}

void redirect() { server.sendHeader("Location", "/"); server.send(302); }

void setup() {
  Serial.begin(115200);
  delay(500);
  ac.begin();
  dht.begin();
  pinMode(kPirPin, INPUT);
  lastMotionTime = millis();

  prefs.begin("ac", true);
  acPower = prefs.getBool("power", false);
  prefs.end();
  Serial.printf("[NVS] 恢復 acPower: %s\n", acPower ? "ON" : "OFF");

  WiFi.begin(ssid, password);
  Serial.print("[WiFi] 連線中");
  for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) {
    delay(500); Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n[WiFi] 已連線，IP: " + WiFi.localIP().toString());
    configTime(8 * 3600, 0, "pool.ntp.org", "time.nist.gov");
    Serial.print("[NTP] 對時中");
    struct tm t;
    for (int i = 0; i < 20 && !getLocalTime(&t); i++) {
      delay(500); Serial.print(".");
    }
    Serial.printf("\n%s[NTP] 對時完成\n", ts().c_str());
  } else {
    Serial.println("\n[WiFi] 連線失敗，請確認 SSID 與密碼");
  }

  mqttClient.setServer(mqtt_server_panasonic, 1883);

  server.on("/", []()           { server.send(200, "text/html", htmlPage()); });
  server.on("/status",    []()  { server.send(200, "application/json", statusJson()); });
  server.on("/power/on",  []()  { acPower = true; lastMotionTime = millis(); sendAC(); redirect(); });
  server.on("/power/off", []()  { acPower = false;             sendAC(); redirect(); });
  server.on("/temp/up",   []()  { if (acTemp < 30) acTemp++;  sendAC(); redirect(); });
  server.on("/temp/down", []()  { if (acTemp > 16) acTemp--;  sendAC(); redirect(); });
  server.on("/mode/cool", []()  { acMode = kPanasonicAcCool;  sendAC(); redirect(); });
  server.on("/mode/heat", []()  { acMode = kPanasonicAcHeat;  sendAC(); redirect(); });
  server.on("/mode/dry",  []()  { acMode = kPanasonicAcDry;   sendAC(); redirect(); });
  server.on("/mode/fan",  []()  { acMode = kPanasonicAcFan;   sendAC(); redirect(); });
  server.on("/swingv/1",  []()  { acSwingV = 1; if (acPower) sendAC(); redirect(); });
  server.on("/swingv/2",  []()  { acSwingV = 2; if (acPower) sendAC(); redirect(); });
  server.on("/swingv/3",  []()  { acSwingV = 3; if (acPower) sendAC(); redirect(); });
  server.on("/swingv/4",  []()  { acSwingV = 4; if (acPower) sendAC(); redirect(); });
  server.on("/swingv/5",  []()  { acSwingV = 5; if (acPower) sendAC(); redirect(); });
  server.on("/fan/1",     []()  { acFan = 1;    if (acPower) sendAC(); redirect(); });
  server.on("/fan/2",     []()  { acFan = 2;    if (acPower) sendAC(); redirect(); });
  server.on("/fan/3",     []()  { acFan = 3;    if (acPower) sendAC(); redirect(); });
  server.on("/fan/4",     []()  { acFan = 4;    if (acPower) sendAC(); redirect(); });
  server.begin();
  Serial.printf("%s[HTTP] 伺服器啟動\n", ts().c_str());
}

void loop() {
  server.handleClient();
  mqttClient.loop();

  if (digitalRead(kPirPin)) {
    if (pirHighSince == 0) pirHighSince = millis();
    if (millis() - pirHighSince >= kPirMinDurationMs) {
      lastMotionTime = millis();
    }
  } else {
    pirHighSince = 0;
  }

  struct tm tOff;
  bool after1010 = getLocalTime(&tOff) &&
                   (tOff.tm_hour > 10 || (tOff.tm_hour == 10 && tOff.tm_min >= 10));
  if (acPower && after1010 && (millis() - lastMotionTime > kNoMotionOffMs)) {
    Serial.printf("%s[自動-無人] 2 小時無人，自動關機\n", ts().c_str());
    acPower = false;
    sendAC();
    lastMotionTime = millis();  // 重置，避免連續觸發
  }

  if (millis() - lastWifiCheck > kWifiCheckMs) {
    lastWifiCheck = millis();
    if (WiFi.status() != WL_CONNECTED) {
      Serial.printf("%s[WiFi] 斷線，重連中...\n", ts().c_str());
      WiFi.disconnect();
      WiFi.begin(ssid, password);
    }
  }

  if (millis() - lastDhtRead > 30000) {
    lastDhtRead = millis();
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    if (!isnan(t) && !isnan(h)) {
      roomTemp     = t;
      roomHumidity = h;
      if (millis() - lastDhtLog > 120000) {
        lastDhtLog = millis();
        Serial.printf("%s[DHT11] 室溫:%.1f°C 濕度:%.0f%%\n", ts().c_str(), roomTemp, roomHumidity);
        mqttReconnect();
        if (mqttClient.connected()) {
          char buf[8];
          dtostrf(roomTemp, 4, 1, buf);
          mqttClient.publish("panasonic/sensor/temp", buf, true);
          dtostrf(roomHumidity, 4, 0, buf);
          mqttClient.publish("panasonic/sensor/humidity", buf, true);
        }
      }
      checkAutoAC();
    } else {
      Serial.printf("%s[DHT11] 讀取失敗\n", ts().c_str());
    }
  }
}

#endif // PANASONIC_WEB
