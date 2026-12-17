#include <WiFi.h>
#include "Adafruit_MQTT.h"
#include "Adafruit_MQTT_Client.h"
#include <Wire.h>
#include <BH1750.h>
#include "DHT.h"
#include <Adafruit_SGP30.h>
#include <Preferences.h>

// --- WiFi & Adafruit IO Configuration ---
#define WLAN_SSID       "***********"
#define WLAN_PASS       "************"
#define AIO_SERVER      "io.adafruit.com"
#define AIO_SERVERPORT  ****
#define AIO_USERNAME    "**********"
#define AIO_KEY         "******************"

WiFiClient client;
Adafruit_MQTT_Client mqtt(&client, AIO_SERVER, AIO_SERVERPORT, AIO_USERNAME, AIO_KEY);

Adafruit_MQTT_Publish pub_temp = Adafruit_MQTT_Publish(&mqtt, AIO_USERNAME "/feeds/temperature");
Adafruit_MQTT_Publish pub_hum = Adafruit_MQTT_Publish(&mqtt, AIO_USERNAME "/feeds/humidity");
Adafruit_MQTT_Publish pub_soil = Adafruit_MQTT_Publish(&mqtt, AIO_USERNAME "/feeds/soil-moisture");
Adafruit_MQTT_Publish pub_eco2 = Adafruit_MQTT_Publish(&mqtt, AIO_USERNAME "/feeds/eco2");
Adafruit_MQTT_Publish pub_light = Adafruit_MQTT_Publish(&mqtt, AIO_USERNAME "/feeds/light");

Adafruit_MQTT_Subscribe sub_mode = Adafruit_MQTT_Subscribe(&mqtt, AIO_USERNAME "/feeds/mode-cmd");
Adafruit_MQTT_Subscribe sub_pump = Adafruit_MQTT_Subscribe(&mqtt, AIO_USERNAME "/feeds/pump-cmd");
Adafruit_MQTT_Subscribe sub_fan = Adafruit_MQTT_Subscribe(&mqtt, AIO_USERNAME "/feeds/fan-cmd");
Adafruit_MQTT_Subscribe sub_led = Adafruit_MQTT_Subscribe(&mqtt, AIO_USERNAME "/feeds/led-cmd");
Adafruit_MQTT_Subscribe sub_settings = Adafruit_MQTT_Subscribe(&mqtt, AIO_USERNAME "/feeds/settings-cmd");

// --- System State ---
Preferences preferences;
bool manualMode = false;
unsigned long lastPublishTime = 0;
const unsigned long PUBLISH_INTERVAL = 60000; // 1 minute publish

// --- ESP32-S3 Pin Definitions ---
// Sensors
#define SOIL_PIN1 1
#define SOIL_PIN2 4
#define DHTPIN 2
#define DHTTYPE DHT22

// I2C 1 (BH1750)
#define SDA_1 8
#define SCL_1 9

// I2C 2 (SGP30)
#define SDA_2 41
#define SCL_2 42

// Actuators
#define PUMP_PIN 11 
#define FAN1_PIN 12
#define FAN2_PIN 13
#define LED_PIN 5

// --- Sensor Objects ---
DHT dht(DHTPIN, DHTTYPE);
TwoWire I2C_2 = TwoWire(1);
BH1750 lightMeter;
Adafruit_SGP30 sgp;

// --- Moving Average Variables ---
// DHT22
#define WINDOW_SIZE_DHT 5              
#define MEASURE_INTERVAL_DHT 2000   
float tempBuffer[WINDOW_SIZE_DHT];
float humBuffer[WINDOW_SIZE_DHT];
int indexBuffer_dht = 0;
int mesuresRemplies_dht = 0;
float sommeTemp = 0.0;
float sommeHum  = 0.0;
unsigned long lastMeasure_dht = 0;
float tempMoy = 0.0;
float humMoy = 0.0;

