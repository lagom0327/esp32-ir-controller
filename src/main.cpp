#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <IRrecv.h>
#include <IRutils.h>
#include <ir_Gree.h>
#include "config.h"

const uint16_t kIrLedPin = 4;
const uint16_t kRecvPin  = 15;

IRsend   irsend(kIrLedPin);              // 唯一發射器，冷氣和電風扇共用
IRGreeAC greeAC(kIrLedPin);              // 只做狀態編碼，不呼叫 begin()/send()
IRrecv   irrecv(kRecvPin, 1024, 50, true);
decode_results recvResults;

// SDL SL-FDC16A 電風扇按鈕代碼 (SYMPHONY 12-bit)
const uint64_t SDL_POWER    = 0xD81;
const uint64_t SDL_MODE     = 0xD84;
const uint64_t SDL_SPEED_UP = 0xD82;
const uint64_t SDL_SPEED_DN = 0xDC6;
const uint64_t SDL_SWING    = 0xD90;
const uint64_t SDL_TIMER    = 0xD88;
const uint64_t SDL_SLEEP    = 0xDA0;

WiFiClient espClient;
PubSubClient client(espClient);

const char* log_topic          = "homeassistant/sensor/gree_log/state";
const char* availability_topic = "homeassistant/sensor/esp32_ir/availability";

bool          sdlPowerState    = false;
unsigned long irSendTime       = 0;
bool          sdlPowerSynced   = false;
unsigned long mqttConnectedAt  = 0;

const char* sdl_power_state_topic     = "homeassistant/switch/sdl_power/state";
const char* sdl_power_cmd_topic       = "homeassistant/switch/sdl_power/set";
const char* sdl_power_config_topic    = "homeassistant/switch/sdl_power/config";
const char* sdl_power_sync_cmd_topic  = "homeassistant/switch/sdl_power_sync/set";
const char* sdl_power_sync_cfg_topic  = "homeassistant/switch/sdl_power_sync/config";

void haLog(String msg) {
  Serial.println(msg);
  if (client.connected()) client.publish(log_topic, msg.c_str(), true);
}

void sendGree(bool power, uint8_t temp = 26,
    uint8_t mode = kGreeCool, uint8_t fan = kGreeAuto) {
  greeAC.setModel(gree_ac_remote_model_t::YAW1F);
  greeAC.setPower(power);
  if (power) {
    greeAC.setMode(mode);
    greeAC.setTemp(temp);
    greeAC.setFan(fan);
    greeAC.setSwingVertical(true, kGreeSwingAuto);
  }
  irsend.sendGree(greeAC.getRaw(), kGreeStateLength);  // 用 irsend 送出

  client.publish("homeassistant/climate/gree/state/mode",
    power ? (mode == kGreeCool ? "cool" :
             mode == kGreeHeat ? "heat" :
             mode == kGreeDry  ? "dry"  : "fan_only") : "off", true);
  char tmpStr[4];
  itoa(temp, tmpStr, 10);
  client.publish("homeassistant/climate/gree/state/temp", tmpStr, true);
  haLog(power ? "✅ 冷氣已開啟" : "❌ 冷氣已關閉");
}

void publishSdlPowerState() {
  client.publish(sdl_power_state_topic, sdlPowerState ? "ON" : "OFF", true);
}

void sendSDL(uint64_t code) {
  irsend.sendSymphony(code, 12);
  if (code == SDL_POWER) irSendTime = millis();
  Serial.print("[SDL] 發射 0x");
  Serial.println(code, HEX);
}

void callback(char* topic, byte* payload, unsigned int length) {
  String t = String(topic);
  String msg = "";
  for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];
  Serial.println("[MQTT] topic: " + t + " / msg: " + msg);

  // 開機時從 HA retained 訊息恢復電風扇狀態
  if (t == String(sdl_power_state_topic) && !sdlPowerSynced) {
    sdlPowerState = (msg == "ON");
    sdlPowerSynced = true;
    Serial.println("[SDL] 從 HA 恢復電源狀態: " + msg);
    return;
  }

  // 格力冷氣
  if (t == "homeassistant/climate/gree/set/power") {
    if (msg == "ON")  sendGree(true,  26, kGreeCool);
    if (msg == "OFF") sendGree(false, 26, kGreeCool);
    return;
  }
  if (t == "homeassistant/climate/gree/set/mode") {
    if (msg == "off")      { sendGree(false); return; }
    if (msg == "cool")     sendGree(true, 26, kGreeCool);
    if (msg == "heat")     sendGree(true, 26, kGreeHeat);
    if (msg == "dry")      sendGree(true, 26, kGreeDry);
    if (msg == "fan_only") sendGree(true, 26, kGreeFan);
    return;
  }
  if (t == "homeassistant/climate/gree/set/temp") {
    uint8_t tmp = (uint8_t)msg.toInt();
    if (tmp >= 16 && tmp <= 30) sendGree(true, tmp, kGreeCool);
    return;
  }

  // SDL 電風扇狀態手動同步（只改狀態，不發 IR）
  if (t == String(sdl_power_sync_cmd_topic)) {
    sdlPowerState = (msg == "ON");
    publishSdlPowerState();
    return;
  }

  // SDL 電風扇電源 switch（發 IR + 改狀態）
  if (t == String(sdl_power_cmd_topic)) {
    bool target = (msg == "ON");
    if (target != sdlPowerState) {
      sendSDL(SDL_POWER);
      sdlPowerState = target;
      publishSdlPowerState();
    }
    return;
  }

  // SDL 電風扇（payload 為按鈕名稱）
  if (t == "homeassistant/fan/sdl/set/button") {
    if (msg == "power") {
      sendSDL(SDL_POWER);
      sdlPowerState = !sdlPowerState;
      publishSdlPowerState();
    }
    if (msg == "mode")     sendSDL(SDL_MODE);
    if (msg == "speed_up") sendSDL(SDL_SPEED_UP);
    if (msg == "speed_dn") sendSDL(SDL_SPEED_DN);
    if (msg == "swing")    sendSDL(SDL_SWING);
    if (msg == "timer")    sendSDL(SDL_TIMER);
    if (msg == "sleep")    sendSDL(SDL_SLEEP);
    return;
  }
}

