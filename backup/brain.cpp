#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <IRrecv.h>
#include <IRutils.h>
#include <ir_Gree.h>   // 格力
#include <ir_Midea.h>  // 美的

// --- 網路與 MQTT 設定 ---
const char* ssid = "TP-Link_6172";         
const char* password = "22711168"; // 填入 Wi-Fi 密碼
const char* mqtt_server = "192.168.1.101";    // 換成你 Mac Mini 的 IP

const uint16_t kIrLedPin = 4;  // 1314 發射器接 P4
const uint16_t kRecvPin  = 15; // KY-022 接收器接 P15

IRGreeAC  greeAC(kIrLedPin);
IRMideaAC mideaAC(kIrLedPin);
IRrecv    irrecv(kRecvPin, 1024, 50, true);
decode_results recvResults;

WiFiClient espClient;
PubSubClient client(espClient);

// --- MQTT Log 主題 ---
const char* log_state_topic = "homeassistant/sensor/gree_log/state";

unsigned long lastScanTime = 0;
int scanStep = 0;

// 同時把 Log 印到電腦並送上 MQTT 讓手機看
void haLog(String message) {
  Serial.println(message); 
  if (client.connected()) {
    client.publish(log_state_topic, message.c_str(), true); 
  }
}

void setup_wifi() {
    delay(10);
    Serial.printf("\n[Wi-Fi] 正在連線至基地台: %s ", ssid);
    WiFi.begin(ssid, password);
    
    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED) {
      delay(500);
      Serial.print("."); // 這樣就能在畫面上看到進度
      attempts++;
      if (attempts > 30) { // 如果超過 15 秒連不上，噴出警告
        Serial.println("\n[錯誤] Wi-Fi 連線逾時！請檢查 SSID 和密碼。");
        attempts = 0;
      }
    }
    Serial.println("\n[Wi-Fi] 🎉 連線成功！");
    Serial.print("[Wi-Fi] ESP32 區網 IP 地址: ");
    Serial.println(WiFi.localIP());
}

void reconnect() {
    while (!client.connected()) {
        Serial.print("[MQTT] 嘗試連接 Mac Mini MQTT 伺服器...");
        if (client.connect("ESP32_Gree_Scanner")) {
          Serial.println("已連線！");
          String discovery_json = "{\"name\": \"冷氣除錯日誌\", \"state_topic\": \"homeassistant/sensor/gree_log/state\", \"unique_id\": \"gree_scan_log_01\", \"icon\": \"mdi:terminal\", \"device\": {\"identifiers\": [\"esp32_gree\"], \"name\": \"ESP32 紅外線遙控器\"}}";
          client.publish("homeassistant/sensor/gree_log/config", discovery_json.c_str(), true);
          haLog("🤖 掃描器已成功連線至 HA 網路日誌系統！");
        } else {
          Serial.print("失敗, 狀態碼 = ");
          Serial.print(client.state());
          Serial.println("，5秒後重試...");
          delay(5000);
        }
      }
}

void setup() {
    // 💡 確保 Serial 第一時間啟動
    Serial.begin(115200);
    delay(500); 
    
    Serial.println("\n\n==============================================");
    Serial.println("   ⚙️  ESP32 應用程式主核心已成功啟動！ ⚙️   ");
    Serial.println("==============================================");
  
    greeAC.begin();
    mideaAC.begin();
    irrecv.enableIRIn();

    setup_wifi(); // 開始跑有聲音的 Wi-Fi 連線
    
    client.setServer(mqtt_server, 1883);
    client.setBufferSize(512);
    
    Serial.println("\n==============================================");
    Serial.println("   🕵️‍♂️ 台灣冷氣【通訊協定暴力掃描器】初始化完畢 🕵️‍♂️   ");
    Serial.println("==============================================");
  }
  
  void loop() {
    if (!client.connected()) { reconnect(); }
    client.loop();
  
    if (millis() - lastScanTime > 8000) {
      lastScanTime = millis();
      scanStep++;
      if (scanStep > 3) scanStep = 1; 
  
      switch (scanStep) {
        case 1:
          haLog("⏳ [測試中] 模式 1：格力主型號 (YAW1F)");
          greeAC.setModel(gree_ac_remote_model_t::YAW1F); 
          greeAC.on(); greeAC.setMode(kGreeCool); greeAC.setTemp(26); greeAC.send();
          break;
  
        case 2:
          haLog("⏳ [測試中] 模式 2：格力標準通用型 (Default)");
          greeAC.on(); greeAC.setMode(kGreeCool); greeAC.setTemp(26); greeAC.send();
          break;
  
        case 3:
          haLog("⏳ [測試中] 模式 3：美的 Midea 協定 (禾聯常客)");
          mideaAC.on(); mideaAC.setMode(kMideaACCool);
          mideaAC.setTemp(26); mideaAC.send();
          break;
      }
    }

    // 接收器驗證：有抓到訊號就印到 Serial
    if (irrecv.decode(&recvResults)) {
      Serial.print("[IR接收] 協定: ");
      Serial.print(typeToString(recvResults.decode_type));
      Serial.print("  代碼: 0x");
      serialPrintUint64(recvResults.value, 16);
      Serial.println();
      irrecv.resume();
    }
  }