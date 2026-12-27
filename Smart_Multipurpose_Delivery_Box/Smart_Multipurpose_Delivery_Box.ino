#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <HX711.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ================= WIFI =================
const char* ssid = "YOUR_WIFI_NAME";
const char* password = "YOUR_WIFI_PASSWORD";

// ================= TELEGRAM =================
// Configure the values in a private working copy only.
#define BOT_TOKEN "YOUR_TELEGRAM_BOT_TOKEN"
#define CHAT_ID "YOUR_AUTHORISED_CHAT_ID"

WiFiClientSecure client;
UniversalTelegramBot bot(BOT_TOKEN, client);

// ================= FOOD COMPARTMENT: HX711 =================
// Conflict-free pins (change to 4 / 2 only if wires have not been moved)
#define HX711_DT 32
#define HX711_SCK 33

HX711 scale;
float calibrationFactor = -7050.0;  // Replace with your raw-per-gram calibration value

float previousFoodWeight = 0.0;
float currentFoodWeight = 0.0;
float foodThreshold = 150.0;  // 150 g triggers food arrived
float foodEmptyLimit = 50.0;  // below 50 g = food collected

// ================= PARCEL COMPARTMENT: ULTRASONIC =================
// Conflict-free pins (change to 13 / 12 only if wires have not been moved)
#define TRIG_PIN 25
#define ECHO_PIN 27

float fullDistance = 15.0;   // 15 cm or less = parcel box FULL
float emptyDistance = 35.0;  // Measure your empty parcel box height (cm) minus ~3 cm

#define PARCEL_EMPTY 0
#define PARCEL_AVAILABLE 1
#define PARCEL_FULL 2

int currentParcelState = PARCEL_EMPTY;
int pendingParcelState = PARCEL_EMPTY;
int parcelConfirmCount = 0;

// ================= LCD =================
LiquidCrystal_I2C lcd(0x27, 20, 4);

// ================= RELAYS / SOLENOIDS / BUZZER =================
#define RELAY_FOOD_PIN 14    // Solenoid 1: Food Door
#define RELAY_PARCEL_PIN 26  // Solenoid 2: Parcel Door
#define BUZZER_PIN 15

#define FOOD_UNLOCK_LEVEL HIGH
#define PARCEL_UNLOCK_LEVEL HIGH

const unsigned long UNLOCK_PULSE_MS = 2000;

// ================= TIMING =================
unsigned long lastFoodCheck = 0;
const unsigned long foodInterval = 2000;

unsigned long lastParcelCheck = 0;
const unsigned long parcelInterval = 3000;

unsigned long lastBotCheck = 0;
const unsigned long botInterval = 2500;

// ================= HELPERS =================

void beep(int times) {
  for (int i = 0; i < times; i++) {
    digitalWrite(BUZZER_PIN, HIGH);
    delay(150);
    digitalWrite(BUZZER_PIN, LOW);
    delay(150);
  }
}

void sendTelegram(String message) {
  bot.sendMessage(CHAT_ID, message, "");
}

void displayIdleScreen() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Smart Drop-Off Box");
  lcd.setCursor(0, 1);
  lcd.print("Food & Parcel Locked");
}

int lockedLevel(int unlockLevel) {
  return unlockLevel == HIGH ? LOW : HIGH;
}

// ================= SOLENOID CONTROL =================

void unlockDoor(int relayPin, String doorName, int unlockLevel) {
  Serial.println("Unlocking " + doorName + ": GPIO " + String(relayPin) + (unlockLevel == HIGH ? " -> HIGH" : " -> LOW"));

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Access Granted");
  lcd.setCursor(0, 1);
  lcd.print(doorName + " Unlocked");

  digitalWrite(relayPin, unlockLevel);
  beep(2);
  delay(UNLOCK_PULSE_MS);
  digitalWrite(relayPin, lockedLevel(unlockLevel));
  Serial.println(doorName + " locked again");

  sendTelegram(
    "SMART DROP-OFF BOX\n\n" + doorName + " unlatched via Telegram.");

  displayIdleScreen();
}

// ================= FOOD COMPARTMENT (HX711) =================

float getFoodWeightG() {
  if (!scale.is_ready()) {
    return -1.0;  // Zero blocking time when HX711 is offline or mid-conversion
  }

  float weightG = scale.get_units(3);  // Directly in grams once calibrated
  return weightG < 0 ? 0.0 : weightG;
}

