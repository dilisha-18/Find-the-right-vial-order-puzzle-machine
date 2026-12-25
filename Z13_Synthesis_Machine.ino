/*
  PROJECT Z-13 - Chemical Synthesis Machine (v2)
  ESP32 + 4x RC522 (vial slots) + 16x2 I2C LCD + red/green LEDs + servo lock

  The puzzle starts open (no access card needed on this ESP).

  Libraries needed (Arduino Library Manager):
    - MFRC522               (by GithubCommunity / miguelbalboa)
    - LiquidCrystal I2C     (by Frank de Brabander)
    - ESP32Servo            (by Kevin Harrington / John K. Bennett)
*/

#include <SPI.h>
#include <Wire.h>
#include <MFRC522.h>
#include <LiquidCrystal_I2C.h>
#include <ESP32Servo.h>

// ---------------- PIN CONFIGURATION ----------------

// RFID (shared SPI bus)
#define SCK_PIN   18
#define MISO_PIN  19
#define MOSI_PIN  23
#define RST_PIN   22

#define NUM_VIALS 4

// SS (SDA) pin of the reader for slot 1, 2, 3, 4
// These are the same pins your vial readers used before (GPIO 21 is now free).
byte ssPins[NUM_VIALS] = {25, 26, 27, 32};

// Other hardware
#define GREEN_LED_PIN  4
#define RED_LED_PIN    33
#define SERVO_PIN      13
#define LCD_SDA_PIN    16
#define LCD_SCL_PIN    17
#define RESET_BTN_PIN  14   // optional staff reset button (to GND)

// ---------------- SETTINGS ----------------

#define LCD_ADDRESS 0x27    // try 0x3F if the LCD stays blank

const int SERVO_LOCKED_ANGLE   = 0;    // adjust to suit your latch
const int SERVO_UNLOCKED_ANGLE = 90;   // adjust to suit your latch

// false = "Try again" appears as soon as one wrong vial is placed
// true  = "Try again" appears only once all 4 slots are filled
const bool TRY_AGAIN_ONLY_WHEN_FULL = false;

// A slot is considered empty after this many consecutive failed reads
const int MISS_LIMIT = 3;

// ---------------- OBJECTS ----------------

MFRC522 readers[NUM_VIALS] = {
  MFRC522(ssPins[0], RST_PIN),
  MFRC522(ssPins[1], RST_PIN),
  MFRC522(ssPins[2], RST_PIN),
  MFRC522(ssPins[3], RST_PIN)
};

LiquidCrystal_I2C lcd(LCD_ADDRESS, 16, 2);
Servo lockServo;

// ---------------- RFID UID CONFIGURATION ----------------

// Four vial tags (index 0 = slot 1 = first reader, etc.)
byte vialUID[NUM_VIALS][4] = {
  {0xA4, 0x35, 0x31, 0x07},
  {0x59, 0x5C, 0x2D, 0x07},
  {0x82, 0xB3, 0x33, 0x06},
  {0xC3, 0x7A, 0x2C, 0x07}
};

// ---------------- GAME STATE ----------------

enum GameState { PLAYING, SOLVED };
enum SlotState { SLOT_EMPTY, SLOT_CORRECT, SLOT_WRONG };

GameState state = PLAYING;
SlotState slotState[NUM_VIALS] = {SLOT_EMPTY, SLOT_EMPTY, SLOT_EMPTY, SLOT_EMPTY};
int missCount[NUM_VIALS] = {0, 0, 0, 0};

unsigned long lastStatusTime = 0;

String lastLine1 = "";
String lastLine2 = "";

// ---------------- HELPERS ----------------

void showLCD(const String &line1, const String &line2 = "") {
  if (line1 == lastLine1 && line2 == lastLine2) return;  // avoid flicker
  lastLine1 = line1;
  lastLine2 = line2;
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(line1);
  lcd.setCursor(0, 1);
  lcd.print(line2);
}

void setLeds(bool green, bool red) {
  digitalWrite(GREEN_LED_PIN, green ? HIGH : LOW);
  digitalWrite(RED_LED_PIN, red ? HIGH : LOW);
}

void moveServo(int angle) {
  lockServo.attach(SERVO_PIN, 500, 2400);
  lockServo.write(angle);
  delay(700);            // give the servo time to arrive
  lockServo.detach();    // stops jitter and saves current
}

bool compareUID(MFRC522::Uid *uid, byte expectedUID[]) {
  if (uid->size != 4) return false;
  for (byte i = 0; i < 4; i++) {
    if (uid->uidByte[i] != expectedUID[i]) return false;
  }
  return true;
}

// Returns true if a tag is currently sitting on the reader.
// Uses WUPA so a tag that was previously halted is still detected.
bool tagPresent(MFRC522 &reader) {
  // Same register reset the library does inside PICC_IsNewCardPresent()
  reader.PCD_WriteRegister(MFRC522::TxModeReg, 0x00);
  reader.PCD_WriteRegister(MFRC522::RxModeReg, 0x00);
  reader.PCD_WriteRegister(MFRC522::ModWidthReg, 0x26);

  byte atqa[2];
  byte atqaSize = sizeof(atqa);

  MFRC522::StatusCode status = reader.PICC_WakeupA(atqa, &atqaSize);
  if (status != MFRC522::STATUS_OK && status != MFRC522::STATUS_COLLISION) {
    return false;
  }
  return reader.PICC_ReadCardSerial();
}

void printUID(MFRC522::Uid *uid) {
  Serial.print("UID:");
  for (byte i = 0; i < uid->size; i++) {
    Serial.print(uid->uidByte[i] < 0x10 ? " 0" : " ");
    Serial.print(uid->uidByte[i], HEX);
  }
  Serial.println();
}

// ---------------- RESET ----------------

