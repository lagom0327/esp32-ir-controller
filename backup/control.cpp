#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <IRremoteESP8266.h>
#include <IRsend.h> // 💡 引入紅外線發射函式庫

// --- 網路與 MQTT 設定 ---
const char* ssid = "TP-Link_6172";         
const char* password = "22711168"; // 填入 Wi-Fi 密碼
const char* mqtt_server = "192.168.1.101";    // 換成你 Mac Mini 的 IP

// --- 紅外線發射硬體設定 ---
const uint16_t kIrLedPin = 4; // 1314 發射器接在 GPIO 4 (P4)
IRsend irsend(kIrLedPin);

// --- 💡 關鍵修復：替換為反轉後的位元組密碼 ---
const uint64_t GREE_AC_ON  = 0x400086005040A909ULL;
const uint64_t GREE_AC_OFF = 0xC00082005000A901ULL;

WiFiClient espClient;
PubSubClient client(espClient);

// --- MQTT 主題 ---
const char* command_topic = "homeassistant/switch/gree_ac/set";
const char* state_topic = "homeassistant/switch/gree_ac/state";

void setup_wifi() {
  Serial.printf("\n正在連線至 %s ", ssid);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWi-Fi 連線成功！ IP: " + WiFi.localIP().toString());
}

// 監聽 Home Assistant 發來的開關指令
void callback(char* topic, byte* payload, unsigned int length) {
  String message = "";
  for (int i = 0; i < length; i++) { message += (char)payload[i]; }
  
  Serial.print("收到 HA 控制指令: ");
  Serial.println(message);

  if (message == "ON") {
    Serial.println(">>> 執行硬體動作：發射 Gree 開機紅外線！ <<<");
    irsend.sendGree(GREE_AC_ON);        // 透過 1314 晶片打出開機訊號
    client.publish(state_topic, "ON");  // 回報狀態給 HA：冷氣已開啟
  } 
  else if (message == "OFF") {
    Serial.println(">>> 執行硬體動作：發射 Gree 關機紅外線！ <<<");
    irsend.sendGree(GREE_AC_OFF);       // 透過 1314 晶片打出關機訊號
    client.publish(state_topic, "OFF"); // 回報狀態給 HA：冷氣已關閉
  }
}

void reconnect() {
  while (!client.connected()) {
    Serial.print("嘗試連接 MQTT 伺服器...");
    if (client.connect("ESP32_Gree_AC")) {
      Serial.println("已連線！");
      client.subscribe(command_topic);
      
      // 發送 Auto Discovery 訊息，讓 HA 自動生成開關面板
      String discovery_json = "{\"name\": \"Gree 冷氣\", \"command_topic\": \"homeassistant/switch/gree_ac/set\", \"state_topic\": \"homeassistant/switch/gree_ac/state\", \"unique_id\": \"gree_ac_01\", \"device\": {\"identifiers\": [\"esp32_gree\"], \"name\": \"ESP32 紅外線遙控器\", \"manufacturer\": \"Jiarong\", \"model\": \"NodeMCU-32S\"}}";
      client.publish("homeassistant/switch/gree_ac/config", discovery_json.c_str(), true);
      
      client.publish(state_topic, "OFF"); // 預設狀態設為關閉
    } else {
      Serial.print("失敗, rc=");
      Serial.print(client.state());
      Serial.println(" 5秒後重試...");
      delay(5000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  irsend.begin(); // 💡 初始化紅外線發射管
  setup_wifi();
  client.setServer(mqtt_server, 1883);
  client.setCallback(callback);
  client.setBufferSize(512); // 防止自動發現的 JSON 封包過長被切斷
}

void loop() {
  if (!client.connected()) {
    reconnect();
  }
  client.loop();
}