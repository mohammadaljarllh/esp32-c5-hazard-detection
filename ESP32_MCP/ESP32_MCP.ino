#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Preferences.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <SPIFFS.h>
#include <WiFiManager.h>
#include <time.h>
#include "Adafruit_SGP40.h"
// ===== MCP9808 settings =====
#define MCP9808_ADDR      0x18
#define REG_AMBIENT_TEMP  0x05
#define REG_RESOLUTION    0x08

// I2C pins (ESP32-C5)
#define SDA_PIN 2
#define SCL_PIN 3

// ===== MQ2 & Alarm & LED pins =====
#define ALARM_PIN 26
#define LED_PIN   12

// ===== TFT ST7735S 80x160 IPS pins =====
#define TFT_CS    8
#define TFT_DC    9
#define TFT_RST   13
#define TFT_SCLK  6
#define TFT_MOSI  7

// Password for the temporary Wi-Fi setup network (8+ characters). Change before uploading.
#define SETUP_AP_PASSWORD "change-me-123"

// ====reset sleep mode=======
#define BUTTON_PIN 5 

Adafruit_ST7735 tft = Adafruit_ST7735(TFT_CS, TFT_DC, TFT_RST);
Adafruit_SGP40 sgp;

WebServer server(80);
Preferences prefs;

// ===== User Settings =====
float tempThreshold = 30.0;
int vocThreshold = 300; 


// ===== Danger States =====
bool smokeDetected = false;
bool tempDanger = false;
bool extremeDanger = false;
bool sleepMode = false;
bool rapidRiseDanger = false; 
int sleepDurationMinutes = 10; 

// ===== Screen update timing =====
unsigned long lastScreenUpdate = 0;
const unsigned long screenInterval = 2000; 
int lastVocIndex = 100; // because SGP40 baseline is 100

// ===== Timing for temp Rise =====
float previousTemp = 0.0;
unsigned long lastTempCheckTime = 0;

// ===== WiFi settings =====
void handleResetWiFi() {
    WiFiManager wm;
    wm.resetSettings();
    server.send(200, "text/plain", "WiFi settings erased. Rebooting...");
    delay(1000);
    ESP.restart();
}


// =====  MCP9808 functions =====
void mcp9808_write8(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(MCP9808_ADDR);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}



void mcp9808_readN(uint8_t reg, uint8_t *buf, uint8_t len) {
  Wire.beginTransmission(MCP9808_ADDR);
  Wire.write(reg);
  Wire.endTransmission(false);
  Wire.requestFrom(MCP9808_ADDR, len);

  for (uint8_t i = 0; i < len; i++) {
    buf[i] = Wire.available() ? Wire.read() : 0;
  }
}



float mcp9808_readTempC() {
  uint8_t d[2];
  mcp9808_readN(REG_AMBIENT_TEMP, d, 2);

  uint16_t raw = ((uint16_t)(d[0] & 0x1F) << 8) | d[1];
  if (d[0] & 0x10) raw -= 8192;

  return raw * 0.0625f;
}



// ===== Alarm control =====
void alarmOn() {
  digitalWrite(ALARM_PIN, HIGH);
}

void alarmOff() {
  digitalWrite(ALARM_PIN, LOW);
}

//===== TFT display  =====
void updateDisplay(float temp, bool smoke, bool tempDangerFlag, bool extremeFlag) {
  tft.fillScreen(ST77XX_BLACK);
  tft.setCursor(0, 5);

  if (extremeFlag) {
    tft.setTextColor(ST77XX_RED);
    tft.setTextSize(3);
    tft.println(" FIRE");
    tft.println(" DANGER!");
    tft.setTextSize(2);
    tft.println("SMOKE+HEAT");
    return;
  }

  if (smoke) {
    tft.setTextColor(ST77XX_YELLOW);
    tft.setTextSize(3);
    tft.println(" SMOKE");
    tft.println(" ALERT!");
    return;
  }

  if (tempDangerFlag) {
    tft.setTextColor(ST77XX_ORANGE);
    tft.setTextSize(3);
    tft.println(" HIGH");
    tft.println(" TEMP!");
    tft.print("T=");
    tft.print(temp, 1);
    tft.println("C");
    return;
  }

  tft.setTextColor(ST77XX_GREEN);
  tft.setTextSize(2);
  tft.println(" Temp:");
  tft.setCursor(10, 35);
  tft.setTextSize(5);
  tft.print(temp, 1);
  tft.setTextSize(2);
  tft.println("C");
}

