#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "HX711.h"

// Pin Definitions
#define BUTTON_PIN 12
#define LED_POWER 27
#define LED_AP 26
#define SENSOR_OPTO 15
#define DT_PIN 16
#define SCK_PIN 17

// Global Variables
HX711 scale;
WebServer server(80);
Preferences preferences;

// Configuration
String ssid = "";
String password = "";
String device_id = "";
String server_ip = "";

// Device State
bool active = false;
bool apModeActive = false;
bool isMonitoringActive = false;
bool isChamberDetected = false;
String currentSessionId = "";

// Sensor Data
int dropCount = 0;
int minuteDropCount = 0;
float initialWeight = 0.0;
bool isInitialWeightSent = false;
bool isLoadCellReady = false;

// Button Handling
bool lastButtonState = HIGH;
bool currentButtonState;
unsigned long lastDebounceTime = 0;
unsigned long debounceDelay = 50;
unsigned long buttonPressStart = 0;
const unsigned long longPressDuration = 3000;

// Timing
unsigned long lastPingTime = 0;
unsigned long lastMinuteTime = 0;

// Function prototypes
void sendPing();
bool checkInfusionSessionStatus();
void setupAP();
void startMonitoring();
void stopMonitoring();
void handleDropSensor();
void sendMonitoringData(int tpm, float weight);
void reconnectWiFi();
bool sendShutdown();
String getHTML();

void setup() {
  Serial.begin(115200);
  delay(300);

  if (digitalRead(BUTTON_PIN) == LOW) {
    Serial.println("Tombol ditekan saat boot, abaikan input awal...");
    delay(1000);
  }

  // Inisialisasi GPIO
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_POWER, OUTPUT);
  pinMode(LED_AP, OUTPUT);
  digitalWrite(LED_POWER, LOW);
  digitalWrite(LED_AP, LOW);

  // Inisialisasi Preferences
  preferences.begin("infusee", false);

  // Ambil konfigurasi
  ssid = preferences.getString("ssid", "");
  password = preferences.getString("password", "");
  device_id = preferences.getString("device_id", "");
  server_ip = preferences.getString("server_ip", "");
  active = preferences.getBool("device_on", false);
  lastButtonState = active;

  // LED sesuai status
  digitalWrite(LED_POWER, active ? HIGH : LOW);

  // Reset WiFi awal
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(100);

  if (active) {
    Serial.println("ALAT DINYALAKAN");
    initSystem();
  } else {
    Serial.println("ALAT DALAM KEADAAN OFF");
  }
}

void loop() {
  handleButtonToggle();

  if (active) {
    server.handleClient();

    if (isMonitoringActive) {
      handleDropSensor();

      unsigned long currentTime = millis();
      if (currentTime - lastMinuteTime >= 60000) {
        float beratSekarang = isLoadCellReady ? scale.get_units(10) : -1.0;
        sendMonitoringData(minuteDropCount, beratSekarang);
        minuteDropCount = 0;
        lastMinuteTime = currentTime;
      }
    }
  }

  delay(1);
}

void initSystem() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), password.c_str());

  Serial.print("Mencoba konek WiFi...");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) {
    Serial.print(".");
    delay(500);
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("WiFi Terhubung: " + WiFi.localIP().toString());
    sendPing();
  } else {
    Serial.println("Gagal konek WiFi, masuk mode AP.");
    setupAP();
  }

  // Inisialisasi sensor
  scale.begin(DT_PIN, SCK_PIN);
  delay(100);
  if (scale.is_ready()) {
    Serial.println("Load cell terdeteksi.");
    scale.set_scale(412.0);
    scale.tare();
    isLoadCellReady = true;
  } else {
    Serial.println("Load cell TIDAK terdeteksi.");
    isLoadCellReady = false;
  }

  pinMode(SENSOR_OPTO, INPUT);

  // Endpoint monitoring
  server.on("/start-monitoring", HTTP_POST, []() {
    if (!server.hasArg("plain")) {
      server.send(400, "text/plain", "Bad request");
      return;
    }
    String body = server.arg("plain");
    DynamicJsonDocument doc(256);
    deserializeJson(doc, body);
    currentSessionId = doc["id_session"].as<String>();
    startMonitoring();
    server.send(200, "application/json", "{\"status\":\"monitoring_started\"}");
  });

  server.on("/stop-monitoring", HTTP_POST, []() {
    if (!server.hasArg("plain")) {
      server.send(400, "text/plain", "Bad request");
      return;
    }
    String body = server.arg("plain");
    DynamicJsonDocument doc(256);
    deserializeJson(doc, body);
    if (doc["command"].as<String>() == "stop") {
      stopMonitoring();
      server.send(200, "application/json", "{\"status\":\"monitoring_stopped\"}");
    } else {
      server.send(400, "text/plain", "Unknown command");
    }
  });

  server.begin();
}

