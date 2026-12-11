#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ESP32Servo.h>
#include <Preferences.h>
#include <cctype>
#include <vector>

#include "rfid.h"

#define SERVO_PIN 12

constexpr int SERVO_DEFAULT_ANGLE = 80;
constexpr int SERVO_COFFEE_ANGLE = 0;
constexpr unsigned long SERVO_HOLD_DURATION_MS = 8000;
const char* MASTER_KEY_UID = "05:82:7D:78:5E:A3:00";
constexpr unsigned long KEY_FETCH_RETRY_INTERVAL_MS = 5000;
constexpr unsigned long PENDING_SYNC_RETRY_INTERVAL_MS = 30000;
constexpr unsigned long WIFI_RECONNECT_RETRY_INTERVAL_MS = 15000;
constexpr size_t MAX_PENDING_TRANSACTIONS = 50;

struct PendingTransaction {
  String uid;
  String requestId;
};

Servo coffeeServo;
Preferences transactionStore;
std::vector<String> validKeys;
std::vector<PendingTransaction> pendingTransactions;
bool validKeysLoaded = false;
bool masterModeActive = false;
bool pendingQueueAvailable = false;
unsigned long lastKeyFetchAttempt = 0;
unsigned long lastPendingSyncAttempt = 0;
unsigned long lastWifiReconnectAttempt = 0;

const char* ssid = "MS2-NEU";
const char* password = "#709062##";

const char* deploymentID = "AKfycbySTBE65WKZQi0hF9iCSfWVVLKRC8ciZpAeXDwFIVFD6dVVj8CRbxr8_0cwfXEaU9Zp";

bool isValidRequestId(const String& requestId) {
  if (requestId.isEmpty() || requestId.length() > 80) {
    return false;
  }
  for (size_t index = 0; index < requestId.length(); ++index) {
    const char character = requestId[index];
    if (!((character >= 'A' && character <= 'Z') ||
          (character >= 'a' && character <= 'z') ||
          (character >= '0' && character <= '9') ||
          character == '_' || character == '-')) {
      return false;
    }
  }
  return true;
}

bool parsePendingTransactions(
  const String& serialized,
  std::vector<PendingTransaction>& transactions
) {
  std::vector<PendingTransaction> parsedTransactions;
  int start = 0;

  while (start < serialized.length()) {
    int end = serialized.indexOf('\n', start);
    if (end < 0) {
      end = serialized.length();
    }
    if (end == start) {
      return false;
    }

    const String record = serialized.substring(start, end);
    const int separator = record.indexOf('|');
    if (separator <= 0 || separator != record.lastIndexOf('|')) {
      return false;
    }

    PendingTransaction transaction;
    transaction.requestId = record.substring(0, separator);
    transaction.uid = record.substring(separator + 1);
    if (!isValidRequestId(transaction.requestId) ||
        transaction.uid.isEmpty() ||
        transaction.uid.indexOf('\n') >= 0 ||
        parsedTransactions.size() >= MAX_PENDING_TRANSACTIONS) {
      return false;
    }
    parsedTransactions.push_back(transaction);
    start = end + 1;
  }

  transactions = parsedTransactions;
  return true;
}

bool persistPendingTransactions(const std::vector<PendingTransaction>& transactions) {
  if (!pendingQueueAvailable) {
    return false;
  }

  if (transactions.empty()) {
    if (transactionStore.isKey("pending") &&
        !transactionStore.remove("pending")) {
      Serial.println("Fehler: Ausstehende Transaktionen konnten nicht sicher gespeichert werden.");
      return false;
    }
    if (transactionStore.isKey("pending")) {
      Serial.println("Fehler: Ausstehende Transaktionen konnten nicht sicher gespeichert werden.");
      return false;
    }
    return true;
  }

  String serialized;
  for (const PendingTransaction& transaction : transactions) {
    serialized += transaction.requestId;
    serialized += '|';
    serialized += transaction.uid;
    serialized += '\n';
  }

  if (transactionStore.putString("pending", serialized) == 0 ||
      transactionStore.getString("pending", "") != serialized) {
    Serial.println("Fehler: Ausstehende Transaktionen konnten nicht sicher gespeichert werden.");
    return false;
  }
  return true;
}

