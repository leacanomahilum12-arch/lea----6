
/* =====================================================
   LEA - ACTIVITY 6
   ESP32 + DHT11 + FIREBASE + 2 RELAYS
   CUSTOM WIFI MANAGER + LITTLEFS WEBSITE
   HOSTED WEBSITE RELAY CONTROL THROUGH FIREBASE
   ===================================================== */

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <DHT.h>
#include <time.h>

/* =====================================================
   PIN CONFIGURATION
   ===================================================== */

#define DHT_PIN 4
#define DHT_TYPE DHT11

#define RELAY1_PIN 26
#define RELAY2_PIN 27

#define RELAY_ON LOW
#define RELAY_OFF HIGH

#define SAMPLE_INTERVAL 10000UL
#define RELAY_POLL_INTERVAL 1000UL

/* =====================================================
   FIREBASE CONFIGURATION
   ===================================================== */

const char* DATABASE_URL =
  "https://leaa-16562-default-rtdb.europe-west1.firebasedatabase.app";

const char* AP_SSID = "lea esp";

/* =====================================================
   OBJECTS
   ===================================================== */

WebServer server(80);
Preferences preferences;
DHT dht(DHT_PIN, DHT_TYPE);

/* =====================================================
   GLOBAL VARIABLES
   ===================================================== */

bool relay1State = false;
bool relay2State = false;

unsigned long lastSample = 0;
unsigned long lastRelayPoll = 0;

/* =====================================================
   WIFI PORTAL
   ===================================================== */

void startPortal() {

  Serial.println();
  Serial.println("Starting LEA WiFi Manager...");

  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP);

  bool started = WiFi.softAP(AP_SSID);

  if (started) {

    Serial.println("WiFi Manager AP started!");

    Serial.print("WiFi Name: ");
    Serial.println(AP_SSID);

    Serial.print("Open this address: http://");
    Serial.println(WiFi.softAPIP());

  } else {

    Serial.println("Failed to start WiFi AP.");

  }

  server.stop();

  server.on("/", HTTP_GET, []() {

    if (LittleFS.exists("/wifi.html")) {

      File file = LittleFS.open("/wifi.html", "r");

      server.streamFile(file, "text/html");

      file.close();

    } else {

      server.send(404, "text/plain", "wifi.html missing");

    }

  });

  server.on("/save", HTTP_POST, []() {

    String ssid = server.arg("ssid");
    String pass = server.arg("pass");

    ssid.trim();

    if (ssid.length() == 0) {

      server.send(
        400,
        "text/plain",
        "WiFi name is required."
      );

      return;
    }

    if (pass.length() > 0 && pass.length() < 8) {

      server.send(
        400,
        "text/plain",
        "WiFi password must have at least 8 characters."
      );

      return;
    }

    preferences.begin("lea-wifi", false);

    preferences.putString("ssid", ssid);
    preferences.putString("pass", pass);
    preferences.putBool("portal", false);

    preferences.end();

    server.send(200, "text/html",

      "<html><body style='font-family:Arial;text-align:center;"
      "background:#0b1220;color:white;padding:40px'>"

      "<h2>WiFi Settings Saved!</h2>"

      "<p>Lea's ESP32 is restarting and connecting to your WiFi.</p>"

      "</body></html>"

    );

    delay(2000);

    ESP.restart();

  });

  server.onNotFound([]() {

    server.sendHeader(
      "Location",
      "http://192.168.4.1/"
    );

    server.send(302, "text/plain", "");

  });

  server.begin();

  while (true) {

    server.handleClient();

    delay(2);

  }

}

/* =====================================================
   CONNECT TO SAVED WIFI
   ===================================================== */

void initializeWiFi() {

  preferences.begin("lea-wifi", false);

  bool portalRequested =
    preferences.getBool("portal", false);

  String ssid =
    preferences.getString("ssid", "");

  String pass =
    preferences.getString("pass", "");

  preferences.end();

  if (portalRequested || ssid.length() == 0) {

    startPortal();

  }

  WiFi.mode(WIFI_STA);

  WiFi.begin(
    ssid.c_str(),
    pass.c_str()
  );

  Serial.print("Connecting to WiFi");

  unsigned long startTime = millis();

  while (
    WiFi.status() != WL_CONNECTED &&
    millis() - startTime < 25000
  ) {

    Serial.print(".");

    delay(500);

  }

  Serial.println();

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println(
      "WiFi connection failed. Opening portal..."
    );

    preferences.begin("lea-wifi", false);

    preferences.putBool("portal", true);

    preferences.end();

    startPortal();

  }

  Serial.println("WiFi Connected!");

  Serial.print("Connected WiFi: ");
  Serial.println(WiFi.SSID());

  Serial.print("ESP32 IP Address: ");
  Serial.println(WiFi.localIP());

}

