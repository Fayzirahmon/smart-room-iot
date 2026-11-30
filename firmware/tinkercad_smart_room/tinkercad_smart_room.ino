#include <Adafruit_LiquidCrystal.h>

Adafruit_LiquidCrystal lcd(0);            // Tinkercad I2C LCD

// ---------- Pin map ----------
const int PIN_BUTTON_MASTER   = 2;
const int PIN_BUTTON_COOLING  = 3;
const int PIN_BUTTON_LIGHTING = 4;
const int PIN_FAN             = 5;
const int PIN_LED_LIGHTING    = 6;
const int PIN_TILT            = 7;
const int PIN_BUZZER          = 8;
const int PIN_TRIG            = 10;
const int PIN_ECHO            = 11;
const int PIN_LED_ALARM       = 13;
const int PIN_TEMP            = A0;
const int PIN_LDR             = A1;
const int PIN_POT             = A2;
const int PIN_LED_POWER       = A3;

// ---------- Settings ----------
const float TEMP_FAN_ON_C         = 27.0;
const float TEMP_FAN_OFF_C        = 26.0;  // fan stops here (1 C hysteresis, stops rapid on/off)
const float TEMP_FAN_MAX_C        = 40.0;
const int   FAN_DUTY_MIN          = 77;
const int   FAN_DUTY_MAX          = 255;
const int   PRESENCE_DISTANCE_CM  = 100;
const unsigned long STANDBY_TIMEOUT_MS = 10000;
const unsigned long SENSE_INTERVAL_MS  = 500;
const unsigned long DEBOUNCE_MS        = 50;
const bool ALARM_ENABLED = false;
const unsigned long LONG_PRESS_MS      = 3000;
const unsigned long TILT_ARM_DELAY_MS  = 2000;
const unsigned long TILT_CONFIRM_MS    = 500;

// ---------- State ----------
bool systemOn        = false;
bool coolingEnabled  = true;
bool lightingEnabled = true;
bool alarmEnabled    = ALARM_ENABLED;
bool alarmLatched    = false;
bool fanRunning      = false;
bool lightsOn        = false;
bool inStandby       = false;
int  fanDuty         = 0;
float temperatureC   = 0;
long distanceCm      = 0;
unsigned long lastPresenceMs = 0;
unsigned long lastSenseMs    = 0;
int  tiltRestLevel   = HIGH;
bool tiltArmed       = false;
unsigned long tiltArmAtMs = 0;
bool tiltChanging    = false;
bool masterDown      = false;
bool masterLongHandled = false;           // the 3-second hold was already used
int  masterLastRaw   = HIGH;
unsigned long masterDownMs = 0;
unsigned long masterLastChangeMs = 0;
unsigned long tiltChangeStartMs = 0;
long lastDisplaySignature = -1;

// button memory (index 0 = master, 1 = cooling, 2 = lighting)
const int BUTTON_COUNT = 3;
const int BUTTON_PINS[BUTTON_COUNT] = {PIN_BUTTON_MASTER, PIN_BUTTON_COOLING, PIN_BUTTON_LIGHTING};
int lastReading[BUTTON_COUNT] = {HIGH, HIGH, HIGH};
unsigned long lastChangeMs[BUTTON_COUNT] = {0, 0, 0};

// Returns true once each time button number "index" goes from released to pressed
bool buttonWasPressed(int index) {
  int reading = digitalRead(BUTTON_PINS[index]);
  if (reading != lastReading[index] && millis() - lastChangeMs[index] > DEBOUNCE_MS) {
    lastChangeMs[index] = millis();
    lastReading[index] = reading;
    if (reading == LOW) return true;
  }
  return false;
}

float readTemperatureC() {
  float volts = analogRead(PIN_TEMP) * 5.0 / 1023.0;
  return (volts - 0.5) * 100.0;
}

long readDistanceCm() {
  digitalWrite(PIN_TRIG, LOW);  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  long echoMicros = pulseIn(PIN_ECHO, HIGH, 30000);
  return echoMicros / 58;
}