void loadPendingTransactions() {
  if (!transactionStore.begin("coffeeQueue", false)) {
    Serial.println("Fehler: Lokaler Transaktionsspeicher konnte nicht geoeffnet werden.");
    return;
  }

  const String serialized = transactionStore.getString("pending", "");
  std::vector<PendingTransaction> loadedTransactions;
  if (!parsePendingTransactions(serialized, loadedTransactions)) {
    Serial.println("Fehler: Warteschlange ist ungueltig; Kaffeeausgabe bleibt aus Sicherheitsgruenden gesperrt.");
    return;
  }

  pendingTransactions = loadedTransactions;
  pendingQueueAvailable = true;
  Serial.printf(
    "%u ausstehende Transaktion(en) aus dem Flash geladen.\n",
    static_cast<unsigned>(pendingTransactions.size())
  );
  for (size_t index = 0; index < pendingTransactions.size(); ++index) {
    const PendingTransaction& transaction = pendingTransactions[index];
    Serial.printf(
      "[%u] UID: %s | Transaktions-ID: %s\n",
      static_cast<unsigned>(index + 1),
      transaction.uid.c_str(),
      transaction.requestId.c_str()
    );
  }
}

String urlEncode(const String& value) {
  const char hex[] = "0123456789ABCDEF";
  String encoded;

  for (size_t index = 0; index < value.length(); ++index) {
    const unsigned char character = static_cast<unsigned char>(value[index]);
    const bool isUnreserved =
      (character >= 'A' && character <= 'Z') ||
      (character >= 'a' && character <= 'z') ||
      (character >= '0' && character <= '9') ||
      character == '-' || character == '_' || character == '.' || character == '~';

    if (isUnreserved) {
      encoded += static_cast<char>(character);
    } else {
      encoded += '%';
      encoded += hex[character >> 4];
      encoded += hex[character & 0x0F];
    }
  }
  return encoded;
}

bool parseKeysResponse(const String& response, std::vector<String>& keys) {
  const int keysIndex = response.indexOf("\"keys\"");
  if (keysIndex < 0) {
    return false;
  }

  int index = response.indexOf(':', keysIndex + 6);
  if (index < 0) {
    return false;
  }
  ++index;

  while (index < response.length() &&
         std::isspace(static_cast<unsigned char>(response[index]))) {
    ++index;
  }
  if (index >= response.length() || response[index] != '[') {
    return false;
  }
  ++index;

  std::vector<String> parsedKeys;
  while (index < response.length()) {
    while (index < response.length() &&
           (std::isspace(static_cast<unsigned char>(response[index])) ||
            response[index] == ',')) {
      ++index;
    }
    if (index >= response.length()) {
      return false;
    }
    if (response[index] == ']') {
      keys = parsedKeys;
      return true;
    }
    if (response[index] != '"') {
      return false;
    }

    ++index;
    String key;
    bool closed = false;
    while (index < response.length()) {
      const char character = response[index++];
      if (character == '"') {
        closed = true;
        break;
      }
      if (character == '\\') {
        if (index >= response.length()) {
          return false;
        }
        const char escaped = response[index++];
        switch (escaped) {
          case '"': key += '"'; break;
          case '\\': key += '\\'; break;
          case '/': key += '/'; break;
          case 'b': key += '\b'; break;
          case 'f': key += '\f'; break;
          case 'n': key += '\n'; break;
          case 'r': key += '\r'; break;
          case 't': key += '\t'; break;
          default: return false;
        }
      } else {
        key += character;
      }
    }
    if (!closed) {
      return false;
    }
    key.trim();
    if (!key.isEmpty()) {
      parsedKeys.push_back(key);
    }
  }

  return false;
}

