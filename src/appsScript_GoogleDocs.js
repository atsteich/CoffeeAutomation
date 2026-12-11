function doGet(e) {
  var parameters = e && e.parameter ? e.parameter : {};
  var spreadsheet = SpreadsheetApp.getActiveSpreadsheet();
  var sheet = spreadsheet.getSheetByName("Kaffeestrichliste");
  if (!sheet) {
    return ContentService.createTextOutput("ERR:ROSTER_SHEET_NOT_FOUND");
  }
  var lastRow = sheet.getLastRow();
  var values = lastRow >= 2 ? sheet.getRange(2, 1, lastRow - 1, 1).getValues() : [];

  if (parameters.action === "listKeys") {
    var keys = values
      .map(function(row) {
        return String(row[0]).trim();
      })
      .filter(function(key) {
        return key.length > 0;
      });

    return ContentService
      .createTextOutput(JSON.stringify({ keys: keys }))
      .setMimeType(ContentService.MimeType.JSON);
  }

  var targetName = parameters.name;
  var requestId = parameters.requestId;

  if (!targetName) {
    return ContentService.createTextOutput("ERR:MISSING_NAME");
  }
  if (!requestId || !/^[A-Za-z0-9_-]{1,80}$/.test(requestId)) {
    return ContentService.createTextOutput("ERR:INVALID_REQUEST_ID");
  }

  var lock = LockService.getScriptLock();
  if (!lock.tryLock(10000)) {
    return ContentService.createTextOutput("ERR:BUSY");
  }

  try {
    var properties = PropertiesService.getScriptProperties();
    var propertyKey = "coffee_request_" + requestId;
    var previousResult = properties.getProperty(propertyKey);
    var logSheet = getLogSheet(spreadsheet);

    if (previousResult) {
      var previous = JSON.parse(previousResult);
      return ContentService.createTextOutput(
        previous.name === targetName ? "OK" : "ERR:REQUEST_ID_CONFLICT"
      );
    }

    var existingLog = logSheet
      .getRange("E:E")
      .createTextFinder(requestId)
      .matchEntireCell(true)
      .findNext();
    if (existingLog) {
      var existingName = logSheet.getRange(existingLog.getRow(), 2).getValue();
      return ContentService.createTextOutput(
        existingName === targetName ? "OK" : "ERR:REQUEST_ID_CONFLICT"
      );
    }

    for (var i = 0; i < values.length; i++) {
      if (String(values[i][0]).trim() === targetName) {
        var row = 2 + i;
        var userName = String(sheet.getRange(row, 2).getValue()).trim();
        var cell = sheet.getRange(row, 3);
        var currentValue = Number(cell.getValue()) || 0;
        var newValue = currentValue + 1;
        cell.setValue(newValue);
        var logRow = logSheet.getLastRow() + 1;
        logSheet.getRange(logRow, 1, 1, 5).setValues([
          [new Date(), targetName, userName, newValue, requestId]
        ]);
        logSheet.getRange(logRow, 1).setNumberFormat("yyyy-MM-dd HH:mm:ss");

        properties.setProperty(propertyKey, JSON.stringify({
          name: targetName,
          createdAt: Date.now()
        }));

        var requestCount = Number(properties.getProperty("request_count")) || 0;
        requestCount++;
        properties.setProperty("request_count", String(requestCount));
        if (requestCount % 100 === 0) {
          removeExpiredRequests(properties);
        }

        return ContentService.createTextOutput("OK");
      }
    }

    return ContentService.createTextOutput("ERR:UNKNOWN_NAME");
  } finally {
    lock.releaseLock();
  }
}

function getLogSheet(spreadsheet) {
  var logSheet = spreadsheet.getSheetByName("Logdatei");
  if (!logSheet) {
    logSheet = spreadsheet.insertSheet("Logdatei");
  }

  var headers = [
    "Zeitstempel",
    "Benutzer-ID",
    "Benutzername",
    "Kaffeeanzahl",
    "Transaktions-ID"
  ];
  if (logSheet.getLastRow() === 0) {
    logSheet.getRange(1, 1, 1, headers.length).setValues([headers]);
    logSheet.getRange("A:A").setNumberFormat("yyyy-MM-dd HH:mm:ss");
  } else {
    var existingHeaders = logSheet.getRange(1, 1, 1, 3).getValues()[0];
    if (existingHeaders[0] === "Zeitstempel" &&
        existingHeaders[1] === "Benutzer-ID" &&
        existingHeaders[2] === "Transaktions-ID") {
      var lastRow = logSheet.getLastRow();
      if (lastRow >= 2) {
        var oldTransactionIds = logSheet.getRange(2, 3, lastRow - 1, 1).getValues();
        logSheet.getRange(2, 5, oldTransactionIds.length, 1).setValues(oldTransactionIds);
        logSheet.getRange(2, 3, lastRow - 1, 1).clearContent();
      }
      logSheet.getRange(1, 1, 1, headers.length).setValues([headers]);
      logSheet.getRange("A:A").setNumberFormat("yyyy-MM-dd HH:mm:ss");
    }
  }

  return logSheet;
}

function removeExpiredRequests(properties) {
  var cutoff = Date.now() - 7 * 24 * 60 * 60 * 1000;
  var allProperties = properties.getProperties();

  Object.keys(allProperties).forEach(function(key) {
    if (key.indexOf("coffee_request_") !== 0) {
      return;
    }
    var request = JSON.parse(allProperties[key]);
    if (request.createdAt < cutoff) {
      properties.deleteProperty(key);
    }
  });
}
