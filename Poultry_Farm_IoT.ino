
#define BLYNK_TEMPLATE_ID "YOUR_TEMPLATE_ID"
#define BLYNK_TEMPLATE_NAME "Poultry Farm IoT"
#define BLYNK_AUTH_TOKEN "YOUR_NEW_AUTH_TOKEN"

#include <Arduino.h>
#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <DHT.h>

// =====================================
// POULTRY FARM AUTOMATION
// FINAL IoT DEMONSTRATION FIRMWARE
// =====================================

// -------- WIFI --------
char ssid[] = "YOUR_WIFI_NAME";
char pass[] = "YOUR_WIFI_PASSWORD";

// -------- ESP32 PINS --------
#define MQ_PIN 34
#define DHT_PIN 18

#define FAN1_PIN 23
#define FAN2_PIN 19

#define MOTOR_IN1 25
#define MOTOR_IN2 26

#define RELAY_ON LOW
#define RELAY_OFF HIGH

DHT dht(DHT_PIN, DHT11);

U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(
  U8G2_R0, U8X8_PIN_NONE
);

// =====================================
// MQ-137 DEMONSTRATION LEVELS
// =====================================
// RAW ADC only, NOT calibrated NH3 PPM
// Sensor response direction is unverified.

const int LEVEL1 = 1600;
const int LEVEL2 = 1800;
const int HYSTERESIS = 50;

// =====================================
// CONVEYOR SETTINGS
// =====================================

// TRUE = motor limited to 2 seconds
// FALSE = use requested operating times
// Only select FALSE after validating
// motor current, driver heat and belt load.

const bool SAFE_TEST_MODE = true;

// Requested operating schedule
const unsigned long NORMAL_RUN_MS = 5000UL;
const unsigned long HIGH_RUN_MS = 120000UL;

// Normal conveyor cycle every 60 seconds
const unsigned long MOTOR_INTERVAL_MS = 60000UL;

// Safe first-test pulse
const unsigned long TEST_RUN_MS = 2000UL;

unsigned long normalRunDuration() {
  return SAFE_TEST_MODE ?
         TEST_RUN_MS : NORMAL_RUN_MS;
}

unsigned long highRunDuration() {
  return SAFE_TEST_MODE ?
         TEST_RUN_MS : HIGH_RUN_MS;
}

// =====================================
// SENSOR VARIABLES
// =====================================

float temperature = NAN;
float humidity = NAN;

int mqRaw = 0;
bool mqFault = false;
int badMQCount = 0;

bool sensorReady = false;

// =====================================
// FAN VARIABLES
// =====================================

// V6 Blynk fan control:
// 0 = AUTO
// 1 = BOTH OFF
// 2 = FAN 1 ON
// 3 = BOTH ON

int fanMode = 0;
int autoStage = 0;
int fanStage = 0;

// =====================================
// MOTOR VARIABLES
// =====================================

bool motorAuto = false;
bool motorRunning = false;

bool highLatched = false;
bool manualButtonPressed = false;

unsigned long motorStartMs = 0;
unsigned long motorDurationMs = 0;
unsigned long lastMotorCycleMs = 0;

// =====================================
// TIMERS
// =====================================

unsigned long lastSensorMs = 0;
unsigned long lastOLEDMs = 0;
unsigned long lastBlynkSendMs = 0;
unsigned long lastNetworkMs = 0;

// =====================================
// MOTOR CONTROL
// =====================================

void stopMotor() {

  digitalWrite(MOTOR_IN1, LOW);
  digitalWrite(MOTOR_IN2, LOW);

  motorRunning = false;
}

void startMotor(unsigned long durationMs) {

  // Do not restart an active motor pulse
  if (motorRunning) return;

  motorDurationMs = durationMs;
  motorStartMs = millis();
  lastMotorCycleMs = motorStartMs;

  digitalWrite(MOTOR_IN2, LOW);
  digitalWrite(MOTOR_IN1, HIGH);

  motorRunning = true;

  Serial.print("MOTOR ON | Duration(ms): ");
  Serial.println(durationMs);
}