//  ===== JSON Handlers =====

void handleTempJSON() {
  
  
server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
server.sendHeader("Pragma", "no-cache");
server.sendHeader("Expires", "-1");
server.sendHeader("Access-Control-Allow-Origin", "*");  
  float t = mcp9808_readTempC();
  String json = "{\"temp\": " + String(t, 2) + "}";
  server.send(200, "application/json", json);
}

void handleSmokeJSON() {
server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
server.sendHeader("Pragma", "no-cache");
server.sendHeader("Expires", "-1");
server.sendHeader("Access-Control-Allow-Origin", "*");  
  
  // Send both the true/false and the raw value
 String json = "{\"smoke\": " + String(smokeDetected ? "true" : "false") + ", \"rawValue\": " + String(lastVocIndex) + "}";
  server.send(200, "application/json", json);
}

void handleTempDangerJSON() {
  server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
server.sendHeader("Pragma", "no-cache");
server.sendHeader("Expires", "-1");
server.sendHeader("Access-Control-Allow-Origin", "*");  
  String json = "{\"danger\": ";
  json += tempDanger ? "true" : "false";
  json += "}";
  server.send(200, "application/json", json);
}

void handleExtremeJSON() {
  server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
server.sendHeader("Pragma", "no-cache");
server.sendHeader("Expires", "-1");
server.sendHeader("Access-Control-Allow-Origin", "*");  
  String json = "{\"extreme\": ";
  json += extremeDanger ? "true" : "false";
  json += "}";
  server.send(200, "application/json", json);
}

void handleSettingsJSON() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  String json = "{\"tempTh\": " + String(tempThreshold, 1) +", \"vocTh\": " + String(vocThreshold) + ", \"sleepDuration\": " + String(sleepDurationMinutes) +  ", \"sleepMode\": " + String(sleepMode ? "true" : "false") + "}";
  server.send(200, "application/json", json);
}

// ===== Save Settings =====
void handleSave() {
  if (server.hasArg("temp")) tempThreshold = server.arg("temp").toFloat();
  if (server.hasArg("vocTh")) vocThreshold = server.arg("vocTh").toInt();

  sleepMode = server.hasArg("sleepMode") ? true : false; 
  if (server.hasArg("sleepTime")) sleepDurationMinutes = server.arg("sleepTime").toInt();

  prefs.putFloat("tempTh", tempThreshold);
  prefs.putInt("vocTh", vocThreshold); 
  prefs.putBool("sleepMode", sleepMode);
  prefs.putInt("sleepDuration", sleepDurationMinutes);
  server.send(200, "text/html","<h3>Settings Saved!</h3><a href='/'>Back</a>");
}
void initTime() {
    configTime(0, 0, "pool.ntp.org", "time.nist.gov");

    struct tm timeinfo;
    int retry = 0;
    
    // Try to get time, but timeout after 10 attempts (2 seconds)
    while (!getLocalTime(&timeinfo) && retry < 10) {
        Serial.print(".");
        delay(200);
        retry++;
    }
    if (retry >= 10) {
        Serial.println("\nFailed to obtain time");
    } else {
        Serial.println("\nTime successfully synchronized");
    }
}


