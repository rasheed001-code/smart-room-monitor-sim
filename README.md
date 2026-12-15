# Smart Room Monitor (Simulation-First)

A simulated embedded system built on Wokwi that monitors temperature, humidity, and motion — with OLED display, LED alerts, and a buzzer. No physical hardware required.

Built as part of the **YouthMakers Innovation Hub 30-Day Challenge** (#YIH30Days).

**Board history:** Started on Arduino Uno (Days 1–14). Upgraded to ESP32 on Day 15 to solve the Uno's RAM ceiling and unlock WiFi for the stretch goal.

---
> **✅ Challenge Complete — Day 30 of 30**
> Built over 30 days for the YouthMakers Innovation Hub Challenge (#YIH30Days).
> [Watch the demo](https://drive.google.com/file/d/1Gq4qe5fty4I20XmzSQQv_xbeET8fpTrT/view?usp=drive_link) · [Open the dashboard](https://smart-room-monitor.netlify.app/) · [View the portfolio page](https://smart-room-monitor.netlify.app/portfolio)

---

## Project Summary

A simulated embedded system on ESP32 that monitors temperature, humidity, and motion—with OLED display, LED alerts, a non-blocking buzzer, WiFi connectivity, HTTP data posting, and a deployed dashboard. Built over 30 days as part of the YouthMakers Innovation Hub Challenge (#YIH30Days).

**What works:** DHT22 + PIR sensing, OLED display, LED/buzzer alerts, WiFi, HTTP POST, dashboard deployment (mock data).
**Known issues:** Button mute not reliably toggling; ESP32 → JSONBin HTTPS blocked by Wokwi free-tier TLS limitation.
**Board history:** Arduino Uno (Days 1–14) → ESP32 (Days 15–30).

---

## The Problem

I wanted to build a room monitor, but I had no physical components where I am. Most embedded tutorials assume you have an Arduino, sensors, and a breadboard. I didn't.

So I'm building it in simulation first. The code is real. The logic is real. The only thing virtual is the wire.

> **Note on Days 20–21:** A power outage prevented posting and committing on these days. The project was not abandoned—it was paused. Days 20–21 are acknowledged as missed in the daily log. The challenge continues.

---

## What It Does

- Reads temperature and humidity (DHT22)
- Detects motion (PIR sensor)
- Displays live readings on a 0.96" OLED (SSD1306)
- Turns on a **red LED** when temperature exceeds 30°C
- Turns on a **green LED** when motion is detected
- Plays a **repeating beep pattern** when alerts are active (non-blocking state machine)
- **Mute button** (debounced, edge-triggered) — *currently under investigation, see Known Issues*

---

## What I'd Do With More Time

- Fix the button mute bug (debug the debounce + edge detection interaction)
- Replace JSONBin with an HTTP-capable storage API or move to real hardware
- Add `ArduinoJson` for proper JSON serialization instead of string concatenation
- Add a second sensor (light, gas, or sound) to make the monitor more useful
- Build a proper case/enclosure (even cardboard) for a physical version
- Add OTA (over-the-air) firmware updates

---


## Tech Stack

| Tool | Purpose |
|------|---------|
| [Wokwi](https://wokwi.com) | Browser-based Arduino/ESP32 simulator |
| Arduino C++ | Firmware |
| GitHub | Code + documentation |
| Adafruit DHT / SSD1306 / GFX libraries | Sensor + display drivers |

---

## Circuit

### Current board: ESP32 (Day 15 onward)

| Component | ESP32 Pin |
|-----------|-----------|
| DHT22 Data | GPIO4 |
| PIR Signal | GPIO5 |
| Button | GPIO15 (to GND, INPUT_PULLUP) |
| Red LED | GPIO18 (via 220Ω) |
| Green LED | GPIO19 (via 220Ω) |
| Buzzer (+) | GPIO23 |
| OLED SDA | GPIO21 |
| OLED SCL | GPIO22 |
| All VCC | 3V3 |
| All GND | GND |

**Note:** ESP32 uses 3.3V logic, not 5V. In Wokwi this works fine. On real hardware, check sensor voltage ratings.

### Original board: Arduino Uno (Days 1–14)

| Component | Uno Pin |
|-----------|---------|
| DHT22 Data | 2 |
| PIR Signal | 3 |
| Button | 4 (to GND, INPUT_PULLUP) |
| Red LED | 8 (via 220Ω) |
| Green LED | 9 (via 220Ω) |
| Buzzer (+) | 10 |
| OLED SDA | A4 |
| OLED SCL | A5 |
| All VCC | 5V |
| All GND | GND |

The Uno version is archived in `code/` (see file list below). It works but hits the Uno's 2KB RAM ceiling — the OLED buffer alone takes 1KB.

---

## How to Run

### ESP32 (current)

1. Open the Wokwi project: https://wokwi.com/projects/482135167733386241
2. Click the green **Run** button.
3. Wait 5 seconds for the PIR sensor to warm up (30 seconds on real hardware).
4. Click the DHT22 sensor to change temperature/humidity.
5. Click the PIR sensor to trigger motion.
6. Press the button to toggle mute *(see Known Issues)*.
7. Watch the OLED, LEDs, buzzer, and Serial Monitor respond.

**Serial Monitor baud rate: 115200** (not 9600 — ESP32 default)

### Arduino Uno (archived)

The Uno version is in `code/day11_commented.ino`. It runs at 9600 baud. Same behavior, same wiring as the table above.

---

## Code Structure

The firmware is split into six single-responsibility functions (both boards):

| Function | Responsibility |
|----------|---------------|
| `handleButton()` | Reads button, debounces, toggles mute on press edge |
| `readSensors()` | Reads DHT22 (rate-limited to 2000ms on ESP32) and PIR |
| `updateAlerts()` | Decides `tempAlert` / `motionAlert`, sets LEDs |
| `updateBuzzer()` | Non-blocking beep/silence state machine (ESP32 version) |
| `updateSerial()` | Prints one status line per second |
| `updateOLED()` | Redraws the OLED once per second |

**On the ESP32 version:** `loop()` runs every ~10ms. Serial and OLED refresh once per second via `millis()` timers. The DHT22 is read only every 2000ms; the last valid values are reused in between.

**On the Uno version:** `loop()` runs every 1000ms with `delay(1000)`. Simpler, but it caused the DHT22 `NaN` flicker and the buzzer reliability bug that the ESP32 version fixes.

---

## File List

| File | Board | Description |
|------|-------|-------------|
| `code/day1_blink.ino` | Uno | First blink |
| `code/day3_dht22.ino` | Uno | DHT22 reading |
| `code/day4_pir.ino` | Uno | PIR motion detection |
| `code/day5_oled.ino` | Uno | OLED display |
| `code/day6_threshold.ino` | Uno | Threshold logic + LEDs |
| `code/day8_buzzer.ino` | Uno | Buzzer alerts (RAM fix) |
| `code/day9_button.ino` | Uno | Mute button + debounce |
| `code/day10_refactored.ino` | Uno | Functions refactor |
| `code/day11_commented.ino` | Uno | Full comments |
| `code/day15_esp32_port.ino` | ESP32 | Port + buzzer fix (button bug open) |

---

## Progress Log

### Week 1 (Days 1–7) — Foundations & First Readings (Arduino Uno)
- **Day 1:** Blink LED on simulated Arduino Uno
- **Day 2:** Project brief written, GitHub repo created
- **Day 3:** DHT22 temperature/humidity reading to Serial Monitor
- **Day 4:** PIR motion detection integrated
- **Day 5:** OLED display showing live sensor data
- **Day 6:** Threshold logic — red LED (temp alert), green LED (motion alert)
- **Day 7:** Week 1 recap — full system working

### Week 2 (Days 8–14) — Reliability & Testing (Arduino Uno)
- **Day 8:** Buzzer alerts with three patterns (motion, temp, urgent). Hit the Uno's RAM ceiling — fixed by moving `display.begin()` first and wrapping strings in `F()`.
- **Day 9:** Mute button with 50ms debounce
- **Day 10:** Refactored `loop()` into six single-responsibility functions
- **Day 11:** Added file header, function comments, inline explanations. Renamed `dhtOk` → `sensorReadOk`.
- **Day 12:** Five deliberate break tests — all passed
- **Day 13:** 10-step integration test (run twice) + 5-minute extended run — all passed
- **Day 14:** Week 2 recap

### Week 3 (Days 15–21) — ESP32 & Stretch Goal
- **Day 15:** Ported to ESP32 (RAM ceiling solved, WiFi available). Fixed the buzzer reliability bug: DHT22 now read every 2000ms via `millis()`, and the buzzer uses a non-blocking beep/silence state machine instead of calling `tone()`/`noTone()` every loop. **Button mute still under investigation — see Known Issues.**
- **Day 16:** ESP32 connects to WiFi (Wokwi-GUEST). IP address printed to Serial and shown on OLED as `W:OK`. Reconnect logic added.
- **Day 17:** HTTP POST to httpbin.org. Sensor data (temp, humidity, motion) sent as JSON every 10 seconds. Server response printed to Serial.
- **Day 18:** Built a standalone dashboard (`dashboard/index.html`) using Chart.js. Displays temperature line chart, humidity/motion cards, and a HOT badge. Currently populated with mock data — real ESP32→dashboard connection requires Wokwi Private Gateway (paid) or local hardware.
- **Day 19:** Documented the Wokwi free-tier gateway limitation (`docs/limitations.md`). Explored three workarounds: Private Gateway (paid), public dashboard deployment (free, feasible), real hardware (future). Decision: attempt public dashboard deployment in Week 4 if time allows.
-  **Day 20–21:** Missed due to power outage. No commits. Documented in `docs/limitations.md` and this log.


### Week 4 (Days 22–30) — *Dashboard Deployment*
- **Day 22:** Catch-up day. Updated README, reviewed remaining tasks, planned Week 4 deliverables (demo video, portfolio page, final post). Dashboard remains mock-data (public deployment deferred to Week 4 if time allows).
-  **Day 23:** Attempted ESP32 → JSONBin.io → dashboard pipeline. JSONBin PUT returned -1 (TLS handshake timeout). Confirmed Wokwi's free tier does not reliably support HTTPS to external APIs. Documented in `docs/limitations.md`.
- **Day 24:** Deployed dashboard (mock-data version) to Netlify. Public URL: [YOUR_NETLIFY_URL]. Dashboard UI works; live ESP32 connection blocked by Wokwi free-tier TLS limitation.
- **Day 25:** Catch-up post covering Days 23–25. Updated README, documented TLS limitation, confirmed dashboard is live.
---
### Dashboard not connected to live ESP32 (Wokwi free tier limitation)
The Wokwi public gateway allows the ESP32 to send data out (Day 17 HTTP POST) but does not allow it to reach a server running on the local computer. The dashboard UI is built and working with mock data. To connect it end-to-end, either:
- Use Wokwi Private Gateway (paid), or
- Run the same dashboard on a public server and have ESP32 POST to it

---


## Demo Video

[Watch the 78-second demo](https://drive.google.com/file/d/1Gq4qe5fty4I20XmzSQQv_xbeET8fpTrT/view?usp=sharing) — Wokwi simulation, OLED, LEDs, buzzer, WiFi, HTTP POST, and the deployed dashboard.

---

## Portfolio Page

[View the portfolio page](https://smart-room-monitor.netlify.app/portfolio) — links to the demo video, dashboard, repo, and limitations doc.

---


## Known Issues

### Button mute not toggling reliably (open)

**Symptom:** Pressing the mute button does not always toggle the mute state. The Serial Monitor shows the button pin going LOW, but `muted` does not always flip.

**What's been tried:**
- Edge detection (`buttonWasPressed` flag — only toggle on HIGH→LOW transition)
- Boot-time button state reading (prevents auto-mute if button is held at boot)
- Debug logging on every raw pin change (`BTN raw -> LOW/HIGH @ X ms`)
- Debounce delay of 50ms

**Status:** Under investigation. Next step is to log the debounced state and the exact moment the toggle condition is evaluated, to see whether the issue is in the debounce window, the edge flag, or the `muted` assignment itself.

**Workaround:** None yet. The buzzer can be silenced by setting `muted = true` in code, but the physical button does not reliably toggle it.

**Affects:** Both Uno and ESP32 versions.

---

## What I've Learned So Far

- PIR sensors need 30–60 seconds to warm up. Don't trust them immediately.
- DHT22 needs 2 seconds between reads. Reading faster returns `NaN` — and a `NaN` that flips `tempAlert` to false will kill your buzzer.
- On ESP32, calling `tone()` and `noTone()` every loop can leave the LEDC peripheral in a state where the tone stops restarting. Use a non-blocking beep state machine instead.
- `INPUT_PULLUP` means unpressed = HIGH, pressed = LOW. It's inverted from what you'd expect.
- Buttons lie. Debouncing is not optional.
- Edge detection ≠ level detection. A button held down is not a button pressed repeatedly.
- I2C only needs two wires (SDA + SCL). ESP32 defaults to GPIO21/22.
- The Uno has 2KB of RAM. The OLED buffer takes 1KB. ESP32 has ~320KB — the upgrade was necessary, not optional.
- Refactoring into functions makes porting to a new board a pin-mapping exercise, not a rewrite.
- A debug log is a deliverable. Every test, every result, every fix — documented.

---

## What's Next

- Debug the button mute issue (after Day 15's pause for a test)
- Connect ESP32 to WiFi in Wokwi
- Send sensor data to a simple dashboard (stretch goal)
- Polish the circuit layout
- Full wiring diagram
- Final demo video
- Portfolio page
- Day 30 showcase post

---

## Links

- **Wokwi simulation (ESP32):** https://wokwi.com/projects/482135167733386241
- **Wokwi simulation (Uno, archived):** https://wokwi.com/projects/481109413513101313
- **LinkedIn journey:** https://www.linkedin.com/in/abdulrasheed-sanni-9882b1383/
- **Challenge:** [YouthMakers Innovation Hub](https://www.linkedin.com/company/youthmakers-innovation-hub/) — #YIH30Days

---

## Author

**Sanni Abdulrasheed Moyosore**
Embedded systems learner. Building in public for 30 days.
https://www.linkedin.com/in/abdulrasheed-sanni-9882b1383/ · https://github.com/rasheed001-code

---

*We make. We build. We innovate.* ⚡
