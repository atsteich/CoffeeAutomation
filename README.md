# Kaffee-Strichliste

ESP32-Projekt zur Ausgabe von Kaffee über RFID-Karten und zur Buchung der
Kaffees in Google Sheets. Die Firmware liest die erlaubten Karten beim Start
aus einem Google-Apps-Script-Web-Endpunkt. Eine gültige Karte betätigt den
Servo; anschließend wird der Kaffee in der Tabelle verbucht und protokolliert.

## Komponenten und Dateien

- `src/main.cpp`: WLAN-Verbindung, Abruf und Prüfung der IDs, Servo und
  HTTP-Anfragen an Apps Script.
- `src/rfid.cpp`, `include/rfid.h`: Initialisierung des MFRC522-Lesers und
  Auslesen der Karten-UID.
- `src/appsScript_GoogleDocs.js`: Apps Script für den Abruf gültiger IDs,
  die Aktualisierung der Strichliste und das Ereignisprotokoll.
- `platformio.ini`: PlatformIO-Konfiguration für das ESP32-Dev-Modul und
  verwendete Bibliotheken.

## Tabellenstruktur

Das Google-Spreadsheet muss ein Tabellenblatt mit dem exakten Namen
`Kaffeestrichliste` enthalten:

| Spalte | Inhalt |
| --- | --- |
| A | Benutzer-ID (RFID-UID) |
| B | Benutzername |
| C | Kaffeeanzahl |

Die Überschriften stehen in Zeile 1; Benutzerdaten beginnen in Zeile 2.
Leere IDs werden beim Abruf ignoriert. Die Firmware und das Script vergleichen
die IDs als Text. Die UID wird vom MFRC522 großgeschrieben und mit Doppelpunkten
zwischen den Bytes ausgegeben, zum Beispiel `A1:B2:C3:D4`.

Das Script erstellt bei der ersten Buchung zusätzlich das Tabellenblatt
`Logdatei`, sofern es noch nicht existiert. Dort werden folgende Spalten
angelegt:

| Spalte | Inhalt |
| --- | --- |
| A | Zeitstempel der Buchung |
| B | Benutzer-ID |
| C | Benutzername |
| D | Kaffeeanzahl nach der Buchung |
| E | Transaktions-ID |

Jeder erfolgreich vom Script gebuchte Kaffee wird an das Protokoll angehängt.
Eine wiederholte Anfrage mit derselben Transaktions-ID soll keine weitere
Buchung und keinen zweiten Logeintrag erzeugen.

## Apps Script einrichten

1. Öffne das Google Apps Script, das mit dem Spreadsheet verknüpft ist.
2. Übertrage den Inhalt aus `src/appsScript_GoogleDocs.js` in das Projekt und
   speichere es.
3. Stelle sicher, dass das Script Zugriff auf das Spreadsheet hat und dass
   dessen Tabellenblatt `Kaffeestrichliste` heißt.
4. Wähle **Bereitstellen → Neue Bereitstellung** (oder bearbeite die bestehende
   Web-App-Bereitstellung mit einer neuen Version).
5. Wähle als Typ **Web-App**. Stelle den Zugriff so ein, dass das ESP32-Gerät
   den Endpunkt aufrufen darf. Verwende nur die für deine Umgebung nötige
   Zugriffsfreigabe.
6. Kopiere die Web-App-Bereitstellungs-ID in `deploymentID` in `src/main.cpp`.
   Die ID ist der Teil der Web-App-URL zwischen `/s/` und `/exec`.
7. Teste die Schlüsselabfrage im Browser:

   ```text
   https://script.google.com/macros/s/DEPLOYMENT_ID/exec?action=listKeys
   ```

   Erwartete Antwort, beispielhaft:

   ```json
   {"keys":["A1:B2:C3:D4","11:22:33:44"]}
   ```

   Werden statt JSON eine Fehlermeldung oder eine HTML-Seite angezeigt, kann
   die Firmware die Schlüssel nicht laden. Prüfe dann Bereitstellung, Zugriff,
   Deployment-ID und den Tabellenblattnamen.

Das Script unterstützt zwei GET-Aufrufe:

- `?action=listKeys`: liefert die IDs aus Spalte A ab Zeile 2 als JSON.
- `?name=RFID_UID&requestId=TRANSAKTIONS_ID`: prüft die ID, erhöht Spalte C,
  ergänzt `Logdatei` und antwortet bei Erfolg mit `OK`.

## Firmware konfigurieren und bauen

