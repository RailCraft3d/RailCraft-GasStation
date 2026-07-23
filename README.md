# RailCraft Gasstation

Arduino firmware for a model railway petrol-station price sign using an ESP32-C6 and an SSD1306 OLED with 128 × 32 pixels.

The display is mounted in portrait orientation and shows four configurable price lines. Prices and the display style are configured through a RailCraft-branded web interface and remain visible even when Wi-Fi has not yet been configured.

## Features

- ESP32-C6 firmware for the Arduino IDE
- 0.91-inch SSD1306 I²C OLED, 128 × 32 pixels
- Portrait display layout for a model railway gas station price sign
- Four configurable price lines: Line 1, Line 2, Line 3 and Line 4
- Five selectable international display formats
- Captive Wi-Fi setup with no credentials stored in the source code
- Device-specific setup network: `RailCraft-Setup-XXXXXX`
- Web interface at `http://RailCraft-Gasstation-XXXXXX.local/`
- Persistent settings stored in ESP32 NVS/Preferences
- Wi-Fi reset from the web interface

## Display formats

The admin interface provides five display styles:

| Format | Example | Notes |
| --- | --- | --- |
| Germany | `1,72⁹` | Two large decimals plus a small final 9 |
| Europe, 3 decimals | `1,729` | Three regular decimals |
| Denmark/Scandinavia | `16,59` | Up to two integer digits and two decimals |
| USA | `3.59 9/10` | Two large decimals plus a small 9/10 fraction |
| Cent/Pence per litre | `175.5` | Up to three integer digits and one decimal |

The web form accepts both comma and period as decimal separator where appropriate. For the Germany and USA formats, entering only two decimals is accepted; the final small 9 is added automatically.

## Hardware

- ESP32-C6 board
- SSD1306-compatible I²C OLED, 128 × 32 pixels, four pins
- USB cable for programming and power

## Wiring

Use 3.3 V for the display. Pin order varies between OLED modules, so follow the labels printed on the module rather than its physical pin order.

| OLED | ESP32-C6 |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| SDA | GPIO 19 |
| SCL | GPIO 20 |

The default I²C address is `0x3C`.

If your ESP32-C6 board uses different I²C pins, change these two values near the top of `RailCraft-GasStation.ino`:

```cpp
#define RAILCRAFT_OLED_SDA 19
#define RAILCRAFT_OLED_SCL 20
```

## Open and upload with Arduino IDE

1. Download this repository as a ZIP file and extract it. Keep the folder name `RailCraft-GasStation` unchanged.
2. Open `RailCraft-GasStation.ino` in the Arduino IDE.
3. Install **esp32 by Espressif Systems** through the Boards Manager.
4. Install these libraries through the Library Manager:
   - **WiFiManager** by tzapu
   - **Adafruit SSD1306** by Adafruit
   - **Adafruit GFX Library** by Adafruit
5. Select the matching ESP32-C6 board under **Tools → Board**.
6. Select the board's COM port and click **Upload**.

The versions used during development were WiFiManager 2.0.17, Adafruit SSD1306 2.5.17, Adafruit GFX Library 1.12.6 and ESP32 core 3.3.10.

## First Wi-Fi setup

1. Power on the board.
2. Connect a phone or computer to `RailCraft-Setup-XXXXXX`.
3. If the setup page does not open automatically, visit `http://192.168.4.1/`.
4. Select the local Wi-Fi network and enter its password.
5. Open `http://RailCraft-Gasstation-XXXXXX.local/` after the device connects.

`XXXXXX` is derived from the chip ID and therefore differs for every device. The router's network overview can be used to find the assigned IP address if `.local` name resolution is unavailable.

## Configure prices

Open the web interface and choose the display format first. Then enter values for Line 1 through Line 4 using the example shown for the selected format.

The prices are shown immediately after startup, independently of the Wi-Fi connection state. They are stored in NVS/Preferences, so saving does not depend on a LittleFS or SPIFFS partition scheme.

## Repository layout

```text
RailCraft-GasStation/
├── RailCraft-GasStation.ino
├── README.md
├── LICENSE
├── THIRD_PARTY_LICENSES.md
└── .gitignore
```

## License

The RailCraft Gasstation source code is available under the MIT License. See [LICENSE](LICENSE). Third-party components and their licenses are documented in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