// ===== HTML Page =====
void handleRoot() {
  String html = R"HTML(
<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<title>ESP32-C5 Live Panel</title>
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<style>
  body {
    background:#121212;
    color:#f5f5f5;
    font-family:Arial, sans-serif;
    text-align:center;
    margin:0;
    padding:20px;
  }
  h1 {
    margin-bottom:10px;
  }
  .main-container {
    display:flex;
    flex-direction:column;
    gap:20px;
    align-items:center;
  }

  .row {
    display:flex;
    flex-wrap:wrap;
    gap:20px;
    justify-content:center;
    width:100%;
    max-width:860px; /* Fits two 420px cards side by side */
  }
  .card {
    background:#1e1e1e;
    padding:20px;
    border-radius:12px;
    box-shadow:0 0 10px rgba(0,0,0,0.6);
    flex: 1 1 300px; /* allow cards to sit next to each other */
    max-width:420px;
    box-sizing:border-box;
  }
  .card-wide {
    max-width:860px; /* Allows Settings and Alerts to span across both columns */
    width:100%;
  }
  .card h2 {
    margin-top:0;
  }
  label {
    display:block;
    text-align:left;
    margin:8px 0 4px;
    font-size:0.9rem;
  }
  input, select {
    width:100%;
    padding:8px;
    border-radius:6px;
    border:1px solid #444;
    background:#222;
    color:#f5f5f5;
    box-sizing:border-box;
  }
  button {
    margin-top:12px;
    padding:10px 16px;
    border:none;
    border-radius:6px;
    background:#3f51b5;
    color:white;
    cursor:pointer;
    font-weight:bold;
    width:100%;
  }
  button:hover {
    background:#5c6bc0;
  }
  .alert {
    display:none;
    padding:10px;
    margin:5px 0;
    border-radius:8px;
    font-weight:bold;
  }
  #smokeAlert { background:#b00020; }
  #tempAlert { background:#ff8c00; }
  #extremeAlert { background:#ff1744; }
  .temp-display { font-size: 2.5rem; font-weight: bold; margin: 20px 0; }
</style>
</head>
<body>

<h1>ESP32-C5 & RISC_V</h1>
<p>Live Panel</p>

<div class="main-container">

  <div class="card card-wide">
    <h2>Alerts</h2>
    <div id="extremeAlert" class="alert">☠️ EXTREME DANGER — SMOKE & HIGH TEMPERATURE DETECTED! ☠️</div>
    <div id="smokeAlert" class="alert">🚨 SMOKE DETECTED! 🚨</div>
    <div id="tempAlert" class="alert">⚠️ HIGH TEMPERATURE! ⚠️</div>
    <div id="tempAlert" class="alert">⚠️ RAPID TEMP RISE! ⚠️</div>
    <p id="noAlertsMsg" style="color:#4CAF50; font-weight:bold; margin-bottom:0;">No active alerts.</p>
  </div>
  
  <div class="row">
    <div class="card">
      <h2>Live Temperature</h2>
      <div class="temp-display"><span id="tempValue">--</span> °C</div>
    </div>

    <div class="card">
      <h2>Air Quality</h2>
      <p>Status: <b id="airStatus">--</b></p>
      <p>VOC Index: <span id="vocValue">--</span> / 500</p>
      <progress id="airBar" value="0" max="500" style="width:100%;"></progress>
    </div>
  </div>
   
  <div class="card card-wide">
    <h2>Settings</h2>
    <form action="/save" method="POST">
      <label for="tempThInput">Temperature Alarm Threshold (°C):</label>
      <input type="number" step="0.1" name="temp" id="tempThInput" style="margin-bottom:15px;">

      <label for="vocThInput">Air Quality/Smoke Threshold (Index 100-500):</label>
      <input type="number" name="vocTh" id="vocThInput" min="100" max="500">
      <p style="font-size:0.75rem; color:#aaa; margin-top:4px;">Default is 300. Lower numbers make it more sensitive.</p>


      
      <div style="background:#2a2a2a; padding:10px; border-radius:6px; margin-top:15px; text-align:left;">
        <label style="display:flex; align-items:center; font-weight:bold; color:#f5f5f5;">
          <input type="checkbox" name="sleepMode" id="sleepModeCheckbox" style="width:auto; margin-right:10px;">
          Enable Battery Sleep Mode
        </label>
        
        <label style="margin-top:10px;">Sleep Duration (Minutes):</label>
        <input type="number" name="sleepTime" id="sleepTimeInput" min="1" max="1440">
        
        <p style="font-size:0.8rem; color:#aaa; margin-bottom:0;">Device stays awake for 90s on boot to read sensors.</p>
      </div>
            
      <button type="submit">Save Settings</button>
      <button type="button" onclick="location.href='/resetwifi'" style="background:#b00020; margin-top:10px;">Reset WiFi</button>
    </form>
  </div>
</div>

<script>
function loadSettings() {
  fetch('/settings')
    .then(r => r.json())
    .then(data => {
      if (data.tempTh !== undefined) document.getElementById('tempThInput').value = data.tempTh.toFixed(1);
      if (data.sleepMode) document.getElementById('sleepModeCheckbox').checked = true;
      if (data.sleepDuration !== undefined) document.getElementById('sleepTimeInput').value = data.sleepDuration;
      if (data.vocTh !== undefined) document.getElementById('vocThInput').value = data.vocTh;
    });
}

window.onload = function() {
  loadSettings();
  updateAllData();
  // Refresh live data every 2 seconds while awake
  setInterval(updateAllData, 2000); 
};

function updateAllData() {
  updateTemp();
  updateSmoke();
  updateTempDanger();
  updateExtreme();
}

function updateTemp() {
  fetch('/temp').then(r => r.json()).then(data => {
    document.getElementById('tempValue').innerText = data.temp.toFixed(2);
  });
}

function updateSmoke() {
  fetch('/smoke').then(r => r.json()).then(data => {
      let smokeAlert = document.getElementById('smokeAlert');
      // Show the big red banner if the user's custom threshold is breached
      smokeAlert.style.display = data.smoke ? "block" : "none";
      
      document.getElementById('vocValue').innerText = data.rawValue;
      document.getElementById('airBar').value = data.rawValue;
      
      let statusEl = document.getElementById('airStatus');
      
      // Tier 4: Danger (Triggered by your custom vocThreshold, default 300)
      if (data.smoke) {
        statusEl.innerText = "🚨 DANGER - SMOKE/GAS";
        statusEl.style.color = "#ff1744"; // Red
      } 
      // Tier 3: Poor Air Quality
      else if (data.rawValue >= 250) {   
        statusEl.innerText = "⚠️ Poor Air Quality";
        statusEl.style.color = "#ff8c00"; // Orange
      } 
      // Tier 2: Moderate Air Quality
      else if (data.rawValue >= 150) {
        statusEl.innerText = "🟡 Moderate Air";
        statusEl.style.color = "#ffd600"; // Yellow
      } 
      // Tier 1: Clean Air (Baseline is usually around 100)
      else {
        statusEl.innerText = "✅ Clean Air";
        statusEl.style.color = "#4CAF50"; // Green
      }
      
      checkAllAlerts();
  });
}

function updateTempDanger() {
  fetch('/tempDanger').then(r => r.json()).then(data => {
    document.getElementById('tempAlert').style.display = data.danger ? "block" : "none";
    checkAllAlerts();
  });
}

function updateExtreme() {
  fetch('/extreme').then(r => r.json()).then(data => {
    document.getElementById('extremeAlert').style.display = data.extreme ? "block" : "none";
    checkAllAlerts();
  });
}

function checkAllAlerts() {
  let hasAlerts = document.getElementById('smokeAlert').style.display === "block" || 
                  document.getElementById('tempAlert').style.display === "block" || 
                  document.getElementById('extremeAlert').style.display === "block";
  document.getElementById('noAlertsMsg').style.display = hasAlerts ? "none" : "block";
}
document.addEventListener('DOMContentLoaded', function() {
  if ("Notification" in window) {
    Notification.requestPermission().then(function(permission) {
      console.log("Notification permission:", permission);
    });
  }
});
// === Notification ==== 
let lastNotificationTime = 0; // Timer to prevent spam


function triggerBrowserNotification(title, message) {
  if ("Notification" in window && Notification.permission === "granted") {
    let now = Date.now();
    // Only send a notification once every 60 seconds (60000 ms)
    if (now - lastNotificationTime > 60000) {
      new Notification(title, {
        body: message,
        icon: "⚠️" // Shows a warning icon
      });
      lastNotificationTime = now;
    }
  }
}


function checkAllAlerts() {
  let extreme = document.getElementById('extremeAlert').style.display === "block";
  let smoke = document.getElementById('smokeAlert').style.display === "block";
  let temp = document.getElementById('tempAlert').style.display === "block";
  
  if (extreme) {
    triggerBrowserNotification("🔥 EXTREME DANGER", "Smoke and High Heat Detected!");
  } else if (smoke) {
    triggerBrowserNotification("🚨 SMOKE ALERT", "Poor air quality or smoke detected in the room.");
  } else if (temp) {
    triggerBrowserNotification("⚠️ HIGH TEMP", "Room temperature has exceeded the safety limit.");
  }
  
  document.getElementById('noAlertsMsg').style.display = (extreme || smoke || temp) ? "none" : "block";
}
</script>
</body>
</html>
)HTML";

  server.send(200, "text/html", html);
}
void handleLog() {
    File f = SPIFFS.open("/temp_log.csv", FILE_READ);
    if (!f) {
        server.send(404, "text/plain", "No log file");
        return;
    }

    server.streamFile(f, "text/plain");
    f.close();
}

