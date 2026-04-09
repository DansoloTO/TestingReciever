#include <Arduino.h>
#include <SPI.h>
#include <LoRa.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <vector>
#include <algorithm>
#include <WiFi.h>
#include <HTTPClient.h>

// --- Network Credentials ---
const char* ssid = "Myadz";
const char* password = "Myadz.03040812";

// Supabase Configuration
const char* supabase_url = "https://ttsrktldvvqrgkfhsbbl.supabase.co/rest/v1/sensor_logs";
const char* supabase_key = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJzdXBhYmFzZSIsInJlZiI6InR0c3JrdGxkdnZxcmdrZmhzYmJsIiwicm9sZSI6ImFub24iLCJpYXQiOjE3NzI1NDYxODcsImV4cCI6MjA4ODEyMjE4N30.DkQAOtyA4gezkPFCWPtyoS2UKw2NYvZcAlsAWbql3QY";

// --- Hardware Configuration (LilyGo T-LoRa32 v1.6.1) ---
#define TRIG_PIN 13
#define ECHO_PIN 12
#define SCK 5
#define MISO 19
#define MOSI 27
#define SS 18
#define RST 23
#define DIO0 26
#define BAND 915E6
#define OLED_SDA 21
#define OLED_SCL 22
#define OLED_RST -1

// --- Water Level Calibration ---
const float SENSOR_HEIGHT_CM = 56.0;   
const float MAX_WATER_RISE_PER_CYCLE = 15.0; 

Adafruit_SSD1306 display(128, 64, &Wire, OLED_RST);

// --- Monitoring Variables ---
String dataLinao = "No Data", dataPardo = "No Data";
float confirmedLevelT = 0; 
bool tabunocIsVar = false;
unsigned long lastTabunocUpdate = 0;

// --- Supabase Integration Function ---
void sendToSupabase(String sensorId, float waterLevel, int rssi) {
    if (WiFi.status() == WL_CONNECTED) {
        HTTPClient http;
        String url = String(supabase_url) + "?sensor_id=eq." + sensorId;
        http.begin(url);
        
        http.addHeader("apikey", supabase_key);
        http.addHeader("Authorization", "Bearer " + String(supabase_key));
        http.addHeader("Content-Type", "application/json");
        http.addHeader("Prefer", "return=minimal");

        String json = "{";
        json += "\"water_level_cm\":" + String(waterLevel, 1) + ",";
        json += "\"rssi_dbm\":" + String(rssi); 
        json += "}";

        Serial.print("Supabase Update [" + sensorId + "]: ");
        int httpResponseCode = http.PATCH(json);
        
        if (httpResponseCode >= 200 && httpResponseCode < 300) {
            Serial.println("SUCCESS! (Code: " + String(httpResponseCode) + ")");
        } else {
            Serial.println("FAILED! (Code: " + String(httpResponseCode) + ")");
            Serial.println("Response: " + http.getString()); 
        }
        http.end();
    }
}

// Fast Median Filter (3 samples)
float getLocalDistance() {
    std::vector<float> s;
    for(int i = 0; i < 3; i++) {
        digitalWrite(TRIG_PIN, LOW); delayMicroseconds(2);
        digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
        digitalWrite(TRIG_PIN, LOW);
        long d = pulseIn(ECHO_PIN, HIGH, 25000);
        float dist = (d == 0) ? SENSOR_HEIGHT_CM : (d * 0.034 / 2);
        s.push_back(dist);
        delay(10);
    }
    std::sort(s.begin(), s.end());
    return s[1];
}

void updateOLED() {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(WHITE);
    display.setCursor(15, 0);
    display.println("CEBU MASTER MONITOR");
    display.drawLine(0, 10, 128, 10, WHITE);
    
    display.setCursor(0, 15); display.print("Linao:   "); display.print(dataLinao);
    if(dataLinao != "VARIABLE" && dataLinao != "No Data") display.print(" cm");

    display.setCursor(0, 32); display.print("Tabunoc: "); 
    if(tabunocIsVar) display.print("VARIABLE");
    else { display.print(confirmedLevelT, 1); display.print(" cm"); }

    display.setCursor(0, 49); display.print("Pardo:   "); display.print(dataPardo);
    if(dataPardo != "VARIABLE" && dataPardo != "No Data") display.print(" cm");
    
    display.display();
}

void setup() {
    Serial.begin(115200);
    pinMode(TRIG_PIN, OUTPUT);
    pinMode(ECHO_PIN, INPUT);

    // WiFi Setup
    Serial.print("Connecting to WiFi: ");
    WiFi.begin(ssid, password);
    int wifiRetry = 0;
    while (WiFi.status() != WL_CONNECTED && wifiRetry < 20) { 
        delay(500); Serial.print("."); wifiRetry++;
    }
    if (WiFi.status() == WL_CONNECTED) Serial.println("\nWiFi Connected!");

    Wire.begin(OLED_SDA, OLED_SCL);
    display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
    
    SPI.begin(SCK, MISO, MOSI, SS);
    LoRa.setPins(SS, RST, DIO0);
    if (!LoRa.begin(BAND)) { 
        Serial.println("LoRa Init Failed!");
        while (1); 
    }
    updateOLED();
}

void loop() {
    // 1. READ LOCAL SENSOR (Tabunoc)
    float currentDist = getLocalDistance();
    float currentLevel = SENSOR_HEIGHT_CM - currentDist;
    if (currentLevel < 0) currentLevel = 0;

    float change = currentLevel - confirmedLevelT;

    if (change > 0) {
        if (change > MAX_WATER_RISE_PER_CYCLE) {
            tabunocIsVar = true; // Noise/Object detected
        } else {
            confirmedLevelT = currentLevel; 
            tabunocIsVar = false;
        }
    } else if (change < -5.0) {
        confirmedLevelT = currentLevel; // Valid drop
        tabunocIsVar = false;
    } else {
        tabunocIsVar = false; // Steady or minimal drop
    }

    // Sync Tabunoc Local Data to Supabase every 30 seconds
    if (millis() - lastTabunocUpdate > 30000) {
        sendToSupabase("LORA-TABUNOC", confirmedLevelT, -10); 
        lastTabunocUpdate = millis();
    }

    // 2. CHECK FOR REMOTE DATA (Linao & Pardo)
    // Checking multiple times ensures we catch LoRa packets while handling WiFi
    for(int i = 0; i < 10; i++) {
        int packetSize = LoRa.parsePacket();
        if (packetSize) {
            String incoming = "";
            while (LoRa.available()) incoming += (char)LoRa.read();
            int rssi = LoRa.packetRssi();
            Serial.println("LoRa Received: " + incoming);

            if (incoming.startsWith("L:")) {
                dataLinao = incoming.substring(2);
                sendToSupabase("LORA-LINAO", dataLinao.toFloat(), rssi);
            } 
            else if (incoming.startsWith("P:")) {
                dataPardo = incoming.substring(2);
                sendToSupabase("LORA-PARDO", dataPardo.toFloat(), rssi);
            }
        }
        delay(10); 
    }

    updateOLED();
    
    // Non-blocking WiFi check
    if (WiFi.status() != WL_CONNECTED && millis() % 10000 < 1000) {
        WiFi.begin(ssid, password);
    }
}