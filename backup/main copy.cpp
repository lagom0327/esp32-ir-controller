#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>

// --- 網路與 MQTT 設定 ---
const char* ssid = "TP-Link_6172";         
const char* password = "22711168"; // 填入 Wi-Fi 密碼
const char* mqtt_server = "192.168.1.101";    // 換成你 Mac 的 IP

WiFiClient espClient;
PubSubClient client(espClient);

// --- MQTT 主題設定 ---
// 這是我們接收 HA 控制指令的頻道
const char* command_topic = "homeassistant/climate/gree_ac/set";
// 這是我們回報冷氣狀態給 HA 的頻道
const char* state_topic = "homeassistant/climate/gree_ac/state";

void setup_wifi() {
  Serial.printf("\n正在連線至 %s ", ssid);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWi-Fi 連線成功！ IP: " + WiFi.localIP().toString());
}

// 當收到 HA 發來的指令時會觸發這個 Function
void callback(char* topic, byte* payload, unsigned int length) {
  String message = "";
  for (int i = 0; i < length; i++) { message += (char)payload[i]; }
  
  Serial.print("收到 HA 指令: ");
  Serial.println(message);

  if (message == "ON") {
    Serial.println(">>> 執行：發射紅外線開機訊號！ <<<");
    // 未來這裡放發射紅外線的 Code
    client.publish(state_topic, "ON"); // 回報 HA：我已開機
  } 
  else if (message == "OFF") {
    Serial.println(">>> 執行：發射紅外線關機訊號！ <<<");
    // 未來這裡放發射紅外線的 Code
    client.publish(state_topic, "OFF"); // 回報 HA：我已關機
  }
}

void reconnect() {
  while (!client.connected()) {
    Serial.print("嘗試連接 MQTT...");
    if (client.connect("ESP32_Gree_AC")) {
      Serial.println("已連線！");
      // 1. 訂閱控制頻道
      client.subscribe(command_topic);
      
      // 2. 發送 Auto Discovery 魔法訊號給 HA！
      // 這段 JSON 會告訴 HA 自動建立一個冷氣開關
      String discovery_json = "{\"name\": \"Gree 冷氣\", \"command_topic\": \"homeassistant/climate/gree_ac/set\", \"state_topic\": \"homeassistant/climate/gree_ac/state\", \"unique_id\": \"gree_ac_01\", \"device\": {\"identifiers\": [\"esp32_gree\"], \"name\": \"ESP32 紅外線遙控器\", \"manufacturer\": \"Jiarong\", \"model\": \"NodeMCU-32S\"}}";
      client.publish("homeassistant/switch/gree_ac/config", discovery_json.c_str(), true);
      
      // 預設狀態為關機
      client.publish(state_topic, "OFF");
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
  setup_wifi();
  client.setServer(mqtt_server, 1883);
  client.setCallback(callback);

  // 💡 關鍵修復：把預設的 256 bytes 加大到 512 bytes！
  client.setBufferSize(512);
}

void loop() {
  if (!client.connected()) {
    reconnect();
  }
  client.loop(); // 保持 MQTT 連線與監聽
}