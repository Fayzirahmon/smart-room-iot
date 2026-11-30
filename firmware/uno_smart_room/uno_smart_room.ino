/*
  Smart Room Comfort & Energy Saver - REAL BUILD (Maker UNO / Arduino UNO)
  Board in Arduino IDE: "Arduino Uno".
  Library needed: "LiquidCrystal I2C" by Frank de Brabander (Library Manager).
  Run i2c_scanner.ino first to find the LCD address (usually 0x27 or 0x3F).
*/
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <SoftwareSerial.h>

// ---------- Hardware options: change these to match what you wired ----------
const uint8_t LCD_ADDRESS = 0x27;
const uint8_t LCD_COLUMNS = 20;
const uint8_t LCD_ROWS    = 4;
const bool SENSOR_IS_LM35 = false;
const bool LDR_READS_LOW_IN_DARK = true;
const bool ALARM_ENABLED  = false;

LiquidCrystal_I2C lcd(LCD_ADDRESS, LCD_COLUMNS, LCD_ROWS);
SoftwareSerial wemosLink(12, 9);         // RX (unused), TX = D9 -> divider -> Wemos D6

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
const float TEMP_FAN_OFF_C        = 26.0;  // fan stops here (1 C hysteresis)
const float TEMP_FAN_MAX_C        = 40.0;
const int   FAN_DUTY_MIN          = 120;   // about 47%: a real motor stalls below this
const unsigned long FAN_KICK_MS   = 500;   // full power for this long when the fan starts from standstill
const int   FAN_DUTY_MAX          = 255;
const int   PRESENCE_DISTANCE_CM  = 100;
const unsigned long STANDBY_TIMEOUT_MS = 10000;
const unsigned long SENSE_INTERVAL_MS  = 500;
const unsigned long DEBOUNCE_MS        = 50;
const unsigned long TILT_ARM_DELAY_MS  = 2000;
const unsigned long TILT_CONFIRM_MS    = 500;
const unsigned long LONG_PRESS_MS      = 3000;
const unsigned long ALARM_BUZZ_MS      = 10000;
const unsigned long LINK_INTERVAL_MS = 2000;
const int   TEMP_SAMPLES          = 8;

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
unsigned long lastLinkMs     = 0;
int  lastFanTarget   = 0;
unsigned long fanKickUntilMs = 0;
int  tiltRestLevel   = HIGH;
bool tiltArmed       = false;
unsigned long tiltArmAtMs = 0;
bool tiltChanging    = false;
unsigned long alarmStartMs = 0;
bool masterDown = false;
bool masterLongHandled = false;            // the 3-second hold was already used
int  masterLastRaw = HIGH;
unsigned long masterDownMs = 0;
unsigned long masterLastChangeMs = 0;
unsigned long tiltChangeStartMs = 0;
long rowSignatureShown[4] = {-1, -1, -1, -1};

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
    if (reading == LOW) return true;       // INPUT_PULLUP: LOW = pressed
  }
  return false;
}

float readTemperatureC() {
  long total = 0;
  for (int i = 0; i < TEMP_SAMPLES; i++) total += analogRead(PIN_TEMP);
  float volts = (total / (float)TEMP_SAMPLES) * 5.0 / 1023.0;
  if (SENSOR_IS_LM35) return volts * 100.0;   // LM35: 10 mV per degree
  return (volts - 0.5) * 100.0;               // TMP36: 0.5 V offset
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

  // lights: dark when the LDR reading is on the dark side of the potentiometer threshold
  int ldrValue = analogRead(PIN_LDR);
  int threshold = analogRead(PIN_POT);
  lightsOn = LDR_READS_LOW_IN_DARK ? (ldrValue < threshold) : (ldrValue > threshold);
}

void updateOutputs(unsigned long now) {
  if (!systemOn) {                            // everything off to save power
    analogWrite(PIN_FAN, 0);
    lastFanTarget = 0;
    digitalWrite(PIN_LED_LIGHTING, LOW);
    digitalWrite(PIN_LED_POWER, LOW);
    digitalWrite(PIN_LED_ALARM, LOW);
    noTone(PIN_BUZZER);
    return;
  }
  bool fanAllowed    = coolingEnabled  && !inStandby;
  bool lightsAllowed = lightingEnabled && !inStandby;
  int fanTarget = fanAllowed ? fanDuty : 0;
  if (fanTarget > 0 && lastFanTarget == 0) fanKickUntilMs = now + FAN_KICK_MS;   // starting from standstill
  lastFanTarget = fanTarget;
  bool kicking = (fanTarget > 0 && now < fanKickUntilMs);
  analogWrite(PIN_FAN, kicking ? FAN_DUTY_MAX : fanTarget);
  digitalWrite(PIN_LED_LIGHTING, (lightsAllowed && lightsOn) ? HIGH : LOW);

  // green LED: solid when active, slow blink in standby
  digitalWrite(PIN_LED_POWER, (!inStandby || (now / 500) % 2 == 0) ? HIGH : LOW);

  digitalWrite(PIN_LED_ALARM, alarmLatched ? HIGH : LOW);
  bool buzzerWindow = alarmLatched && (now - alarmStartMs < ALARM_BUZZ_MS);
  if (buzzerWindow && (now / 250) % 2 == 0) tone(PIN_BUZZER, 1000);
  else noTone(PIN_BUZZER);
}