int calculateFanDuty(float tempC) {
  long duty = map((long)(tempC * 10), (long)(TEMP_FAN_ON_C * 10), (long)(TEMP_FAN_MAX_C * 10),
                  FAN_DUTY_MIN, FAN_DUTY_MAX);
  return constrain(duty, FAN_DUTY_MIN, FAN_DUTY_MAX);
}

void readSensors(unsigned long now) {
  temperatureC = readTemperatureC();
  distanceCm   = readDistanceCm();
  if (distanceCm > 0 && distanceCm < PRESENCE_DISTANCE_CM) lastPresenceMs = now;
  inStandby = (now - lastPresenceMs > STANDBY_TIMEOUT_MS);

  // fan with hysteresis
  if (!fanRunning && temperatureC >= TEMP_FAN_ON_C)  fanRunning = true;
  if (fanRunning  && temperatureC <  TEMP_FAN_OFF_C) fanRunning = false;
  fanDuty = fanRunning ? calculateFanDuty(temperatureC) : 0;

  // lights: dark when LDR reading is below the potentiometer threshold
  lightsOn = analogRead(PIN_LDR) < analogRead(PIN_POT);
}

void updateOutputs(unsigned long now) {
  if (!systemOn) {                         // everything off to save power
    analogWrite(PIN_FAN, 0);
    digitalWrite(PIN_LED_LIGHTING, LOW);
    digitalWrite(PIN_LED_POWER, LOW);
    digitalWrite(PIN_LED_ALARM, LOW);
    noTone(PIN_BUZZER);
    return;
  }
  bool fanAllowed    = coolingEnabled  && !inStandby;
  bool lightsAllowed = lightingEnabled && !inStandby;
  analogWrite(PIN_FAN, fanAllowed ? fanDuty : 0);
  digitalWrite(PIN_LED_LIGHTING, (lightsAllowed && lightsOn) ? HIGH : LOW);

  // green LED: solid when active, slow blink in standby
  digitalWrite(PIN_LED_POWER, (!inStandby || (now / 500) % 2 == 0) ? HIGH : LOW);

  digitalWrite(PIN_LED_ALARM, alarmLatched ? HIGH : LOW);
  if (alarmLatched && (now / 250) % 2 == 0) tone(PIN_BUZZER, 1000);
  else noTone(PIN_BUZZER);
}

int currentFanPercent() {
  return (coolingEnabled && !inStandby) ? map(fanDuty, 0, 255, 0, 100) : 0;
}

// One number that changes whenever the LCD text would change
long makeDisplaySignature() {
  if (!systemOn) return 0;
  long flags = systemOn + 2 * coolingEnabled + 4 * lightingEnabled + 8 * alarmLatched + 16 * inStandby + 32 * alarmEnabled;
  long tempTenths = (long)(temperatureC * 10) + 500;
  return flags + 64L * currentFanPercent() + 8192L * tempTenths;
}

void clearRow(int row) {
  lcd.setCursor(0, row);
  lcd.print("                ");
}

void updateDisplay() {
  clearRow(0);
  clearRow(1);
  if (!systemOn) {
    lcd.setCursor(0, 0);
    lcd.print("System OFF");
    lcd.setCursor(0, 1);
    lcd.print("Press MASTER");
    return;
  }
  int fanPercent = currentFanPercent();
  lcd.setCursor(0, 0);
  lcd.print("T:");
  lcd.print(temperatureC, 1);
  lcd.print("C Fan:");
  lcd.print(fanPercent);
  lcd.print("%");

  lcd.setCursor(0, 1);
  if (alarmLatched) lcd.print("ALARM");
  else if (inStandby) lcd.print("STBY");
  else if (alarmEnabled) lcd.print("ARMED");
  else lcd.print("ACTIVE");
  lcd.setCursor(7, 1);
  lcd.print("C:");
  lcd.print(coolingEnabled ? "ON" : "--");
  lcd.print(" L:");
  lcd.print(lightingEnabled ? "ON" : "--");
}