void handleButtonToggle() {
  int reading = digitalRead(BUTTON_PIN);

  if ((millis() - lastDebounceTime) > debounceDelay) {
    if (reading != lastButtonState) {
    lastDebounceTime = millis();
    }
    if (reading != currentButtonState) {
      currentButtonState = reading;

      if (currentButtonState == LOW) {
        buttonPressStart = millis();
      } else if (buttonPressStart != 0) {
        unsigned long pressDuration = millis() - buttonPressStart;
        buttonPressStart = 0;

        if (pressDuration < 10000) {
          if (pressDuration >= longPressDuration) {
            if (!apModeActive) {
              Serial.println("Long press terdeteksi. AP Mode diaktifkan...");
              setupAP();
            } else {
              Serial.println("Long press terdeteksi. AP Mode dimatikan...");
              WiFi.softAPdisconnect(true);
              apModeActive = false;
              digitalWrite(LED_AP, LOW);
            }
          } else {
            active = !active;
            digitalWrite(LED_POWER, active ? HIGH : LOW);
            preferences.putBool("device_on", active);

            if (active) {
              Serial.println("ALAT DINYALAKAN");
              initSystem();
            } else {
              Serial.println("ALAT DIMATIKAN");
              digitalWrite(LED_AP, LOW);
              WiFi.softAPdisconnect(true);
              apModeActive = false;
              sendShutdown();
            }
          }
        } else {
          Serial.println("Durasi tekan tombol terlalu lama atau tidak valid, diabaikan.");
        }
      }
    }
  }

  lastButtonState = reading;
}

void setupAP() {
  WiFi.disconnect(true);
  delay(100);
  WiFi.mode(WIFI_AP);

  device_id = preferences.getString("device_id", "");
  if (device_id == "") {
    device_id = "0000";
    preferences.putString("device_id", device_id);
  }

  String apName = "Infusee-" + device_id;
  String apPassword = preferences.getString("ap_password", "admin123");
  if (apPassword.length() < 8) {
    apPassword = "admin123";
  }

  if (!WiFi.softAP(apName.c_str(), apPassword.c_str())) {
    Serial.println("Gagal memulai AP");
    return;
  }

  apModeActive = true;
  digitalWrite(LED_AP, HIGH);
  Serial.print("AP aktif: ");
  Serial.print(apName);
  Serial.print(" IP: ");
  Serial.println(WiFi.softAPIP());

  server.on("/", HTTP_GET, []() {
    Serial.println("Serving main page...");
    server.send(200, "text/html", getHTML());
  });

  server.on("/save-wifi", HTTP_POST, []() {
    ssid = server.arg("ssid");
    password = server.arg("password");
    preferences.putString("ssid", ssid);
    preferences.putString("password", password);

    connectWiFi();

    String response = "<h1>WiFi Settings Saved.</h1>";
    if (WiFi.status() == WL_CONNECTED) {
      response += "<p>Connected to WiFi successfully! IP: " + WiFi.localIP().toString() + "</p>";
    } else {
      response += "<p style='color:red;'>Failed to connect to WiFi. Please check SSID/Password.</p>";
    }
    response += "<p><a href='/'>Back</a></p>";
    server.send(200, "text/html", response);
  });

  server.on("/save-device", HTTP_POST, []() {
    String newId = server.arg("device_id");
    if (newId != "") {
      device_id = newId;
      preferences.putString("device_id", device_id);
      server.send(200, "text/html", 
        "<h1>Device ID Saved. Device will restart shortly...</h1>"
        "<meta http-equiv='refresh' content='3;url=/'>");
      Serial.println("Restarting in 3s...");
      delay(3000);
      ESP.restart();
    } else {
      server.send(200, "text/html", "<h1>Device ID tidak boleh kosong. <a href='/'>Back</a></h1>");
    }
  });

  server.on("/save-server", HTTP_POST, []() {
    server_ip = server.arg("server_ip");
    preferences.putString("server_ip", server_ip);
    server.send(200, "text/html", "<h1>Server IP Saved. <a href='/'>Back</a></h1>");
  });

  server.on("/save-ap-password", HTTP_POST, []() {
    String apPassword = server.arg("ap_password");
    if (apPassword.length() >= 8) {
      preferences.putString("ap_password", apPassword);
      server.send(200, "text/html", "<h1>Password Saved. Restarting... <a href='/'>Back</a></h1>");
      delay(3000);
      ESP.restart();
    } else {
      server.send(200, "text/html", "<h1>Password min 8 karakter. <a href='/'>Back</a></h1>");
    }
  });

  server.begin();
}