void resetGame() {
  state = PLAYING;
  for (int i = 0; i < NUM_VIALS; i++) {
    slotState[i] = SLOT_EMPTY;
    missCount[i] = 0;
  }
  setLeds(false, false);
  moveServo(SERVO_LOCKED_ANGLE);
  lastLine1 = "";
  lastLine2 = "";
  showLCD("Place the vials", "Placed: 0/" + String(NUM_VIALS));
  Serial.println("\n*** PUZZLE RESET - arrange the vials ***");
}

void handleReset() {
  bool requested = false;

  if (digitalRead(RESET_BTN_PIN) == LOW) {
    delay(50);  // debounce
    if (digitalRead(RESET_BTN_PIN) == LOW) {
      requested = true;
      while (digitalRead(RESET_BTN_PIN) == LOW) delay(10);
    }
  }

  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'r' || c == 'R') requested = true;
  }

  if (requested) resetGame();
}

// ---------------- READER INITIALISATION ----------------

void initialiseReaders() {
  SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN);

  for (int i = 0; i < NUM_VIALS; i++) {
    pinMode(ssPins[i], OUTPUT);
    digitalWrite(ssPins[i], HIGH);
  }

  for (int i = 0; i < NUM_VIALS; i++) {
    readers[i].PCD_Init();
    readers[i].PCD_SetAntennaGain(MFRC522::RxGain_max);
    delay(100);

    byte version = readers[i].PCD_ReadRegister(MFRC522::VersionReg);

    Serial.print("Reader for slot ");
    Serial.print(i + 1);
    Serial.print(": ");

    if (version == 0x00 || version == 0xFF) {
      Serial.println("FAILED");
    } else {
      Serial.println("READY");
    }
  }
}

// ---------------- VIAL DETECTION ----------------

void updateSlot(int index) {
  MFRC522 &reader = readers[index];

  if (tagPresent(reader)) {
    missCount[index] = 0;

    SlotState newState =
      compareUID(&reader.uid, vialUID[index]) ? SLOT_CORRECT : SLOT_WRONG;

    if (newState != slotState[index]) {
      slotState[index] = newState;
      Serial.print(newState == SLOT_CORRECT ? "Vial CORRECT in slot "
                                            : "WRONG VIAL in slot ");
      Serial.println(index + 1);
      printUID(&reader.uid);
    }

    reader.PICC_HaltA();
    reader.PCD_StopCrypto1();

  } else if (slotState[index] != SLOT_EMPTY) {
    missCount[index]++;
    if (missCount[index] >= MISS_LIMIT) {
      slotState[index] = SLOT_EMPTY;
      Serial.print("Vial removed from slot ");
      Serial.println(index + 1);
    }
  }
}

// ---------------- SUCCESS ----------------

void unlockBox() {
  state = SOLVED;

  setLeds(true, false);
  showLCD("Cure is Ready", "Box unlocked");

  Serial.println("\n================================");
  Serial.println("SYNTHESIS COMPLETE!");
  Serial.println("ALL FOUR VIALS ACCEPTED.");
  Serial.println("CURE BOX UNLOCKED.");
  Serial.println("================================\n");

  moveServo(SERVO_UNLOCKED_ANGLE);
}

// ---------------- EVALUATE ALL SLOTS ----------------

void evaluateVials() {
  int correct = 0;
  int wrong = 0;
  int firstWrong = -1;

  for (int i = 0; i < NUM_VIALS; i++) {
    if (slotState[i] == SLOT_CORRECT) {
      correct++;
    } else if (slotState[i] == SLOT_WRONG) {
      wrong++;
      if (firstWrong < 0) firstWrong = i;
    }
  }

  int occupied = correct + wrong;

  if (correct == NUM_VIALS) {
    unlockBox();
    return;
  }

  bool showTryAgain = (wrong > 0) &&
                      (!TRY_AGAIN_ONLY_WHEN_FULL || occupied == NUM_VIALS);

  if (showTryAgain) {
    setLeds(false, true);
    showLCD("Try again", "Check slot " + String(firstWrong + 1));
  } else {
    setLeds(false, false);
    showLCD("Place the vials", "Placed: " + String(correct) + "/" + String(NUM_VIALS));
  }
}

// ---------------- SETUP ----------------

void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(GREEN_LED_PIN, OUTPUT);
  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(RESET_BTN_PIN, INPUT_PULLUP);
  setLeds(false, false);

  Wire.begin(LCD_SDA_PIN, LCD_SCL_PIN);
  lcd.init();
  lcd.backlight();
  showLCD("PROJECT Z-13", "Starting...");

  lockServo.setPeriodHertz(50);

  Serial.println("\nPROJECT Z-13");
  Serial.println("CHEMICAL SYNTHESIS MACHINE");
  Serial.println("----------------------------");
  Serial.println("Send 'r' over Serial (or press reset button) to reset.");

  initialiseReaders();

  resetGame();   // locks servo, clears state, shows "Place the vials"
}

// ---------------- MAIN LOOP ----------------

void loop() {
  handleReset();

  if (state == PLAYING) {
    for (int i = 0; i < NUM_VIALS; i++) {
      updateSlot(i);
    }
    evaluateVials();
  }

  // state == SOLVED: box stays open until reset

  if (millis() - lastStatusTime >= 3000) {
    lastStatusTime = millis();

    Serial.println("\nSLOT STATUS:");
    for (int i = 0; i < NUM_VIALS; i++) {
      Serial.print("Slot ");
      Serial.print(i + 1);
      Serial.print(": ");
      if (slotState[i] == SLOT_CORRECT)      Serial.println("COMPLETE");
      else if (slotState[i] == SLOT_WRONG)   Serial.println("WRONG VIAL");
      else                                   Serial.println("EMPTY");
    }
  }
}
