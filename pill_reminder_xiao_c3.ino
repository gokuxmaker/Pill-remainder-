#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <vector>
#include <time.h>

// -----------------------------------------------------------------------------
// User configuration
// -----------------------------------------------------------------------------
const char *WIFI_SSID = "YOUR_WIFI_SSID";
const char *WIFI_PASS = "YOUR_WIFI_PASSWORD";

// Timezone string example: UTC-8 for PST without DST, or use full TZ database rule.
const char *TZ_INFO = "UTC0";

// -----------------------------------------------------------------------------
// Data structures
// -----------------------------------------------------------------------------
struct PillSchedule {
  String name;
  uint8_t hour;
  uint8_t minute;
  bool takenToday;
  int markedDay;  // tm_yday for the day when takenToday was set
};

std::vector<PillSchedule> schedules;
WebServer server(80);

// App display states
String currentMessage = "Booting...";
bool dueAlertActive = false;
bool showGoodJob = false;
unsigned long goodJobShownAt = 0;

// -----------------------------------------------------------------------------
// Simple web app UI (phone/computer configuration page)
// -----------------------------------------------------------------------------
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width,initial-scale=1" />
  <title>Pill Reminder Config</title>
  <style>
    :root { font-family: Arial, sans-serif; }
    body { margin: 0; background: #0f172a; color: #e2e8f0; display: grid; place-items: center; min-height: 100vh; }
    .card { width: min(500px, 94vw); background: #111827; border-radius: 18px; padding: 18px; box-shadow: 0 10px 30px rgba(0,0,0,0.35); }
    h1 { margin: 0 0 12px; font-size: 1.2rem; }
    .row { display: grid; grid-template-columns: 1fr 110px; gap: 10px; margin: 10px 0; }
    input { width: 100%; border: 1px solid #334155; border-radius: 10px; background: #0b1220; color: white; padding: 10px; }
    .actions { display: flex; justify-content: space-between; align-items: center; margin-top: 16px; }
    button { border: 0; border-radius: 12px; padding: 11px 14px; font-weight: 700; cursor: pointer; }
    #configure { background: #22c55e; color: #052e16; }
    #add { width: 42px; height: 42px; font-size: 1.6rem; line-height: 1; border-radius: 999px; background: #3b82f6; color: #dbeafe; }
    .hint { color: #93c5fd; font-size: 0.86rem; margin-top: 10px; }
  </style>
</head>
<body>
  <div class="card">
    <h1>Pill Reminder Setup</h1>
    <div id="pill-list"></div>
    <div class="actions">
      <button id="configure">Configure</button>
      <button id="add" aria-label="Add pill">+</button>
    </div>
    <div class="hint">Tap + to add pills, then press Configure to send to the ESP32.</div>
  </div>

<script>
const list = document.getElementById('pill-list');
const addBtn = document.getElementById('add');
const configureBtn = document.getElementById('configure');

function addRow(name='', time='10:00') {
  const row = document.createElement('div');
  row.className = 'row';
  row.innerHTML = `
    <input type="text" placeholder="Pill name (e.g., Vitamin D)" value="${name}" />
    <input type="time" value="${time}" />
  `;
  list.appendChild(row);
}

addRow();

addBtn.addEventListener('click', () => addRow('', '10:00'));

configureBtn.addEventListener('click', async () => {
  const rows = [...document.querySelectorAll('.row')];
  const pills = rows.map(r => {
    const [nameInput, timeInput] = r.querySelectorAll('input');
    const [hour, minute] = (timeInput.value || '10:00').split(':').map(Number);
    return { name: nameInput.value.trim(), hour, minute };
  }).filter(p => p.name.length > 0);

  const resp = await fetch('/api/configure', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ pills })
  });

  if (!resp.ok) {
    alert('Failed to configure pills.');
    return;
  }
  alert('Configuration sent to ESP32 successfully!');
});
</script>
</body>
</html>
)rawliteral";

// -----------------------------------------------------------------------------
// Display/touch abstraction layer
// Replace these with Round Display drawing/touch APIs used in your setup.
// -----------------------------------------------------------------------------
void setScreenColor(uint16_t rgb565) {
  // TODO: Replace with TFT fillScreen(rgb565)
  (void)rgb565;
}

void drawCenteredText(const String &line1, const String &line2 = "") {
  // TODO: Replace with TFT drawing methods.
  Serial.println("-----------------------------");
  Serial.println(line1);
  if (line2.length()) Serial.println(line2);
  Serial.println("-----------------------------");
}

bool wasScreenTouched() {
  // TODO: Replace with touch driver logic.
  // Return true when the user taps to acknowledge taking the pill.
  return false;
}

// -----------------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------------
void sortSchedules() {
  std::sort(schedules.begin(), schedules.end(), [](const PillSchedule &a, const PillSchedule &b) {
    if (a.hour != b.hour) return a.hour < b.hour;
    return a.minute < b.minute;
  });
}

String twoDigits(int value) {
  if (value < 10) return "0" + String(value);
  return String(value);
}

bool getLocalTimeSafe(struct tm &timeInfo) {
  if (!getLocalTime(&timeInfo, 1000)) {
    return false;
  }
  return true;
}