void setup() {
  pinMode(PIN_BUTTON_MASTER, INPUT_PULLUP);
  pinMode(PIN_BUTTON_COOLING, INPUT_PULLUP);
  pinMode(PIN_BUTTON_LIGHTING, INPUT_PULLUP);
  pinMode(PIN_TILT, INPUT_PULLUP);
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_FAN, OUTPUT);
  pinMode(PIN_LED_LIGHTING, OUTPUT);
  pinMode(PIN_LED_ALARM, OUTPUT);
  pinMode(PIN_LED_POWER, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  Serial.begin(9600);
  lcd.begin(16, 2);
  lastPresenceMs = millis();
  readSensors(millis());
}

void toggleSystem(unsigned long now) {
  systemOn = !systemOn;
  alarmLatched = false;
  tiltArmed = false;
  tiltChanging = false;
  tiltArmAtMs = now + TILT_ARM_DELAY_MS;
  lastPresenceMs = now;
}

void toggleAlarm(unsigned long now) {
  alarmEnabled = !alarmEnabled;
  alarmLatched = false;
  tiltArmed = false;
  tiltChanging = false;
  tiltArmAtMs = now + TILT_ARM_DELAY_MS;
}

void handleButtons(unsigned long now) {
  // master button: short press = system ON/OFF (on release), hold 3 s = alarm ON/OFF
  int masterRaw = digitalRead(PIN_BUTTON_MASTER);
  if (masterRaw != masterLastRaw && now - masterLastChangeMs > DEBOUNCE_MS) {
    masterLastChangeMs = now;
    masterLastRaw = masterRaw;
    if (masterRaw == LOW) {
      masterDown = true;
      masterDownMs = now;
      masterLongHandled = false;
    } else {
      if (masterDown && !masterLongHandled) toggleSystem(now);
      masterDown = false;
    }
  }
  if (masterDown && !masterLongHandled && systemOn && now - masterDownMs >= LONG_PRESS_MS) {
    masterLongHandled = true;                  // held long enough: alarm ON/OFF, no system toggle on release
    toggleAlarm(now);
  }
  if (systemOn && buttonWasPressed(1)) {
    coolingEnabled = !coolingEnabled;
  }
  if (systemOn && buttonWasPressed(2)) {
    lightingEnabled = !lightingEnabled;
  }
}

void checkTamper(unsigned long now) {
  if (!alarmEnabled || !systemOn || alarmLatched) return;
  if (!tiltArmed) {
    if (now >= tiltArmAtMs) {
      tiltRestLevel = digitalRead(PIN_TILT);
      tiltArmed = true;
    }
    return;
  }
  if (digitalRead(PIN_TILT) != tiltRestLevel) {
    if (!tiltChanging) {
      tiltChanging = true;
      tiltChangeStartMs = now;
    } else if (now - tiltChangeStartMs >= TILT_CONFIRM_MS) {
      alarmLatched = true;                   // changed position and stayed changed
    }
  } else {
    tiltChanging = false;                    // it went back: ignore the blip
  }
}

void logStatus() {
  Serial.print("system=");  Serial.print(systemOn);
  Serial.print(" temp=");   Serial.print(temperatureC);
  Serial.print(" fan=");    Serial.print(fanDuty);
  Serial.print(" dist=");   Serial.print(distanceCm);
  Serial.print(" standby=");Serial.print(inStandby);
  Serial.print(" alarm=");  Serial.print(alarmLatched);
  Serial.print(" tilt=");   Serial.print(digitalRead(PIN_TILT));
  Serial.print(" rest=");   Serial.println(tiltRestLevel);
}

void loop() {
  unsigned long now = millis();
  handleButtons(now);
  checkTamper(now);
  if (now - lastSenseMs >= SENSE_INTERVAL_MS) {
    lastSenseMs = now;
    readSensors(now);
    logStatus();
  }
  updateOutputs(now);
  long signature = makeDisplaySignature();
  if (signature != lastDisplaySignature) {
    updateDisplay();
    lastDisplaySignature = signature;
  }
}