void checkFoodWeight() {
  float reading = getFoodWeightG();
  if (reading < 0) {
    return;  // Skip cycle on sensor timeout
  }

  currentFoodWeight = reading;
  if (currentFoodWeight < 0) return;
  float addedWeight = currentFoodWeight - previousFoodWeight;

  if (addedWeight > foodThreshold) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Smart Drop-Off Box");
    lcd.setCursor(0, 1);
    lcd.print("Food Arrived!");

    sendTelegram(
      "SMART DROP-OFF BOX\n\n"
      "Food has arrived in the Food compartment ("
      + String(currentFoodWeight, 1) + " g).");

    beep(2);
    delay(3000);
    previousFoodWeight = currentFoodWeight;
    displayIdleScreen();
  }

  if (currentFoodWeight < foodEmptyLimit && previousFoodWeight >= foodEmptyLimit) {
    previousFoodWeight = 0.0;

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Smart Drop-Off Box");
    lcd.setCursor(0, 1);
    lcd.print("Food Box Empty");

    sendTelegram(
      "SMART DROP-OFF BOX\n\n"
      "Food compartment is now empty.");

    beep(1);
    delay(3000);
    displayIdleScreen();
  }
}

// ================= PARCEL COMPARTMENT (ULTRASONIC) =================

float getParcelDistanceCM() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);

  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 30000);
  if (duration == 0) {
    return -1.0;
  }

  return duration * 0.0343 / 2.0;
}

int classifyParcelState(float distance) {
  if (distance <= fullDistance) {
    return PARCEL_FULL;
  } else if (distance <= emptyDistance) {
    return PARCEL_AVAILABLE;
  } else {
    return PARCEL_EMPTY;
  }
}

void checkParcelSpace() {
  float distance = getParcelDistanceCM();
  if (distance == -1.0) {
    Serial.println("HC-SR04 ERROR: Timeout");
    return;
  }

  int detectedState = classifyParcelState(distance);

  // Require 2 consecutive matching readings before alerting
  if (detectedState == pendingParcelState) {
    parcelConfirmCount++;
  } else {
    pendingParcelState = detectedState;
    parcelConfirmCount = 1;
  }

  if (parcelConfirmCount < 2 || detectedState == currentParcelState) {
    return;
  }

  int previousState = currentParcelState;
  currentParcelState = detectedState;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Smart Drop-Off Box");

  if (currentParcelState == PARCEL_FULL) {
    lcd.setCursor(0, 1);
    lcd.print("Parcel Box: FULL");
    sendTelegram(
      "SMART DROP-OFF BOX\n\n"
      "Parcel compartment is FULL ("
      + String(distance, 1) + " cm clearance).");
    beep(3);
  } else if (currentParcelState == PARCEL_AVAILABLE) {
    lcd.setCursor(0, 1);
    lcd.print("Parcel Arrived!");
    if (previousState == PARCEL_EMPTY) {
      sendTelegram(
        "SMART DROP-OFF BOX\n\n"
        "A new parcel has arrived. Space is still available ("
        + String(distance, 1) + " cm clearance).");
      beep(2);
    } else {
      sendTelegram(
        "SMART DROP-OFF BOX\n\n"
        "Parcel compartment now has space available ("
        + String(distance, 1) + " cm clearance).");
      beep(1);
    }
  } else {
    lcd.setCursor(0, 1);
    lcd.print("Parcel Box Empty");
    sendTelegram(
      "SMART DROP-OFF BOX\n\n"
      "Parcel compartment is now empty.");
    beep(1);
  }

  delay(3000);
  displayIdleScreen();
}

// ================= TELEGRAM COMMAND HANDLER =================

void sendMenu(String chat_id) {
  String menu = "SMART DROP-OFF BOX CONTROLS\n\n";
  menu += "/open_food - Unlock Food Door (Solenoid 1)\n";
  menu += "/open_parcel - Unlock Parcel Door (Solenoid 2)\n";
  menu += "/status - Check food weight and parcel space";
  bot.sendMessage(chat_id, menu, "");
}