// BH1750
#define WINDOW_SIZE_BH 10           
#define MEASURE_INTERVAL_BH 2000    
float luxBuffer[WINDOW_SIZE_BH];
float sommeLux = 0.0;
int indexBuffer_bh = 0;
int mesuresRemplies_bh = 0;
unsigned long lastMeasure_bh = 0;
float luxMoy = 0.0;

// SGP30
#define WINDOW_SIZE_SGP 10 
uint16_t eco2Buffer[WINDOW_SIZE_SGP];
uint16_t tvocBuffer[WINDOW_SIZE_SGP];
uint32_t sommeEco2 = 0;
uint32_t sommeTvoc = 0;
int indexBuffer_sgp = 0;
int mesuresRemplies_sgp = 0;
unsigned long lastMeasure_sgp = 0;
uint16_t eco2Moy = 400; 
uint16_t tvocMoy = 0;

// Capacitive Soil Moisture
const int soilDry = 2500;  
const int soilWet = 1150;  
float averageMoisture = 0.0;

// --- PWM Properties (For ESP32 Core 3.x) ---
const int pwmFreq = 5000;
const int pwmResolution = 8; // 8-bit resolution (0-255)

// --- Constants & Thresholds ---
float TARGET_MOISTURE = 20.0;     
float TARGET_TEMP = 29.0;
float TEMP_LOWER = 26.0;          
float TEMP_UPPER = 32.0;          
float HUMIDITY_FORCE_VENT = 60.0; 
float TARGET_LUX = 1000.0;       
uint16_t ECO2_UPPER = 600;        
uint16_t ECO2_LOWER = 420;

// --- State Variables ---
unsigned long forcedVentStartTime = 0;
bool isForcedVentilating = false;
const unsigned long FORCED_VENT_DURATION = 120000; // 2 minutes
int currentLedPwm = 0; // Current PWM duty cycle for LED (0-255)

// --- Helper Functions ---
void connectMQTT() {
  if (mqtt.connected()) return;
  Serial.print("Connecting to MQTT... ");
  uint8_t retries = 3;
  while (mqtt.connect() != 0) { // connect will return 0 for connected
       Serial.println(mqtt.connectErrorString(mqtt.connect()));
       Serial.println("Retrying MQTT connection in 5 seconds...");
       mqtt.disconnect();
       delay(5000);  
       retries--;
       if (retries == 0) return; // don't block forever
  }
  Serial.println("MQTT Connected!");
}

void sortArray(int *array, int size) {
  for (int i = 0; i < size - 1; i++) {
    for (int j = i + 1; j < size; j++) {
      if (array[i] > array[j]) {
        int temp = array[i];
        array[i] = array[j];
        array[j] = temp;
      }
    }
  }
}

