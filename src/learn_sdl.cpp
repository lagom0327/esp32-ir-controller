#ifdef LEARN_MODE

#include <Arduino.h>
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRutils.h>

const uint16_t kRecvPin = 15;
IRrecv irrecv(kRecvPin, 1024, 50, true);
decode_results results;

void setup() {
  Serial.begin(115200);
  irrecv.enableIRIn();
  Serial.println("\n========================================");
  Serial.println("   SDL SL-FDC16A 遙控器側錄模式");
  Serial.println("========================================");
  Serial.println("把遙控器對著 KY-022，依序按每個按鈕");
  Serial.println("每按一個就記錄下輸出的代碼\n");
}

void loop() {
  if (irrecv.decode(&results)) {
    Serial.println("────────────────────────────────────────");
    Serial.print("協定 : ");
    Serial.println(typeToString(results.decode_type));
    Serial.print("代碼 : 0x");
    serialPrintUint64(results.value, 16);
    Serial.println();
    Serial.print("位元 : ");
    Serial.println(results.bits);
    Serial.println();
    Serial.println(">>> 可直接貼進程式的代碼：");
    Serial.println(resultToSourceCode(&results));
    Serial.println("────────────────────────────────────────\n");
    irrecv.resume();
  }
}

#endif
