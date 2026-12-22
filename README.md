# IoT Hazard Detection System (ESP32-C5, RISC-V)

Final-year project, BEng Computer Systems Engineering, University of Essex (2026), by Mohammad Alenezi.

A prototype that monitors temperature and volatile organic compounds (VOC), sounds a local alarm and serves a live dashboard on the home network. It is a student prototype, **not a certified fire alarm**.

**Full report:** [Final_Year_Report.pdf](docs/Final_Year_Report.pdf)

## Features
- Temperature (MCP9808) and VOC index (SGP40) monitoring, with temperature compensation for the VOC reading
- Alarm on a set temperature, a rise of 0.5 °C or more in 10 seconds, or a VOC threshold; faster beeping when smoke and heat coincide
- Web dashboard with adjustable thresholds and browser notifications
- Wi-Fi setup portal (WiFiManager)
- Optional deep sleep: after 90 seconds awake the device sleeps only if no hazard is detected
- Hourly average temperature logged to SPIFFS (`/log`, `/clearlog`)
- 160x80 ST7735 status display

## Wiring
| Signal | GPIO |
|---|---|
| I2C SDA / SCL (both sensors) | 2 / 3 |
| Button (to GND): toggles sleep mode, wakes from sleep | 5 |
| TFT SCLK / MOSI | 6 / 7 |
| TFT CS / DC / RST | 8 / 9 / 13 |
| LED | 12 |
| Buzzer | 26 |

## Parts
ESP32-C5-DevKit, Sensirion SGP40 breakout, Microchip MCP9808, ST7735 80x160 display, buzzer, LED, push button, breadboard and wires.

## Build
1. In the Arduino IDE, install the `esp32` boards package and select your ESP32-C5 board.
2. Install the libraries: Adafruit GFX, Adafruit ST7735, Adafruit SGP40, WiFiManager.
3. In `ESP32_MCP/ESP32_MCP.ino`, change `SETUP_AP_PASSWORD`.
4. Upload. Join the `ESP32-Setup` network, choose your Wi-Fi, then open the IP address shown in the serial monitor (921600 baud).

## Known limitations
- The dashboard uses plain HTTP with no login, so anyone on the same network can change settings or reset Wi-Fi.
- Temperatures below 0 °C are not converted correctly.
- Humidity is fixed at 50 % for VOC compensation.

## Acknowledgements
Supervisor: Sangeet Saha. Learning resources: DroneBotWorkshop and freeCodeCamp.