bool fetchValidKeys() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Valid keys not fetched: WLAN is not connected.");
    return false;
  }

  const String url =
    String("https://script.google.com/macros/s/") + deploymentID +
    "/exec?action=listKeys";
  HTTPClient http;
  http.setTimeout(20000);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);

  if (!http.begin(url)) {
    Serial.println("Valid keys not fetched: HTTP connection could not be started.");
    return false;
  }

  const int httpCode = http.GET();
  if (httpCode != HTTP_CODE_OK) {
    if (httpCode > 0) {
      Serial.printf("Valid keys fetch failed; HTTP status: %d\n", httpCode);
    } else {
      Serial.printf("Valid keys fetch failed: %s\n", http.errorToString(httpCode).c_str());
    }
    http.end();
    return false;
  }

  const String response = http.getString();
  const int responseSize = http.getSize();
  http.end();

  if (response.isEmpty()) {
    Serial.printf(
      "Valid keys endpoint returned HTTP 200 with an empty body (reported size: %d bytes). "
      "Check the deployed Apps Script version and web-app access.\n",
      responseSize
    );
    return false;
  }

  std::vector<String> fetchedKeys;
  if (!parseKeysResponse(response, fetchedKeys)) {
    String diagnostic = response;
    diagnostic.trim();
    if (diagnostic.startsWith("ERR:")) {
      Serial.println("Apps Script returned an error: " + diagnostic);
    } else if (diagnostic.startsWith("<")) {
      Serial.println("Valid keys fetch returned HTML instead of JSON; check web app deployment and access.");
    } else {
      Serial.printf(
        "Valid keys fetch returned an unexpected response (%u bytes); expected JSON with a keys array.\n",
        static_cast<unsigned>(diagnostic.length())
      );
      diagnostic = diagnostic.substring(0, 160);
      Serial.println("Response preview: " + diagnostic);
    }
    return false;
  }

  validKeys = fetchedKeys;
  validKeysLoaded = true;
  Serial.printf("Loaded %u valid RFID key(s).\n", static_cast<unsigned>(validKeys.size()));
  return true;
}

bool isValidKey(const String& uid) {
  for (const String& key : validKeys) {
    if (key == uid) {
      return true;
    }
  }
  return false;
}

void operateServoForCoffee() {
  coffeeServo.write(SERVO_COFFEE_ANGLE);
  delay(SERVO_HOLD_DURATION_MS);
  if (!masterModeActive) {
    coffeeServo.write(SERVO_DEFAULT_ANGLE);
  }
}

bool sendCoffeeRequest(const String& url) {
  constexpr int MAX_ATTEMPTS = 3;

  for (int attempt = 1; attempt <= MAX_ATTEMPTS; ++attempt) {
    HTTPClient http;
    http.setTimeout(20000);
    http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);

    if (!http.begin(url)) {
      Serial.println("Fehler: HTTP-Verbindung konnte nicht gestartet werden.");
    } else {
      const int httpCode = http.GET();
      if (httpCode == HTTP_CODE_OK) {
        String response = http.getString();
        response.trim();
        http.end();
        if (response == "OK") {
          return true;
        }
        Serial.println("Unerwartete Antwort vom Google Apps Script: " + response);
      } else {
        if (httpCode > 0) {
          Serial.printf("HTTP-Fehler: %d\n", httpCode);
        } else {
          Serial.printf("Fehler: %s\n", http.errorToString(httpCode).c_str());
        }
        http.end();
      }
    }

    if (attempt < MAX_ATTEMPTS) {
      delay(500 * attempt);
    }
  }

  return false;
}

void processPendingTransactions() {
  lastPendingSyncAttempt = millis();
  while (pendingQueueAvailable && !pendingTransactions.empty() &&
         WiFi.status() == WL_CONNECTED) {
    const PendingTransaction& transaction = pendingTransactions.front();
    const String googleUrl =
      String("https://script.google.com/macros/s/") + deploymentID +
      "/exec?name=" + urlEncode(transaction.uid) +
      "&requestId=" + urlEncode(transaction.requestId);

    if (!sendCoffeeRequest(googleUrl)) {
      Serial.println("Transaktion bleibt lokal gespeichert und wird spaeter erneut gesendet.");
      return;
    }

    std::vector<PendingTransaction> remainingTransactions = pendingTransactions;
    remainingTransactions.erase(remainingTransactions.begin());
    if (!persistPendingTransactions(remainingTransactions)) {
      Serial.println("Buchung bestaetigt; Transaktion bleibt lokal gespeichert und wird idempotent erneut gesendet.");
      return;
    }

    pendingTransactions = remainingTransactions;
    Serial.println("Buchung bestaetigt; Transaktion aus lokalem Speicher entfernt.");
  }
}