/* =====================================================
   TIME CONFIGURATION
   ===================================================== */

void initializeTime() {

  configTime(
    8 * 3600,
    0,
    "pool.ntp.org",
    "time.nist.gov"
  );

  Serial.print("Synchronizing time");

  struct tm timeInfo;

  int attempts = 0;

  while (
    !getLocalTime(&timeInfo) &&
    attempts < 20
  ) {

    Serial.print(".");

    delay(500);

    attempts++;

  }

  Serial.println();

  if (getLocalTime(&timeInfo)) {

    Serial.println("Time synchronized!");

  } else {

    Serial.println("Time synchronization failed.");

  }

}

/* =====================================================
   FIREBASE SENSOR UPLOAD
   ===================================================== */

void uploadToFirebase(
  float temperature,
  float humidity
) {

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println(
      "Firebase upload skipped: WiFi disconnected."
    );

    return;

  }

  struct tm timeInfo;

  if (!getLocalTime(&timeInfo)) {

    Serial.println("Cannot get current time.");

    return;

  }

  char dateBuffer[12];
  char timeBuffer[12];

  strftime(
    dateBuffer,
    sizeof(dateBuffer),
    "%Y-%m-%d",
    &timeInfo
  );

  strftime(
    timeBuffer,
    sizeof(timeBuffer),
    "%H:%M:%S",
    &timeInfo
  );

  String path =
    String(DATABASE_URL) +
    "/ESP32_Data/" +
    dateBuffer +
    "/" +
    timeBuffer +
    ".json";

  String json = "{";

  json += "\"temperature\":" + String(temperature, 1) + ",";

  json += "\"humidity\":" + String(humidity, 1);

  json += "}";

  WiFiClientSecure secureClient;

  secureClient.setInsecure();

  HTTPClient http;

  if (http.begin(secureClient, path)) {

    http.addHeader(
      "Content-Type",
      "application/json"
    );

    int responseCode = http.PUT(json);

    if (responseCode > 0) {

      Serial.println(http.getString());

    } else {

      Serial.println(
        http.errorToString(responseCode)
      );

    }

    http.end();

  } else {

    Serial.println(
      "Could not start Firebase sensor request."
    );

  }

}

/* =====================================================
   SENSOR READING
   ===================================================== */

void readSensor() {

  float humidity = dht.readHumidity();

  float temperature = dht.readTemperature();

  if (
    isnan(humidity) ||
    isnan(temperature)
  ) {

    Serial.println("DHT11 reading failed!");

    return;

  }

  Serial.println("------------------------------");

  Serial.print("Temperature: ");

  Serial.print(temperature);

  Serial.println(" C");

  Serial.print("Humidity: ");

  Serial.print(humidity);

  Serial.println(" %");

  uploadToFirebase(
    temperature,
    humidity
  );

}

/* =====================================================
   RELAY HARDWARE CONTROL
   ===================================================== */

void setRelay(int channel, bool state) {

  if (channel == 1) {

    relay1State = state;

    digitalWrite(
      RELAY1_PIN,
      state ? RELAY_ON : RELAY_OFF
    );

  }

  else if (channel == 2) {

    relay2State = state;

    digitalWrite(
      RELAY2_PIN,
      state ? RELAY_ON : RELAY_OFF
    );

  }

}

/* =====================================================
   UPLOAD ACTUAL RELAY STATUS TO FIREBASE

   DATABASE PATH:
   /Relay_Status/relay1
   /Relay_Status/relay2
   ===================================================== */

