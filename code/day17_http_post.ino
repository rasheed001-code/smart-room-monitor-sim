/*
 * Smart Room Monitor — Simulation-First
 * Day 16 — ESP32 + WiFi (non-blocking WiFi)
 *
 * WHAT CHANGED FROM THE PREVIOUS VERSION
 * 1. WiFi no longer blocks. The old connectWiFi() had a while-loop with
 *    delay(500) that could run for 10 s, and loop() called it again every 5 s
 *    whenever WiFi was down. While it ran, nothing else ran: the buzzer
 *    could not end its beep (so it sounded continuously), the button was not
 *    read, and the sensors and OLED froze.
 *    Now startWiFi() only STARTS a connection attempt, and updateWiFi() checks
 *    on it a little each loop pass using millis(). No delay() loops.
 * 2. The first connection attempt starts before the 5 s PIR warm-up, so the
 *    two happen at the same time.
 * 3. WiFi.begin() still passes channel 6 (Wokwi-GUEST is on channel 6).
 * 4. NEW: HTTP POST of temperature, humidity and motion to httpbin.org/post
 *    every 10 s. http.POST() blocks until the server answers (or times out),
 *    so it runs in its own FreeRTOS task on core 0. loop() (buzzer, button,
 *    sensors, OLED) keeps running on core 1 and is never held up by the POST.
 */

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "DHT.h"
#include <WiFi.h>
#include <HTTPClient.h>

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

// ---- WiFi (Wokwi virtual network) ---------------------------------------
const char* WIFI_SSID = "Wokwi-GUEST";
const char* WIFI_PASS = "";
#define WIFI_CHANNEL 6                    // Wokwi-GUEST is on channel 6
#define WIFI_CONNECT_TIMEOUT_MS 10000     // give up on one attempt after this long
#define WIFI_RETRY_INTERVAL_MS 5000       // wait this long before trying again

// ---- HTTP POST ----------------------------------------------------------
const char* POST_URL = "http://httpbin.org/post";   // echoes back what we send
#define HTTP_POST_INTERVAL_MS 10000                 // send every 10 seconds
#define HTTP_TIMEOUT_MS 3000                        // give up on a slow server

// ---- DHT22 timing -------------------------------------------------------
#define DHT_INTERVAL_MS 2000
#define DHT_MAX_FAILS 3

// ---- Serial / OLED refresh ----------------------------------------------
#define REFRESH_INTERVAL_MS 1000

DHT dht(DHTPIN, DHTTYPE);

// --- Global state ---
bool muted = false;
bool lastButtonState = HIGH;
bool buttonWasPressed = false;
unsigned long lastDebounceTime = 0;

float temperature = 0.0;
float humidity = 0.0;
bool sensorReadOk = false;
bool tempAlert = false;
bool motionAlert = false;
const __FlashStringHelper* buzzMode = NULL;

unsigned long lastDhtRead = 0;
uint8_t dhtFailCount = 0;

unsigned long lastRefresh = 0;

// ---- WiFi state ---------------------------------------------------------
bool wifiConnected = false;
bool wifiAttemptActive = false;        // true while an attempt is in progress
unsigned long wifiAttemptStart = 0;    // millis() when the attempt began
unsigned long wifiLastEnd = 0;         // millis() when the last attempt ended/failed

// ---- HTTP state (written by the HTTP task, read by loop()) --------------
volatile bool httpHasResult = false;   // true after the first POST attempt finished
volatile int httpLastCode = 0;         // last HTTP code (>0) or error code (<=0)

// ---- Non-blocking buzzer state machine ----------------------------------
enum BuzzPattern { PAT_OFF = 0, PAT_TEMP, PAT_MOTION, PAT_URGENT };

struct PatternDef {
  unsigned int freq;
  unsigned long onMs;
  unsigned long offMs;
};

const PatternDef PATTERNS[] = {
  {    0,   0,   0 },   // PAT_OFF
  { 1500, 200, 800 },   // PAT_TEMP
  {  800, 300, 700 },   // PAT_MOTION
  { 1000, 100, 400 }    // PAT_URGENT
};

BuzzPattern currentPattern = PAT_OFF;
bool buzzerOn = false;
unsigned long buzzerPhaseStart = 0;

// --- Function prototypes ---
void startWiFi();
void updateWiFi();
void sendHttpPost();
void httpTask(void* param);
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
  display.println(F("Warming up..."));
  display.display();

  // Start the WiFi attempt first, then warm up the PIR. The connection is
  // being made in the background while we wait, so no time is wasted.
  startWiFi();

  // HTTP POST runs in its own task on core 0 so it can never block loop().
  xTaskCreatePinnedToCore(httpTask, "httpTask", 8192, NULL, 1, NULL, 0);

  Serial.println(F("Warming up PIR sensor..."));
  delay(PIR_WARMUP_MS);
  Serial.println(F("PIR ready."));

  lastButtonState = digitalRead(BUTTON);
  buttonWasPressed = (lastButtonState == LOW);
  Serial.print(F("Button at boot: "));
  Serial.println(lastButtonState == LOW ? F("LOW (check wiring!)") : F("HIGH (ok)"));
}

void loop() {
  handleButton();
  readSensors();
  updateAlerts();
  updateBuzzer();
  updateWiFi();      // non-blocking: just checks on the connection

  if (millis() - lastRefresh >= REFRESH_INTERVAL_MS) {
    lastRefresh = millis();
    updateSerial();
    updateOLED();
  }

  delay(10);
}

