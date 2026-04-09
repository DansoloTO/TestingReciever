#include <Arduino.h>
#include <SPI.h>
#include <LoRa.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <vector>
#include <algorithm>

// --- Hardware Pins ---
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

Adafruit_SSD1306 display(128, 64, &Wire, OLED_RST);

// --- Monitoring Variables ---
String dataLinao = "No Data";
String dataPardo = "No Data";
String dataTabunoc = "0.0"; // Local data
bool tabunocIsVariable = false;

// Local Sensor Config (Tabunoc)
const float SENSOR_HEIGHT_CM = 200.0;
float confirmedLevelT = 0;
float pendingLevelT = 0;
int confidenceCountT = 0;

// Function to get local distance for Tabunoc
float getLocalDistance() {
    std::vector<float> samples;
    for(int i = 0; i < 5; i++) {
        digitalWrite(TRIG_PIN, LOW);
        delayMicroseconds(2);
        digitalWrite(TRIG_PIN, HIGH);
        delayMicroseconds(10);
        digitalWrite(TRIG_PIN, LOW);
        long duration = pulseIn(ECHO_PIN, HIGH, 30000);
        float d = (duration == 0) ? SENSOR_HEIGHT_CM : (duration * 0.034 / 2);
        samples.push_back(d);
        delay(20);
    }
    std::sort(samples.begin(), samples.end());
    return samples[2];
}

void updateOLED() {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(WHITE);
    display.setCursor(15, 0);
    display.println("CEBU MASTER MONITOR");
    display.drawLine(0, 10, 128, 10, WHITE);

    // Row 1: Linao (Remote)
    display.setCursor(0, 15);
    display.print("Linao:   ");
    display.print(dataLinao); if(dataLinao != "VARIABLE" && dataLinao != "No Data") display.print(" cm");

    // Row 2: Tabunoc (LOCAL)
    display.setCursor(0, 32);
    display.print("Tabunoc: ");
    if(tabunocIsVariable) display.print("VARIABLE");
    else { display.print(dataTabunoc); display.print(" cm"); }

    // Row 3: Pardo (Remote)
    display.setCursor(0, 49);
    display.print("Pardo:   ");
    display.print(dataPardo); if(dataPardo != "VARIABLE" && dataPardo != "No Data") display.print(" cm");

    display.display();
}

void setup() {
    Serial.begin(115200);
    pinMode(TRIG_PIN, OUTPUT);
    pinMode(ECHO_PIN, INPUT);

    Wire.begin(OLED_SDA, OLED_SCL);
    display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
    
    SPI.begin(SCK, MISO, MOSI, SS);
    LoRa.setPins(SS, RST, DIO0);
    if (!LoRa.begin(BAND)) { while (1); }
    
    updateOLED();
}

void loop() {
    // 1. Process Local Sensor (Tabunoc)
    float currentDist = getLocalDistance();
    float currentLevel = SENSOR_HEIGHT_CM - currentDist;
    if (currentLevel < 0) currentLevel = 0;

    // Filter local Tabunoc data
    if (abs(currentLevel - confirmedLevelT) > 5.0) {
        if (abs(currentLevel - pendingLevelT) < 5.0) confidenceCountT++;
        else { pendingLevelT = currentLevel; confidenceCountT = 0; }

        if (confidenceCountT < 5) tabunocIsVariable = true;
        else { confirmedLevelT = currentLevel; tabunocIsVariable = false; }
    } else {
        tabunocIsVariable = false;
        confidenceCountT = 0;
    }
    dataTabunoc = String(confirmedLevelT, 1);

    // 2. Check for Remote Data (Linao & Pardo)
    int packetSize = LoRa.parsePacket();
    if (packetSize) {
        String incoming = "";
        while (LoRa.available()) incoming += (char)LoRa.read();

        if (incoming.startsWith("L:")) dataLinao = incoming.substring(2);
        else if (incoming.startsWith("P:")) dataPardo = incoming.substring(2);
    }

    // 3. Update the shared screen
    updateOLED();
    delay(1000); 
}