#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Updater.h>
#include <WiFiUdp.h>
#include <Wire.h>
#include <EEPROM.h>
#include <InfluxDbClient.h>
#include <InfluxDbCloud.h>

#include "web_assets.h"

#define FIRMWARE_VERSION "1.0.0"

#define AHT10_ADDRESS 0x38
#define SDA_PIN 0
#define SCL_PIN 2
#define BUTTON_PIN 3 

// EEPROM Settings Structure
struct Settings {
  char ssid[33];
  char pass[65];
  unsigned int interval;
  char influxUrl[64];
  char influxOrg[32];
  char influxBucket[32];
  char influxToken[100];
  char timeZone[16];
  char devName[32];
  unsigned int dbInterval;
  char ntpPrimary[32];   
  char ntpSecondary[32]; 
};

Settings settings;

// Global Objects
ESP8266WebServer server(80);
InfluxDBClient client;
Point sensor("environment");

// Global State Variables
float temperature = 0.0;
float humidity = 0.0;
unsigned long lastSample = 0;
unsigned long lastDbWrite = 0;
bool conversionStarted = false;
bool dbConnected = false;

// Button Debouncing Variables
unsigned long buttonPressTime = 0;
bool buttonActive = false;

void setupInflux() {
  if (strlen(settings.influxUrl) > 0) {
    client.setConnectionParams(settings.influxUrl, settings.influxOrg, settings.influxBucket, settings.influxToken, InfluxDbCloud2CACert);
    client.setWriteOptions(WriteOptions().writePrecision(WritePrecision::S).batchSize(1)); 
  }
}

void loadConfig() {
  EEPROM.begin(1024);
  EEPROM.get(0, settings);
}

void saveConfig() {
  EEPROM.put(0, settings);
  EEPROM.commit();
}

void startAPMode() {
  Serial.println("\nStarting AP Mode...");
  WiFi.disconnect();
  WiFi.mode(WIFI_AP);
  String apSSID = (strlen(settings.devName) > 0) ? String(settings.devName) + "-Config" : "AHT10-Config";
  WiFi.softAP(apSSID.c_str()); 
  Serial.print("AP Created. IP: ");
  Serial.println(WiFi.softAPIP());
}

