[![Stand With Ukraine](https://raw.githubusercontent.com/vshymanskyy/StandWithUkraine/main/banner-direct-team.svg)](https://stand-with-ukraine.pp.ua)


# I2C Protocol Adapter for GGreg20_V3 Geiger Counter (ESP32-S3 / ESPHome)

An open-source hardware-software bridge built on **ESP32-S3** and **ESPHome** (ESP-IDF framework) that converts the standard pulse output of the [**GGreg20_V3 Ionizing Radiation Detector**](https://iot-devices.com.ua/en/product/ggreg20_v3-ionizing-radiation-detector-with-geiger-tube-sbm-20/) into a standardized **I2C Slave** device (`0x66`).

Designed for seamless plug-and-play compatibility with **Meshtastic** nodes, **Arduino** projects, **MicroPython** (ESP8266/ESP32), **Raspberry Pi**, and **Home Assistant**, this adapter eliminates the need to handle hardware interrupts (ISRs) or sliding-window radiation math on your host controller.

<img width="1500" height="1000" alt="GGreg20_V3-I2C-protocol-adapter" src="https://github.com/user-attachments/assets/0097479f-d4eb-45fc-81a8-c695630a0526" />


## 1. Overview & Design Philosophy

### 1.1. Product Background (`GGreg20_V3` Ionizing Radiation Detector)

The [**GGreg20_V3**](https://iot-devices.com.ua/en/product/ggreg20_v3-ionizing-radiation-detector-with-geiger-tube-sbm-20/) by IoT-devices LLC is a compact, low-power Geiger-Müller counter module equipped with a high-voltage converter and a standard digital pulse output (`PULSE`). By default, units are shipped either bundled with a **J305** Geiger-Müller tube or without a tube so users can install their own **SBM-20** or compatible tube.

### 1.2. Why `GGreg20_V3` Has No Native I2C Interface (And How This Adapter Bridges the Gap)

A common question from makers is why the `GGreg20_V3` hardware module outputs raw pulses instead of speaking I2C natively. Adding a dedicated microcontroller directly onto the sensor board would restrict voltage compatibility, increase baseline cost, and limit flexibility for users who prefer direct GPIO/interrupt counting.

* Read the full engineering rationale here: [**Why We Didn't Add the I2C Interface to the GGreg20_V3 Module**](https://iot-devices.com.ua/en/why-we-didnt-add-the-i2c-interface-to-the-ggreg20_v3-module)

This repository provides the official external **I2C Protocol Adapter** for systems that *do* require an I2C bus interface—such as Meshtastic telemetry nodes or timing-sensitive microcontroller builds—while keeping the `GGreg20_V3` hardware untouched.

### 1.3. Two Ways to Use `GGreg20_V3` on Arduino (Native Interrupts Library vs. I2C Adapter)

Depending on your Arduino project architecture, you have two ways to integrate `GGreg20_V3`:

1. **Direct GPIO & Hardware Interrupts (Official Arduino Library):** If your MCU has free external interrupt pins (`INT0`/`INT1`) and no strict blocking routines, you can connect `GGreg20_V3` directly using our dedicated library released in 2022: [**GGreg20_V3 Arduino Library**](https://docs.arduino.cc/libraries/ggreg20_v3/).
2. **Via This I2C Adapter (Zero Interrupts Required):** On Arduino boards with limited interrupt pins, or in sketches heavily loaded with displays, radio transceivers, or addressable LED strips where `noInterrupts()` sections cause missed Geiger pulses, offloading pulse counting to this ESP32-S3 adapter completely solves timing conflicts. Your Arduino simply polls pre-calculated radiation values over `<Wire.h>`.

### 1.4. Plug-and-Play Integration with Meshtastic & Other I2C Hosts

Meshtastic firmware does not support counting raw Geiger pulses on a GPIO pin out of the box, but it includes native I2C telemetry support for ionizing radiation sensors at default address `0x66`. By analyzing the official Meshtastic firmware source code and its integrated I2C radiation sensor driver library, we implemented full register-level protocol compatibility—enabling instant radiation telemetry on any 3.3V Meshtastic node without modifying Meshtastic firmware.

<img width="1612" height="1035" alt="i2c-ggreg20v3-i2c-adapter-real-tests-2026-11-19_193240" src="https://github.com/user-attachments/assets/58b260f7-95a6-4de9-a2b1-d01d6956690a" />


## 2. MCU & Framework Selection: Why ESP32-S3 + ESPHome?

### 2.1. Why Not ESP8266 as an I2C Slave? (No Hardware I2C & Byte Drops in Multi-Byte Reads)

During initial prototyping, we tested implementing the I2C Slave on an ESP8266. However, **the ESP8266 lacks a hardware I2C peripheral** and relies entirely on bit-banged software I2C. Under sequential multi-byte I2C read transactions (such as reading 3-byte radiation intensity registers `0x03–0x05` or `0x06–0x08`), the ESP8266 frequently drops bytes and violates strict I2C clock-stretching timing.

Because the **ESP32-S3** features a true **hardware I2C Slave controller** driven via the ESP-IDF driver, it handles multi-byte sequential polling reliably at 100 kHz without dropping data. *(Note: ESP8266 handles the **I2C Master** role reliably, which is why we include NodeMCU Lua and MicroPython examples in Section 6 as convenient bench-testing masters to emulate a Meshtastic host).*

### 2.2. Why Not ATtiny85? (GPIO Limits & Dedicated Programmer Overhead)

While an 8-pin MCU like the ATtiny85 offers ultra-low power consumption, it has severe drawbacks for an open, user-friendly maker project:

* Only 8 pins total (leaving virtually no spare GPIOs for auxiliary HV power control, buzzer gating, status LEDs, or user buttons).
* Requires an external ISP programmer (or wiring an Arduino UNO as ISP) just to flash the firmware, creating an unnecessary barrier for beginners.

### 2.3. Why ESP32-S3 + Open ESPHome YAML Beats Pre-compiled Binaries

* **Ubiquitous Hardware:** Standard ESP32-S3 development boards (such as the Waveshare ESP32-S3-DevKitC-1-N8R8) are inexpensive, widely available, and already sitting in most makers' parts drawers.
* **Transparency & Customizability:** Distributing closed pre-compiled `.bin` files forces users to accept hardcoded pins and settings. Building the project on **ESPHome** keeps the entire configuration open, readable, and effortless to customize—you can change GPIOs, default tube sensitivity, or Wi-Fi credentials in YAML and re-flash over USB or OTA in minutes.

### 2.4. Built-in Telemetry & Live Debugging in Home Assistant

Because the adapter runs on ESPHome, connecting it to Home Assistant (optional, Wi-Fi can be disabled anytime) gives you a live visual dashboard of raw CPM, dynamic/static dose rates (`µSv/h` and `µR/h`), unread pulse counters, and direct read/write access to I2C configuration registers (`0x00`, `0x01`, `0x10`, `0x12–0x13`).

## 3. Power Architecture, Wiring & Critical Safety Rules

### 3.1. System Architecture & Single Power Chain Diagram

```mermaid
flowchart LR
    subgraph Host["I2C Master Host (3.3V Logic)"]
        M_MCU["Meshtastic Node /<br/>Arduino / MicroPython"]
    end

    subgraph Adapter["I2C Protocol Adapter (ESP32-S3 Slave)"]
        S_I2C["Hardware I2C Slave<br/>Addr: 0x66 (SDA: GPIO8, SCL: GPIO9)"]
        S_PCNT["Hardware PCNT<br/>Pulse Input: GPIO4"]
        S_CTRL["Optional Gating<br/>HV: GPIO5 | Buzz: GPIO6"]
        S_BTN["BOOT Button (GPIO0)<br/>& RGB LED (GPIO38)"]
    end

    subgraph Sensor["Geiger Counter Module"]
        GG["GGreg20_V3<br/>(J305 / SBM-20 Tube)"]
    end

    M_MCU -- "3.3V Power (Pin-to-Pin)" --> Adapter
    M_MCU <== "I2C Bus (3.3V SDA / SCL + GND)" ==> S_I2C
    Adapter -- "3.3V Power + GND" --> GG
    GG -- "Active-Low Pulses" --> S_PCNT
    S_CTRL -. "Optional MOSFET/Relay" .-> GG
```

### 3.2. Single Power Chain Rule (`Master 3.3V -> ESP32-S3 Slave -> GGreg20_V3`)

For reliable operation and clean I2C signal integrity, **all three devices must share a single cascaded 3.3V power chain**:

1. The **I2C Master Host** (e.g., Meshtastic node) supplies **3.3V** and **GND** directly to the `3V3` and `GND` pins of the **ESP32-S3 Slave**.
2. The **ESP32-S3 Slave** supplies **3.3V** and **GND** from its pins to the `VCC` and `GND` pins of the **GGreg20_V3** module.

This guarantees a solid common ground (`GND`), identical 3.3V logic levels across the I2C bus and pulse line, and synchronized power-up/power-down behavior.

### 3.3. Why Dual Power Sources (USB + Host) Are Strictly Prohibited

> [!CAUTION]
> **CRITICAL HARDWARE SAFETY RULE:**
> **NEVER** power the ESP32-S3 Slave via its USB port while it is connected to an independently powered I2C Master Host (and do not power the `GGreg20_V3` from a separate power supply).
>
> * Connecting two separate power supplies creates ground loops, voltage potential differences between 3.3V rails, and reverse current back-feeding through the I2C pull-ups or LDO regulators.
> * This will cause unstable I2C communication, corrupted pulse counts, brownout resets, or permanent damage to the GPIO pins of your Master or Slave board.
> * **Always unplug the USB cable from the ESP32-S3 after flashing** before wiring it to your I2C Master Host.

### 3.4. Pinout & Connection Table

| From Device & Pin | To Device & Pin | Signal / Purpose | Notes |
| :--- | :--- | :--- | :--- |
| **Host** `3V3` | **ESP32-S3** `3V3` | 3.3V Power Supply | Must supply $\ge 100\text{ mA}$ total |
| **Host** `GND` | **ESP32-S3** `GND` | Common Ground | Mandatory shared reference |
| **Host** `SDA` | **ESP32-S3** `GPIO8` | I2C Data (`SDA`) | 3.3V logic (use level shifter for 5V Arduino) |
| **Host** `SCL` | **ESP32-S3** `GPIO9` | I2C Clock (`SCL`) | 3.3V logic (use level shifter for 5V Arduino) |
| **ESP32-S3** `3V3` | **GGreg20_V3** `VCC` | 3.3V Sensor Power | Powered downstream from Slave |
| **ESP32-S3** `GND` | **GGreg20_V3** `GND` | Sensor Ground | Common ground |
| **GGreg20_V3** `PULSE` | **ESP32-S3** `GPIO4` | Geiger Pulse Output | Falling-edge hardware `PCNT` with 13 µs filter |
| **ESP32-S3** `GPIO5` | *External Switch (Opt.)* | HV Power Gate (`Reg 0x11`) | High (`1`) = ON; controls MOSFET/relay if fitted |
| **ESP32-S3** `GPIO6` | *External Switch (Opt.)* | Buzzer/LED Gate (`Reg 0x14`) | High (`1`) = ENABLED; controls indicator if fitted |

*(Note: While internal pull-ups are enabled on `GPIO8` and `GPIO9`, external **4.7 kΩ pull-up resistors** to `3.3V` on `SDA` and `SCL` are recommended for reliable I2C communication over longer wires. If connecting to a 5V board like an Arduino UNO/Nano, you **must** use a bidirectional 3.3V-to-5V I2C logic level converter).*

<img width="3133" height="1455" alt="GGreg20_V3-I2C-ESP32-S3-Meshtastic-WiringDiagram" src="https://github.com/user-attachments/assets/c2722af6-c0e9-43b7-a220-9863fe0069ee" />


### 3.5. Power Consumption Benchmarks (~80 mA Total at 3.3V)

In our standalone testing article [**GGreg20_V3 Energy Consumption Testing**](https://iot-devices.com.ua/en/ggreg20_v3-geiger-counter-energy-consumption-testing/), the `GGreg20_V3` module alone draws roughly 57 mA at 3.3V under typical conditions.

When paired together in this adapter configuration at **3.3V** (with the ESP32-S3 CPU downclocked to **80 MHz**, PSRAM disabled, no external USB-UART bridge powered, and **Wi-Fi turned OFF**):

* **ESP32-S3 Slave Controller:** ~40 mA
* **GGreg20_V3 Sensor Module:** ~40 mA
* **Combined Total System Draw:** **~80 mA at 3.3V** (~264 mW)

Make sure the 3.3V regulator on your Meshtastic or host board can comfortably supply at least **100–150 mA** of continuous current.

## 4. Quick Start: Building & Flashing via ESPHome

### 4.1. Setting Up the ESPHome Build Environment

To compile and flash this firmware, you only need a standard **ESPHome** environment. Rather than duplicating installation steps that may change as tools evolve, we recommend following the **official ESPHome documentation**, which is always up-to-date and covers all supported deployment methods:

* **Home Assistant Add-on (ESPHome Device Builder):** The easiest graphical way to manage YAML configurations, compile firmware, and flash boards directly from your browser.
* **Command Line Interface (Python `pip`):** Lightweight local installation on Windows, macOS, or Linux (`pip install esphome`) for compiling and flashing via terminal.
* **Docker Container:** Isolated, zero-dependency CLI or Web Dashboard deployment on any Docker host.

**Official ESPHome Resources:**

* [**ESPHome Official Website & Documentation**](https://esphome.io/)
* [**Getting Started with ESPHome & Home Assistant**](https://esphome.io/guides/getting_started_hassio/)
* [**Installing ESPHome Locally (CLI & Docker Guides)**](https://esphome.io/guides/installing_esphome/)

*(Note: The first compilation of an ESP-IDF project downloads the required toolchain and framework packages automatically, which may take a few minutes depending on your internet connection and CPU speed; subsequent builds take only seconds).*

### 4.2. Required Project Files

Place both files from this repository into the same ESPHome configuration directory (for example, `/config/esphome/` in Home Assistant or your local ESPHome working folder):

1. `ggreg20v3-i2c-ada-esp32s3.yaml` — Main ESPHome configuration (pulse counter, sliding windows, button actions, NVS register persistence, and Home Assistant entities).
2. `ggreg20_i2c_adapter.h` — C++ hardware I2C Slave driver (`I2C_NUM_0`) and I2C register map implementation.

*(Remember to create or update your `secrets.yaml` with `wifi_ssid` and `wifi_password` if you plan to use Wi-Fi / Home Assistant).*

### 4.3. Initial USB Flash & Subsequent OTA Updates

1. Connect the **ESP32-S3** alone to your computer via USB (disconnected from the Master Host).
2. Compile and upload the firmware using the ESPHome Dashboard (**Install -> Plug into this computer**) or via CLI:
   ```bash
   esphome run ggreg20v3-i2c-ada-esp32s3.yaml
   ```
3. Once flashed, **disconnect the USB cable** and wire the ESP32-S3 into your 3.3V Master Host power chain.
4. For future configuration tweaks, you can temporarily enable Wi-Fi using the `BOOT` button and push updates Over-The-Air (**OTA**).

## 5. Physical Controls & Onboard LED Status

The onboard `BOOT` button (`GPIO0`) and WS2812 RGB LED (`GPIO38`) provide standalone control and visual feedback without needing a screen or Home Assistant connection.

### 5.1. Button Control & LED Feedback Diagram

```mermaid
flowchart LR
    BTN["Onboard BOOT Button<br/>(GPIO0)"]
    
    BTN -- "Short Press (< 1s)" --> SIM["Toggle Simulation Mode<br/>(20–30 CPM, Volatile / No NVS)"]
    SIM -- "Enabled" --> LED_B1["Blue Flash (250 ms)"]
    SIM -- "Disabled" --> LED_B2["Blue Flash (80 ms)"]

    BTN -- "Long Press (> 3s)" --> WIFI["Toggle Wi-Fi Radio<br/>(Saved in NVS Flash)"]
    WIFI -- "Disabled (Low Power)" --> LED_R["1 Long Red Flash (1200 ms)"]
    WIFI -- "Enabled" --> LED_G["3 Short Green Flashes (3 x 150 ms)"]
```

### 5.2. Short Press (`BOOT` < 1s): Diagnostic Simulation Mode (Volatile)

* **Action:** Toggles synthetic radiation pulse generation (~20–30 CPM) on or off.
* **Persistence:** **Volatile (not saved to NVS)** — always resets to `OFF` on reboot so real measurements resume automatically.
* **LED Feedback:** Single **Blue** flash (`250 ms` when enabled, `80 ms` when disabled).
* **Use Case:** Ideal for verifying I2C wiring, Meshtastic telemetry packets, or host sketches without needing a radioactive test source.

### 5.3. Long Press (`BOOT` > 3s): Wi-Fi Power-Saving Toggle (Saved in NVS)

* **Action:** Completely enables or disables the ESP32-S3 Wi-Fi radio.
* **Persistence:** **Saved in NVS** — survives reboots and power cycles.
* **LED Feedback:**
  * **1 long Red flash (`1200 ms`):** Wi-Fi **DISABLED** (recommended for battery-powered Meshtastic nodes to hold total consumption around ~80 mA).
  * **3 short Green flashes (`150 ms` each):** Wi-Fi **ENABLED** (for Home Assistant telemetry or OTA firmware updates).

## 6. Host Integration & Code Examples

### 6.1. Meshtastic Node Configuration (3.3V I2C Bus)

1. Wire `SDA` (`GPIO8`), `SCL` (`GPIO9`), `3V3`, and `GND` to the I2C sensor header on your Meshtastic board.
2. Disable Wi-Fi on the adapter (`BOOT` > 3s -> Red LED flash) to save power.
3. In the Meshtastic mobile app or Web UI, open **Radio Configuration -> Telemetry** and enable **Environment / Radiation Telemetry** (Meshtastic automatically scans I2C address `0x66` using its built-in radiation sensor driver and reads the 500s static dose register `0x06–0x08`).

### 6.2. Arduino I2C Master Example (`<Wire.h>` C++ Sketch)

This minimal sketch reads the 24-bit static radiation intensity (`0x06–0x08`) and 16-bit unread pulse counter (`0x09–0x0A`) every 5 seconds without using any interrupts on the Arduino.

```cpp
#include <Wire.h>

#define ADAPTER_I2C_ADDR 0x66
#define REG_DYN_INTENSITY 0x03   // 3 bytes: T < 123s dynamic dose (0.1 uR/h)
#define REG_STAT_INTENSITY 0x06  // 3 bytes: T = 500s static dose (0.1 uR/h)
#define REG_UNREAD_PULSES 0x09   // 2 bytes: pulses since last read (auto-clears)

uint32_t readRegister24(uint8_t regAddr) {
  Wire.beginTransmission(ADAPTER_I2C_ADDR);
  Wire.write(regAddr);
  if (Wire.endTransmission(false) != 0) {
    return 0xFFFFFFFF; // I2C bus error
  }

  if (Wire.requestFrom((uint8_t)ADAPTER_I2C_ADDR, (uint8_t)3) == 3) {
    uint32_t msb = Wire.read();
    uint32_t mid = Wire.read();
    uint32_t lsb = Wire.read();
    return (msb << 16) | (mid << 8) | lsb;
  }
  return 0xFFFFFFFF;
}

uint16_t readRegister16(uint8_t regAddr) {
  Wire.beginTransmission(ADAPTER_I2C_ADDR);
  Wire.write(regAddr);
  if (Wire.endTransmission(false) != 0) {
    return 0xFFFF;
  }

  if (Wire.requestFrom((uint8_t)ADAPTER_I2C_ADDR, (uint8_t)2) == 2) {
    uint16_t msb = Wire.read();
    uint16_t lsb = Wire.read();
    return (msb << 8) | lsb;
  }
  return 0xFFFF;
}

void setup() {
  Serial.begin(115200);
  Wire.begin();
  Wire.setClock(100000); // 100 kHz standard I2C
  Serial.println("GGreg20_V3 I2C Master Reader Initialized");
}

void loop() {
  uint32_t raw_dyn = readRegister24(REG_DYN_INTENSITY);
  uint32_t raw_stat = readRegister24(REG_STAT_INTENSITY);
  uint16_t pulses = readRegister16(REG_UNREAD_PULSES);

  if (raw_stat != 0xFFFFFFFF) {
    // Registers store intensity in units of 0.1 uR/h
    float dose_dyn_uRh = raw_dyn * 0.1f;
    float dose_stat_uRh = raw_stat * 0.1f;
    float dose_stat_uSvh = dose_stat_uRh * 0.01f; // 1 uR/h = 0.01 uSv/h

    Serial.print("Dynamic: ");
    Serial.print(dose_dyn_uRh, 1);
    Serial.print(" uR/h | Static: ");
    Serial.print(dose_stat_uRh, 1);
    Serial.print(" uR/h (");
    Serial.print(dose_stat_uSvh, 3);
    Serial.print(" uSv/h) | New Pulses: ");
    Serial.println(pulses);
  } else {
    Serial.println("I2C Read Error - check wiring and 3.3V power");
  }

  delay(5000);
}
```

### 6.3. MicroPython I2C Master Example (`machine.I2C` for ESP8266 / ESP32)

This MicroPython script works on both **ESP8266** and **ESP32** boards acting as a 3.3V I2C Master host. Adjust `SDA_PIN` and `SCL_PIN` to match your board (e.g., `SDA=4, SCL=5` on ESP8266 or `SDA=8, SCL=9` on ESP32-S3).

```python
import time
from machine import I2C, Pin

DEV_ADDR = 0x66
SDA_PIN = 4  # GPIO4 (D2 on ESP8266)
SCL_PIN = 5  # GPIO5 (D1 on ESP8266)

i2c = I2C(scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=100000)

def read_regs(reg, length):
    i2c.writeto(DEV_ADDR, bytes([reg]))
    return i2c.readfrom(DEV_ADDR, length)

def write_reg(reg, data_bytes):
    i2c.writeto(DEV_ADDR, bytes([reg]) + bytes(data_bytes))

# Verify Device ID (0x00 -> 0x7D) and Firmware Version (0x01 -> 0x02)
try:
    header = read_regs(0x00, 2)
    print(f"Connected! Device ID: 0x{header[0]:02X}, FW Version: {header[1]}")
except OSError:
    print("Adapter not found at 0x66!")

# Poll dynamic dose (0x03..0x05), static dose (0x06..0x08), and unread pulses (0x09..0x0A)
while True:
    try:
        buf = read_regs(0x03, 8)  # Burst read 8 bytes starting at 0x03
        dyn_raw = (buf[0] << 16) | (buf[1] << 8) | buf[2]
        stat_raw = (buf[3] << 16) | (buf[4] << 8) | buf[5]
        pulses = (buf[6] << 8) | buf[7]

        dyn_uRh = dyn_raw * 0.1
        stat_uRh = stat_raw * 0.1
        stat_uSvh = stat_uRh * 0.01

        print(
            f"Dyn: {dyn_uRh:.1f} uR/h | "
            f"Stat: {stat_uRh:.1f} uR/h ({stat_uSvh:.3f} uSv/h) | "
            f"Unread pulses: {pulses}"
        )
    except OSError as err:
        print("I2C read error:", err)

    time.sleep(5)
```

### 6.4. NodeMCU (ESP8266) as a Testbench I2C Master (Lua Script Emulating Meshtastic)

Because an ESP8266 running NodeMCU firmware works reliably as an **I2C Master**, it also serves as a convenient bench tool to emulate a Meshtastic host polling the ESP32-S3 adapter. Save this script as `i2c_master_test.lua` on your NodeMCU board:

```lua
-- NodeMCU (ESP8266) I2C Master Testbench for GGreg20_V3 I2C Adapter
local I2C_ID   = 0
local SDA_PIN  = 2      -- GPIO4 (D2 on NodeMCU)
local SCL_PIN  = 1      -- GPIO5 (D1 on NodeMCU)
local DEV_ADDR = 0x66

i2c.setup(I2C_ID, SDA_PIN, SCL_PIN, i2c.SLOW)

local function read_regs(reg, len)
  i2c.start(I2C_ID)
  if not i2c.address(I2C_ID, DEV_ADDR, i2c.TRANSMITTER) then
    i2c.stop(I2C_ID)
    return nil
  end
  i2c.write(I2C_ID, reg)
  i2c.stop(I2C_ID)

  i2c.start(I2C_ID)
  if not i2c.address(I2C_ID, DEV_ADDR, i2c.RECEIVER) then
    i2c.stop(I2C_ID)
    return nil
  end
  local data = i2c.read(I2C_ID, len)
  i2c.stop(I2C_ID)
  return data
end

-- Helper function to write configuration registers (e.g. sensitivity)
function write_reg(reg, ...)
  local bytes = {...}
  i2c.start(I2C_ID)
  i2c.address(I2C_ID, DEV_ADDR, i2c.TRANSMITTER)
  i2c.write(I2C_ID, reg, unpack(bytes))
  i2c.stop(I2C_ID)
end

-- Verify Device ID (0x00 -> 0x7D) and Firmware Version (0x01 -> 0x02)
local id_bytes = read_regs(0x00, 2)
if id_bytes then
  local dev_id, fw_ver = string.byte(id_bytes, 1, 2)
  print(string.format("Connected! Device ID: 0x%02X, FW Version: %d", dev_id, fw_ver))
else
  print("Adapter not found at 0x66!")
end

-- Poll dynamic dose (0x03..0x05), static dose (0x06..0x08), and unread pulses (0x09..0x0A) every 5s
tmr.create():alarm(5000, tmr.ALARM_AUTO, function()
  local buf = read_regs(0x03, 8) -- Burst read 8 bytes starting from 0x03
  if buf and #buf == 8 then
    local b0, b1, b2, b3, b4, b5, b6, b7 = string.byte(buf, 1, 8)
    local dyn_raw  = b0 * 65536 + b1 * 256 + b2
    local stat_raw = b3 * 65536 + b4 * 256 + b5
    local pulses   = b6 * 256 + b7

    print(string.format(
      "Dyn: %.1f uR/h | Stat: %.1f uR/h (%.3f uSv/h) | Unread pulses: %d",
      dyn_raw * 0.1, stat_raw * 0.1, stat_raw * 0.001, pulses
    ))
  else
    print("I2C burst read failed")
  end
end)
```

### 6.5. Home Assistant Entities, Configuration & Diagnostics

When Wi-Fi is enabled and the node is added to Home Assistant via the ESPHome integration, the following entities are exposed:

* **Sensors:** `Raw CPM (1m)`, `Radiation Dose Dynamic (60s)` (`µSv/h` and `µR/h`), `Radiation Dose Static (500s)` (`µSv/h` and `µR/h`).
* **Diagnostic Sensors:** `I2C Reg 0x03-0x05 Dynamic (0.1 µR)`, `I2C Reg 0x06-0x08 Static (0.1 µR)`, `I2C Reg 0x09-0x0A Unread Pulses`.
* **Switches:** `Diagnostic Simulation Mode (20-30 CPM)`, `GGreg20_V3 HV Power (Reg 0x11)`, `Indication LED & Buzzer (Reg 0x14)`.
* **Configuration Inputs (Range-Validated & Saved in NVS):** `I2C Reg 0x00 Device ID` (`0–255`), `I2C Reg 0x01 Firmware Version` (`0–255`), `I2C Reg 0x10 Device Address` (`3–119`), `I2C Reg 0x12-0x13 Sensor Sensitivity` (`0–510 imp/µR`).

## 7. Technical Reference

### 7.1. I2C Bus Transaction Sequence Diagram

```mermaid
sequenceDiagram
    participant Master as I2C Master (Meshtastic / Arduino / Python / Lua)
    participant Slave as ESP32-S3 I2C Slave (0x66)

    Note over Master,Slave: Standard Multi-Byte Register Read (e.g., Static Dose 0x06..0x08)
    Master->>Slave: START + Addr(0x66, W) + RegPointer(0x06) + STOP/RESTART
    Slave->>Slave: Load TX FIFO from registers[0x06..0x14]
    Master->>Slave: START + Addr(0x66, R)
    Slave-->>Master: Byte 0 (0x06 MSB) + ACK
    Slave-->>Master: Byte 1 (0x07 MID) + ACK
    Slave-->>Master: Byte 2 (0x08 LSB) + NACK
    Master->>Slave: STOP

    Note over Master,Slave: Unread Pulse Counter Read (0x09..0x0A)
    Master->>Slave: START + Addr(0x66, W) + RegPointer(0x09) + RESTART
    Slave->>Slave: Snapshot unread_pulses & atomic reset to 0
    Master->>Slave: START + Addr(0x66, R) -> Read 2 Bytes + STOP
```

### 7.2. I2C Register Map (`0x00` – `0x14`)

The adapter implements the full 21-byte I2C register map matching the radiation telemetry protocol supported by the Meshtastic firmware:

| Address | Size | Access | Valid Range | Default | Description & Units |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `0x00` | 8-bit | R | `0x00` – `0xFF` | `0x7D` (`125`) | Device ID |
| `0x01` | 8-bit | R | `0` – `255` | `0x02` (`2`) | Firmware Version |
| `0x02` | 8-bit | — | — | `0x00` | Reserved |
| `0x03–0x05` | 24-bit | R | `0` – `1,440,000` | `0` | Dynamic Radiation Intensity ($T < 123\text{ s}$), Big-Endian, in `0.1 µR/h` |
| `0x06–0x08` | 24-bit | R | `0` – `1,440,000` | `0` | Static Radiation Intensity ($T = 500\text{ s}$), Big-Endian, in `0.1 µR/h` |
| `0x09–0x0A` | 16-bit | R | `0` – `65,535` | `0` | Unread Pulse Counter (Big-Endian; auto-resets to `0` upon read) |
| `0x0B` | 8-bit | — | — | `0x00` | Reserved |
| `0x0C` | 8-bit | R/W | `0` / `1` | `0` | Low-Power Mode flag (`0` = Normal, `1` = Low Power) |
| `0x0D–0x0F` | 24-bit | — | — | `0x00` | Reserved |
| `0x10` | 8-bit | R/W | `0x03` – `0x77` | `0x66` (`102`) | I2C Slave Address (validated & persisted in NVS) |
| `0x11` | 8-bit | R/W | `0` / `1` | `1` | HV Generator / `GGreg20_V3` Power Enable (`1` = ON, drives `GPIO5`) |
| `0x12–0x13` | 16-bit | R/W | `0` – `510` | `159` (`0x009F`) | Tube Sensitivity in `imp/µR`, **Little-Endian** (`0x12` = LSB, `0x13` = MSB) |
| `0x14` | 8-bit | R/W | `0` / `1` | `1` | Indication LED & Buzzer Enable (`1` = ENABLED, drives `GPIO6`) |

*(Note: Out-of-range values written to `0x10` or `0x12–0x13` either via I2C or Home Assistant are automatically rejected and never saved to NVS).*

### 7.3. Tube Sensitivity & Conversion Factors (`J305` vs. `SBM-20` Technical Notes)

In the register map (`0x12–0x13`), tube sensitivity $S$ is specified in **impulses per microroentgen** ($\text{imp}/\mu\text{R}$), which equals the number of counts registered per minute ($\text{CPM}$) at an exposure rate of $60\ \mu\text{R/h}$ ($0.6\ \mu\text{Sv/h}$):

$$\text{Dose Rate } [\mu\text{R/h}] = \text{CPM} \times \frac{60}{S}, \qquad \text{Dose Rate } [\mu\text{Sv/h}] = \text{CPM} \times \frac{0.6}{S}$$

* **Default Tube — `J305` (`S = 159 imp/µR`):**
  * Conversion factor: $0.6 / 159 \approx 0.00378\ \mu\text{Sv/h}$ per $1\ \text{CPM}$ ($0.378\ \mu\text{R/h}$ per $1\ \text{CPM}$).
  * Technical background: [**Geiger Tube J305 Conversion Factor Technical Note**](https://iot-devices.com.ua/en/geiger-tube-j305-conversion-factor-difference-for-radiation-source-power-and-absorbed-dose-technical-note-en/).
* **Alternative Tube — `SBM-20` (`S = 105 imp/µR`):**
  * Conversion factor: $0.6 / 105 \approx 0.00571\ \mu\text{Sv/h}$ per $1\ \text{CPM}$ ($0.571\ \mu\text{R/h}$ per $1\ \text{CPM}$).
  * If you install an `SBM-20` tube in your `GGreg20_V3`, simply set `I2C Reg 0x12-0x13 Sensor Sensitivity` to `105` in Home Assistant or write `0x69, 0x00` to register `0x12` over I2C.
  * Technical background: [**Technical Note: How to Calculate the Conversion Factor for Geiger Tube SBM-20**](https://iot-devices.com.ua/en/technical-note-how-to-calculate-the-conversion-factor-for-geiger-tube-sbm20/).

### 7.4. Sliding Window Algorithms & Diagram

Every second (`1 Hz` refresh rate), newly counted pulses feed two independent sliding-window integrators:

```mermaid
flowchart TD
    IN["1-Second Pulse Count<br/>(Hardware PCNT GPIO4 or Simulation)"] --> UNREAD["Increment Unread Counter<br/>(Reg 0x09–0x0A)"]
    IN --> DYN_BUF["Dynamic Circular Buffer<br/>(Max Window: 120s, T < 123s)"]
    IN --> STAT_BUF["Static Circular Buffer<br/>(Fixed Window: 500s, T = 500s)"]

    DYN_BUF --> TEST{"3-Sigma Poisson Test<br/>(10s Probe vs. Current Window)"}
    TEST -- "|Short - Expected| > 3σ<br/>(Rapid Jump Up or Down)" --> SHRINK["Shrink Window to Last 10s<br/>(Discard Stale History Immediately)"]
    TEST -- "Stable Background" --> EXPAND["Expand Window by +1s<br/>(Up to 120s Max)"]

    SHRINK --> REG_DYN["Update Reg 0x03–0x05<br/>(Dynamic Search Intensity)"]
    EXPAND --> REG_DYN
    STAT_BUF --> REG_STAT["Update Reg 0x06–0x08<br/>(Static Background Intensity)"]
```

1. **Adaptive Dynamic Window (`0x03–0x05`, $T < 123\text{ s}$):** Designed for local radiation source searching. A 10-second probe window is continuously compared against the current dynamic average using a $3\sigma$ Poisson significance test. When a sudden spike or drop occurs, the window immediately shrinks to the latest 10 seconds to eliminate lag, then gradually widens back to 120 seconds once the level stabilizes.
2. **Static Background Window (`0x06–0x08`, $T = 500\text{ s}$):** A fixed 500-second sliding average providing high statistical precision for long-term environmental background monitoring (used by Meshtastic telemetry).

## 8. Repository Structure

```text
├── README.md                            # Project documentation & wiring guide
├── LICENSE                              # Apache License 2.0
├── ggreg20v3-i2c-ada-esp32s3.yaml       # Main ESPHome YAML configuration
└── ggreg20_i2c_adapter.h                # Hardware I2C Slave driver & register map (C++)
```

## 9. Related Articles, Documentation, Credits & MIT License

* **Hardware & Product Page:** [GGreg20_V3 Ionizing Radiation Detector](https://iot-devices.com.ua/en/product/ggreg20_v3-ionizing-radiation-detector-with-geiger-tube-sbm-20/)
* **Official Arduino Interrupts Library:** [GGreg20_V3 on Arduino Library Registry](https://docs.arduino.cc/libraries/ggreg20_v3/)
* **ESPHome Documentation & Installation:**
  * [ESPHome Official Documentation](https://esphome.io/)
  * [Getting Started with ESPHome & Home Assistant](https://esphome.io/guides/getting_started_hassio/)
  * [Installing ESPHome Locally (CLI & Docker)](https://esphome.io/guides/installing_esphome/)
* **Meshtastic Firmware Reference (I2C Radiation Sensor Implementation):**
  * [Meshtastic EnvironmentTelemetry Module (`EnvironmentTelemetry.cpp`)](https://github.com/meshtastic/firmware/blob/master/src/modules/Telemetry/EnvironmentTelemetry.cpp)
  * [Meshtastic I2C Radiation Sensor Driver (`src/modules/Telemetry/Sensor/`)](https://github.com/meshtastic/firmware/tree/master/src/modules/Telemetry/Sensor)
* **Engineering Articles & Technical Notes:**
  * [Why We Didn't Add the I2C Interface to the GGreg20_V3 Module](https://iot-devices.com.ua/en/why-we-didnt-add-the-i2c-interface-to-the-ggreg20_v3-module)
  * [GGreg20_V3 Geiger Counter Energy Consumption Testing](https://iot-devices.com.ua/en/ggreg20_v3-geiger-counter-energy-consumption-testing/)
  * [Geiger Tube J305 Conversion Factor Technical Note](https://iot-devices.com.ua/en/geiger-tube-j305-conversion-factor-difference-for-radiation-source-power-and-absorbed-dose-technical-note-en/)
  * [How to Calculate the Conversion Factor for Geiger Tube SBM-20](https://iot-devices.com.ua/en/technical-note-how-to-calculate-the-conversion-factor-for-geiger-tube-sbm20/)
* **Credits & Acknowledgments:**
  * Special thanks to **Manuel Lausmann** from the **MESH HESSEN** community for proposing the integration idea and inspiring this Meshtastic-compatible I2C adapter solution.
* **Author & Maintainer:** Developed by **IoT-devices LLC** (Kyiv, Ukraine) — <https://iot-devices.com.ua>
* **License:** Released under the **Apache License 2.0**.