void uploadRelayStatusToFirebase(
  int channel,
  bool state
) {

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println(
      "Relay status upload skipped: WiFi disconnected."
    );

    return;

  }

  String path =
    String(DATABASE_URL) +
    "/Relay_Status/relay" +
    String(channel) +
    ".json";

  WiFiClientSecure secureClient;

  secureClient.setInsecure();

  HTTPClient http;

  if (!http.begin(secureClient, path)) {

    Serial.println(
      "Cannot start relay status request."
    );

    return;

  }

  http.addHeader(
    "Content-Type",
    "application/json"
  );

  String json = state ? "true" : "false";

  int responseCode = http.PUT(json);

  Serial.print("Relay ");

  Serial.print(channel);

  Serial.print(" status upload: ");

  Serial.println(responseCode);

  if (responseCode < 0) {

    Serial.println(
      http.errorToString(responseCode)
    );

  }

  http.end();

}

/* =====================================================
   READ RELAY COMMAND FROM FIREBASE

   DATABASE PATH:
   /Relay_Control/relay1
   /Relay_Control/relay2
   ===================================================== */

bool readRelayCommandFromFirebase(
  int channel,
  bool &relayCommand
) {

  if (WiFi.status() != WL_CONNECTED) {

    return false;

  }

  String path =
    String(DATABASE_URL) +
    "/Relay_Control/relay" +
    String(channel) +
    ".json";

  WiFiClientSecure secureClient;

  secureClient.setInsecure();

  HTTPClient http;

  if (!http.begin(secureClient, path)) {

    Serial.println(
      "Could not start Firebase relay request."
    );

    return false;

  }

  int responseCode = http.GET();

  if (responseCode != HTTP_CODE_OK) {

    Serial.print("Relay ");

    Serial.print(channel);

    Serial.print(" GET error: ");

    Serial.println(responseCode);

    http.end();

    return false;

  }

  String response = http.getString();

  http.end();

  response.trim();

  if (response == "true") {

    relayCommand = true;

    return true;

  }

  if (response == "false") {

    relayCommand = false;

    return true;

  }

  Serial.print("Invalid Firebase relay command: ");

  Serial.println(response);

  return false;

}

/* =====================================================
   CHECK FIREBASE RELAY COMMANDS

   CHECK EVERY 1 SECOND
   ===================================================== */

void checkFirebaseRelayCommands() {

  if (
    millis() - lastRelayPoll <
    RELAY_POLL_INTERVAL
  ) {

    return;

  }

  lastRelayPoll = millis();

  if (WiFi.status() != WL_CONNECTED) {

    return;

  }

  bool command1 = false;

  bool command2 = false;

  /* ---------------- RELAY 1 ---------------- */

  if (
    readRelayCommandFromFirebase(
      1,
      command1
    )
  ) {

    if (command1 != relay1State) {

      setRelay(1, command1);

      uploadRelayStatusToFirebase(
        1,
        relay1State
      );

      Serial.print("LED 1: ");

      Serial.println(
        relay1State ? "ON" : "OFF"
      );

    }

  }

  /* ---------------- RELAY 2 ---------------- */

  if (
    readRelayCommandFromFirebase(
      2,
      command2
    )
  ) {

    if (command2 != relay2State) {

      setRelay(2, command2);

      uploadRelayStatusToFirebase(
        2,
        relay2State
      );

      Serial.print("LED 2: ");

      Serial.println(
        relay2State ? "ON" : "OFF"
      );

    }

  }

}

/* =====================================================
   WEBSITE FILE HANDLER
   ===================================================== */

void handleFile(
  String path,
  String contentType
) {

  if (LittleFS.exists(path)) {

    File file = LittleFS.open(path, "r");

    server.streamFile(
      file,
      contentType
    );

    file.close();

  } else {

    server.send(
      404,
      "text/plain",
      "File not found: " + path
    );

  }

}

/* =====================================================
   WEBSITE ROUTES
   ===================================================== */