void setup() {
  pinMode(2, OUTPUT);
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  Wire.begin(SDA_PIN, SCL_PIN);
  
  Wire.beginTransmission(AHT10_ADDRESS);
  Wire.write(0xE1);
  Wire.write(0x08);
  Wire.write(0x00);
  Wire.endTransmission();

  loadConfig();
  
  // Standard Fallback Configurations (When there's no stored values in EEPROM, e.g first time boot)
  if (settings.devName[0] == 0 || (uint8_t)settings.devName[0] == 0xFF) {
    strcpy(settings.devName, "ESP-01s-IoT");
  }
  if (settings.dbInterval < 10 || settings.dbInterval > 3600) {
    settings.dbInterval = 60;
  }
  if (settings.interval < 100) {
    settings.interval = 2000;
  }
  if (settings.ntpPrimary[0] == 0 || (uint8_t)settings.ntpPrimary[0] == 0xFF) {
    strcpy(settings.ntpPrimary, "pool.ntp.org");
  }
  if (settings.ntpSecondary[0] == 0 || (uint8_t)settings.ntpSecondary[0] == 0xFF) {
    strcpy(settings.ntpSecondary, "time.google.com");
  }
  saveConfig();
  
  WiFi.hostname(settings.devName);
  WiFi.mode(WIFI_STA);
  WiFi.begin(settings.ssid, settings.pass);

  unsigned long startAttempt = millis();
  bool connected = false;
  while (millis() - startAttempt < 20000) {
    if (WiFi.status() == WL_CONNECTED) {
      connected = true;
      break;
    }
    delay(500);
    Serial.print(".");
  }

  if (!connected) {
    Serial.println("\nConnection Failed!");
    startAPMode();
  } else {
    Serial.println("\nConnected!");
    timeSync(settings.timeZone, settings.ntpPrimary, settings.ntpSecondary);
    setupInflux(); 
  }

  server.on("/", HTTP_GET, []() {
    server.sendHeader("Content-Encoding", "gzip");
    server.sendHeader("Cache-Control", "max-age=86400");
    server.sendHeader("Connection", "close");
    
    server.send_P(200, "text/html", (const char*)dashboard_html_gz, dashboard_html_gz_len);
  });

  server.on("/readings", HTTP_GET, []() {
    char jsonBuffer[64];
    snprintf(jsonBuffer, sizeof(jsonBuffer), "{\"t\":%.4f,\"h\":%.4f}", temperature, humidity);
    server.send(200, "application/json", jsonBuffer);
  });

  server.on("/status", HTTP_GET, []() {
    char jsonBuffer[420]; 
    bool isAP = (WiFi.getMode() & WIFI_AP); 
    
    snprintf(jsonBuffer, sizeof(jsonBuffer),
             "{\"rssi\":%d,\"up\":%lu,\"int\":%d,\"dbInt\":%d,\"ver\":\"%s\",\"mode\":\"%s\",\"ssid\":\"%s\",\"db\":%s,\"name\":\"%s\",\"ntpP\":\"%s\",\"ntpS\":\"%s\"}",
             WiFi.RSSI(), millis(), settings.interval, settings.dbInterval, FIRMWARE_VERSION,
             isAP ? "AP" : "STA", isAP ? (String(settings.devName) + "-Config").c_str() : WiFi.SSID().c_str(),
             dbConnected ? "true" : "false", settings.devName, settings.ntpPrimary, settings.ntpSecondary);
             
    server.send(200, "application/json", jsonBuffer);
  });

  server.on("/scan", HTTP_GET, []() {
    int n = WiFi.scanNetworks();
    String json = "[";
    for (int i = 0; i < n; ++i) {
      if (i) json += ",";
      json += "{\"s\":\"" + WiFi.SSID(i) + "\",\"r\":" + String(WiFi.RSSI(i)) + ",\"e\":" + String(WiFi.encryptionType(i)) + "}";
    }
    json += "]";
    server.send(200, "application/json", json);
  });

  server.on("/save", HTTP_POST, []() {
    bool updated = false;
    bool networkChanged = false;

    if (server.hasArg("int")) {
      unsigned int val = server.arg("int").toInt();
      if(val >= 100 && settings.interval != val) { settings.interval = val; updated = true; }
    }
    
    if (server.hasArg("dbInt")) {
      unsigned int val = server.arg("dbInt").toInt();
      if(val >= 10 && val <= 3600 && settings.dbInterval != val) { settings.dbInterval = val; updated = true; }
    }
    
    if (server.hasArg("devName")) {
      String newName = server.arg("devName");
      if (newName.length() > 0 && newName.length() < 32 && strcmp(settings.devName, newName.c_str()) != 0) {
        strncpy(settings.devName, newName.c_str(), 31);
        settings.devName[31] = '\0';
        updated = true;
        networkChanged = true;
      }
    }

    if (server.hasArg("ntpP")) {
      String val = server.arg("ntpP");
      if (val.length() > 0 && val.length() < 32 && strcmp(settings.ntpPrimary, val.c_str()) != 0) {
        strncpy(settings.ntpPrimary, val.c_str(), 31);
        settings.ntpPrimary[31] = '\0';
        updated = true;
        networkChanged = true; 
      }
    }

    if (server.hasArg("ntpS")) {
      String val = server.arg("ntpS");
      if (val.length() > 0 && val.length() < 32 && strcmp(settings.ntpSecondary, val.c_str()) != 0) {
        strncpy(settings.ntpSecondary, val.c_str(), 31);
        settings.ntpSecondary[31] = '\0';
        updated = true;
        networkChanged = true;
      }
    }

    if (server.hasArg("ssid") && server.hasArg("pass")) {
      String newSSID = server.arg("ssid");
      String newPass = server.arg("pass");
      if (newSSID.length() > 0 && newSSID.length() < 32 && (strcmp(settings.ssid, newSSID.c_str()) != 0 || strcmp(settings.pass, newPass.c_str()) != 0)) {
        strcpy(settings.ssid, newSSID.c_str());
        strcpy(settings.pass, newPass.c_str());
        updated = true;
        networkChanged = true;
      }
    }
    
    if(server.hasArg("dbUrl")) { strncpy(settings.influxUrl, server.arg("dbUrl").c_str(), 63); updated=true; networkChanged=true; }
    if(server.hasArg("dbOrg")) { strncpy(settings.influxOrg, server.arg("dbOrg").c_str(), 31); updated=true; networkChanged=true; }
    if(server.hasArg("dbBkt")) { strncpy(settings.influxBucket, server.arg("dbBkt").c_str(), 31); updated=true; networkChanged=true; }
    if(server.hasArg("dbTkn")) { strncpy(settings.influxToken, server.arg("dbTkn").c_str(), 99); updated=true; networkChanged=true; }

    if (updated) {
      saveConfig();
      server.sendHeader("Connection", "close");
      if (networkChanged) {
        server.send(200, "text/plain", "REBOOTING");
        delay(500);
        ESP.restart();
      } else {
        server.send(200, "text/plain", "OK");
      }
    } else {
      server.sendHeader("Connection", "close");
      server.send(200, "text/plain", "NO_CHANGE");
    }
  });

  server.on("/update", HTTP_POST, []() {
    server.sendHeader("Connection", "close");
    server.send(200, "text/plain", (Update.hasError()) ? "FAIL" : "OK");
    if (!Update.hasError()) ESP.restart();
  }, []() {
    HTTPUpload& upload = server.upload();
    if (upload.status == UPLOAD_FILE_START) {
      Serial.setDebugOutput(true);
      WiFiUDP::stopAll();
      uint32_t maxSketchSpace = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
      if (!Update.begin(maxSketchSpace)) Update.printError(Serial);
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) Update.printError(Serial);
    } else if (upload.status == UPLOAD_FILE_END) {
      if (!Update.end(true)) Update.printError(Serial);
      Serial.setDebugOutput(false);
    }
  });

  server.begin();
}