void setup_wifi() {
  Serial.printf("\n[Wi-Fi] 連線至: %s\n", ssid);
  WiFi.begin(ssid, password);
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED) {
    delay(500); Serial.print(".");
    if (++attempts > 30) { Serial.println("\n[錯誤] 連線逾時，重試..."); attempts = 0; }
  }
  Serial.println("\n[Wi-Fi] 連線成功！IP: " + WiFi.localIP().toString());
}

void reconnect() {
  while (!client.connected()) {
    Serial.print("[MQTT] 連線中...");
    if (client.connect("ESP32_IR_Controller",
                       NULL, NULL,
                       availability_topic, 0, true, "offline")) {
      Serial.println("成功！");
      client.publish(availability_topic, "online", true);

      // 格力冷氣 HA 自動發現
      String disc = R"({"name":"格力冷氣","unique_id":"esp32_gree_ac_01","modes":["off","cool","heat","dry","fan_only"],"mode_command_topic":"homeassistant/climate/gree/set/mode","mode_state_topic":"homeassistant/climate/gree/state/mode","temperature_command_topic":"homeassistant/climate/gree/set/temp","temperature_state_topic":"homeassistant/climate/gree/state/temp","power_command_topic":"homeassistant/climate/gree/set/power","min_temp":16,"max_temp":30,"temp_step":1,"availability_topic":"homeassistant/sensor/esp32_ir/availability","device":{"identifiers":["esp32_gree"],"name":"ESP32 遙控"}})";
      client.publish("homeassistant/climate/gree/config", disc.c_str(), true);
      client.subscribe("homeassistant/climate/gree/set/mode");
      client.subscribe("homeassistant/climate/gree/set/temp");
      client.subscribe("homeassistant/climate/gree/set/power");

      // SDL 電風扇
      client.subscribe("homeassistant/fan/sdl/set/button");

      // SDL 電風扇電源 switch HA 自動發現
      String sdlPwrDisc = R"({"name":"電風扇電源","unique_id":"esp32_sdl_power_01","state_topic":"homeassistant/switch/sdl_power/state","command_topic":"homeassistant/switch/sdl_power/set","availability_topic":"homeassistant/sensor/esp32_ir/availability","device":{"identifiers":["esp32_gree"],"name":"ESP32 遙控"}})";
      client.publish(sdl_power_config_topic, sdlPwrDisc.c_str(), true);

      // SDL 電風扇狀態同步 switch（只改狀態，不發 IR）
      String sdlSyncDisc = R"({"name":"電風扇狀態同步","unique_id":"esp32_sdl_power_sync_01","state_topic":"homeassistant/switch/sdl_power/state","command_topic":"homeassistant/switch/sdl_power_sync/set","availability_topic":"homeassistant/sensor/esp32_ir/availability","device":{"identifiers":["esp32_gree"],"name":"ESP32 遙控"}})";
      client.publish(sdl_power_sync_cfg_topic, sdlSyncDisc.c_str(), true);

      client.subscribe(sdl_power_state_topic);
      client.subscribe(sdl_power_cmd_topic);
      client.subscribe(sdl_power_sync_cmd_topic);
      sdlPowerSynced  = false;
      mqttConnectedAt = millis();

      haLog("🤖 ESP32 遙控器已上線（冷氣 + SDL 電風扇）");
    } else {
      Serial.printf("失敗(%d)，5秒後重試\n", client.state());
      delay(5000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  irsend.begin();          // 唯一的 begin()
  irrecv.enableIRIn();
  setup_wifi();
  client.setServer(mqtt_server, 1883);
  client.setBufferSize(1024);
  client.setCallback(callback);
  Serial.println("✅ ESP32 遙控器初始化完成（冷氣 + SDL 電風扇）");
}

void loop() {
  if (!client.connected()) reconnect();
  client.loop();

  if (!sdlPowerSynced && mqttConnectedAt > 0 && millis() - mqttConnectedAt > 2000) {
    sdlPowerSynced = true;
    publishSdlPowerState();
  }

  if (irrecv.decode(&recvResults)) {
    Serial.print("[IR接收] 協定: ");
    Serial.print(typeToString(recvResults.decode_type));
    Serial.print("  代碼: 0x");
    serialPrintUint64(recvResults.value, 16);
    Serial.println();

    if (recvResults.decode_type == SYMPHONY &&
        recvResults.value == SDL_POWER &&
        recvResults.bits == 12 &&
        millis() - irSendTime > 500) {
      sdlPowerState = !sdlPowerState;
      publishSdlPowerState();
      haLog(sdlPowerState ? "[實體遙控] 電風扇開啟" : "[實體遙控] 電風扇關閉");
    }

    irrecv.resume();
  }
}
