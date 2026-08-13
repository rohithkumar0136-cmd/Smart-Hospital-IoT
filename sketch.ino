#include <WiFi.h>
#include <PubSubClient.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <esp_task_wdt.h>
#include <Arduino.h>
#include <DHT.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Servo.h>
#define DHTPIN 15
#define DHTTYPE DHT22

DHT dht(DHTPIN, DHTTYPE);
#define GREEN_LED 26
#define RED_LED 27
#define BLUE_LED 33
#define BUZZER 25
Servo bedServo;

#define SERVO_PIN 18

int currentAngle = 0;
int targetAngle = 0;
#define BP_PIN 34
#define CONFIRM_BUTTON 4

float temperature = 0;
float humidity = 0;
int bloodPressure = 0;
int oxygenLevel = 0;
int aqi = 0;
bool autoMode = false;
int medicationDose = 0;
int targetDose = 0;
float tempSum = 0;
int bpSum = 0;
int oxygenSum = 0;
int aqiSum = 0;

int sampleCount = 0;
int samplingInterval = 30;   // Default 30 seconds
int manualSamplingInterval = 30;
bool autoSampling = false;
int retryDelay = 1000;   // Start with 1 second
enum SystemState {
  ONLINE,
  DEGRADED,
  OFFLINE
};

SystemState systemState = ONLINE;
bool simulateOffline = false;
struct SensorData {
  float temperature;
  float humidity;
  int bloodPressure;
  int oxygenLevel;
  int aqi;
};
#define BUFFER_SIZE 20

SensorData offlineBuffer[BUFFER_SIZE];
int bufferIndex = 0;

QueueHandle_t sensorQueue;
SemaphoreHandle_t sensorSemaphore;
SemaphoreHandle_t displayMutex;

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
const char* ssid = "Wokwi-GUEST";
const char* password = "";

const char* mqttServer = "io.adafruit.com";
const int mqttPort = 1883;

// Replace these with your own Adafruit IO credentials
#define IO_USERNAME "YOUR_ADAFRUIT_USER_NAME"
#define IO_KEY "YOUR_ADAFRUIT_IO_KEY"