void loop() {
  server.handleClient();

  if (digitalRead(BUTTON_PIN) == LOW) {
    if (!buttonActive) {
      buttonActive = true;
      buttonPressTime = millis();
    } else if (millis() - buttonPressTime > 5000) {
      startAPMode();
      buttonActive = false;
      while(digitalRead(BUTTON_PIN) == LOW) { delay(10); } 
    }
  } else {
    buttonActive = false;
  }

  if (conversionStarted && millis() - lastSample > 75) {
    Wire.requestFrom(AHT10_ADDRESS, 6);
    if (Wire.available() == 6) {
      uint8_t buf[6];
      for (int i = 0; i < 6; i++) buf[i] = Wire.read();
      uint32_t rawHumidity = ((uint32_t)buf[1] << 12) | ((uint32_t)buf[2] << 4) | (buf[3] >> 4);
      humidity = (rawHumidity * 100.0) / 1048576.0;
      uint32_t rawTemperature = (((uint32_t)buf[3] & 0x0F) << 16) | ((uint32_t)buf[4] << 8) | buf[5];
      temperature = ((rawTemperature * 200.0) / 1048576.0) - 50.0;
    }
    conversionStarted = false;
  }
  else if (!conversionStarted && millis() - lastSample > settings.interval) {
    Wire.beginTransmission(AHT10_ADDRESS);
    Wire.write(0xAC);
    Wire.write(0x33);
    Wire.write(0x00);
    Wire.endTransmission();
    conversionStarted = true;
    lastSample = millis();
  }

  if (WiFi.status() == WL_CONNECTED && strlen(settings.influxUrl) > 0) {
    if (millis() - lastDbWrite > ((unsigned long)settings.dbInterval * 1000)) {
      sensor.clearFields();
      sensor.addField("temperature", temperature);
      sensor.addField("humidity", humidity);
      
      if (!client.writePoint(sensor)) {
        dbConnected = false;
      } else {
        dbConnected = true;
      }
      lastDbWrite = millis();
    }
  }
}