void setupWebRoutes() {

  /* MAIN DASHBOARD */

  server.on("/", HTTP_GET, []() {

    handleFile(
      "/index.html",
      "text/html"
    );

  });

  /* CSS */

  server.on("/style.css", HTTP_GET, []() {

    handleFile(
      "/style.css",
      "text/css"
    );

  });

  /* JAVASCRIPT */

  server.on("/app.js", HTTP_GET, []() {

    handleFile(
      "/app.js",
      "application/javascript"
    );

  });

  /* CHANGE WIFI */

  server.on("/change-wifi", HTTP_GET, []() {

    preferences.begin("lea-wifi", false);

    preferences.putBool("portal", true);

    preferences.end();

    server.send(
      200,
      "text/html",

      "<html><body style='font-family:Arial;text-align:center;"
      "padding:40px'>"

      "<h2>Opening WiFi Manager...</h2>"

      "<p>Reconnect to the <b>lea esp</b> WiFi after restart.</p>"

      "</body></html>"

    );

    delay(1500);

    ESP.restart();

  });

  /* LOCAL RELAY STATUS FOR DEBUGGING */

  server.on("/relay-status", HTTP_GET, []() {

    String json = "{";

    json += "\"relay1\":";

    json += relay1State ? "true" : "false";

    json += ",\"relay2\":";

    json += relay2State ? "true" : "false";

    json += "}";

    server.send(
      200,
      "application/json",
      json
    );

  });

  /* NOT FOUND */

  server.onNotFound([]() {

    server.send(
      404,
      "text/plain",
      "Page not found."
    );

  });

  server.begin();

  Serial.println("Website server started.");

}

/* =====================================================
   SETUP
   ===================================================== */

void setup() {

  Serial.begin(115200);

  delay(500);

  Serial.println();

  Serial.println("================================");

  Serial.println("LEA ACTIVITY 6");

  Serial.println("ESP32 DHT11 + FIREBASE");

  Serial.println("HOSTED WEBSITE RELAY CONTROL");

  Serial.println("================================");

  /* ---------------- RELAY INITIALIZATION ---------------- */

  pinMode(RELAY1_PIN, OUTPUT);

  pinMode(RELAY2_PIN, OUTPUT);

  setRelay(1, false);

  setRelay(2, false);

  Serial.println("Relay 1 initialized OFF.");

  Serial.println("Relay 2 initialized OFF.");

  /* ---------------- DHT11 INITIALIZATION ---------------- */

  dht.begin();

  Serial.println("DHT11 initialized.");

  /* ---------------- LITTLEFS INITIALIZATION ---------------- */

  if (!LittleFS.begin(true)) {

    Serial.println("LittleFS mount failed!");

  } else {

    Serial.println("LittleFS mounted.");

    Serial.println(
      LittleFS.exists("/index.html")
      ? "index.html FOUND"
      : "index.html MISSING"
    );

    Serial.println(
      LittleFS.exists("/style.css")
      ? "style.css FOUND"
      : "style.css MISSING"
    );

    Serial.println(
      LittleFS.exists("/app.js")
      ? "app.js FOUND"
      : "app.js MISSING"
    );

    Serial.println(
      LittleFS.exists("/wifi.html")
      ? "wifi.html FOUND"
      : "wifi.html MISSING"
    );

  }

  /* ---------------- WIFI CONNECTION ---------------- */

  initializeWiFi();

  /* ---------------- TIME ---------------- */

  initializeTime();

  /* ---------------- INITIAL FIREBASE RELAY STATUS ---------------- */

  Serial.println("Uploading initial relay status...");

  uploadRelayStatusToFirebase(
    1,
    relay1State
  );

  uploadRelayStatusToFirebase(
    2,
    relay2State
  );

  /* ---------------- WEB SERVER ---------------- */

  setupWebRoutes();

  /* ---------------- READY ---------------- */

  Serial.println();

  Serial.println("==============================");

  Serial.println("LEA ACTIVITY 6 READY!");

  Serial.print("Dashboard: http://");

  Serial.println(WiFi.localIP());

  Serial.println("Firebase sensor upload: ENABLED");

  Serial.println("Firebase relay control: ENABLED");

  Serial.println("Relay checking interval: 0 second");

  Serial.println("==============================");

}

/* =====================================================
   MAIN LOOP
   ===================================================== */

void loop() {

  /* HANDLE LOCAL WEBSITE */

  server.handleClient();

  /* CHECK FIREBASE RELAY COMMANDS */

  checkFirebaseRelayCommands();

  /* DHT11 SENSOR MONITORING */

  if (
    millis() - lastSample >=
    SAMPLE_INTERVAL
  ) {

    lastSample = millis();

    readSensor();

  }

}
