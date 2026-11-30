# Smart Room IoT Controller

An Arduino-based smart room that keeps a room comfortable and saves energy. It cools the room with a fan whose speed follows the temperature, switches a lamp on when it gets dark, goes into standby when nobody is around, raises a tamper alarm if the unit is tilted, and streams live readings to a **Blynk** cloud dashboard on the web and on a phone.

Built for the *Technology and Application of Internet of Things* course at Xiamen University Malaysia (Nov 2026), first in **Tinkercad** and then as a real prototype on a **Maker UNO** with a **Wemos D1 R2 (ESP8266)** as the Wi-Fi gateway.

<p align="center">
  <img src="images/demo.gif" alt="The smart room prototype running" width="640">
</p>

🎬 **Demo video (4 min):** [media/smart_room_demo.mp4](media/smart_room_demo.mp4)  
🔌 **Tinkercad simulation:** [open the circuit](https://www.tinkercad.com/things/8GTL0Tzsbih-assignment-1/editel?sharecode=ScZSJWpBMcgHdy06g1_kr5YAa8f8V6ekWMmhkIzebbY)

---

## Features

| | Feature | How it works |
|---|---|---|
| 🌡️ | **Graded cooling** | TMP36 temperature sensor drives a DC fan through an NPN transistor with PWM. Fan starts at 27 °C, rises linearly to 100 % at 40 °C, and stops below 26 °C (1 °C hysteresis so it doesn't flicker on and off). A 500 ms full-power kick gets the motor spinning from standstill. |
| 💡 | **Automatic lighting** | An LDR measures room light; a potentiometer sets the "dark" threshold. The lamp LED turns on only when it's dark enough. |
| 🚶 | **Presence standby** | An HC-SR04 ultrasonic sensor checks if someone is within 1 m. With no one around, the fan and lamp switch off and the green LED blinks to show standby. |
| 🚨 | **Tamper alarm** | A tilt switch detects if the unit is moved. A change that lasts 0.5 s latches the alarm: red LED, LCD message and a buzzer for 10 s. Hold the master button for 3 s to arm or disarm it. |
| 🔘 | **Physical controls** | Three buttons: **master** (system on/off), **cooling** on/off and **lighting** on/off. |
| 📟 | **Local display** | A 20×4 I2C LCD shows temperature, fan %, mode, distance, lamp and alarm state. Only changed rows are redrawn. |
| ☁️ | **Cloud dashboard** | Every 2 s the UNO sends a CSV line to the Wemos, which pushes it to Blynk (gauges for temperature, fan and distance, LEDs for standby, alarm, system and lamp). |

Control decisions stay on the Arduino, so the room keeps working even if Wi-Fi or the cloud drops; the cloud is used for monitoring.

## Architecture

<p align="center">
  <img src="images/architecture.png" alt="System architecture" width="600">
</p>

```
Sensors ──► Arduino UNO ──serial (D9, 9600 baud)──► Wemos D1 R2 ──Wi-Fi──► Blynk cloud ──► web + phone dashboard
             │
             └──► fan, LEDs, buzzer, LCD
```

Main loop flow: [images/main_loop_flowchart.png](images/main_loop_flowchart.png)

## Hardware

- Maker UNO (Arduino UNO compatible)
- Wemos D1 R2 (ESP8266)
- TMP36 temperature sensor
- LDR + 10 kΩ resistor, 10 kΩ potentiometer
- HC-SR04 ultrasonic sensor
- Tilt switch
- 3 V DC motor with propeller, NPN transistor (2N2222), flyback diode
- 3 push buttons, green / yellow / red LEDs
- 20×4 LCD with I2C backpack
- Buzzer (the Maker UNO's built-in one on D8)
- 1 kΩ + 2 kΩ resistors (5 V → 3.3 V divider for the serial link)

### Pin map (Arduino UNO)

| Pin | Part | Pin | Part |
|---|---|---|---|
| A0 | TMP36 | D5 | Fan (PWM → transistor) |
| A1 | LDR | D6 | Yellow LED (lamp) |
| A2 | Potentiometer | D7 | Tilt switch |
| A3 | Green LED (power / standby) | D8 | Buzzer |
| A4 / A5 | LCD SDA / SCL | D9 | Serial TX to Wemos D6 |
| D2 | Master button | D10 / D11 | Ultrasonic TRIG / ECHO |
| D3 | Cooling button | D13 | Red LED (alarm) |
| D4 | Lighting button | | |

Buttons use `INPUT_PULLUP`, so each one goes between the pin and GND.

### UNO → Wemos link

UNO D9 → 1 kΩ → Wemos D6, with 2 kΩ from that junction to GND (drops 5 V to about 3.3 V). Connect UNO GND to Wemos G.

<p align="center">
  <img src="images/wemos_divider.png" alt="Voltage divider" width="380">
  <img src="images/wemos_breadboard.png" alt="Wemos breadboard wiring" width="380">
</p>

## Getting started

1. **Arduino UNO** – open [`firmware/uno_smart_room/uno_smart_room.ino`](firmware/uno_smart_room/uno_smart_room.ino), install *LiquidCrystal I2C* (Frank de Brabander) from the Library Manager, select **Arduino Uno** and upload. Unplug the wire on D9 while uploading. If the LCD stays blank, try address `0x3F`.
2. **Blynk** – create a template with these datastreams:

   | Pin | Name | Type |
   |---|---|---|
   | V0 | Temperature | Double |
   | V1 | Fan % | Integer |
   | V2 | Distance (cm) | Integer |
   | V3 | Standby | Integer 0/1 |
   | V4 | Alarm | Integer 0/1 |
   | V5 | System on | Integer 0/1 |
   | V6 | Lamp on | Integer 0/1 |

3. **Wemos D1 R2** – open [`firmware/wemos_bridge/wemos_bridge.ino`](firmware/wemos_bridge/wemos_bridge.ino), install the *Blynk* library and the ESP8266 board package, fill in your template ID, auth token and 2.4 GHz Wi-Fi details, select **LOLIN(WEMOS) D1 R2 & mini** and upload.
4. Power both boards, press the master button and watch the dashboard come alive.

> The Tinkercad version ([`firmware/tinkercad_smart_room`](firmware/tinkercad_smart_room/tinkercad_smart_room.ino)) has the same logic for a 16×2 LCD and no Wi-Fi link.

## Gallery

| Physical prototype | Dark room: lamp on |
|---|---|
| ![Prototype](images/build_overview.jpg) | ![Dark room](images/build_dark_room.jpg) |

| LCD status | Tinkercad circuit |
|---|---|
| ![LCD](images/lcd_status.jpg) | ![Tinkercad](images/tinkercad_circuit.png) |

| Blynk web dashboard | Blynk phone app |
|---|---|
| ![Blynk web](images/blynk_web_dashboard.png) | <img src="images/blynk_phone_app.jpg" width="220" alt="Blynk phone"> |

## Project structure

```
firmware/
  uno_smart_room/         Arduino UNO: sensors, control logic, LCD, serial out
  wemos_bridge/           Wemos D1 R2: reads the serial line, sends it to Blynk
  tinkercad_smart_room/   Simulation version for Tinkercad
images/                   Photos, screenshots and diagrams
media/                    Demo video
```

## What I learned

- Designing a graded PWM control curve with hysteresis, and why a real motor needs a minimum duty and a start-up kick.
- Writing non-blocking Arduino code with `millis()` so buttons, sensors, display and the serial link all stay responsive.
- Debouncing buttons and telling a short press from a 3-second hold.
- Level-shifting a 5 V serial signal for a 3.3 V ESP8266, and bridging a microcontroller to a cloud IoT platform.
- Keeping control local (edge) and using the cloud for monitoring.

## License

[MIT](LICENSE)
