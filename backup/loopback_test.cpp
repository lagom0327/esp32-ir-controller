#include <Arduino.h>
#include <IRrecv.h>
#include <IRsend.h>
#include <IRremoteESP8266.h>
#include <IRutils.h>

const uint16_t kRecvPin = 15;  // KY-022 接收器接 P15
const uint16_t kIrLedPin = 4;  // 1314 發射器接 P4

IRrecv irrecv(kRecvPin, 1024, 50, true);
IRsend irsend(kIrLedPin);
decode_results results;

const uint64_t GREE_AC_ON  = 0x400086005040A909ULL;
unsigned long lastSendTime = 0;

void setup() {
  Serial.begin(115200);
  irsend.begin();      // 初始化發射器
  irrecv.enableIRIn(); // 💡 只有在這裡初始化一次計時器中斷
  
  Serial.println("\n==============================================");
  Serial.println("   🚀 ESP32 紅外線【回路測試環境 V2】已啟動 🚀   ");
  Serial.println("==============================================");
  Serial.println("提示：請將 1314 透明小燈泡 與 KY-022 接收器【面對面頭碰頭】靠在一起（距離 1~2 公分）。");
  Serial.println("系統每 5 秒會自動發射一次訊號...\n");
}

void loop() {
  // 每 5 秒自動發射一次 Gree 開機訊號
  if (millis() - lastSendTime > 5000) {
    lastSendTime = millis();
    
    Serial.println("\n[發射端] 🛰️ 正在發射 Gree 開機訊號 (0x09A9405000860040)...");
    irsend.sendGree(GREE_AC_ON);
    
    // 💡 修正：移除了原本會導致計時器崩潰的重複註冊程式碼
  }

  // 檢查接收器有沒有抓到訊號
  if (irrecv.decode(&results)) {
    Serial.println("[接收端] 🎉 成功！自己抓到自己發射的紅外線訊號了！");
    Serial.print("        協定 : ");
    Serial.println(typeToString(results.decode_type));
    Serial.print("        代碼 : 0x");
    serialPrintUint64(results.value, 16);
    Serial.println();
    
    irrecv.resume(); // 繼續等待下一次
  }
}