void resetTakenFlagsIfNewDay(const tm &nowTm) {
  for (auto &pill : schedules) {
    if (pill.markedDay != nowTm.tm_yday) {
      pill.takenToday = false;
    }
  }
}

int findDuePillIndex(const tm &nowTm) {
  int nowMinutes = nowTm.tm_hour * 60 + nowTm.tm_min;
  for (size_t i = 0; i < schedules.size(); ++i) {
    auto &p = schedules[i];
    int pMinutes = p.hour * 60 + p.minute;
    if (nowMinutes >= pMinutes && !p.takenToday) {
      return (int)i;
    }
  }
  return -1;
}

int findNextUpcomingPillIndex(const tm &nowTm) {
  int nowMinutes = nowTm.tm_hour * 60 + nowTm.tm_min;
  for (size_t i = 0; i < schedules.size(); ++i) {
    int pMinutes = schedules[i].hour * 60 + schedules[i].minute;
    if (pMinutes > nowMinutes) return (int)i;
  }
  return -1;
}

void showNextReminder(const tm &nowTm) {
  if (schedules.empty()) {
    dueAlertActive = false;
    setScreenColor(0x0000);
    drawCenteredText("No pills configured", "Open web setup page");
    return;
  }

  int nextIdx = findNextUpcomingPillIndex(nowTm);
  if (nextIdx < 0) {
    dueAlertActive = false;
    setScreenColor(0x0000);
    drawCenteredText("All done for today!", "Great work");
    return;
  }

  const auto &p = schedules[nextIdx];
  dueAlertActive = false;
  setScreenColor(0x0000);
  drawCenteredText("Next: " + p.name, twoDigits(p.hour) + ":" + twoDigits(p.minute));
}

void handleReminderLogic() {
  tm nowTm;
  if (!getLocalTimeSafe(nowTm)) {
    drawCenteredText("Waiting for time sync...");
    return;
  }

  resetTakenFlagsIfNewDay(nowTm);

  if (showGoodJob) {
    if (millis() - goodJobShownAt > 2000) {
      showGoodJob = false;
      showNextReminder(nowTm);
    }
    return;
  }

  int dueIdx = findDuePillIndex(nowTm);
  if (dueIdx >= 0) {
    auto &p = schedules[dueIdx];
    dueAlertActive = true;

    // Red background when due.
    setScreenColor(0xF800);
    drawCenteredText("You have a " + p.name, "pill to take at " + twoDigits(p.hour) + ":" + twoDigits(p.minute));

    if (wasScreenTouched()) {
      p.takenToday = true;
      p.markedDay = nowTm.tm_yday;
      showGoodJob = true;
      goodJobShownAt = millis();
      setScreenColor(0x07E0);
      drawCenteredText("Good job!");
    }
    return;
  }

  showNextReminder(nowTm);
}

// -----------------------------------------------------------------------------
// HTTP handlers
// -----------------------------------------------------------------------------
void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleConfigure() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"missing body\"}");
    return;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, server.arg("plain"));
  if (err) {
    server.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }

  JsonArray pills = doc["pills"].as<JsonArray>();
  if (pills.isNull()) {
    server.send(400, "application/json", "{\"error\":\"missing pills array\"}");
    return;
  }

  schedules.clear();
  for (JsonObject p : pills) {
    String name = p["name"] | "";
    int hour = p["hour"] | 0;
    int minute = p["minute"] | 0;

    if (name.length() == 0) continue;
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) continue;

    schedules.push_back({name, (uint8_t)hour, (uint8_t)minute, false, -1});
  }

  sortSchedules();
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleStatus() {
  tm nowTm;
  String nowText = "unknown";
  if (getLocalTimeSafe(nowTm)) {
    nowText = twoDigits(nowTm.tm_hour) + ":" + twoDigits(nowTm.tm_min);
  }

  JsonDocument out;
  out["ip"] = WiFi.localIP().toString();
  out["now"] = nowText;
  out["pill_count"] = (int)schedules.size();

  String payload;
  serializeJson(out, payload);
  server.send(200, "application/json", payload);
}

void setupWebServer() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/configure", HTTP_POST, handleConfigure);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.begin();
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  drawCenteredText("Connecting Wi-Fi...");
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print('.');
  }

  String ip = WiFi.localIP().toString();
  drawCenteredText("Wi-Fi connected", ip);
}

void setupTime() {
  configTzTime(TZ_INFO, "pool.ntp.org", "time.nist.gov");

  tm nowTm;
  for (int i = 0; i < 30; ++i) {
    if (getLocalTimeSafe(nowTm)) {
      drawCenteredText("Time synced", twoDigits(nowTm.tm_hour) + ":" + twoDigits(nowTm.tm_min));
      return;
    }
    delay(300);
  }

  drawCenteredText("Time sync pending", "Will retry in loop");
}

void setup() {
  Serial.begin(115200);
  delay(400);

  setScreenColor(0x0000);
  drawCenteredText("Pill Reminder", "XIAO ESP32-C3");

  connectWiFi();
  setupTime();
  setupWebServer();

  drawCenteredText("Open setup page:", WiFi.localIP().toString());
}

void loop() {
  server.handleClient();
  handleReminderLogic();
  delay(120);
}
