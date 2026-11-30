/*
 * Smart Room Monitor — Simulation-First
 * Day 15 — ESP32 port (v4: v3 + beep timing debug log)
 *
 * WHAT CHANGED
 * 1. DHT22 is read only every 2000 ms (millis() timer); the last valid values
 *    are reused in between, so tempAlert stays stable.
 * 2. Buzzer uses a non-blocking beep/silence state machine (millis()).
 *    tone() only when a beep starts, noTone() only when it ends.
 * 3. loop() runs every ~10 ms; Serial and OLED refresh once per second.
 * 4. NEW: button state is read at boot so a button that is already LOW
 *    cannot auto-mute the buzzer.
 * 5. NEW: debug lines on Serial: "Button at boot", "BTN raw", "Mute".
 *    Remove the lines marked DEBUG once the problem is solved.
 */

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "DHT.h"

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

#define DHTPIN 4
#define DHTTYPE DHT22
#define PIRPIN 5
#define BUTTON 15
#define RED_LED 18
#define GREEN_LED 19
#define BUZZER 23

#define I2C_SDA 21
#define I2C_SCL 22

#define TEMP_THRESHOLD 30.0
#define DEBOUNCE_DELAY 50
#define PIR_WARMUP_MS 5000

// ---- DHT22 timing -------------------------------------------------------
// The DHT22 gives a fresh reading only every ~2 s. Reading faster returns NaN.
#define DHT_INTERVAL_MS 2000
// One bad read is ignored (last good values are reused). Only after this many
// failures in a row do we declare the sensor dead.
#define DHT_MAX_FAILS 3

// ---- Serial / OLED refresh ----------------------------------------------
#define REFRESH_INTERVAL_MS 1000

DHT dht(DHTPIN, DHTTYPE);

bool muted = false;
bool lastButtonState = HIGH;
bool buttonWasPressed = false;      // edge-detection flag
unsigned long lastDebounceTime = 0;

float temperature = 0.0;            // last VALID temperature
float humidity = 0.0;               // last VALID humidity
bool sensorReadOk = false;          // true once we have a valid reading
bool tempAlert = false;
bool motionAlert = false;
const __FlashStringHelper* buzzMode = NULL;

unsigned long lastDhtRead = 0;      // millis() of last DHT22 attempt
uint8_t dhtFailCount = 0;           // consecutive failed reads

unsigned long lastRefresh = 0;      // millis() of last Serial/OLED update

// ---- Non-blocking buzzer state machine ---------------------------------
// Each alert is a repeating pattern: beep for onMs, silence for offMs.
enum BuzzPattern { PAT_OFF = 0, PAT_TEMP, PAT_MOTION, PAT_URGENT };

struct PatternDef {
  unsigned int freq;    // tone frequency (Hz)
  unsigned long onMs;   // beep duration
  unsigned long offMs;  // silence duration
};

// Index matches BuzzPattern. The PAT_OFF entry is unused.
const PatternDef PATTERNS[] = {
  {    0,   0,   0 },   // PAT_OFF
  { 1500, 200, 800 },   // PAT_TEMP   : beep 200 ms, silence 800 ms
  {  800, 300, 700 },   // PAT_MOTION : beep 300 ms, silence 700 ms
  { 1000, 100, 400 }    // PAT_URGENT : beep 100 ms, silence 400 ms
};

BuzzPattern currentPattern = PAT_OFF;  // pattern currently playing
bool buzzerOn = false;                 // true while a beep is sounding
unsigned long buzzerPhaseStart = 0;    // millis() when the current beep/silence began

// DEBUG: prints a line every time a beep starts or stops, with the time.
// Set to false (or delete the logBeep() calls) when you are done testing.
#define DEBUG_BEEP true
void logBeep(const __FlashStringHelper* what) {
  if (!DEBUG_BEEP) return;
  Serial.print(F("BEEP "));
  Serial.print(what);
  Serial.print(F(" @ "));
  Serial.print(millis());
  Serial.println(F(" ms"));
}