In `src/main.cpp` müssen WLAN-Zugangsdaten (`ssid`, `password`) und die
Apps-Script-Bereitstellungs-ID (`deploymentID`) zu deiner Installation passen.
Die Firmware folgt Weiterleitungen des Apps-Script-Web-Endpunkts auch dann,
wenn Google sie auf eine andere Hostadresse umleitet.
Die UID der Masterkarte wird in `MASTER_KEY_UID` in `src/main.cpp` eingetragen.
Beim Scan dieser Karte fährt der Servo dauerhaft auf den Coffee Angle. Normale
Karten setzen ihn danach nicht zurück; erst ein Neustart des ESP32 fährt ihn
wieder auf die Ursprungsposition. Die Masterkarte muss nicht in der
Google-Sheets-Schlüsselliste stehen.
Diese Werte sind derzeit direkt im Quellcode eingetragen. Teile den Quellcode
nicht öffentlich, solange er echte Zugangsdaten enthält. Für ein öffentliches
Repository sollten Zugangsdaten in eine lokale, nicht eingecheckte
Konfigurationsdatei ausgelagert werden.

Mit PlatformIO:

```text
pio run
pio run --target upload
pio device monitor
```

Der serielle Monitor ist auf `115200` Baud eingestellt. In VS Code können die
entsprechenden PlatformIO-Aktionen alternativ über die Statusleiste oder die
PlatformIO-Seitenleiste gestartet werden.

## Servo separat testen

Ein eigenständiges Testprojekt liegt in `servo_test/`. Es verwendet GPIO 12 und
bewegt den Servo abwechselnd auf 0 und 90 Grad, jeweils mit zwei Sekunden
Pause. Das Testprojekt ist von der Kaffee-Firmware getrennt und verändert
deren `setup()`-/`loop()`-Funktionen nicht.

Im Projektstamm ausführen:

```text
pio run -d servo_test
pio run -d servo_test --target upload
pio device monitor -d servo_test
```

Die Testwinkel und die Wartezeit können in `servo_test/src/main.cpp` angepasst
werden. Vor dem Test sicherstellen, dass die Bewegung mechanisch möglich ist
und die Stromversorgung des Servos geeignet ist.

## Hardware-Pins

Die Pins sind im Quellcode definiert und müssen zur Verdrahtung passen.

| Funktion | ESP32-Pin |
| --- | --- |
| Servo-Signal | GPIO 12 |
| MFRC522 SDA/SS | GPIO 5 |
| MFRC522 SCK | GPIO 17 |
| MFRC522 MOSI | GPIO 16 |
| MFRC522 MISO | GPIO 4 |
| MFRC522 RST | GPIO 15 |

Der Servo benötigt eine geeignete Stromversorgung. Bei einer externen
Servo-Stromversorgung müssen deren Masse und die ESP32-Masse verbunden sein.
Den Servo nicht ohne Prüfung der Stromaufnahme aus einem ungeeigneten
ESP32-Ausgang versorgen.

## Ablauf beim Start und bei einer Karte

1. Der ESP32 initialisiert Servo und RFID-Leser und startet die WLAN-Verbindung.
   `WiFi.begin()` startet die Verbindung; zusätzlich ist die automatische
   Wiederverbindung aktiviert. Ist WLAN getrennt oder schlägt die Verbindung
   fehl, fordert die Firmware alle 15 Sekunden explizit einen neuen
   Verbindungsversuch an. Der RFID-Leser und die Masterkarte funktionieren
   auch ohne WLAN.
2. Solange WLAN verfügbar ist, ruft der ESP32 `?action=listKeys` ab. Bei
   Fehlern wird alle fünf Sekunden erneut versucht, die Liste abzurufen.
   Normale Karten werden erst akzeptiert, wenn die Liste erfolgreich geladen
   wurde.
3. Die gültigen IDs bleiben nur im RAM. Nach einem Neustart werden sie erneut
   aus Google Sheets geladen. Noch nicht bestätigte Buchungen werden dagegen
   dauerhaft im ESP32-Flash gespeichert und beim Start wieder geladen.
4. Bei einer gescannten UID prüft die Firmware zuerst, ob es die Masterkarte
   ist. Andernfalls muss die UID lokal in der geladenen Liste enthalten sein.
   Unbekannte IDs lösen keine Ausgabe aus.
5. Die Masterkarte stellt den Servo auf den Coffee Angle und aktiviert einen
   Modus, der bis zum Neustart bestehen bleibt.