void updateMotorStop() {

  if (motorRunning &&
      millis() - motorStartMs >=
      motorDurationMs) {

    stopMotor();
    Serial.println("MOTOR OFF");
  }
}

void setMotorTimer(bool enabled) {

  motorAuto = enabled;

  if (!enabled) {
    stopMotor();
  }

  lastMotorCycleMs = millis();

  Serial.print("CONVEYOR TIMER: ");
  Serial.println(enabled ? "ON" : "OFF");
}

// =====================================
// MQ-137 MEDIAN FILTER
// =====================================

int readMQ137() {

  int readings[15];

  for (int i = 0; i < 15; i++) {
    readings[i] = analogRead(MQ_PIN);
    delay(5);
  }

  for (int i = 0; i < 14; i++) {

    for (int j = i + 1; j < 15; j++) {

      if (readings[j] < readings[i]) {

        int temp = readings[i];
        readings[i] = readings[j];
        readings[j] = temp;
      }
    }
  }

  return readings[7];
}

// =====================================
// AUTOMATIC FAN CALCULATION
// =====================================

void calculateAutoFan() {

  if (mqFault || !sensorReady) return;

  if (autoStage == 0) {

    if (mqRaw >= LEVEL2) {
      autoStage = 2;
    }
    else if (mqRaw >= LEVEL1) {
      autoStage = 1;
    }
  }

  else if (autoStage == 1) {

    if (mqRaw >= LEVEL2) {
      autoStage = 2;
    }
    else if (mqRaw < LEVEL1 - HYSTERESIS) {
      autoStage = 0;
    }
  }

  else if (autoStage == 2) {

    if (mqRaw < LEVEL2 - HYSTERESIS) {

      if (mqRaw >= LEVEL1) {
        autoStage = 1;
      }
      else {
        autoStage = 0;
      }
    }
  }
}

// =====================================
// FAN OUTPUT CONTROL
// =====================================

void updateFans() {

  if (fanMode == 0) {

    // Basic demonstration fault response
    fanStage = (!sensorReady || mqFault)
               ? 2 : autoStage;
  }

  else if (fanMode == 1) {
    fanStage = 0;
  }

  else if (fanMode == 2) {
    fanStage = 1;
  }

  else {
    fanStage = 2;
  }

  digitalWrite(
    FAN1_PIN,
    fanStage >= 1 ? RELAY_ON : RELAY_OFF
  );

  digitalWrite(
    FAN2_PIN,
    fanStage >= 2 ? RELAY_ON : RELAY_OFF
  );
}

// =====================================
// AUTOMATIC CONVEYOR LOGIC
// =====================================

void updateConveyor() {

  unsigned long now = millis();

  updateMotorStop();

  if (!sensorReady || mqFault) {
    return;
  }

  bool highNow = (autoStage == 2);

  // Reset high event latch after recovery
  if (!highNow && highLatched) {

    highLatched = false;
    lastMotorCycleMs = now;

    Serial.println("NORMAL MODE RESTORED");
  }

  // Automatic conveyor disabled
  if (!motorAuto) {
    return;
  }

  // HIGH SENSOR MODE
  if (highNow) {

    if (!highLatched) {

      highLatched = true;

      Serial.println("HIGH SENSOR LEVEL");

      // Start only if motor is idle
      startMotor(highRunDuration());
    }

    // No repeated high pulses while
    // remaining in the same high event
    return;
  }

  // NORMAL / MEDIUM MODE
  if (!motorRunning &&
      now - lastMotorCycleMs >=
      MOTOR_INTERVAL_MS) {

    Serial.println("NORMAL CONVEYOR CYCLE");

    startMotor(normalRunDuration());
  }
}

// =====================================
// BLYNK PHONE CONTROLS
// =====================================

// V6 - Fan mode slider
BLYNK_WRITE(V6) {

  fanMode = constrain(
    param.asInt(), 0, 3
  );

  updateFans();

  Serial.print("PHONE FAN MODE: ");
  Serial.println(fanMode);
}

