#include <Arduino.h>
#include <SPI.h>
#include <MFRC522.h>

#include "rfid.h"

#define RFID_RST_PIN 15
#define RFID_MISO_PIN 4
#define RFID_MOSI_PIN 16
#define RFID_SCK_PIN 17
#define RFID_SDA_PIN 5

namespace {
MFRC522 reader(RFID_SDA_PIN, RFID_RST_PIN);
}

void setupRfid() {
  SPI.begin(RFID_SCK_PIN, RFID_MISO_PIN, RFID_MOSI_PIN, RFID_SDA_PIN);
  reader.PCD_Init();
  delay(4);
  Serial.println("RC522 firmware/version diagnostic:");
  reader.PCD_DumpVersionToSerial();
  Serial.println("Present a card to read its UID.");
}

String readRfidUid() {
  if (!reader.PICC_IsNewCardPresent() || !reader.PICC_ReadCardSerial()) {
    return "";
  }

  String uid;
  for (byte index = 0; index < reader.uid.size; ++index) {
    if (index > 0) {
      uid += ':';
    }
    if (reader.uid.uidByte[index] < 0x10) {
      uid += '0';
    }
    uid += String(reader.uid.uidByte[index], HEX);
  }
  uid.toUpperCase();

  reader.PICC_HaltA();
  reader.PCD_StopCrypto1();
  return uid;
}