void reconnectWiFi() {
  WiFi.disconnect(true);
  delay(100);
  WiFi.mode(WIFI_STA);
  
  WiFi.begin(ssid.c_str(), password.c_str());
  
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) {
    delay(100);
    Serial.print(".");
  }
  
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Failed to connect, starting AP...");
    setupAP();
  } else {
    if (apModeActive) {
      WiFi.softAPdisconnect(true);
      apModeActive = false;
      digitalWrite(LED_AP, LOW);
    }
  }
}

void connectWiFi() {
  WiFi.disconnect();
  WiFi.begin(ssid.c_str(), password.c_str());
  
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) {
    delay(100);
    Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("Connected to WiFi: " + WiFi.localIP().toString());
    delay(1000);
    sendPing();
  } else {loadcell
    Serial.println("Failed to connect to WiFi");
    if (active) {
      digitalWrite(LED_AP, HIGH);
      apModeActive = true;
    }
  }
}

void startMonitoring() {
    if (!isMonitoringActive) {
        Serial.println("Memulai monitoring...");
        dropCount = 0;
        minuteDropCount = 0;
        isMonitoringActive = true;

        delay(2000);
        float berat = isLoadCellReady ? scale.get_units(10) : -1.0;
        sendMonitoringData(0, berat);
    }
}

void stopMonitoring() {
    if (isMonitoringActive) {
        Serial.println("Menghentikan monitoring...");
        isMonitoringActive = false;
    }
}

void handleDropSensor() {
  static int lastState = HIGH;
  int sensorState = digitalRead(SENSOR_OPTO);

  if (!isChamberDetected && sensorState == HIGH) {
    isChamberDetected = true;
    Serial.println("Chamber terdeteksi, mulai deteksi tetesan...");
    delay(500);
  }

  if (isChamberDetected) {
    if (lastState == LOW && sensorState == HIGH) {
      dropCount++;
      minuteDropCount++;
      Serial.print("Tetesan! Total: ");
      Serial.print(dropCount);
      Serial.print(" | Menit ini: ");
      Serial.println(minuteDropCount);
    }
    lastState = sensorState;
  }
}

bool checkInfusionSessionStatus() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Not connected to WiFi, cannot check session status");
    return false;
  }

  HTTPClient http;
  String url = "http://" + String(server_ip) + ":8000/session-status";
  http.begin(url);
  http.addHeader("Content-Type", "application/json");

  // Kirim ID perangkat sebagai payload
  DynamicJsonDocument doc(128);
  doc["id_perangkat_infusee"] = device_id;
  String payload;
  serializeJson(doc, payload);

  Serial.println("Checking infusion session status...");
  int httpCode = http.POST(payload);

  if (httpCode == HTTP_CODE_OK) {
    String response = http.getString();
    Serial.println("Response: " + response);

    DynamicJsonDocument resDoc(256);
    DeserializationError error = deserializeJson(resDoc, response);

    if (error) {
      Serial.print("JSON parsing failed: ");
      Serial.println(error.c_str());
      http.end();
      return false;
    }

    // Ambil data dari response
    String status = resDoc["status_sesi_infus"].as<String>();
    String sessionId = resDoc["id_session"].as<String>();

    http.end();

    if (status == "active" && sessionId != "") {
      currentSessionId = sessionId;
      Serial.println("Sesi aktif ditemukan: " + sessionId);
      startMonitoring();
      return true;
    } else {
      Serial.println("Tidak ada sesi aktif.");
      return false;
    }

  } else {
    Serial.printf("Failed to check session status. Error: %d\n", httpCode);
  }

  http.end();
  return false;
}

void sendPing() {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    String url = "http://" + String(server_ip) + ":8000/device/ping";
    String payload = "{\"id_perangkat_infusee\":\"" + String(device_id) + "\", \"alamat_ip_infusee\":\"" + WiFi.localIP().toString() + "\", \"status_device\":\"online\"}";

    const int maxRetries = 5;
    int attempt = 0;
    int code = -1;

    while (attempt < maxRetries) {
      http.begin(url);
      http.addHeader("Content-Type", "application/json");

      code = http.POST(payload);
      Serial.println("Ping Attempt #" + String(attempt + 1) + " - Response: " + String(code));

      if (code == 200) {
        Serial.println(http.getString());
        checkInfusionSessionStatus();
        break;
      } else {
        Serial.println("Ping failed. Retrying in 2 seconds...");
        http.end();
        delay(5000);
      }

      attempt++;
    }

    if (code != 200) {
      Serial.println("Ping failed after maximum retries.");
    } else {
      http.end();
    }
  } else {
    Serial.println("WiFi not connected. Ping skipped.");
  }
}