// V7 - Manual conveyor push button
BLYNK_WRITE(V7) {

  bool pressed = (param.asInt() == 1);

  if (pressed && !manualButtonPressed) {

    Serial.println("PHONE MOTOR COMMAND");

    startMotor(normalRunDuration());
  }

  manualButtonPressed = pressed;
}

// V8 - Conveyor automatic timer switch
BLYNK_WRITE(V8) {

  bool enabled = (param.asInt() == 1);

  setMotorTimer(enabled);
}

// On every Blynk connection
BLYNK_CONNECTED() {

  Serial.println("BLYNK CONNECTED!");

  // Restore Fan Mode only.
  // Motor timer deliberately stays OFF
  // following ESP32 restart.
  Blynk.syncVirtual(V6);

  Blynk.virtualWrite(V8, 0);
  Blynk.virtualWrite(V7, 0);

  manualButtonPressed = false;
}

// =====================================
// SERIAL MONITOR COMMANDS
// =====================================

void checkSerial() {

  while (Serial.available()) {

    char cmd = Serial.read();

    switch (cmd) {

      case 'A':
      case 'a':
        fanMode = 0;
        break;

      case '0':
        fanMode = 1;
        break;

      case '1':
        fanMode = 2;
        break;

      case '2':
        fanMode = 3;
        break;

      case 'M':
      case 'm':
        startMotor(normalRunDuration());
        break;

      case 'S':
      case 's':
        setMotorTimer(false);
        break;

      case 'T':
      case 't':
        setMotorTimer(!motorAuto);
        break;

      default:
        continue;
    }

    updateFans();

    if (Blynk.connected()) {

      Blynk.virtualWrite(V6, fanMode);

      Blynk.virtualWrite(
        V8, motorAuto ? 1 : 0
      );
    }
  }
}

// =====================================
// OLED DISPLAY
// =====================================

void updateOLED() {

  char line[32];

  oled.clearBuffer();
  oled.setFont(u8g2_font_6x10_tf);

  oled.drawStr(0, 10, "POULTRY IoT SYSTEM");

  if (isnan(temperature)) {

    oled.drawStr(0, 21, "Temp: ERROR");
  }
  else {

    snprintf(
      line, sizeof(line),
      "Temp: %.1f C", temperature
    );

    oled.drawStr(0, 21, line);
  }

  if (isnan(humidity)) {

    oled.drawStr(0, 31, "Hum: ERROR");
  }
  else {

    snprintf(
      line, sizeof(line),
      "Hum: %.1f %%", humidity
    );

    oled.drawStr(0, 31, line);
  }

  if (mqFault || !sensorReady) {

    oled.drawStr(0, 41, "MQ: CHECK SENSOR");
  }
  else {

    snprintf(
      line, sizeof(line),
      "MQ RAW: %d", mqRaw
    );

    oled.drawStr(0, 41, line);
  }

  snprintf(
    line, sizeof(line),
    "F1:%s F2:%s",
    fanStage >= 1 ? "ON" : "OFF",
    fanStage >= 2 ? "ON" : "OFF"
  );

  oled.drawStr(0, 51, line);

  snprintf(
    line, sizeof(line),
    "M:%s T:%s",
    motorRunning ? "ON" : "OFF",
    motorAuto ? "ON" : "OFF"
  );

  oled.drawStr(0, 61, line);

  oled.sendBuffer();
}

// =====================================
// SEND SENSOR DATA TO BLYNK
// =====================================

void sendBlynkData() {

  if (!Blynk.connected()) return;

  if (!isnan(temperature)) {
    Blynk.virtualWrite(V0, temperature);
  }

  if (!isnan(humidity)) {
    Blynk.virtualWrite(V1, humidity);
  }

  if (sensorReady && !mqFault) {
    Blynk.virtualWrite(V2, mqRaw);
  }

  Blynk.virtualWrite(
    V3, fanStage >= 1 ? 1 : 0
  );

  Blynk.virtualWrite(
    V4, fanStage >= 2 ? 1 : 0
  );

  Blynk.virtualWrite(
    V5, motorRunning ? 1 : 0
  );
}

