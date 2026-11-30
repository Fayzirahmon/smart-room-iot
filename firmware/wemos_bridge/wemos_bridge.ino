/*
  Wemos D1 R2 bridge to Blynk. Reads one line from the Uno every 2 s and sends it to Blynk.
  Board in Arduino IDE: "LOLIN(WEMOS) D1 R2 & mini". Serial Monitor: 9600.
  Library needed: "Blynk" by Volodymyr Shymanskyy (Library Manager).
  Wiring: Uno D9 -> 1k -> Wemos D6, with 2k from that point to GND, and Uno GND -> Wemos G.

  Blynk datastreams (Virtual Pins) to create in the template:
  V0 temp (Double)   V1 fan % (Integer)   V2 distance cm (Integer)  V3 standby (Integer 0/1)
  V4 alarm (Integer 0/1)   V5 system on (Integer 0/1)   V6 lamp on (Integer 0/1)
*/
// ---------- Fill in your own values (never commit real ones) ----------
#define BLYNK_TEMPLATE_ID   "YOUR_TEMPLATE_ID"
#define BLYNK_TEMPLATE_NAME "SmartRoom"
#define BLYNK_AUTH_TOKEN    "YOUR_BLYNK_AUTH_TOKEN"
char WIFI_NAME[]     = "YOUR_WIFI_NAME";      // must be 2.4 GHz
char WIFI_PASSWORD[] = "YOUR_WIFI_PASSWORD";

#define BLYNK_PRINT Serial
#include <ESP8266WiFi.h>
#include <BlynkSimpleEsp8266.h>
#include <SoftwareSerial.h>

SoftwareSerial unoLink(D6, D7);                   // D6 = receive from the Uno

String getField(const String &line, int index) {  // comma-separated field number "index" (0 = first)
  int start = 0;
  for (int i = 0; i < index; i++) {
    start = line.indexOf(',', start);
    if (start < 0) return "";
    start++;
  }
  int end = line.indexOf(',', start);
  if (end < 0) end = line.length();
  return line.substring(start, end);
}

void handleLine(String line) {
  line.trim();
  if (line.length() == 0) return;
  Serial.print("Uno says: ");
  Serial.println(line);
  if (getField(line, 6) == "") {                  // need all 7 values
    Serial.println("Incomplete line, skipped");
    return;
  }
  Blynk.virtualWrite(V0, getField(line, 0).toFloat());
  for (int i = 1; i < 7; i++) Blynk.virtualWrite(V0 + i, getField(line, i).toInt());
}

void setup() {
  Serial.begin(9600);
  unoLink.begin(9600);
  Blynk.begin(BLYNK_AUTH_TOKEN, WIFI_NAME, WIFI_PASSWORD);
}

void loop() {
  Blynk.run();
  while (unoLink.available()) handleLine(unoLink.readStringUntil('\n'));
}
