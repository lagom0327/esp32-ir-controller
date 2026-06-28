#include <Arduino.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <ir_Gree.h> // 💡 引入格力冷氣專用的高階驅動標頭檔

const uint16_t kIrLedPin = 4; // 1314 發射器接 P4
IRGreeAC greeAC(kIrLedPin);   // 💡 直接宣告一個格力冷氣控制物件

unsigned long lastSendTime = 0;
bool acState = false;

void setup() {
  Serial.begin(115200);
  greeAC.begin(); // 初始化冷氣物件（底層會自動設定好計時器與腳位）
  
  Serial.println("\n==============================================");
  Serial.println("   🚀 ESP32 格力冷氣【高階 API 測試】已啟動 🚀   ");
  Serial.println("==============================================");
  Serial.println("提示：將 1314 發射器對準冷氣接收窗（建議先近距離測試）。");
  Serial.println("系統每 10 秒會交替發射【開機 (26度/冷風)】與【關機】指令...\n");
}

void loop() {
  if (millis() - lastSendTime > 10000) { // 每 10 秒動一次
    lastSendTime = millis();
    
    acState = !acState; // 切換開關狀態
    
    if (acState) {
      Serial.println("\n[發射指令] 👉 正在發射：【開機】+ 冷氣模式 + 26度 + 自動風速");
      greeAC.on();
      greeAC.setMode(kGreeCool); // 修正：改成 kGreeCool
      greeAC.setTemp(26);
      greeAC.setFan(kGreeFanAuto); //  修正：改成編譯器提示的 kGreeFanAuto
      greeAC.send(); // 🚀 讓套件庫自動算出正確的 Checksum 與波形並發射
    } 
    else {
      Serial.println("\n[發射指令] 👉 正在發射：【關機】指令");
      greeAC.off();
      greeAC.send(); // 🚀 發射關機封包
    }
  }
}