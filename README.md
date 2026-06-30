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
| `nodemcu-32s` | 主程式（格力冷氣 + SDL 電風扇，需 Home Assistant） |
| `panasonic-web` | Panasonic 冷氣網頁控制（ESP32 TYPE-C，無需 HA） |
| `learn` | 側錄模式（用 KY-022 記錄遙控器訊號） |

```bash
pio run -e nodemcu-32s -t upload    # 舊版 Gree + HA
pio run -e panasonic-web -t upload  # Panasonic 網頁控制版
```

---

## Panasonic 網頁控制版硬體

### 零件清單

| 零件 | 型號 | 說明 |
|------|------|------|
| 開發板 | ESP32 TYPE-C（ESP32-D0WD-V3） | 主控制器 |
| IR 發射 LED | 940nm 紅外線 LED | 發送 IR 訊號給冷氣 |
| IR 接收模組 | KY-022 | 側錄遙控器訊號／診斷用 |
| 電晶體 | 2SD471（NPN） | 驅動 IR LED |
| 限流電阻 | 10Ω | IR LED 串聯限流 |
| 基極電阻 | 1kΩ | 電晶體 B 腳限流 |
| 溫濕度感測器 | DHT11 模組（3 腳版，含上拉電阻） | 室溫偵測，觸發自動開機 |
| 人體感應器 | HC-SR501 PIR 模組 | 偵測是否有人，2 小時無人自動關機 |

### 接線

**電源軌（麵包板）**

| 開發板 | 麵包板 |
|--------|--------|
| 3.3V | 紅軌（+） |
| GND | 藍軌（-） |

所有零件的 VCC 接紅軌、GND 接藍軌，不需要每個都拉回開發板。

**IR 發射電路（同舊版）**

```
3.3V → 10Ω → IR LED+ → IR LED- → 電晶體 C → E → GND
D4 → 1kΩ → 電晶體 B
```

電晶體 2SD471 正面朝自己，腳位由左至右：E、C、B

**KY-022 IR 接收模組**

| KY-022 | 接到 |
|--------|------|
| + / VCC | 紅軌 |
| - / GND | 藍軌 |
| S / OUT | D15 |

**DHT11 溫濕度感測器（3 腳模組版）**

| DHT11 | 接到 |
|-------|------|
| + / VCC | 紅軌 |
| - / GND | 藍軌 |
| S / DATA | D14 |

> 注意：4 腳裸 IC 版需在 DATA 和 VCC 之間加 10kΩ 上拉電阻；3 腳模組版已內建，不需要另外加。

**HC-SR501 人體感應器**

| HC-SR501 | 接到 |
|----------|------|
| VCC | VIN（USB 5V，不能接 3.3V） |
| GND | 藍軌 |
| OUT | D13 |

> HC-SR501 需要 5–12V 供電，ESP32 的 VIN 腳在 USB 供電時輸出 ~5V，直接接 VIN 即可。OUT 輸出為 3.3V 邏輯，ESP32 可直接讀取。

**HC-SR501 模組設定（背面）**

模組背面有兩個旋鈕和一組跳線（3 支針腳）：

| 項目 | 建議設定 | 說明 |
|------|---------|------|
| 跳線（中間） | **H**（Repeatable trigger） | 有人持續在場就持續輸出 HIGH，確保計時不中斷 |
| 延遲旋鈕（右） | 逆時針到底（最短，約 3 秒） | 2 小時無人關機由軟體控制，硬體 delay 越短越好 |
| 靈敏度旋鈕（左） | 依空間調整（中等到最大） | 小空間約 1/2 圈，大空間順時針到底 |

跳線位置：背面有 3 支針腳排成一列，旁邊印有 H / L 標示，將跳線帽套在 **H 那側的兩支針腳**上。

---

## Panasonic 網頁控制版（panasonic-web）

瀏覽器開啟 ESP32 的 IP 即可控制冷氣，不需要 Home Assistant。

### 自動開機規則

| 規則 | 條件 |
|------|------|
| 溫度觸發 | 上班日 07:30～10:00，室溫 > 25°C |
| 定時觸發 | 上班日 08:30 固定開機 |
| 無人關機 | HC-SR501 偵測不到人超過 2 小時，自動關機 |

### 國定假日維護

假日清單寫在 `src/panasonic_web.cpp` 的 `HOLIDAYS[]` 陣列。

**每年年底須更新**，查詢來源：[政府行政機關辦公日曆 data.gov.tw](https://data.gov.tw/dataset/123662)

只需加入**落在週一到週五**的假日（含週末假日的補假）：

**2026 下半年清單（已內建）：**

| 日期 | 節日 | 星期 |
|------|------|------|
| 20260925 | 中秋節 | 五 |
| 20260928 | 教師節 | 一 |
| 20261009 | 國慶補假 | 五 |
| 20261026 | 光復節補假 | 一 |
| 20261225 | 行憲紀念日 | 五 |

**注意事項：**

- **颱風假**：政府 CSV 也不會提前記錄，無法自動處理。颱風天請手動按網頁關機，或直接拔開發板電源。
- **軍人節（9/3）**：屬「特定節日」，只適用軍事機關，一般公司不放假，故未列入陣列，視需求自行加入。
- **補班日**：2026 全年無補班日，若未來有補班，目前程式不會在週六觸發，需另行處理。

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
