#include <Arduino.h>
#include <IRrecv.h>
#include <IRremoteESP8266.h>
#include <IRutils.h>

// 定義接收器 (KY-022) 連接的腳位
const uint16_t kRecvPin = 15; 
// 宣告一個紅外線接收物件，設定緩衝區大小為 1024 (冷氣訊號很長，需要較大緩衝區)
IRrecv irrecv(kRecvPin, 1024, 50, true); 
decode_results results; // 用來存放解析結果的結構

void setup() {
  Serial.begin(115200);
  // 啟動紅外線接收器
  irrecv.enableIRIn();  
  Serial.println("\n--- 紅外線側錄機已啟動 ---");
  Serial.println("請將 Gree 遙控器對準 KY-022 模組，並按下任意按鍵...");
}

void loop() {
  // 如果成功接收到訊號並解碼完成
  if (irrecv.decode(&results)) {
    Serial.println("\n================ 收到新訊號 ================");
    
    // 印出人類可讀的詳細解析結果 (會自動判斷是不是 Gree 協議以及詳細溫度、風量)
    Serial.println(resultToHumanReadableBasic(&results));

    // 重新準備接收下一個訊號
    irrecv.resume(); 
  }
  delay(100);
}