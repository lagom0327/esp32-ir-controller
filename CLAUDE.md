# CLAUDE.md

## 專案概述

ESP32 NodeMCU-32S 透過 IR 控制格力冷氣和 SDL SL-FDC16A 電風扇，並透過 MQTT 整合 Home Assistant。

---

## 建置與燒錄

```bash
# 主程式（冷氣 + 電風扇）
pio run -e nodemcu-32s -t upload

# 側錄模式（記錄遙控器 IR 代碼）
pio run -e learn -t upload

# Serial Monitor
pio device monitor
```

IDE 的 clang 警告（`Arduino.h not found`、`uint16_t` unknown 等）是假陽性，PlatformIO 編譯正常，忽略即可。

---

## 設定檔

機密資訊放在 `include/config.h`（gitignore 排除），範本在 `include/config.h.example`。
**不要把帳密寫進 `src/main.cpp`。**

---

## 硬體

| GPIO | 用途 |
|------|------|
| 4    | IR 發射 LED（經 2SD471 NPN 電晶體驅動） |
| 15   | KY-022 IR 接收模組 |

**電晶體電路**（2SD471，正面朝自己腳位由左至右：E、C、B）：
```
3.3V → 10Ω → LED+ → LED− → C → E → GND
GPIO4 → 1kΩ → B
```

---

## 架構重點

### IR 發射
- `irsend`（IRsend）是唯一發射器，冷氣和電風扇共用
- `greeAC`（IRGreeAC）只做狀態編碼，不呼叫 `begin()` 或 `send()`
- 格力冷氣用 `irsend.sendGree()`，SDL 電風扇用 `irsend.sendSymphony()`

### SDL 電風扇 IR 代碼（SYMPHONY 12-bit）

| 常數 | 代碼 | 功能 |
|------|------|------|
| SDL_POWER | 0xD81 | 開關 |
| SDL_MODE | 0xD84 | 模式 |
| SDL_SPEED_UP | 0xD82 | 風速加 |
| SDL_SPEED_DN | 0xDC6 | 風速減 |
| SDL_SWING | 0xD90 | 擺頭 |
| SDL_TIMER | 0xD88 | 定時 |
| SDL_SLEEP | 0xDA0 | 睡眠 |

### SDL 電源狀態（sdlPowerState）

追蹤電風扇開關狀態，有三個來源會更新它：
1. **HA switch（電風扇電源）**：command topic `sdl_power/set`，發 IR 並更新
2. **HA switch（電風扇狀態同步）**：command topic `sdl_power_sync/set`，只更新狀態，不發 IR（用於手動對齊實際狀態）
3. **KY-022 接收實體遙控器**：偵測到 SYMPHONY SDL_POWER → toggle

**自偵測抑制**：`sendSDL()` 發射 SDL_POWER 後記錄 `irSendTime`，loop 裡 IR 接收判斷需 `millis() - irSendTime > 500` 才處理，避免自己發射的訊號被 KY-022 接收導致 double-toggle。

**開機狀態恢復**：重連 MQTT 後訂閱 `sdl_power_state_topic`，broker 的 retained 訊息回來時在 callback 裡恢復狀態（`sdlPowerSynced` flag）。若 2 秒內無 retained 訊息，fallback publish OFF。

### MQTT Discovery

ESP32 連線後自動向 HA 發送 discovery payload，無需手動設定。Discovery config 都在 `reconnect()` 裡的 `client.publish(...config...)` 呼叫。

修改 entity 名稱或新增 entity 時，改 `reconnect()` 裡對應的 JSON 字串，重燒後 HA 自動更新。

---

## MQTT Topic 對照

| Topic | 用途 |
|-------|------|
| `homeassistant/climate/gree/set/mode` | 冷氣模式指令 |
| `homeassistant/climate/gree/set/temp` | 冷氣溫度指令 |
| `homeassistant/climate/gree/set/power` | 冷氣開關指令 |
| `homeassistant/fan/sdl/set/button` | 電風扇按鈕（payload 為按鈕名稱） |
| `homeassistant/switch/sdl_power/state` | 電風扇電源狀態（retain，兩個 switch 共用） |
| `homeassistant/switch/sdl_power/set` | 電風扇電源指令（發 IR） |
| `homeassistant/switch/sdl_power_sync/set` | 電風扇狀態同步指令（不發 IR） |
| `homeassistant/sensor/esp32_ir/availability` | 裝置可用性（online/offline） |
| `homeassistant/sensor/gree_log/state` | Debug log |