int currentFanPercent() {
  return (coolingEnabled && !inStandby) ? map(fanDuty, 0, 255, 0, 100) : 0;
}

bool lampIsLit() {
  return systemOn && lightingEnabled && !inStandby && lightsOn;
}

// ---------- LCD ----------
// Each row has a "signature" number that changes when its text would change,
// so only rows that changed are redrawn.
long rowSignature(int row) {
  if (!systemOn) return row < 2 ? 1 : 0;
  switch (row) {
    case 0: return (long)(temperatureC * 10) * 128L + currentFanPercent();
    case 1: return coolingEnabled + 2 * lightingEnabled + 4 * alarmLatched + 8 * inStandby;
    case 2: return distanceCm;
    case 3: return lampIsLit() + 2 * alarmLatched + 4 * alarmEnabled;
  }
  return 0;
}

void padRow(int printed) {
  for (int i = printed; i < LCD_COLUMNS; i++) lcd.print(' ');
}

void drawRow(int row) {
  int printed = 0;
  lcd.setCursor(0, row);
  if (!systemOn) {
    if (row == 0) printed += lcd.print("System OFF");
    if (row == 1) printed += lcd.print("Press MASTER");
    padRow(printed);
    return;
  }
  if (row == 0) {
    printed += lcd.print("T:");
    printed += lcd.print(temperatureC, 1);
    printed += lcd.print("C Fan:");
    printed += lcd.print(currentFanPercent());
    printed += lcd.print("%");
  } else if (row == 1) {
    if (alarmLatched) printed += lcd.print("ALARM");
    else if (inStandby) printed += lcd.print("STBY");
    else printed += lcd.print("ACTIVE");
    padRow(printed);
    lcd.setCursor(7, row);
    printed = 7;
    printed += lcd.print("C:");
    printed += lcd.print(coolingEnabled ? "ON" : "--");
    printed += lcd.print(" L:");
    printed += lcd.print(lightingEnabled ? "ON" : "--");
  } else if (row == 2) {
    printed += lcd.print("Dist:");
    if (distanceCm > 0) printed += lcd.print(distanceCm);
    else printed += lcd.print("---");
    printed += lcd.print("cm");
  } else if (row == 3) {
    printed += lcd.print("Lamp:");
    printed += lcd.print(lampIsLit() ? "ON" : "OFF");
    printed += lcd.print(" Alarm:");
    if (alarmLatched) printed += lcd.print("TRIGGERED");
    else printed += lcd.print(alarmEnabled ? "armed" : "off");
  }
  padRow(printed);
}

void updateDisplay() {
  for (int row = 0; row < LCD_ROWS && row < 4; row++) {
    long signature = rowSignature(row);
    if (signature != rowSignatureShown[row]) {
      drawRow(row);
      rowSignatureShown[row] = signature;
    }
  }
}

// One line for the Wemos: temp,fan%,distance,standby,alarm,systemOn,lamp
void sendToWemos() {
  wemosLink.print(temperatureC, 1);          wemosLink.print(',');
  wemosLink.print(currentFanPercent());      wemosLink.print(',');
  wemosLink.print(distanceCm);               wemosLink.print(',');
  wemosLink.print(inStandby ? 1 : 0);        wemosLink.print(',');
  wemosLink.print(alarmLatched ? 1 : 0);     wemosLink.print(',');
  wemosLink.print(systemOn ? 1 : 0);         wemosLink.print(',');
  wemosLink.println(lampIsLit() ? 1 : 0);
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
  wemosLink.begin(9600);
  lcd.init();
  lcd.backlight();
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
      alarmLatched = true;                    // changed position and stayed changed
      alarmStartMs = now;
    }
  } else {
    tiltChanging = false;                     // it went back: ignore the blip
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
  if (now - lastLinkMs >= LINK_INTERVAL_MS) {
    lastLinkMs = now;
    sendToWemos();
  }
  updateOutputs(now);
  updateDisplay();
}