6. Bei einer normalen gültigen Karte speichert der ESP32 die UID und eine
   Transaktions-ID zuerst dauerhaft. Nur wenn das Speichern gelingt, wird der
   Kaffee ausgegeben. Danach sendet der ESP32 die Buchungsanfrage. Bei einer
   HTTP- oder Antwortstörung erfolgen bis zu drei Versuche mit derselben
   Transaktions-ID. Das Script antwortet nur bei erfolgreicher beziehungsweise
   bereits verbuchter Transaktion mit `OK`; erst dann wird die Transaktion aus
   dem lokalen Speicher entfernt.
7. Nicht bestätigte Buchungen bleiben gespeichert. Der ESP32 versucht bei
   vorhandener WLAN-Verbindung etwa alle 30 Sekunden, die älteste offene
   Transaktion erneut zu senden. Das gilt auch nach einem Neustart. Die lokale
   Warteschlange fasst höchstens 50 Transaktionen. Ist sie voll oder der
   Speicher nicht verfügbar, wird kein weiterer Kaffee ausgegeben. Beim Start
   werden Anzahl, UID und Transaktions-ID der gespeicherten Buchungen im
   seriellen Monitor ausgegeben.
8. Nach dem Kartenscan wartet die Firmware zwei Sekunden bis zum nächsten
   Lesezyklus.

## Zu beachten

- **Buchung vor Synchronisierung:** Bei einem Netzwerkausfall wird der Kaffee
  ausgegeben und die Buchung später nachgesendet. Die Warteschlange übersteht
  Neustarts. Ein Stromausfall genau nach dem Speichern der Transaktion, aber
  vor der tatsächlichen Ausgabe, kann jedoch zu einer Buchung ohne Kaffee
  führen; Ausgabe und Cloud-Buchung sind nicht atomar.
- **Warteschlange voll oder Speicherfehler:** In diesen Fällen wird kein
  weiterer Kaffee ausgegeben, damit keine Buchung verloren geht. Bei dauerhaft
  fehlgeschlagenen Buchungen die WLAN-Verbindung, Apps-Script-Antwort und
  Gültigkeit der gespeicherten IDs prüfen.
- **Bedeutung des Logs:** Der Zeitstempel dokumentiert die Verarbeitung der
  Buchung im Apps Script und bestätigt nicht, dass tatsächlich Kaffee in eine
  Tasse geflossen ist.
- **Schlüsseländerungen:** Änderungen im Tabellenblatt werden erst beim
  nächsten erfolgreichen Abruf nach einem Neustart verwendet. Eine
  regelmäßige Aktualisierung der Liste während des Betriebs ist nicht
  implementiert.
- **Tabellenblattnamen:** Das Script verwendet `Kaffeestrichliste` und
  `Logdatei` exakt so geschrieben.

## Fehlersuche

| Meldung / Symptom | Mögliche Ursache und Prüfung |
| --- | --- |
| `Valid keys fetch returned an unexpected response` | Browser-Test des `/exec?action=listKeys`-Endpunkts durchführen. Der Endpunkt muss JSON mit einem `keys`-Array liefern. |
| `Fehler: Kein Name angegeben.` beim Listenabruf | Wahrscheinlich ist eine alte Apps-Script-Version bereitgestellt oder die Firmware verwendet eine andere Deployment-ID. Script neu bereitstellen und ID kontrollieren. |
| `ERR:ROSTER_SHEET_NOT_FOUND` | Tabellenblatt `Kaffeestrichliste` fehlt oder ist anders geschrieben. |
| `RFID key is not in the locally loaded valid-key list.` | UID mit den Werten in Spalte A vergleichen; Format und führende/abschließende Leerzeichen prüfen. |
| Kaffee ausgegeben, aber noch nicht registriert | WLAN prüfen. Die Buchung bleibt lokal gespeichert und wird bei Verbindung erneut gesendet. |
| `Fehler: Ausstehende Transaktionen konnten nicht sicher gespeichert werden.` nach einer erfolgreichen Buchung | Firmware aktualisieren. Die Buchung bleibt lokal gespeichert und wird mit derselben Transaktions-ID erneut gesendet; das Apps Script muss doppelte IDs erkennen, damit der Zähler nicht nochmals erhöht wird. |
| Zähler ändert sich, aber kein Logeintrag erscheint | Apps-Script-Ausführungen und Berechtigungen des Scripts prüfen; den aktuellen Script-Code neu bereitstellen. |