// Starts ONE connection attempt and returns immediately (no waiting).
void startWiFi() {
  Serial.print(F("Connecting to WiFi: "));
  Serial.println(WIFI_SSID);

  WiFi.mode(WIFI_STA);
  // Pass channel 6 explicitly: Wokwi-GUEST listens on channel 6.
  WiFi.begin(WIFI_SSID, WIFI_PASS, WIFI_CHANNEL);

  wifiAttemptActive = true;
  wifiAttemptStart = millis();
}

// Called every loop pass. Never blocks.
//  - Connected          -> note it (print the IP the first time).
//  - Attempt in progress -> give up after WIFI_CONNECT_TIMEOUT_MS.
//  - No attempt running  -> start a new one after WIFI_RETRY_INTERVAL_MS.
void updateWiFi() {
  unsigned long now = millis();

  if (WiFi.status() == WL_CONNECTED) {
    if (!wifiConnected) {
      wifiConnected = true;
      wifiAttemptActive = false;
      Serial.print(F("WiFi connected. IP: "));
      Serial.println(WiFi.localIP());
    }
    return;
  }

  // Not connected. If we were connected a moment ago, the link dropped.
  if (wifiConnected) {
    wifiConnected = false;
    wifiLastEnd = now;
    Serial.println(F("WiFi lost."));
  }

  if (wifiAttemptActive) {
    if (now - wifiAttemptStart >= WIFI_CONNECT_TIMEOUT_MS) {
      wifiAttemptActive = false;
      wifiLastEnd = now;
      WiFi.disconnect();
      Serial.println(F("WiFi attempt timed out. Will retry."));
    }
  } else if (now - wifiLastEnd >= WIFI_RETRY_INTERVAL_MS) {
    startWiFi();
  }
}

// Task body: wait, POST, repeat. Runs on core 0, separate from loop().
// vTaskDelay() only pauses THIS task; loop() is not affected.
void httpTask(void* param) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(HTTP_POST_INTERVAL_MS));
    sendHttpPost();
  }
}

// Sends one JSON POST. It may take up to a few seconds, which is fine
// because it runs inside httpTask, not inside loop().
void sendHttpPost() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("HTTP POST skipped: WiFi not connected"));
    return;
  }

  // Copy the shared values once so the payload is consistent.
  bool ok = sensorReadOk;
  float t = temperature;
  float h = humidity;
  bool m = motionAlert;

  if (!ok) {
    Serial.println(F("HTTP POST skipped: no valid sensor reading"));
    return;
  }

  char payload[96];
  snprintf(payload, sizeof(payload),
           "{\"temperature\":%.1f,\"humidity\":%.1f,\"motion\":%s}",
           t, h, m ? "true" : "false");

  HTTPClient http;
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.begin(POST_URL);
  http.addHeader("Content-Type", "application/json");

  // Each message goes out in a single println so it cannot be split by
  // output from loop().
  Serial.println(String("HTTP POST payload: ") + payload);

  int code = http.POST((uint8_t*)payload, strlen(payload));

  if (code > 0) {
    String body = http.getString();
    body.replace("\n", " ");
    Serial.println(String("HTTP POST success. Code: ") + code +
                   " | Response: " + body.substring(0, 200));
  } else {
    Serial.println(String("HTTP POST failed. Error: ") + http.errorToString(code));
  }

  httpLastCode = code;
  httpHasResult = true;
  http.end();
}

void handleButton() {
  bool reading = digitalRead(BUTTON);
  if (reading != lastButtonState) {
    lastDebounceTime = millis();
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
  if (millis() - lastDhtRead >= DHT_INTERVAL_MS) {
    lastDhtRead = millis();

    float h = dht.readHumidity();
    float t = dht.readTemperature();

    if (isnan(h) || isnan(t)) {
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

  motionAlert = (digitalRead(PIRPIN) == HIGH);
}

void updateAlerts() {
  tempAlert = (sensorReadOk && temperature > TEMP_THRESHOLD);
  digitalWrite(RED_LED, tempAlert);
  digitalWrite(GREEN_LED, motionAlert);
}

void updateBuzzer() {
  unsigned long now = millis();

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

  if (wanted != currentPattern) {
    currentPattern = wanted;
    buzzerPhaseStart = now;

    if (wanted == PAT_OFF) {
      if (buzzerOn) {
        noTone(BUZZER);
        buzzerOn = false;
      }
    } else {
      tone(BUZZER, PATTERNS[wanted].freq);
      buzzerOn = true;
    }
    return;
  }

  if (currentPattern == PAT_OFF) return;

  const PatternDef &p = PATTERNS[currentPattern];

  if (buzzerOn) {
    if (now - buzzerPhaseStart >= p.onMs) {
      noTone(BUZZER);
      buzzerOn = false;
      buzzerPhaseStart = now;
    }
  } else {
    if (now - buzzerPhaseStart >= p.offMs) {
      tone(BUZZER, p.freq);
      buzzerOn = true;
      buzzerPhaseStart = now;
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
  Serial.print(buzzMode);
  Serial.print(F(" | WiFi: "));
  if (wifiConnected) {
    Serial.print(WiFi.localIP());
  } else {
    Serial.print(F("disconnected"));
  }
  Serial.print(F(" | HTTP: "));
  if (!httpHasResult) {
    Serial.println(F("pending"));
  } else if (httpLastCode > 0) {
    Serial.println(httpLastCode);       // e.g. 200 = server accepted it
  } else {
    Serial.println(F("fail"));
  }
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
  display.print(F(" W:"));
  display.print(wifiConnected ? F("OK") : F("--"));

  display.display();
}