float getMoisture(int pin) {
  const int numSamples = 15;
  int samples[numSamples];
  int sum = 0;
  
  for (int i = 0; i < numSamples; i++) {
    samples[i] = analogRead(pin);
    delay(5); 
  }
  
  sortArray(samples, numSamples);
  
  int validSamples = numSamples - 6;
  for (int i = 3; i < numSamples - 3; i++) {
      sum += samples[i];
  }
  
  int soilRaw = sum / validSamples;
  Serial.print("Capteur Sol (Pin "); Serial.print(pin); Serial.print(") - ADC Brut : "); Serial.println(soilRaw);
  
  float moisture = (soilDry - soilRaw) * 100.0 / (soilDry - soilWet);
  return constrain(moisture, 0, 100);
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  
  // Connect to WiFi
  Serial.println(); Serial.print("Connecting to "); Serial.println(WLAN_SSID);
  WiFi.begin(WLAN_SSID, WLAN_PASS);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected");
  
  // Load Preferences
  preferences.begin("greenhouse", false);
  TARGET_MOISTURE = preferences.getFloat("t_moist", 20.0);
  TARGET_TEMP = preferences.getFloat("t_temp", 29.0);
  TEMP_LOWER = TARGET_TEMP - 3.0;
  TEMP_UPPER = TARGET_TEMP + 3.0;
  HUMIDITY_FORCE_VENT = preferences.getFloat("t_hum", 60.0);
  TARGET_LUX = preferences.getFloat("t_lux", 1000.0);
  ECO2_UPPER = preferences.getUShort("t_eco2", 600);
  ECO2_LOWER = max(400, (int)ECO2_UPPER - 180);
  
  // Setup MQTT subscriptions
  mqtt.subscribe(&sub_mode);
  mqtt.subscribe(&sub_pump);
  mqtt.subscribe(&sub_fan);
  mqtt.subscribe(&sub_led);
  mqtt.subscribe(&sub_settings);

  // Initialize I2C buses
  Wire.begin(SDA_1, SCL_1);
  I2C_2.begin(SDA_2, SCL_2);

  if (lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, 0x23, &Wire)) {
    Serial.println("BH1750 initialisé (0x23)");
  } else if (lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, 0x5C, &Wire)) {
    Serial.println("BH1750 initialisé (0x5C)");
  } else {
    Serial.println("Erreur : BH1750 non détecté !");
  }

  if (!sgp.begin(&I2C_2)) {
    Serial.println("SGP30 non détecté !");
  } else {
    Serial.println("SGP30 initialisé");
  }

  dht.begin();
  Serial.println("DHT22 initialisé");

  // Initialize Analog Pins
  pinMode(SOIL_PIN1, INPUT);
  pinMode(SOIL_PIN2, INPUT);

  // Initialize Actuators
  pinMode(PUMP_PIN, OUTPUT);
  digitalWrite(PUMP_PIN, LOW);

  ledcAttach(FAN1_PIN, pwmFreq, pwmResolution);
  ledcAttach(FAN2_PIN, pwmFreq, pwmResolution);
  ledcAttach(LED_PIN, pwmFreq, pwmResolution);
}