void handleClearLog() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  SPIFFS.remove("/temp_log.csv");
  server.send(200, "text/plain", "Log cleared successfully");
}

void handleToggleSleep() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  sleepMode = !sleepMode;
  prefs.putBool("sleepMode", sleepMode);
  
  String json = "{\"sleepMode\": " + String(sleepMode ? "true" : "false") + "}";
  server.send(200, "application/json", json);
}


// ===== Setup =====
void setup() {
  Serial.begin(921600);
  SPIFFS.begin(true);
  
  prefs.begin("settings", false);
  sleepDurationMinutes = prefs.getInt("sleepDuration", 10);
  tempThreshold = prefs.getFloat("tempTh", 30.0);
  vocThreshold = prefs.getInt("vocTh", 300);

  WiFiManager wm;
  WiFi.mode(WIFI_STA);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  tempThreshold = prefs.getFloat("tempTh", 30.0);
  sleepMode = prefs.getBool("sleepMode", false);
  

  // Tell the ESP32 to wake up if GPIO 5 gets pulled LOW (button pressed)
esp_deep_sleep_enable_gpio_wakeup(1ULL << BUTTON_PIN, ESP_GPIO_WAKEUP_GPIO_LOW);

    // If it cannot connect, it will start AP mode automatically
    if (!wm.autoConnect("ESP32-Setup", SETUP_AP_PASSWORD)) {
        Serial.println("Failed to connect");
        ESP.restart();
    }
    initTime();
    Serial.println("Connected to WiFi");
    Serial.print("Connected! IP Address: ");
  Serial.println(WiFi.localIP());
  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(100000);
  mcp9808_write8(REG_RESOLUTION, 3);
  if (!sgp.begin()) {
    Serial.println("SGP40 sensor not found!");
  }
  
  pinMode(ALARM_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);

  SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.initR(INITR_MINI160x80);
  tft.setRotation(1);
  tft.fillScreen(ST77XX_BLACK);
  
  
  
  

  server.on("/", handleRoot);
  server.on("/temp", handleTempJSON);
  server.on("/smoke", handleSmokeJSON);
  server.on("/tempDanger", handleTempDangerJSON);
  server.on("/extreme", handleExtremeJSON);
  server.on("/settings", handleSettingsJSON);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/log", handleLog);
  server.on("/clearlog", handleClearLog);
  server.on("/resetwifi", handleResetWiFi);
  server.begin();
}