// =====================================
// WIFI / BLYNK RECONNECTION
// =====================================

void maintainNetwork() {

  if (millis() - lastNetworkMs < 10000) {
    return;
  }

  lastNetworkMs = millis();

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("RECONNECTING WIFI...");
    WiFi.reconnect();
  }

  else if (!Blynk.connected()) {

    Serial.println("RECONNECTING BLYNK...");
    Blynk.connect(500);
  }
}

// =====================================
// SETUP
// =====================================

void setup() {

  Serial.begin(115200);

  // Motor OFF
  digitalWrite(MOTOR_IN1, LOW);
  digitalWrite(MOTOR_IN2, LOW);

  pinMode(MOTOR_IN1, OUTPUT);
  pinMode(MOTOR_IN2, OUTPUT);

  // Fan relays OFF during setup
  digitalWrite(FAN1_PIN, RELAY_OFF);
  digitalWrite(FAN2_PIN, RELAY_OFF);

  pinMode(FAN1_PIN, OUTPUT);
  pinMode(FAN2_PIN, OUTPUT);

  // OLED
  Wire.begin(21, 22);

  oled.setI2CAddress(0x3C * 2);
  oled.begin();

  // DHT11
  dht.begin();

  // MQ-137 ADC
  analogReadResolution(12);
  analogSetPinAttenuation(
    MQ_PIN, ADC_11db
  );

  // Conveyor automatic timer
  // is OFF on startup
  motorAuto = false;

  lastMotorCycleMs = millis();

  // Wi-Fi
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, pass);

  // Blynk
  Blynk.config(BLYNK_AUTH_TOKEN);

  Serial.println("POULTRY IoT STARTED");

  Serial.println(
    SAFE_TEST_MODE
      ? "SAFE TEST MODE: 2 SEC MOTOR"
      : "REQUESTED MOTOR TIMINGS ACTIVE"
  );

  Serial.println(
    "A=AUTO 0=OFF 1=FAN1 2=BOTH"
  );

  Serial.println(
    "M=MOTOR S=STOP T=TIMER"
  );

  updateOLED();
}

// =====================================
// MAIN LOOP
// =====================================

void loop() {

  unsigned long now = millis();

  // Check motor timeout first
  updateMotorStop();

  // Network tasks
  if (WiFi.status() == WL_CONNECTED &&
      Blynk.connected()) {
    Blynk.run();
  }

  maintainNetwork();

  // Serial commands
  checkSerial();

  // Read sensors
  if (!sensorReady ||
      now - lastSensorMs >= 2500) {

    lastSensorMs = millis();

    temperature = dht.readTemperature();
    humidity = dht.readHumidity();

    mqRaw = readMQ137();

    // Basic ADC rail-fault detection
    if (mqRaw < 20 || mqRaw > 4070) {

      badMQCount++;

      if (badMQCount > 3) {
        badMQCount = 3;
      }
    }
    else {
      badMQCount = 0;
    }

    mqFault = (badMQCount >= 3);
    sensorReady = true;

    calculateAutoFan();
    updateFans();

    Serial.print("MQ RAW: ");
    Serial.print(mqRaw);

    Serial.print(" | TEMP: ");
    Serial.print(temperature);

    Serial.print(" | HUM: ");
    Serial.print(humidity);

    Serial.print(" | FAN STAGE: ");
    Serial.print(fanStage);

    Serial.print(" | MOTOR: ");
    Serial.print(
      motorRunning ? "ON" : "OFF"
    );

    Serial.print(" | TIMER: ");
    Serial.println(
      motorAuto ? "ON" : "OFF"
    );
  }

  // Automatic waste-removal logic
  updateConveyor();

  // OLED update
  if (millis() - lastOLEDMs >= 500) {

    lastOLEDMs = millis();
    updateOLED();
  }

  // Blynk live readings
  if (millis() - lastBlynkSendMs >= 2500) {

    lastBlynkSendMs = millis();
    sendBlynkData();
  }

  delay(5);
}