void handleButton();
void readSensors();
void updateAlerts();
void updateBuzzer();
void updateSerial();
void updateOLED();

void setup() {
  Serial.begin(115200);
  Wire.begin(I2C_SDA, I2C_SCL);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("OLED init failed"));
    for (;;);
  }

  dht.begin();
  pinMode(PIRPIN, INPUT);
  pinMode(BUTTON, INPUT_PULLUP);
  pinMode(RED_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);
  pinMode(BUZZER, OUTPUT);

  digitalWrite(RED_LED, LOW);
  digitalWrite(GREEN_LED, LOW);
  noTone(BUZZER);

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println(F("Smart Room Monitor"));
  display.println(F("ESP32 - Warming up..."));
  display.display();

  Serial.println(F("Smart Room Monitor - Day 15 (ESP32)"));
  Serial.println(F("Warming up PIR sensor..."));
  delay(PIR_WARMUP_MS);
  Serial.println(F("PIR ready."));

  // Read the button's real state at boot. If it already reads LOW (held or
  // mis-wired), treat it as "already pressed" so it cannot auto-mute.
  lastButtonState = digitalRead(BUTTON);
  buttonWasPressed = (lastButtonState == LOW);
  // DEBUG: show what the button pin reads at boot
  Serial.print(F("Button at boot: "));
  Serial.println(lastButtonState == LOW ? F("LOW (check wiring!)") : F("HIGH (ok)"));

  // After the warm-up delay millis() is already past DHT_INTERVAL_MS, so the
  // first readSensors() in loop() reads the DHT22 immediately.
}

void loop() {
  // These run on every pass (~every 10 ms) so the button and the beep
  // timing are accurate.
  handleButton();
  readSensors();     // rate-limited inside: one DHT22 read per 2 s
  updateAlerts();
  updateBuzzer();    // non-blocking (millis()-based)

  // Serial and OLED only need to refresh about once per second.
  if (millis() - lastRefresh >= REFRESH_INTERVAL_MS) {
    lastRefresh = millis();
    updateSerial();
    updateOLED();
  }

  delay(10);         // short pause only; no more delay(1000)
}

void handleButton() {
  bool reading = digitalRead(BUTTON);
  if (reading != lastButtonState) {
    lastDebounceTime = millis();
    // DEBUG: log every raw change on the button pin
    Serial.print(F("BTN raw -> "));
    Serial.print(reading ? F("HIGH") : F("LOW"));
    Serial.print(F(" @ "));
    Serial.print(millis());
    Serial.println(F(" ms"));
  }
  if ((millis() - lastDebounceTime) > DEBOUNCE_DELAY) {
    if (reading == LOW && !buttonWasPressed) {
      muted = !muted;
      buttonWasPressed = true;
      Serial.print(F("Mute: "));
      Serial.println(muted ? F("ON") : F("OFF"));
    }
    if (reading == HIGH) {
      buttonWasPressed = false;
    }
  }
  lastButtonState = reading;
}

void readSensors() {
  // ---- DHT22: read only every DHT_INTERVAL_MS --------------------------
  // Reading faster than ~2 s makes the DHT22 return NaN. That used to flip
  // sensorReadOk/tempAlert to false on alternate loops and kill the buzzer.
  // Now we touch the sensor on a timer and keep the last valid values.
  if (millis() - lastDhtRead >= DHT_INTERVAL_MS) {
    lastDhtRead = millis();

    float h = dht.readHumidity();
    float t = dht.readTemperature();

    if (isnan(h) || isnan(t)) {
      // Bad read: keep the old values. Only flag failure after several in a row.
      if (dhtFailCount < 255) dhtFailCount++;
      if (dhtFailCount >= DHT_MAX_FAILS) {
        sensorReadOk = false;
      }
    } else {
      humidity = h;
      temperature = t;
      dhtFailCount = 0;
      sensorReadOk = true;
    }
  }

  // PIR is a plain digital input, cheap to read every loop.
  motionAlert = (digitalRead(PIRPIN) == HIGH);
}