void loop() {
  connectMQTT();
  
  // Handle MQTT Incoming Subscriptions
  Adafruit_MQTT_Subscribe *subscription;
  while ((subscription = mqtt.readSubscription(20))) { // 20ms timeout
    if (subscription == &sub_mode) {
      String val = (char *)sub_mode.lastread;
      if (val == "ON" || val == "1" || val == "MANUAL") {
        manualMode = true;
        Serial.println("System Mode: MANUAL");
      } else {
        manualMode = false;
        Serial.println("System Mode: AUTO");
      }
    }

    if (subscription == &sub_settings) {
      String payload = (char *)sub_settings.lastread;
      Serial.print("Received settings: ");
      Serial.println(payload);
      
      int firstComma = payload.indexOf(',');
      int secondComma = payload.indexOf(',', firstComma + 1);
      int thirdComma = payload.indexOf(',', secondComma + 1);
      int fourthComma = payload.indexOf(',', thirdComma + 1);

      if (firstComma > 0 && secondComma > 0 && thirdComma > 0 && fourthComma > 0) {
        TARGET_MOISTURE = payload.substring(0, firstComma).toFloat();
        TARGET_TEMP = payload.substring(firstComma + 1, secondComma).toFloat();
        HUMIDITY_FORCE_VENT = payload.substring(secondComma + 1, thirdComma).toFloat();
        TARGET_LUX = payload.substring(thirdComma + 1, fourthComma).toFloat();
        ECO2_UPPER = payload.substring(fourthComma + 1).toInt();

        TEMP_LOWER = TARGET_TEMP - 3.0;
        TEMP_UPPER = TARGET_TEMP + 3.0;
        ECO2_LOWER = max(400, (int)ECO2_UPPER - 180);

        preferences.putFloat("t_moist", TARGET_MOISTURE);
        preferences.putFloat("t_temp", TARGET_TEMP);
        preferences.putFloat("t_hum", HUMIDITY_FORCE_VENT);
        preferences.putFloat("t_lux", TARGET_LUX);
        preferences.putUShort("t_eco2", ECO2_UPPER);

        Serial.println("Settings updated and saved to NVM!");
      }
    }
    
    if (manualMode) { // Only process actuator cmds if in manual mode
      if (subscription == &sub_pump) {
        String val = (char *)sub_pump.lastread;
        digitalWrite(PUMP_PIN, (val == "ON" || val == "1") ? HIGH : LOW);
      }
      if (subscription == &sub_fan) {
        int fanSpeed = atoi((char *)sub_fan.lastread);
        ledcWrite(FAN1_PIN, fanSpeed);
        ledcWrite(FAN2_PIN, fanSpeed);
      }
      if (subscription == &sub_led) {
        int ledVal = atoi((char *)sub_led.lastread);
        currentLedPwm = ledVal;
        ledcWrite(LED_PIN, ledVal);
      }
    }
  }

  unsigned long now = millis();

  // --- 1. Read Sensors (Non-blocking) ---
  if (now - lastMeasure_bh >= MEASURE_INTERVAL_BH) {
    lastMeasure_bh = now;
    float lux = lightMeter.readLightLevel();
    if (lux >= 0) {
      if (mesuresRemplies_bh == WINDOW_SIZE_BH) sommeLux -= luxBuffer[indexBuffer_bh];
      else mesuresRemplies_bh++;
      luxBuffer[indexBuffer_bh] = lux;
      sommeLux += lux;
      indexBuffer_bh = (indexBuffer_bh + 1) % WINDOW_SIZE_BH;
      luxMoy = sommeLux / mesuresRemplies_bh;
    }
  }

  if (now - lastMeasure_sgp >= 1000) {
    lastMeasure_sgp = now;
    if (sgp.IAQmeasure()) {
      if (mesuresRemplies_sgp == WINDOW_SIZE_SGP) {
        sommeEco2 -= eco2Buffer[indexBuffer_sgp];
        sommeTvoc -= tvocBuffer[indexBuffer_sgp];
      } else mesuresRemplies_sgp++;
      
      eco2Buffer[indexBuffer_sgp] = sgp.eCO2;
      tvocBuffer[indexBuffer_sgp] = sgp.TVOC;
      sommeEco2 += sgp.eCO2;
      sommeTvoc += sgp.TVOC;
      
      indexBuffer_sgp = (indexBuffer_sgp + 1) % WINDOW_SIZE_SGP;
      eco2Moy = sommeEco2 / mesuresRemplies_sgp;
      tvocMoy = sommeTvoc / mesuresRemplies_sgp;
    }
  }

  if (now - lastMeasure_dht >= MEASURE_INTERVAL_DHT) {
    lastMeasure_dht = now;
    float h = dht.readHumidity();
    float t = dht.readTemperature();
    if (!isnan(h) && !isnan(t)) {
      if (mesuresRemplies_dht == WINDOW_SIZE_DHT) {
        sommeTemp -= tempBuffer[indexBuffer_dht];
        sommeHum  -= humBuffer[indexBuffer_dht];
      } else mesuresRemplies_dht++;
      
      tempBuffer[indexBuffer_dht] = t;
      humBuffer[indexBuffer_dht]  = h;
      sommeTemp += t;
      sommeHum  += h;
      
      indexBuffer_dht = (indexBuffer_dht + 1) % WINDOW_SIZE_DHT;
      tempMoy = sommeTemp / mesuresRemplies_dht;
      humMoy  = sommeHum  / mesuresRemplies_dht;
    }
  }

  static unsigned long lastSoilMeasure = 0;
  if (now - lastSoilMeasure >= 2000) {
    lastSoilMeasure = now;
    float moisture1 = getMoisture(SOIL_PIN1);
    float moisture2 = getMoisture(SOIL_PIN2);
    averageMoisture = (moisture1 + moisture2) / 2.0;

    Serial.println("--- Current Sensor Readings ---");
    Serial.printf("Temp: %.1f C | Hum: %.1f %% \n", tempMoy, humMoy);
    Serial.printf("Lux: %.1f | eCO2: %d ppm\n", luxMoy, eco2Moy);
    Serial.printf("Soil Moisture: %.1f %%\n", averageMoisture);
    Serial.printf("Mode: %s\n", manualMode ? "MANUAL" : "AUTO");
    Serial.println("-------------------------------");
  }

  // --- 2. Publish to Adafruit IO ---
  if (now - lastPublishTime >= PUBLISH_INTERVAL) {
    lastPublishTime = now;
    if (mqtt.connected()) {
      Serial.println("Publishing data to Adafruit IO...");
      pub_temp.publish(tempMoy);
      pub_hum.publish(humMoy);
      pub_soil.publish(averageMoisture);
      pub_eco2.publish((uint32_t)eco2Moy);
      pub_light.publish(luxMoy);
    }
  }

  // --- 3. Actuator Control Logic (AUTO MODE) ---
  if (!manualMode) {
    // A. Soil Moisture Control (Pump)
    if (averageMoisture > 0.0) { 
      if (averageMoisture < (TARGET_MOISTURE - 2.0)) {
        digitalWrite(PUMP_PIN, HIGH); 
      } else if (averageMoisture >= TARGET_MOISTURE) {
        digitalWrite(PUMP_PIN, LOW);  
      }
    } else {
      digitalWrite(PUMP_PIN, LOW); 
    }

    // B. Forced Ventilation Check (With Hysteresis to prevent oscillation)
    if (mesuresRemplies_dht > 0) {
      // Turn ON full ventilation if it gets too hot, too humid, or eCO2 is too high
      if (tempMoy > TEMP_UPPER || humMoy > HUMIDITY_FORCE_VENT || eco2Moy > ECO2_UPPER) {
        if (!isForcedVentilating) {
          isForcedVentilating = true;
          Serial.println("Condition met: Starting Forced Ventilation (Temp, Hum, or eCO2 high)!");
        }
      } 
      // Turn OFF full ventilation ONLY when ALL conditions are nominal
      // e.g. Humidity < 55%, Temp < 29C, and eCO2 < 420 ppm
      else if (tempMoy < (TEMP_UPPER - 1.0) && humMoy < (HUMIDITY_FORCE_VENT - 5.0) && eco2Moy < ECO2_LOWER) {
        if (isForcedVentilating) {
          isForcedVentilating = false;
          Serial.println("Conditions normalized: Stopping Forced Ventilation.");
        }
      }
    }

    // C. Temperature and Fan Control
    if (isForcedVentilating) {
      // Run fans at full power while forcing ventilation
      ledcWrite(FAN1_PIN, 255);
      ledcWrite(FAN2_PIN, 255);
    } else {
      // Normal temperature control
      if (mesuresRemplies_dht > 0) {
        if (tempMoy >= TEMP_LOWER && tempMoy <= TEMP_UPPER) {
          // Medium speed to maintain temps between 28C and 30C
          ledcWrite(FAN1_PIN, 150); 
          ledcWrite(FAN2_PIN, 150);
        } else if (tempMoy < TEMP_LOWER) {
          // Fans off when temp drops below 28C
          ledcWrite(FAN1_PIN, 0);
          ledcWrite(FAN2_PIN, 0);
        }
      }
    }

    // D. Light Control
    static unsigned long lastLightControl = 0;
    if (now - lastLightControl >= 2000) { 
      lastLightControl = now;
      if (mesuresRemplies_bh > 0) {
        if (luxMoy < TARGET_LUX) {
          if (currentLedPwm < 255) {
            currentLedPwm += 10;
            if (currentLedPwm > 255) currentLedPwm = 255;
          }
        } else if (luxMoy > TARGET_LUX) {
          if (currentLedPwm > 0) {
            currentLedPwm -= 10;
            if (currentLedPwm < 0) currentLedPwm = 0;
          }
        }
        ledcWrite(LED_PIN, currentLedPwm);
      }
    }
  } // end auto mode
}