WiFiClient espClient;
PubSubClient client(espClient);
const char* tempFeed = IO_USERNAME "/feeds/medical-dashboard.temperature";
const char* humFeed = IO_USERNAME "/feeds/humidity";
const char* bpFeed = IO_USERNAME "/feeds/medical-dashboard.blood-pressure";
const char* statusFeed = IO_USERNAME "/feeds/medical-dashboard.status";
const char* medFeed = IO_USERNAME "/feeds/medical-dashboard.medication-dose";
const char* bedFeed ="Neetha/feeds/medical-dashboard.bed-angle";
const char* bedModeFeed = IO_USERNAME "/feeds/medical-dashboard.bed-mode";
const char* samplingFeed =IO_USERNAME "/feeds/medical-dashboard.sampling-rate";
const char* oxygenFeed = IO_USERNAME "/feeds/facility-dashboard.oxygen-level";
const char* aqiFeed = IO_USERNAME "/feeds/facility-dashboard.aqi";
const char* roomTempFeed = IO_USERNAME "/feeds/facility-dashboard.room-temperature";
void callback(char* topic, byte* payload, unsigned int length) {

  String message = "";

  for (int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  // -------- Medication Feed --------
  if (strcmp(topic, medFeed) == 0) {

    int receivedDose = message.toInt();

    if (receivedDose > 80) {

      Serial.println("Critical dose selected!");
      Serial.println("Press the button to confirm...");

      while (digitalRead(CONFIRM_BUTTON) == HIGH) {
        client.loop();
        vTaskDelay(100 / portTICK_PERIOD_MS);
      }

      Serial.println("Dose Confirmed!");
    }

    targetDose = receivedDose;

    Serial.print("Medication Dose = ");
    Serial.println(targetDose);
  }

 // -------- Bed Angle Feed --------
    else if (strcmp(topic, bedFeed) == 0) {
      if (!autoMode) {
        targetAngle = message.toInt();

        if (targetAngle == 10)
            Serial.println("Sleeping Mode");
        else if (targetAngle == 45)
            Serial.println("Breathing Support Mode");
        else if (targetAngle == 90)
            Serial.println("Emergency Mode");

        Serial.print("Manual Bed Angle = ");
        Serial.println(targetAngle);

    }
    else {

        Serial.println("Automatic Mode Active - Manual Control Disabled");

    }
}

  // -------- Bed Mode Feed --------
  else if (strcmp(topic, bedModeFeed) == 0) {

    Serial.print("Received: ");
    Serial.println(message);

    if (message == "ON") {
        Serial.println("Bed Mode ON");
        targetAngle = 45;
    } else {
        Serial.println("Bed Mode OFF");
    }
}
// -------- Sampling Rate Feed --------
else if (strcmp(topic, samplingFeed) == 0) {

    manualSamplingInterval = message.toInt();

    if (!autoSampling) {
        samplingInterval = manualSamplingInterval;
    }

    Serial.print("Sampling Interval = ");
    Serial.print(samplingInterval);
    Serial.println(" sec");
}
}

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
void sensorTask(void *pvParameters) {
  while (1) {
    checkSystemHealth();
    if (digitalRead(CONFIRM_BUTTON) == LOW) {
      simulateOffline = !simulateOffline;

    if (simulateOffline) {
      systemState = OFFLINE;
      Serial.println("===== OFFLINE MODE =====");
    } 
    else {
      systemState = ONLINE;
      Serial.println("===== ONLINE MODE =====");
      if (bufferIndex > 0) {

        Serial.println("Synchronizing Offline Data...");

        for (int i = 0; i < bufferIndex; i++) {

          Serial.print("Uploaded Record ");
          Serial.println(i + 1);

    }

        bufferIndex = 0;

    Serial.println("Synchronization Complete");
}
    }

      delay(300);
}
    temperature = dht.readTemperature();
    humidity = dht.readHumidity();
    bloodPressure = map(analogRead(BP_PIN), 0, 4095, 80, 180);
    oxygenLevel = analogRead(35);
    aqi = analogRead(32);
    tempSum += temperature;
    bpSum += bloodPressure; 
    oxygenSum += oxygenLevel;
    aqiSum += aqi;

    sampleCount++;

    SensorData data;
    data.temperature = temperature;
    data.humidity = humidity;
    data.bloodPressure = bloodPressure;
    data.oxygenLevel = oxygenLevel;
    data.aqi = aqi;
    if (systemState == OFFLINE && bufferIndex < BUFFER_SIZE) {
      offlineBuffer[bufferIndex] = data;
      bufferIndex++;

      Serial.print("Offline Data Stored: ");
      Serial.println(bufferIndex);

}
    if(sensorQueue != NULL){
      xQueueSend(sensorQueue, &data, portMAX_DELAY);
    }
    xSemaphoreGive(sensorSemaphore);

    Serial.print("Temperature: ");
    Serial.print(temperature);
    Serial.print(" °C   ");

    Serial.print("Humidity: ");
    Serial.print(humidity);
    Serial.println(" %");

    Serial.print("Blood Pressure: ");
    Serial.println(bloodPressure);

    Serial.print("Oxygen Level: ");
    Serial.println(oxygenLevel);

    Serial.print("AQI: ");
    Serial.println(aqi);

    Serial.println("----------------------");
    // -------- Automatic Bed Adjustment --------

    if (oxygenLevel < 1500) {
      autoMode = true;
      autoSampling = true;

      targetAngle = 45;
      samplingInterval = 5;

      Serial.println("Low Oxygen Level");
      Serial.println("Sampling = 5 sec");

}
    else if (bloodPressure > 150) {

      autoMode = true;
      autoSampling = true;

      targetAngle = 90;
      samplingInterval = 5;

      Serial.println("Emergency Mode");
      Serial.println("Sampling = 5 sec");

}
    else {

      autoMode = false;
      autoSampling = false;

      samplingInterval = manualSamplingInterval;

      Serial.println("Patient Stable");
      Serial.print("Sampling = ");
      Serial.print(samplingInterval);
      Serial.println(" sec");
}
    if (sampleCount >= 15) {
      Serial.println("----- Periodic Data Aggregation -----");

      Serial.print("Average Temperature: ");
      Serial.println(tempSum / sampleCount);

      Serial.print("Average Blood Pressure: ");
      Serial.println(bpSum / sampleCount);

      Serial.print("Average Oxygen Level: ");
      Serial.println(oxygenSum / sampleCount);

      Serial.print("Average AQI: ");
      Serial.println(aqiSum / sampleCount);

      Serial.println("-------------------------------------");

  // Reset for next cycle
      tempSum = 0;
      bpSum = 0;
      oxygenSum = 0;
      aqiSum = 0;
      sampleCount = 0;
}

    vTaskDelay(samplingInterval * 1000 / portTICK_PERIOD_MS);
    
    
  }
}
void displayTask(void *pvParameters) {
  while (1) {
    SensorData receivedData;
    if (xSemaphoreTake(sensorSemaphore, portMAX_DELAY) == pdTRUE) {
      if (xQueueReceive(sensorQueue, &receivedData, portMAX_DELAY) == pdTRUE) {
        if (xSemaphoreTake(displayMutex, portMAX_DELAY) == pdTRUE) {
          display.clearDisplay();
          if(systemState == OFFLINE){
            display.setTextSize(1);
            display.setTextColor(SSD1306_WHITE);

            display.setCursor(0,0);
            display.println("LOGGING");
            display.println("OFFLINE");

            display.display();

            xSemaphoreGive(displayMutex);

            vTaskDelay(1000 / portTICK_PERIOD_MS);

            continue;
}

            display.setTextSize(1);
            display.setTextColor(SSD1306_WHITE);

            display.setCursor(0, 0);
            display.println("Smart Hospital");

            display.setCursor(0, 20);
            display.print("Temp: ");
            display.print(receivedData.temperature);
            display.println(" C");

            display.setCursor(0, 40);
            display.print("Hum : ");
            display.print(receivedData.humidity);
            display.println(" %");

            display.setCursor(0, 50);
            display.print("MED: ");
            display.print(medicationDose);
            display.println(" mg/hr");

            display.setCursor(0, 52);
            display.print("O2: ");
            display.print(receivedData.oxygenLevel);

            display.setCursor(70, 52);
            display.print("AQI:");
            display.print(receivedData.aqi);

            display.display();
            xSemaphoreGive(displayMutex);
        }
      }
    }

    vTaskDelay(1000 / portTICK_PERIOD_MS);
  }
}

void mqttTask(void *pvParameters) {

  vTaskDelay(3000 / portTICK_PERIOD_MS);

  while (1) {

    if (!client.connected()) {
      reconnect();
    }

    client.loop();   // ONLY this

    vTaskDelay(20 / portTICK_PERIOD_MS);
  }
}
void publishTask(void *pvParameters) {

  while (1) {

    if (client.connected()) {

      client.publish(tempFeed, String(temperature).c_str());
      vTaskDelay(1000 / portTICK_PERIOD_MS);

      client.publish(roomTempFeed, String(temperature).c_str());
      vTaskDelay(1000 / portTICK_PERIOD_MS);

      client.publish(humFeed, String(humidity).c_str());
      vTaskDelay(1000 / portTICK_PERIOD_MS);

      client.publish(oxygenFeed, String(oxygenLevel).c_str());
      vTaskDelay(1000 / portTICK_PERIOD_MS);

      client.publish(aqiFeed, String(aqi).c_str());
    }

    vTaskDelay(30000 / portTICK_PERIOD_MS);
  }
}
void alertTask(void *pvParameters) {

  while (1) {
    if(systemState == OFFLINE){
      digitalWrite(BUZZER,HIGH);
      vTaskDelay(300/portTICK_PERIOD_MS);

      digitalWrite(BUZZER,LOW);
      vTaskDelay(300/portTICK_PERIOD_MS);

      continue;
}
    if (medicationDose < targetDose) {
      medicationDose++;}
    else if (medicationDose > targetDose) {
      medicationDose--;}
    Serial.print("Medication Dose = ");
    Serial.println(medicationDose);

    // NORMAL (0-50 mg/hr)
    if (medicationDose <= 50) {

      digitalWrite(GREEN_LED, HIGH);
      digitalWrite(BLUE_LED, LOW);
      digitalWrite(RED_LED, LOW);
      digitalWrite(BUZZER, LOW);
    }

    // WARNING (51-80 mg/hr)
    else if (medicationDose <= 80) {

      digitalWrite(GREEN_LED, LOW);
      digitalWrite(BLUE_LED, HIGH);
      digitalWrite(RED_LED, LOW);
      digitalWrite(BUZZER, LOW);
    }

    // CRITICAL (>80 mg/hr)
    else {

      digitalWrite(GREEN_LED, LOW);
      digitalWrite(BLUE_LED, LOW);

      // Blink red LED rapidly
      digitalWrite(RED_LED, HIGH);
      digitalWrite(BUZZER, HIGH);
      vTaskDelay(200 / portTICK_PERIOD_MS);

      digitalWrite(RED_LED, LOW);
      digitalWrite(BUZZER, LOW);
      vTaskDelay(200 / portTICK_PERIOD_MS);

      continue;
    }

    vTaskDelay(500 / portTICK_PERIOD_MS);
  }
}
void checkSystemHealth() {
  if (simulateOffline) {

    systemState = OFFLINE;
    return;

}

  if (WiFi.status() != WL_CONNECTED) {

    systemState = OFFLINE;
    Serial.println("System State : OFFLINE");

}
  else if (!client.connected()) {

    systemState = DEGRADED;
    Serial.println("System State : DEGRADED");

}
  else {

    systemState = ONLINE;
    Serial.println("System State : ONLINE");

}

}
void connectWiFi() {

  WiFi.begin(ssid, password);

  Serial.print("Connecting to WiFi");

  int retry = 0;

  while (WiFi.status() != WL_CONNECTED && retry < 20) {

    delay(500);
    Serial.print(".");
    retry++;

  }

  if (WiFi.status() == WL_CONNECTED) {

    Serial.println();
    Serial.println("WiFi Connected");

  }
  else {

    Serial.println();
    Serial.println("WiFi Connection Failed");

  }

}
void servoTask(void *pvParameters)
{
    while (1)
    {
        if (currentAngle < targetAngle)
        {
            currentAngle++;
            bedServo.write(currentAngle);
        }
        else if (currentAngle > targetAngle)
        {
            currentAngle--;
            bedServo.write(currentAngle);
        }

        vTaskDelay(20 / portTICK_PERIOD_MS);
    }
}

void reconnect() {

  if (!client.connected()) {

    Serial.print("Connecting to Adafruit IO...");
    Serial.println("Trying MQTT connection...");

    if (client.connect(("ESP32-" + String(random(10000))).c_str(), IO_USERNAME, IO_KEY)) {

      Serial.println("Connected");
      Serial.println("MQTT Connected Successfully");
      retryDelay = 1000;
      if (bufferIndex > 0) {
        Serial.println("Synchronizing Offline Data...");
        for (int i = 0; i < bufferIndex; i++) {
          client.publish(tempFeed, String(offlineBuffer[i].temperature).c_str());
          client.publish(humFeed, String(offlineBuffer[i].humidity).c_str());
          client.publish(bpFeed, String(offlineBuffer[i].bloodPressure).c_str());
          client.publish(oxygenFeed, String(offlineBuffer[i].oxygenLevel).c_str());
          client.publish(aqiFeed, String(offlineBuffer[i].aqi).c_str());

          Serial.print("Uploaded Record ");
          Serial.println(i + 1);

          delay(500);
    }

      bufferIndex = 0;

      Serial.println("Synchronization Complete");
}

      bool sub = client.subscribe(medFeed);
      bool sub2 = client.subscribe(bedFeed);
      bool sub3 = client.subscribe(bedModeFeed);
      bool sub4 = client.subscribe(samplingFeed);
      Serial.print("Sampling Subscribe Result: ");
      Serial.println(sub4);

      if(sub4){
        Serial.println("Subscribed to Sampling Rate Feed");
}

      Serial.print("Bed Mode Subscribe Result: ");
      Serial.println(sub3);

      Serial.print("Medication Subscribe Result: ");
      Serial.println(sub);

      Serial.print("Bed Subscribe Result: ");
      Serial.println(sub2);

      if (sub) {
        Serial.println("Subscribed to Medication Dose feed");
        } 
      else {
        Serial.println("Medication Subscription Failed");
        }
      if (sub2) {
        Serial.println("Subscribed to Bed Angle feed");
        } 
      else {
        Serial.println("Bed Angle Subscription Failed");}

      for (int i = 0; i < 20; i++) {
        client.loop();
        delay(100);
}

    } else {
        Serial.print("MQTT Failed! State = ");
        Serial.println(client.state());

        Serial.print("WiFi Status = ");
        Serial.println(WiFi.status());

        Serial.print("Retrying in ");
        Serial.print(retryDelay / 1000);
        Serial.println(" seconds");

        delay(retryDelay);

        retryDelay = retryDelay * 2;

      if (retryDelay > 16000) {
        retryDelay = 16000;
    }
}
  }
}

void setup() {
  Serial.begin(115200);
  connectWiFi();

  client.setServer(mqttServer, mqttPort);
  client.setCallback(callback);
  dht.begin();
  bedServo.attach(SERVO_PIN);
  bedServo.write(0);
  sensorQueue = xQueueCreate(5, sizeof(SensorData));
  sensorSemaphore = xSemaphoreCreateBinary();
  displayMutex = xSemaphoreCreateMutex();
  if (sensorQueue == NULL || sensorSemaphore == NULL || displayMutex == NULL) {
    Serial.println("FreeRTOS object creation failed!");
    while (1);
}
  pinMode(GREEN_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(BLUE_LED, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  pinMode(CONFIRM_BUTTON, INPUT_PULLUP);
  Wire.begin(21, 22);

if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
  Serial.println("OLED initialization failed");
  while (true);
}


  display.clearDisplay();
  display.display();

  xTaskCreate(
    sensorTask,
    "Sensor Task",
    4096,
    NULL,
    1,
    NULL
  );
  xTaskCreate(
  displayTask,
  "Display Task",
  4096,
  NULL,
  1,
  NULL
  );
  xTaskCreate(
  mqttTask,
  "MQTT Task",
  4096,
  NULL,
  1,
  NULL
  );
  xTaskCreate(
    publishTask,
    "Publish Task",
    4096,
    NULL,
    1,
    NULL
);
  xTaskCreate(
  alertTask,
  "Alert Task",
  2048,
  NULL,
  1,
  NULL
);
xTaskCreate(
  servoTask,
  "Servo Task",
  2048,
  NULL,
  1,
  NULL
);
//esp_task_wdt_init(10, true);
//esp_task_wdt_add(NULL);
  

}

void loop() {
  //esp_task_wdt_reset();
  vTaskDelay(1000 / portTICK_PERIOD_MS);
}