void updateAlerts() {
  tempAlert = (sensorReadOk && temperature > TEMP_THRESHOLD);
  digitalWrite(RED_LED, tempAlert);
  digitalWrite(GREEN_LED, motionAlert);
}

// Non-blocking beep pattern.
//  - Work out which pattern SHOULD be playing (muted/off/temp/motion/urgent).
//  - If it changed, switch to it and start its first beep now.
//  - Otherwise check the clock: after onMs call noTone() (start silence);
//    after offMs call tone() again (start next beep).
// tone() is called only when a beep STARTS, noTone() only when it ENDS (or the
// alert clears / is muted). This avoids the ESP32 LEDC restart problem caused
// by calling tone()/noTone() on every loop.
void updateBuzzer() {
  unsigned long now = millis();

  // 1) Decide which pattern is wanted right now.
  BuzzPattern wanted;
  if (muted) {
    wanted = PAT_OFF;
    buzzMode = F("MUTED");
  } else if (tempAlert && motionAlert) {
    wanted = PAT_URGENT;
    buzzMode = F("URGENT");
  } else if (tempAlert) {
    wanted = PAT_TEMP;
    buzzMode = F("TEMP");
  } else if (motionAlert) {
    wanted = PAT_MOTION;
    buzzMode = F("MOTION");
  } else {
    wanted = PAT_OFF;
    buzzMode = F("OFF");
  }

  // 2) Pattern changed: switch immediately.
  if (wanted != currentPattern) {
    currentPattern = wanted;
    buzzerPhaseStart = now;

    if (wanted == PAT_OFF) {
      if (buzzerOn) {          // only silence if something is actually sounding
        noTone(BUZZER);
        buzzerOn = false;
        logBeep(F("OFF (alert cleared or muted)"));
      }
    } else {
      // Start the first beep of the new pattern right away. If a beep was
      // already sounding, tone() just retunes it (no noTone() in between).
      tone(BUZZER, PATTERNS[wanted].freq);
      buzzerOn = true;
      logBeep(F("ON (new pattern)"));
    }
    return;
  }

  // 3) Same pattern as before: nothing to do if it is off.
  if (currentPattern == PAT_OFF) return;

  // 4) Advance the beep / silence cycle using elapsed time.
  const PatternDef &p = PATTERNS[currentPattern];

  if (buzzerOn) {
    if (now - buzzerPhaseStart >= p.onMs) {   // beep finished -> silence
      noTone(BUZZER);
      buzzerOn = false;
      buzzerPhaseStart = now;
      logBeep(F("OFF"));
    }
  } else {
    if (now - buzzerPhaseStart >= p.offMs) {  // silence finished -> beep
      tone(BUZZER, p.freq);
      buzzerOn = true;
      buzzerPhaseStart = now;
      logBeep(F("ON"));
    }
  }
}

void updateSerial() {
  if (!sensorReadOk) {
    Serial.println(F("DHT read failed!"));
    return;
  }
  Serial.print(F("Temp: "));
  Serial.print(temperature);
  Serial.print(F(" C | Hum: "));
  Serial.print(humidity);
  Serial.print(F(" % | M:"));
  Serial.print(motionAlert ? F("Y") : F("N"));
  Serial.print(F(" | Buzzer: "));
  Serial.println(buzzMode);
}

void updateOLED() {
  display.clearDisplay();
  display.setCursor(0, 0);
  display.setTextSize(1);
  display.println(F("SMART ROOM MONITOR"));
  display.println(F("-----------------"));

  display.setTextSize(2);
  display.setCursor(0, 16);
  if (sensorReadOk) { display.print(temperature, 1); display.print(F(" C")); }
  else              { display.print(F("ERR")); }

  display.setCursor(0, 36);
  if (sensorReadOk) { display.print(humidity, 0); display.print(F(" %")); }
  else              { display.print(F("ERR")); }

  display.setTextSize(1);
  display.setCursor(0, 56);
  display.print(F("M:"));
  display.print(motionAlert ? F("Y") : F("N"));
  display.print(F(" B:"));
  display.print(buzzMode);

  display.display();
}
