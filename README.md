# SmartBlink

A 3D-printed smart desk lamp that turns on when you sit down. Firmware for the **RootMaker (ESP32-S3)** board and **Yoke** modules by RyzoBee.

- **Presence radar:** fades on when you sit down, off 2 minutes after you leave. In Smart Blink, the detection range is set to about 2 m and can be adjusted
- **Touch:** tap for on/off, slide for brightness, hold to go from warm to cool white
- **Knock:** 2× on/off, 3× next colour, 5× radar on/off
- **Home Assistant (optional):** auto-discovered over MQTT
- **Works standalone:** no app, no account, no cloud

- 3D model: MakerWorld (coming soon)
- Assembly guide (PDF): [docs/SmartBlink-Assembly-Guide.pdf](docs/SmartBlink-Assembly-Guide.pdf)
- Firmware: [latest release](https://github.com/amdydesign/smartblink/releases/latest) → `SmartBlink-full.bin`

## Hardware

| Module | RootMaker port |
| --- | --- |
| LED chain: Yoke-RGBW → Yoke-TRGBW → Yoke-RGBW (OUT → IN) | Port 1 |
| Yoke-RAD60 radar | Port 2 |
| Yoke-TOUCH4 | Port 3 |

Get the kit: https://ryzobee.kckb.me/robert90839

## Install

Download `SmartBlink-full.bin` from the [latest release](https://github.com/amdydesign/smartblink/releases/latest), then:

1. Connect the RootMaker with a USB-C data cable.
2. In Chrome or Edge open https://espressif.github.io/esptool-js/ and click **Connect**.
3. Flash address `0x0`, file `SmartBlink-full.bin`, click **Program**.

No port showing up? Hold **BOOT** while plugging in.

## Wi-Fi and Home Assistant

Power the lamp on 3 times in a row, each within 10 s. It glows blue. Join the `SmartBlink-XXXX` network on your phone, pick your Wi-Fi and, for Home Assistant, enter your MQTT broker. The lamp then appears in Home Assistant by itself: light (colour and white tone), presence, auto mode, off delay, radar range and knock settings.

Updates over Wi-Fi work with ArduinoOTA.

## Build from source

Arduino IDE or arduino-cli with the ESP32 core 3.x and the [Ryzobee board package](https://github.com/Ryzobee/Ryzobee_arduino_esp32).

- Board: ESP32-S3, Flash 16 MB, PSRAM enabled, partition scheme `16M Flash (3MB APP/9.9MB FATFS)`
- Sketch: open `SmartBlink/SmartBlink.ino`
- Libraries: [Yoke_arduino_lib](https://github.com/Ryzobee/Yoke_arduino_lib), WiFiManager, PubSubClient, ArduinoJson

## Credits

Design and firmware by **Amdy**. Electronics: RootMaker and Yoke by [RyzoBee](https://www.ryzobee.com). Made in collaboration with RyzoBee; hardware provided free of charge. The kit link is an affiliate link.