void handleNewMessages(int numNewMessages) {
  for (int i = 0; i < numNewMessages; i++) {
    String chat_id = String(bot.messages[i].chat_id);
    String text = bot.messages[i].text;

    if (chat_id != CHAT_ID) {
      bot.sendMessage(chat_id, "Unauthorized user.", "");
      beep(5);
      continue;
    }

    if (text == "/start" || text == "/menu") {
      sendMenu(chat_id);
    } else if (text == "/open_food") {
      unlockDoor(RELAY_FOOD_PIN, "Food Door", FOOD_UNLOCK_LEVEL);
    } else if (text == "/open_parcel") {
      unlockDoor(RELAY_PARCEL_PIN, "Parcel Door", PARCEL_UNLOCK_LEVEL);
    } else if (text == "/status") {
      float w = getFoodWeightG();
      float d = getParcelDistanceCM();

      String statusMsg = "SMART DROP-OFF BOX STATUS\n\n";
      statusMsg += "Parcel Compartment:\n";
      if (d == -1.0) {
        statusMsg += "Distance: Sensor Error";
      } else {
        int st = classifyParcelState(d);
        String stateText = (st == PARCEL_FULL)        ? "FULL"
                           : (st == PARCEL_AVAILABLE) ? "Space Available"
                                                      : "Empty";
        statusMsg += "Clearance: " + String(d, 1) + " cm (" + stateText + ")";
      }

      bot.sendMessage(chat_id, statusMsg, "");
    } else {
      bot.sendMessage(chat_id, "Unknown command. Send /menu for options.", "");
    }
  }
}

// ================= SERIAL TEST =================
// Serial Monitor (115200): f = food door, p = parcel door

void checkSerialTest() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'f') {
      unlockDoor(RELAY_FOOD_PIN, "Food Door", FOOD_UNLOCK_LEVEL);
    } else if (c == 'p') {
      unlockDoor(RELAY_PARCEL_PIN, "Parcel Door", PARCEL_UNLOCK_LEVEL);
    }
  }
}

// ================= SETUP =================

void setup() {
  Serial.begin(115200);

  pinMode(RELAY_FOOD_PIN, OUTPUT);
  pinMode(RELAY_PARCEL_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  digitalWrite(RELAY_FOOD_PIN, lockedLevel(FOOD_UNLOCK_LEVEL));
  digitalWrite(RELAY_PARCEL_PIN, lockedLevel(PARCEL_UNLOCK_LEVEL));
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(TRIG_PIN, LOW);

  lcd.init();
  lcd.backlight();

  lcd.setCursor(0, 0);
  lcd.print("Smart Drop-Off Box");
  lcd.setCursor(0, 1);
  lcd.print("Starting...");

  scale.begin(HX711_DT, HX711_SCK);
  scale.set_scale(calibrationFactor);

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Calibrating Food");
  lcd.setCursor(0, 1);
  lcd.print("Remove Weight");

  delay(3000);
  if (scale.wait_ready_timeout(1000)) {
    scale.tare();
  } else {
    Serial.println("HX711 not ready during boot tare");
  }

  WiFi.begin(ssid, password);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setTxPower(WIFI_POWER_11dBm);
  client.setInsecure();
  client.setTimeout(2);
  bot.waitForResponse = 1000;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Connecting WiFi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  unsigned long tTls = millis();
  bool tlsOk = client.connect("api.telegram.org", 443);
  Serial.printf("\nTLS connect: %s in %lu ms\n", tlsOk ? "OK" : "FAIL", millis() - tTls);
  client.stop();

  Serial.print("\nWiFi RSSI: ");
  Serial.print(WiFi.RSSI());
  Serial.println(" dBm");

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("WiFi Connected");
  lcd.setCursor(0, 1);
  lcd.print(WiFi.localIP());

  sendMenu(CHAT_ID);

  delay(2000);
  displayIdleScreen();
}

// ================= LOOP =================

void loop() {
  checkSerialTest();

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi dropped - reconnecting...");
    WiFi.reconnect();
    delay(1000);
    return;
  }

  if (millis() - lastBotCheck >= botInterval) {
    lastBotCheck = millis();
    unsigned long t0 = millis();
    int numNewMessages = bot.getUpdates(bot.last_message_received + 1);
    Serial.printf("Poll: %lu ms | msgs=%d | RSSI=%d dBm\n",
                  millis() - t0, numNewMessages, WiFi.RSSI());
    if (numNewMessages > 0) {
      for (int i = 0; i < numNewMessages; i++) {
        Serial.printf("RX [%s]: '%s'\n",
                      bot.messages[i].chat_id.c_str(),
                      bot.messages[i].text.c_str());
      }
      handleNewMessages(numNewMessages);
    }
  }

  if (millis() - lastFoodCheck >= foodInterval) {
    lastFoodCheck = millis();
    checkFoodWeight();
  }
}