void registerCoffee(const String& uid) {
  if (uid == MASTER_KEY_UID) {
    masterModeActive = true;
    coffeeServo.write(SERVO_COFFEE_ANGLE);
    Serial.println("Masterkey erkannt; Servo bleibt bis zum Neustart im Coffee Angle.");
    return;
  }

  if (!validKeysLoaded) {
    Serial.println("Key list is not available; coffee will not be dispensed.");
    return;
  }
  if (!isValidKey(uid)) {
    Serial.println("RFID key is not in the locally loaded valid-key list.");
    return;
  }

  if (!pendingQueueAvailable) {
    Serial.println("Lokaler Transaktionsspeicher ist nicht verfuegbar; Kaffee wird nicht ausgegeben.");
    return;
  }
  if (pendingTransactions.size() >= MAX_PENDING_TRANSACTIONS) {
    Serial.println("Lokale Warteschlange ist voll; Kaffee wird nicht ausgegeben.");
    return;
  }

  const String requestId =
    String(static_cast<uint32_t>(ESP.getEfuseMac()), HEX) + "-" +
    String(static_cast<uint32_t>(esp_random()), HEX);
  PendingTransaction transaction;
  transaction.uid = uid;
  transaction.requestId = requestId;

  std::vector<PendingTransaction> updatedTransactions = pendingTransactions;
  updatedTransactions.push_back(transaction);
  if (!persistPendingTransactions(updatedTransactions)) {
    Serial.println("Transaktion konnte nicht dauerhaft gespeichert werden; Kaffee wird nicht ausgegeben.");
    return;
  }
  pendingTransactions = updatedTransactions;

  Serial.println("Transaktion dauerhaft gespeichert; Kaffee wird ausgegeben.");
  operateServoForCoffee();

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WLAN nicht verbunden; Transaktion bleibt fuer spaetere Synchronisierung gespeichert.");
    return;
  }

  processPendingTransactions();
}


void setup() {
  Serial.begin(115200);
  loadPendingTransactions();
  lastPendingSyncAttempt = millis() - PENDING_SYNC_RETRY_INTERVAL_MS;
  coffeeServo.attach(SERVO_PIN);
  coffeeServo.write(SERVO_DEFAULT_ANGLE);
  setupRfid();

  Serial.println("Verbinde mit WLAN; RFID bleibt unabhaengig davon aktiv...");
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid, password);
  lastKeyFetchAttempt = millis();
  lastWifiReconnectAttempt = millis();
  Serial.println("Warten auf RFID-Karte... Masterkey ist sofort verfuegbar.");
}

void loop() {
  const wl_status_t wifiStatus = WiFi.status();
  const bool wifiNeedsReconnect =
    wifiStatus == WL_DISCONNECTED ||
    wifiStatus == WL_CONNECTION_LOST ||
    wifiStatus == WL_CONNECT_FAILED ||
    wifiStatus == WL_NO_SSID_AVAIL;
  if (wifiNeedsReconnect &&
      millis() - lastWifiReconnectAttempt >= WIFI_RECONNECT_RETRY_INTERVAL_MS) {
    lastWifiReconnectAttempt = millis();
    if (WiFi.reconnect()) {
      Serial.println("WLAN getrennt; erneuter Verbindungsversuch gestartet.");
    } else {
      Serial.println("WLAN getrennt; erneuter Verbindungsversuch konnte nicht gestartet werden.");
    }
  }

  if (!pendingTransactions.empty() &&
      millis() - lastPendingSyncAttempt >= PENDING_SYNC_RETRY_INTERVAL_MS) {
    processPendingTransactions();
  }

  const String uid = readRfidUid();
  if (uid.isEmpty()) {
    if (!validKeysLoaded &&
        millis() - lastKeyFetchAttempt >= KEY_FETCH_RETRY_INTERVAL_MS) {
      lastKeyFetchAttempt = millis();
      fetchValidKeys();
    }
    delay(50);
    return;
  }

  Serial.println("RFID UID: " + uid);
  registerCoffee(uid);
  delay(2000);
  Serial.println("Warten auf RFID-Karte...");
}