bool sendShutdown() {
  if (WiFi.status() == WL_CONNECTED && server_ip != "" && device_id != "") {
    HTTPClient http;
    String url = "http://" + server_ip + ":8000/device/off";
    http.begin(url);
    http.addHeader("Content-Type", "application/json");

    String payload = "{\"id_perangkat_infusee\":\"" + device_id + "\"}";
    int code = http.POST(payload);
    Serial.println("Shutdown Response: " + String(code));
    http.end();
    return code == 200;
  }
  Serial.println("Mematikan sistem...");
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  WiFi.softAPdisconnect(true);
  apModeActive = false;
  digitalWrite(LED_AP, LOW);
  isMonitoringActive = false;
  server.stop();
  stopMonitoring();
  return false;
}

void sendMonitoringData(int tpm, float weight) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Not connected to WiFi");
    return;
  }

  if (isnan(weight) || weight < 0) weight = 0;

  HTTPClient http;
  String url = "http://" + String(server_ip) + ":8000/monitoring";
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", "Bearer " + String(device_id));

  DynamicJsonDocument doc(256);
  doc["id_session"] = currentSessionId;
  doc["berat"] = weight;
  doc["tpm_sensor"] = tpm;

  String requestBody;
  serializeJson(doc, requestBody);

  int httpCode = http.POST(requestBody);
  if (httpCode > 0) {
      Serial.print("Data terkirim! Response: ");
      Serial.println(http.getString());
  } else {
      Serial.print("Gagal kirim data. Code: ");
      Serial.println(httpCode);
  }

  http.end();
}

String getHTML() {
  String ssid_display = ssid != "" ? ssid : "";
  String password_display = password != "" ? password : "";
  String device_display = device_id != "" ? device_id : "";
  String serverip_display = server_ip != "" ? server_ip : "";

  String apName = "Infusee-" + device_id;

  String html = R"rawliteral(
  <!DOCTYPE html>
  <html>
  <head>
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <style>
      * { box-sizing: border-box; font-family: Arial, sans-serif; }
      body { background: #f8f8f8; margin: 0; padding: 20px; }
      .section {
        background: white; padding: 15px; margin-bottom: 20px;
        border-radius: 8px; box-shadow: 0 2px 5px rgba(0,0,0,0.1);
        max-width: 400px; margin-left: auto; margin-right: auto;
      }
      h2 { margin-top: 0; font-size: 18px; color: #333; }
      label { display: block; margin-top: 10px; font-weight: bold; font-size: 14px; }
      input[type=text], input[type=password] {
        width: 100%; padding: 8px; margin-top: 5px;
        border: 1px solid #ccc; border-radius: 4px;
      }
      input[type=submit], button {
        margin-top: 15px; width: 100%; padding: 10px;
        background: #007BFF; color: white; border: none; border-radius: 5px;
        font-size: 14px; cursor: pointer;
      }
      input[type=submit]:hover, button:hover {
        background: #0056b3;
      }
      small { color: #888; font-size: 12px; }
    </style>
  </head>
  <body onload="checkSession()">

    <div class="section">
      <h2>WiFi Settings</h2>
      <form action="/save-wifi" method="POST">
        <label>SSID:</label>
        <input type="text" name="ssid" value=")rawliteral" + ssid_display + R"rawliteral(" required>
        <label>Password:</label>
        <input type="password" name="password" id="wifi_password" value=")rawliteral" + password_display + R"rawliteral(" required>
        <label><input type="checkbox" onclick="togglePassword('wifi_password')"> Show Password</label>
        <input type="submit" value="Save WiFi Settings">
      </form>
    </div>

    <div class="section">
      <h2>Server IP/Domain</h2>
      <form action="/save-server" method="POST">
        <input type="text" name="server_ip" value=")rawliteral" + serverip_display + R"rawliteral(" required placeholder="192.168.1.1">
        <input type="submit" value="Save Server IP">
      </form>
    </div>

    <div class="section">
      <h2>Device ID</h2>
      <form action="/save-device" method="POST">
        <input type="text" name="device_id" value=")rawliteral" + device_display + R"rawliteral(" 
               placeholder=")rawliteral" + apName + R"rawliteral(" required>
        <input type="submit" value="Save Device ID">
      </form>
    </div>

    <div class="section">
      <h2>Control Panel Password</h2>
      <form action="/save-ap-password" method="POST">
        <input type="password" name="ap_password" id="ap_password" placeholder="min 8 characters" required>
        <label><input type="checkbox" onclick="togglePassword('ap_password')"> Show Password</label>
        <input type="submit" value="Change Panel Password">
      </form>
      <small>Password digunakan untuk WiFi Access Point "Infusee-ControlPanel"</small>
    </div>

    <script>
      function togglePassword(id) {
        var x = document.getElementById(id);
        x.type = (x.type === "password") ? "text" : "password";
      }
    </script>

  </body>
  </html>
  )rawliteral";

  return html;
}