// ===== Main loop =====
void loop() {
  server.handleClient();
  unsigned long now = millis();

  // 1. NON-BLOCKING SENSOR POLLING (Read exactly once per second)
  static unsigned long lastSensorPoll = 0;
  static float t = 0.0; // Remembers temp between loops
  
  if (now - lastSensorPoll >= 1000) {
    lastSensorPoll = now;
    t = mcp9808_readTempC();
    // Feed current temp (t) into SGP40 for highly accurate VOC calculation
    lastVocIndex = sgp.measureVocIndex(t, 50.0);
  }

  // ---  Temperature  Rise  ---
  // Check the temperature every 10 seconds (10000 ms)
  if (now - lastTempCheckTime >= 10000) {
    if (previousTemp > 0.0) { // Ignore the very first boot reading
      float tempDifference = t - previousTemp;
      // If temp rises by 0.5C or more in just 10 seconds, trigger rapid alarm!
      rapidRiseDanger = (tempDifference >= 0.5); 
    }
    previousTemp = t; // Save current temp for the next 10-second check
    lastTempCheckTime = now;
  }

  // --- Alarm Logic ---
  smokeDetected = (lastVocIndex >= vocThreshold); 
  tempDanger = (t >= tempThreshold) || rapidRiseDanger; 
  extremeDanger = (smokeDetected && tempDanger);

  if (extremeDanger) {
    // ULTRA FAST BEEP: 100ms ON, 100ms OFF
    bool franticPulse = (now % 200 < 100);
    digitalWrite(LED_PIN, franticPulse);
    digitalWrite(ALARM_PIN, franticPulse);
    
  } else if (smokeDetected || tempDanger) {
    // SLOW WARNING BEEP: 200ms ON, 800ms OFF
    bool slowPulse = (now % 1000 < 200);
    digitalWrite(LED_PIN, slowPulse);
    digitalWrite(ALARM_PIN, slowPulse);
    
  } else {
    // Room is safe
    digitalWrite(LED_PIN, LOW);
    digitalWrite(ALARM_PIN, LOW);
  }

  // --- Screen Update ---
  if (now - lastScreenUpdate >= screenInterval) {
    lastScreenUpdate = now;
    updateDisplay(t, smokeDetected, tempDanger, extremeDanger);
  }

  // --- Data Logging (Every 2 mins) ---
  static unsigned long lastReading = 0;
  static float tempSum = 0;
  static int tempCount = 0;

  if (now - lastReading >= 120000) {  
    lastReading = now;
    tempSum += t; // Use the stored 't'
    tempCount++;

    if (tempCount >= 30) {
      float hourlyAvg = tempSum / tempCount;
      File f = SPIFFS.open("/temp_log.csv", FILE_APPEND);
      if (f) {
        struct tm timeinfo;
        getLocalTime(&timeinfo);
        char timestamp[25];
        strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%S", &timeinfo);        
        f.printf("%s,%.2f\n", timestamp, hourlyAvg);
        f.close();
      }
      tempSum = 0;
      tempCount = 0;
    }
  }

  // --- NON-BLOCKING BUTTON DEBOUNCE ---
  static unsigned long lastDebounceTime = 0;
  static int lastButtonState = HIGH;
  static int buttonState = HIGH;

  int reading = digitalRead(BUTTON_PIN);

  // If the switch changed (due to noise or pressing)
  if (reading != lastButtonState) {
    lastDebounceTime = now;
  }

  // If the reading has been stable for 50ms
  if ((now - lastDebounceTime) > 50) {
    if (reading != buttonState) {
      buttonState = reading;

      // Only toggle sleep mode when the button is actively pushed DOWN
      if (buttonState == LOW) {
        sleepMode = !sleepMode; 
        prefs.putBool("sleepMode", sleepMode); 
        Serial.println(sleepMode ? "Sleep Mode ON!" : "Sleep Mode OFF!");
      }
    }
  }
  lastButtonState = reading;

  // ===== Deep Sleep Logic =====
  if (sleepMode) {
    if (now > 90000) { 
      // Only go to sleep if the room is perfectly safe!
      if (!extremeDanger && !smokeDetected && !tempDanger) {
        Serial.println("Room is safe. Going to Deep Sleep...");
        uint64_t sleepTime = (uint64_t)sleepDurationMinutes * 60ULL * 1000000ULL; 
        esp_sleep_enable_timer_wakeup(sleepTime);
        esp_deep_sleep_enable_gpio_wakeup(1ULL << BUTTON_PIN, ESP_GPIO_WAKEUP_GPIO_LOW);
        esp_deep_sleep_start(); 
      } else {
        // DANGER DETECTED! Cancel sleep mode to continuously monitor!
        Serial.println("DANGER DETECTED! Canceling Sleep Mode...");
        sleepMode = false; 
        prefs.putBool("sleepMode", false); 
      }
    }
  }
}