#include <WiFi.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <math.h>

//--------------------- WiFi and ThingSpeak Settings ---------------------
const char* ssid = "PMS";             // Your WiFi SSID
const char* password = "PMS@1234";             // Your WiFi password
const char* serverName = "http://api.thingspeak.com/update";
String apiKey = "C920SGGCTUCKZYH1";

//--------------------- I2C LCD Setup ---------------------
LiquidCrystal_I2C lcd(0x27, 16, 2);

//--------------------- DHT11 Sensor Setup ------------------
#define DHT11_PIN 5
DHT dht11(DHT11_PIN, DHT11);

//--------------------- TDS Sensor Setup ---------------------
#define TdsSensorPin 32       // Ensure this is an ADC1 pin
#define VREF 3.3              
#define SCOUNT  30            // Number of samples for median filtering

int analogBuffer[SCOUNT];
int analogBufferIndex = 0;
float tdsValue = 0;
float temperature = 25.0;  // Will be updated by the DHT11

//--------------------- Turbidity and pH Sensor Setup ---------------------
int turbiditySensorPin = 33; // ADC1 pin
const float calibration_value = 21.34;
int pHSensorPin = 34;        // ADC1 pin

//--------------------- Timing Variables ---------------------
unsigned long previousTdsSampleTime = 0;    // For TDS median filtering
unsigned long previousSensorUpdate = 0;     // For sensor update & print
unsigned long previousUploadTime = 0;       // For ThingSpeak upload

// Update intervals (in milliseconds)
const unsigned long sensorInterval = 3000;    // Sensor update/print every 3 seconds
const unsigned long uploadInterval = 20000;     // Upload data every 20 seconds

//--------------------- Global Variables for Latest Sensor Values ---------------------
float latestPhValue = 0;
float latestTdsValue = 0;
float latestTempC  = 0;
float latestTempF  = 0;
float latestHumi   = 0;
int   latestTurbidity = 0;

//--------------------- Function: Median Filtering for TDS ---------------------
int getMedianNum(int bArray[], int iFilterLen) {
  int bTab[iFilterLen];
  memcpy(bTab, bArray, sizeof(int) * iFilterLen);
  // Simple bubble sort
  for (int j = 0; j < iFilterLen - 1; j++) {
    for (int i = 0; i < iFilterLen - j - 1; i++) {
      if (bTab[i] > bTab[i + 1]) {
        int tmp = bTab[i];
        bTab[i] = bTab[i + 1];
        bTab[i + 1] = tmp;
      }
    }
  }
  // Return median value
  if (iFilterLen & 1)
    return bTab[(iFilterLen - 1) / 2];
  else
    return (bTab[iFilterLen / 2] + bTab[iFilterLen / 2 - 1]) / 2;
}

