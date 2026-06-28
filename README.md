# ESP32 IR 遙控器

透過 MQTT 控制格力冷氣和 SDL SL-FDC16A 電風扇，並整合 Home Assistant 自動發現。

---

## 零件清單

| 零件 | 型號 / 規格 | 說明 |
|------|------------|------|
| 開發板 | NodeMCU-32S（ESP32） | 主控制器 |
| IR 發射 LED | 940nm 紅外線 LED | 發送 IR 訊號給冷氣和電風扇 |
| IR 接收模組 | KY-022 | 側錄遙控器訊號 |
| 電晶體 | 2SD471（NPN, 25V/1A, TO-92）表面刻 D471 L203A | 驅動 IR LED |
| 限流電阻 | 10Ω | IR LED 串聯限流 |
| 基極電阻 | 1kΩ | 電晶體 B 腳限流 |
| 麵包板 + 跳線 | — | 電路搭建 |

---

## 電路接線

### IR 發射電路（GPIO4 → 電晶體 → IR LED）

電晶體腳位（2SD471，正面朝自己由左至右）：**E、C、B**

| 零件／線 | 麵包板位置 | 說明 |
|---------|-----------|------|
| 10Ω 電阻 | 紅軌 ↔ c3 | 3.3V 限流後接 LED 正極 |
| IR LED 長腳（正極） | b3 | 和 10Ω 同列（row 3） |
| IR LED 短腳（負極） | b5 | 和電晶體 C 腳同列（row 5） |
| 電晶體 C 腳（中） | e5 | 和 LED 負極同列 |
| 電晶體 E 腳（左） | e8 | 接 GND |
| 電晶體 B 腳（右） | e10 | 接 1kΩ 電阻 |
| 1kΩ 電阻 | d10 ↔ d14 | 橫插 |
| 黃線 GPIO4 | 開發板 GPIO4 → a14 | 控制 B 腳 |
| 紅線 3.3V | 開發板 3.3V → 麵包板紅軌 | 供電 |
| 黑線 GND | 開發板 GND → a8 | 電路接地（E 腳同列） |

**電流路徑：**
```
3.3V → 10Ω → IR LED正極(b3) → IR LED負極(b5)
     → 電晶體C腳(e5) → 電晶體E腳(e8) → GND

GPIO4 → 1kΩ → 電晶體B腳(e10) → 開關控制
```

### IR 接收電路（KY-022 → GPIO15）

| KY-022 腳位 | 接到 |
|------------|------|
| S（Signal） | GPIO15 |
| +（VCC） | 3.3V |
| −（GND） | GND |

---

## 軟體設定

### 快速開始

1. 複製設定範本：
   ```bash
   cp include/config.h.example include/config.h
   ```
2. 編輯 `include/config.h`，填入你的資訊：
   ```cpp
   static const char* const ssid        = "你的WiFi名稱";
   static const char* const password    = "你的WiFi密碼";
   static const char* const mqtt_server = "192.168.x.x";  // Home Assistant IP
   ```
3. `include/config.h` 已加入 `.gitignore`，不會被上傳到版本控制。

### 編譯環境

| PlatformIO 環境 | 用途 |
|----------------|------|
| `nodemcu-32s` | 主程式（冷氣 + 電風扇控制） |
| `learn` | 側錄模式（用 KY-022 記錄遙控器訊號） |

燒錄主程式：
```bash
pio run -e nodemcu-32s -t upload
```

---

## MQTT 控制指令

### 格力冷氣

| Topic | Payload | 說明 |
|-------|---------|------|
| `homeassistant/climate/gree/set/mode` | `cool` / `heat` / `dry` / `fan_only` / `off` | 設定模式 |
| `homeassistant/climate/gree/set/temp` | `16` ~ `30` | 設定溫度（°C） |
| `homeassistant/climate/gree/set/power` | `ON` / `OFF` | 開關 |

### SDL SL-FDC16A 電風扇

Topic：`homeassistant/fan/sdl/set/button`

| Payload | 功能 |
|---------|------|
| `power` | 開關 |
| `mode` | 切換模式 |
| `speed_up` | 風速加 |
| `speed_dn` | 風速減 |
| `swing` | 擺頭 |
| `timer` | 定時 |
| `sleep` | 睡眠模式 |

### SDL 電風扇電源狀態

HA 裡有兩個 switch entity，皆顯示同一個狀態：

| HA Entity | Command Topic | 行為 |
|-----------|--------------|------|
| 電風扇電源 | `homeassistant/switch/sdl_power/set` | 發 IR 訊號 **並** 更新狀態 |
| 電風扇狀態同步 | `homeassistant/switch/sdl_power_sync/set` | 只更新狀態，**不發** IR（用於手動對齊實際狀態） |

State Topic（兩者共用）：`homeassistant/switch/sdl_power/state`（`ON` / `OFF`，retain）

狀態更新來源：
- ESP32 開機時從 broker retained 訊息自動恢復上次狀態
- 實體遙控器按 power → KY-022 接收後自動 toggle（發射後 500ms 內的反射訊號會被忽略，避免 double-toggle）

---

## Home Assistant 整合

ESP32 上線後自動向 HA 發送 MQTT Discovery，無需手動設定。  
可用性狀態：`homeassistant/sensor/esp32_ir/availability`（`online` / `offline`）