void setup() {
  Serial.begin(115200);
  
  // Initialize LCD
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("PH   TDS   TRB");
  
  // Initialize DHT sensor
  dht11.begin();
  
  // Attempt to connect to WiFi with a timeout (15 seconds)
  Serial.println("Connecting to WiFi");
  WiFi.begin(ssid, password);
  unsigned long startAttemptTime = millis();
  const unsigned long wifiTimeout = 15000;  // 15 seconds timeout
  
  while (WiFi.status() != WL_CONNECTED && (millis() - startAttemptTime < wifiTimeout)) {
    delay(500);
    Serial.print(".");
  }
  
  if(WiFi.status() == WL_CONNECTED){
    Serial.println("");
    Serial.print("Connected to WiFi. IP Address: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("");
    Serial.println("WiFi connection failed, continuing in offline mode.");
  }
}

void loop() {
  unsigned long currentMillis = millis();
  
  // --- TDS Buffer Sampling (every 40 ms) for median filtering ---
  if (currentMillis - previousTdsSampleTime >= 40) {
    previousTdsSampleTime = currentMillis;
    analogBuffer[analogBufferIndex++] = analogRead(TdsSensorPin);
    if (analogBufferIndex >= SCOUNT)
      analogBufferIndex = 0;
  }
  
  // --- Sensor Update and Print every sensorInterval (3 seconds) ---
  if (currentMillis - previousSensorUpdate >= sensorInterval) {
    previousSensorUpdate = currentMillis;
    
    // ---- Read DHT11 for Temperature and Humidity ----
    float humi = dht11.readHumidity();
    float tempC = dht11.readTemperature();  // in Celsius
    if (isnan(humi) || isnan(tempC)) {
      Serial.println("DHT11 read failed!");
      humi = 0;
      tempC = 0;
    } else {
      temperature = tempC;  // Use temperature for TDS compensation
    }
    
    // ---- Calculate TDS ----
    int medianValue = getMedianNum(analogBuffer, SCOUNT);
    float voltage = medianValue * VREF / 4095.0;
    float coeff = 1.0 + 0.02 * (temperature - 25.0);
    float compV = voltage / coeff;
    tdsValue = (133.42 * pow(compV, 3) - 255.86 * pow(compV, 2) + 857.39 * compV) * 0.5;
    
    // ---- Calculate Turbidity ----
    int turADC = analogRead(turbiditySensorPin);
    int turbidity = map(turADC, 0, 1650, 1000, 0);
    turbidity = max(0, turbidity);
    
    // ---- Calculate pH ----
    const int numSamples = 10;
    int phBuffer[numSamples];
    for (int i = 0; i < numSamples; i++) {
      phBuffer[i] = analogRead(pHSensorPin);
      delay(30);
    }
    for (int i = 0; i < numSamples - 1; i++) {
      for (int j = i + 1; j < numSamples; j++) {
        if (phBuffer[i] > phBuffer[j]) {
          int tmp = phBuffer[i];
          phBuffer[i] = phBuffer[j];
          phBuffer[j] = tmp;
        }
      }
    }
    unsigned long sumADC = 0;
    for (int i = 2; i < 8; i++) {
      sumADC += phBuffer[i];
    }
    float phVoltage = ((float)sumADC * 3.33 / 4095.0) / 6.0;
    float phValue = -5.70 * phVoltage + calibration_value;
    
    // ---- Calculate Temperature in Fahrenheit ----
    float tempF = tempC * 9.0 / 5.0 + 32.0;
    
    // ---- Save Latest Sensor Values for Upload ----
    latestPhValue      = phValue;
    latestTdsValue     = tdsValue;
    latestTempC        = tempC;
    latestTempF        = tempF;
    latestHumi         = humi;
    latestTurbidity    = turbidity;
    
    // ---- Print all sensor values to Serial Monitor ----
    Serial.print("pH: ");
    Serial.print(phValue, 2);
    Serial.print(" | TDS: ");
    Serial.print(tdsValue, 0);
    Serial.print(" ppm | Turbidity: ");
    Serial.print(turbidity);
    Serial.print(" | Temp: ");
    Serial.print(tempC, 1);
    Serial.print(" °C, ");
    Serial.print(tempF, 1);
    Serial.print(" °F | Humidity: ");
    Serial.print(humi, 1);
    Serial.println("%");
    
    // ---- Update LCD display (showing pH, TDS, Turbidity) ----
    lcd.setCursor(0, 1);
    lcd.print("                "); // Clear previous data
    lcd.setCursor(0, 1);
    lcd.print(phValue, 1);
    lcd.print(" ");
    lcd.print((int)tdsValue);
    lcd.print(" ");
    lcd.print(turbidity);
  }
  
  // --- Upload Sensor Values to ThingSpeak every uploadInterval (20 seconds) ---
  if (currentMillis - previousUploadTime >= uploadInterval) {
    previousUploadTime = currentMillis;
    
    if (WiFi.status() == WL_CONNECTED) {
      WiFiClient client;
      HTTPClient http;
      http.begin(client, serverName);
      http.addHeader("Content-Type", "application/x-www-form-urlencoded");
      
      String httpRequestData = "api_key=" + apiKey +
        "&field1=" + String(latestPhValue, 2) +
        "&field2=" + String(latestTdsValue, 0) +
        "&field3=" + String(latestTurbidity) +
        "&field4=" + String(latestTempC, 1) +
        "&field5=" + String(latestTempF, 1) +
        "&field6=" + String(latestHumi, 1);
      
      int httpResponseCode = http.POST(httpRequestData);
      Serial.println("Data successfully uploaded to the Thingspeak server");
      Serial.print("ThingSpeak HTTP Response code: ");
      Serial.println(httpResponseCode);
      http.end();
    } else {
      Serial.println("WiFi Disconnected. Skipping upload.");
    }
  }
}
