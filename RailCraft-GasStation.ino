/*
  RailCraft Gasstation
  ESP32-C6 + SSD1306 OLED 128x32, portrait mounted

  First start or missing Wi-Fi credentials:
    1. Connect to "RailCraft-Setup-XXXXXX".
    2. Open http://192.168.4.1 in a browser.
    3. Select Wi-Fi network and enter the password.

  Afterwards the price editor is available at:
    http://RailCraft-Gasstation-XXXXXX.local/
*/

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFiManager.h>

// ESP32-C6 I2C pins.
#define RAILCRAFT_OLED_SDA 19
#define RAILCRAFT_OLED_SCL 20

constexpr uint8_t OLED_SDA = RAILCRAFT_OLED_SDA;
constexpr uint8_t OLED_SCL = RAILCRAFT_OLED_SCL;
constexpr uint8_t OLED_ADDRESS = 0x3C;
constexpr int OLED_WIDTH = 128;
constexpr int OLED_HEIGHT = 32;
constexpr int OLED_RESET = -1;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, OLED_RESET);
WiFiManager wifiManager;
Preferences preferences;
WebServer *webServer = nullptr;

String setupAccessPoint;
String networkHostname;
bool storageReady = false;
bool mdnsStarted = false;
String lastStorageError;

enum PriceFormat : uint8_t {
  FORMAT_DE_SMALL_9 = 0,
  FORMAT_EU_3_DECIMALS = 1,
  FORMAT_DK_2_DECIMALS = 2,
  FORMAT_US_9_10 = 3,
  FORMAT_CENT_1_DECIMAL = 4
};

uint8_t displayFormat = FORMAT_DE_SMALL_9;

String line1Price = "2.729";
String line2Price = "1.789";
String line3Price = "1.659";
String line4Price = "1.659";

const uint8_t DIGIT_SEGMENTS[10] PROGMEM = {
  0b00111111,  // 0
  0b00000110,  // 1
  0b01011011,  // 2
  0b01001111,  // 3
  0b01100110,  // 4
  0b01101101,  // 5
  0b01111101,  // 6
  0b00000111,  // 7
  0b01111111,  // 8
  0b01101111   // 9
};

const char *formatKey(uint8_t format) {
  switch (format) {
    case FORMAT_DE_SMALL_9: return "de";
    case FORMAT_EU_3_DECIMALS: return "eu3";
    case FORMAT_DK_2_DECIMALS: return "dk2";
    case FORMAT_US_9_10: return "us";
    case FORMAT_CENT_1_DECIMAL: return "cent1";
    default: return "de";
  }
}

const char *formatLabel(uint8_t format) {
  switch (format) {
    case FORMAT_DE_SMALL_9: return "Germany: 1,72^9";
    case FORMAT_EU_3_DECIMALS: return "Europe, 3 decimals: 1,729";
    case FORMAT_DK_2_DECIMALS: return "Denmark/Scandinavia: 16,59";
    case FORMAT_US_9_10: return "USA: 3.59 9/10";
    case FORMAT_CENT_1_DECIMAL: return "Cent/Pence per litre: 175.5";
    default: return "Germany: 1,72^9";
  }
}

String formatPlaceholder(uint8_t format) {
  switch (format) {
    case FORMAT_DE_SMALL_9: return "1,729";
    case FORMAT_EU_3_DECIMALS: return "1,729";
    case FORMAT_DK_2_DECIMALS: return "16,59";
    case FORMAT_US_9_10: return "3.599";
    case FORMAT_CENT_1_DECIMAL: return "175.5";
    default: return "1,729";
  }
}

uint8_t parseFormat(String value) {
  value.trim();
  value.toLowerCase();
  if (value == "eu3") return FORMAT_EU_3_DECIMALS;
  if (value == "dk2") return FORMAT_DK_2_DECIMALS;
  if (value == "us") return FORMAT_US_9_10;
  if (value == "cent1") return FORMAT_CENT_1_DECIMAL;
  return FORMAT_DE_SMALL_9;
}

void drawDigit(uint8_t digit, int x, int y, int w, int h, int thickness) {
  const uint8_t segments = pgm_read_byte(&DIGIT_SEGMENTS[digit]);
  const int horizontalWidth = w - 2 * thickness;
  const int verticalHeight = (h - 3 * thickness) / 2;
  const int middleY = y + thickness + verticalHeight;
  const int lowerY = middleY + thickness;

  if (segments & 0b00000001) display.fillRect(x + thickness, y, horizontalWidth, thickness, SSD1306_WHITE);
  if (segments & 0b00000010) display.fillRect(x + w - thickness, y + thickness, thickness, verticalHeight, SSD1306_WHITE);
  if (segments & 0b00000100) display.fillRect(x + w - thickness, lowerY, thickness, verticalHeight, SSD1306_WHITE);
  if (segments & 0b00001000) display.fillRect(x + thickness, y + h - thickness, horizontalWidth, thickness, SSD1306_WHITE);
  if (segments & 0b00010000) display.fillRect(x, lowerY, thickness, verticalHeight, SSD1306_WHITE);
  if (segments & 0b00100000) display.fillRect(x, y + thickness, thickness, verticalHeight, SSD1306_WHITE);
  if (segments & 0b01000000) display.fillRect(x + thickness, middleY, horizontalWidth, thickness, SSD1306_WHITE);
}

void drawSeparator(int x, int y, int h) {
  display.fillRect(x, y + h - 3, 2, 2, SSD1306_WHITE);
}

void drawSmallFractionNine(int x, int y) {
  drawDigit(9, x, y, 4, 11, 1);
}

void drawTinyFraction910(int x, int y) {
  drawDigit(9, x + 1, y + 2, 4, 7, 1);
  display.drawFastHLine(x + 1, y + 11, 8, SSD1306_WHITE);
  drawDigit(1, x - 1, y + 14, 3, 7, 1);
  drawDigit(0, x + 3, y + 14, 3, 7, 1);
}

int digitAt(const String &price, uint8_t index) {
  uint8_t found = 0;
  for (uint8_t i = 0; i < price.length(); ++i) {
    if (isDigit(price[i])) {
      if (found == index) return price[i] - '0';
      ++found;
    }
  }
  return 0;
}

void drawGermanPrice(int top, const String &price) {
  constexpr int BIG_W = 8;
  constexpr int BIG_H = 24;
  constexpr int BIG_T = 2;
  const int y = top + 10;

  drawDigit(digitAt(price, 0), 0, y, BIG_W, BIG_H, BIG_T);
  drawSeparator(8, y, BIG_H);
  drawDigit(digitAt(price, 1), 11, y, BIG_W, BIG_H, BIG_T);
  drawDigit(digitAt(price, 2), 20, y, BIG_W, BIG_H, BIG_T);
  drawSmallFractionNine(28, top + 10);
}

void drawEu3Price(int top, const String &price) {
  constexpr int BIG_W = 7;
  constexpr int BIG_H = 24;
  constexpr int BIG_T = 2;
  const int y = top + 10;

  drawDigit(digitAt(price, 0), 0, y, BIG_W, BIG_H, BIG_T);
  drawSeparator(8, y, BIG_H);
  drawDigit(digitAt(price, 1), 10, y, BIG_W, BIG_H, BIG_T);
  drawDigit(digitAt(price, 2), 17, y, BIG_W, BIG_H, BIG_T);
  drawDigit(digitAt(price, 3), 24, y, BIG_W, BIG_H, BIG_T);
}

void drawTwoDecimalPrice(int top, const String &price) {
  constexpr int BIG_W = 7;
  constexpr int BIG_H = 24;
  constexpr int BIG_T = 2;
  const int y = top + 10;
  const int sep = price.indexOf('.');
  const String whole = sep >= 0 ? price.substring(0, sep) : price;
  const String decimals = sep >= 0 ? price.substring(sep + 1) : "00";
  const bool twoWholeDigits = whole.length() > 1;

  if (twoWholeDigits) {
    drawDigit(whole[whole.length() - 2] - '0', 0, y, BIG_W, BIG_H, BIG_T);
    drawDigit(whole[whole.length() - 1] - '0', 8, y, BIG_W, BIG_H, BIG_T);
  } else {
    drawDigit(whole[0] - '0', 8, y, BIG_W, BIG_H, BIG_T);
  }
  drawSeparator(16, y, BIG_H);
  drawDigit(decimals[0] - '0', 18, y, BIG_W, BIG_H, BIG_T);
  drawDigit(decimals[1] - '0', 25, y, BIG_W, BIG_H, BIG_T);
}

void drawUsPrice(int top, const String &price) {
  constexpr int BIG_W = 7;
  constexpr int BIG_H = 24;
  constexpr int BIG_T = 2;
  const int y = top + 10;

  drawDigit(digitAt(price, 0), 0, y, BIG_W, BIG_H, BIG_T);
  drawSeparator(8, y, BIG_H);
  drawDigit(digitAt(price, 1), 11, y, BIG_W, BIG_H, BIG_T);
  drawDigit(digitAt(price, 2), 19, y, BIG_W, BIG_H, BIG_T);
  drawTinyFraction910(26, top + 9);
}

void drawCentPrice(int top, const String &price) {
  constexpr int BIG_W = 7;
  constexpr int BIG_H = 24;
  constexpr int BIG_T = 2;
  const int y = top + 10;
  const int sep = price.indexOf('.');
  const String whole = sep >= 0 ? price.substring(0, sep) : price;
  const char decimal = sep >= 0 && sep + 1 < static_cast<int>(price.length()) ? price[sep + 1] : '0';

  const int hundreds = whole.length() >= 3 ? whole[whole.length() - 3] - '0' : 0;
  const int tens = whole.length() >= 2 ? whole[whole.length() - 2] - '0' : 0;
  const int ones = whole.length() >= 1 ? whole[whole.length() - 1] - '0' : 0;

  drawDigit(hundreds, 0, y, BIG_W, BIG_H, BIG_T);
  drawDigit(tens, 8, y, BIG_W, BIG_H, BIG_T);
  drawDigit(ones, 16, y, BIG_W, BIG_H, BIG_T);
  drawSeparator(23, y, BIG_H);
  drawDigit(decimal - '0', 25, y, BIG_W, BIG_H, BIG_T);
}

void drawStoredPrice(int top, const String &price) {
  switch (displayFormat) {
    case FORMAT_EU_3_DECIMALS:
      drawEu3Price(top, price);
      break;
    case FORMAT_DK_2_DECIMALS:
      drawTwoDecimalPrice(top, price);
      break;
    case FORMAT_US_9_10:
      drawUsPrice(top, price);
      break;
    case FORMAT_CENT_1_DECIMAL:
      drawCentPrice(top, price);
      break;
    case FORMAT_DE_SMALL_9:
    default:
      drawGermanPrice(top, price);
      break;
  }
}

void showPrices() {
  display.clearDisplay();
  display.setRotation(1);

  drawStoredPrice(0, line1Price);
  drawStoredPrice(31, line2Price);
  drawStoredPrice(62, line3Price);
  drawStoredPrice(93, line4Price);

  display.display();
}

void showSetupScreen() {
  display.clearDisplay();
  display.setRotation(0);
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setTextWrap(false);
  display.setCursor(0, 0);
  display.print(F("WiFi Setup"));
  display.setCursor(0, 11);
  display.print(F("RailCraft-Setup-"));
  display.setCursor(0, 22);
  display.print(setupAccessPoint.substring(setupAccessPoint.length() - 6));
  display.display();
}

String makeChipSuffix() {
  char suffix[7];
  const uint32_t chipId = static_cast<uint32_t>(ESP.getEfuseMac() & 0xFFFFFF);
  snprintf(suffix, sizeof(suffix), "%06X", chipId);
  return String(suffix);
}

bool startStorage() {
  return preferences.begin("gasprices", false);
}

bool hasOnlyDigits(const String &value) {
  for (uint8_t i = 0; i < value.length(); ++i) {
    if (!isDigit(value[i])) return false;
  }
  return value.length() > 0;
}

bool splitPrice(String input, String &whole, String &decimals) {
  input.trim();
  input.replace(',', '.');
  const int sep = input.indexOf('.');
  if (sep < 0 || input.indexOf('.', sep + 1) >= 0) return false;
  whole = input.substring(0, sep);
  decimals = input.substring(sep + 1);
  whole.trim();
  decimals.trim();
  return hasOnlyDigits(whole) && hasOnlyDigits(decimals);
}

bool normalizePrice(String input, String &normalized, uint8_t format) {
  String whole;
  String decimals;
  if (!splitPrice(input, whole, decimals)) return false;

  switch (format) {
    case FORMAT_DE_SMALL_9:
      if (whole.length() != 1) return false;
      if (decimals.length() == 2) decimals += '9';
      if (decimals.length() != 3 || decimals[2] != '9') return false;
      normalized = whole + "." + decimals;
      return true;

    case FORMAT_EU_3_DECIMALS:
      if (whole.length() != 1 || decimals.length() != 3) return false;
      normalized = whole + "." + decimals;
      return true;

    case FORMAT_DK_2_DECIMALS:
      if (whole.length() < 1 || whole.length() > 2 || decimals.length() != 2) return false;
      normalized = whole + "." + decimals;
      return true;

    case FORMAT_US_9_10:
      if (whole.length() != 1) return false;
      if (decimals.length() == 2) decimals += '9';
      if (decimals.length() != 3 || decimals[2] != '9') return false;
      normalized = whole + "." + decimals;
      return true;

    case FORMAT_CENT_1_DECIMAL:
      if (whole.length() < 2 || whole.length() > 3 || decimals.length() != 1) return false;
      normalized = whole + "." + decimals;
      return true;

    default:
      return false;
  }
}

void normalizeExistingPricesForFormat() {
  String normalized;
  if (!normalizePrice(line1Price, normalized, displayFormat)) line1Price = formatPlaceholder(displayFormat);
  else line1Price = normalized;

  if (!normalizePrice(line2Price, normalized, displayFormat)) line2Price = formatPlaceholder(displayFormat);
  else line2Price = normalized;

  if (!normalizePrice(line3Price, normalized, displayFormat)) line3Price = formatPlaceholder(displayFormat);
  else line3Price = normalized;

  if (!normalizePrice(line4Price, normalized, displayFormat)) line4Price = formatPlaceholder(displayFormat);
  else line4Price = normalized;
}

void loadPrices() {
  if (!storageReady) return;

  displayFormat = preferences.getUChar("format", FORMAT_DE_SMALL_9);
  if (displayFormat > FORMAT_CENT_1_DECIMAL) displayFormat = FORMAT_DE_SMALL_9;

  line1Price = preferences.getString("line1", preferences.getString("diesel", line1Price));
  line2Price = preferences.getString("line2", preferences.getString("super", line2Price));
  line3Price = preferences.getString("line3", preferences.getString("e10", line3Price));
  line4Price = preferences.getString("line4", preferences.getString("plus", line4Price));

  normalizeExistingPricesForFormat();
}

bool savePrices() {
  lastStorageError = "";

  if (!storageReady) {
    storageReady = startStorage();
  }
  if (!storageReady) {
    lastStorageError = F("Storage could not be opened.");
    return false;
  }

  preferences.putUChar("format", displayFormat);
  preferences.putString("line1", line1Price);
  preferences.putString("line2", line2Price);
  preferences.putString("line3", line3Price);
  preferences.putString("line4", line4Price);

  const bool verified =
      preferences.getUChar("format", 255) == displayFormat &&
      preferences.getString("line1", "") == line1Price &&
      preferences.getString("line2", "") == line2Price &&
      preferences.getString("line3", "") == line3Price &&
      preferences.getString("line4", "") == line4Price;

  if (!verified) {
    lastStorageError = F("NVS/Preferences could not verify the saved values.");
    return false;
  }
  return true;
}

String displayPrice(const String &price) {
  String value = price;
  if (displayFormat == FORMAT_DE_SMALL_9 ||
      displayFormat == FORMAT_EU_3_DECIMALS ||
      displayFormat == FORMAT_DK_2_DECIMALS) {
    value.replace('.', ',');
  }
  return value;
}

void appendPriceField(String &page, const __FlashStringHelper *id,
                      const __FlashStringHelper *label, const String &price) {
  page += F("<label for=\"");
  page += id;
  page += F("\">");
  page += label;
  page += F("</label><input id=\"");
  page += id;
  page += F("\" name=\"");
  page += id;
  page += F("\" inputmode=\"decimal\" autocomplete=\"off\" placeholder=\"");
  page += formatPlaceholder(displayFormat);
  page += F("\" value=\"");
  page += displayPrice(price);
  page += F("\" required>");
}

void appendFormatOption(String &page, uint8_t format) {
  page += F("<option value=\"");
  page += formatKey(format);
  page += F("\"");
  if (displayFormat == format) page += F(" selected");
  page += F(">");
  page += formatLabel(format);
  page += F("</option>");
}

void handleHomePage() {
  String page;
  page.reserve(7600);
  page += F(
    "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>RailCraft Gasstation</title><style>"
    ":root{--railcraft-dark:#1e1e1e;--railcraft-teal:#00b8a9;"
    "--railcraft-white:#ffffff;--railcraft-light:#eceff1;"
    "--railcraft-yellow:#ffc107;--railcraft-soft-text:#cbd3d7}"
    "*{box-sizing:border-box}body{margin:0;padding:24px;font-family:system-ui,sans-serif;"
    "background:var(--railcraft-dark);color:var(--railcraft-white)}"
    "main{max-width:520px;margin:auto;padding:26px;border:1px solid var(--railcraft-teal);"
    "border-radius:16px;box-shadow:0 14px 40px #0008}"
    "h1{margin:0 0 8px;color:var(--railcraft-teal);font-size:1.8rem}"
    ".intro,.hint,footer{color:var(--railcraft-soft-text)}"
    ".status{margin:18px 0;padding:12px;border-left:4px solid var(--railcraft-teal);"
    "background:#00b8a916;border-radius:4px}.saved{border-color:var(--railcraft-yellow);"
    "color:var(--railcraft-yellow)}label{display:block;margin:18px 0 7px;font-weight:700}"
    "input,select{width:100%;padding:13px 14px;font:inherit;font-size:1.05rem;color:var(--railcraft-white);"
    "background:var(--railcraft-dark);border:1px solid var(--railcraft-soft-text);border-radius:8px}"
    "input:focus,select:focus,button:focus{outline:3px solid var(--railcraft-yellow);outline-offset:2px;"
    "border-color:var(--railcraft-yellow)}button{width:100%;margin-top:24px;padding:13px;"
    "font:inherit;font-weight:800;border:0;border-radius:8px;cursor:pointer;"
    "background:var(--railcraft-teal);color:var(--railcraft-dark)}"
    "button:hover{background:var(--railcraft-yellow)}.secondary{margin-top:12px;"
    "background:transparent;color:var(--railcraft-soft-text);border:1px solid var(--railcraft-soft-text)}"
    "hr{margin:26px 0;border:0;border-top:1px solid #ffffff25}footer{margin-top:22px;font-size:.85rem;"
    "overflow-wrap:anywhere}</style></head><body><main>"
    "<h1>RailCraft Gasstation</h1><p class=\"intro\">Price display settings for the model railway gas station</p>");

  if (webServer->hasArg("saved")) {
    page += F("<p class=\"status saved\">Settings saved and display updated.</p>");
  } else {
    page += F("<p class=\"status\">Connected to <strong>");
    page += WiFi.SSID();
    page += F("</strong></p>");
  }

  page += F("<form method=\"post\" action=\"/save\">");
  page += F("<label for=\"format\">Display format</label><select id=\"format\" name=\"format\">");
  appendFormatOption(page, FORMAT_DE_SMALL_9);
  appendFormatOption(page, FORMAT_EU_3_DECIMALS);
  appendFormatOption(page, FORMAT_DK_2_DECIMALS);
  appendFormatOption(page, FORMAT_US_9_10);
  appendFormatOption(page, FORMAT_CENT_1_DECIMAL);
  page += F("</select>");

  appendPriceField(page, F("line1"), F("Line 1"), line1Price);
  appendPriceField(page, F("line2"), F("Line 2"), line2Price);
  appendPriceField(page, F("line3"), F("Line 3"), line3Price);
  appendPriceField(page, F("line4"), F("Line 4"), line4Price);
  page += F(
    "<p class=\"hint\">Examples: Germany 1,729 or 1,72; Europe 1,729; Denmark/Scandinavia 16,59; USA 3.599 or 3.59; Cent/Pence 175.5.</p>"
    "<button type=\"submit\">Save settings</button></form><hr>"
    "<form method=\"post\" action=\"/wifi-reset\" onsubmit=\"return confirm('Reset Wi-Fi credentials?')\">"
    "<button class=\"secondary\" type=\"submit\">Set up Wi-Fi again</button></form><footer>");
  page += networkHostname;
  page += F(".local &middot; ");
  page += WiFi.localIP().toString();
  page += F("</footer></main></body></html>");

  webServer->sendHeader(F("Cache-Control"), F("no-store"));
  webServer->send(200, F("text/html; charset=utf-8"), page);
}

void handleSavePrices() {
  const uint8_t newFormat = parseFormat(webServer->arg("format"));
  String newLine1;
  String newLine2;
  String newLine3;
  String newLine4;

  const bool valid =
      normalizePrice(webServer->arg("line1"), newLine1, newFormat) &&
      normalizePrice(webServer->arg("line2"), newLine2, newFormat) &&
      normalizePrice(webServer->arg("line3"), newLine3, newFormat) &&
      normalizePrice(webServer->arg("line4"), newLine4, newFormat);

  if (!valid) {
    webServer->send(400, F("text/plain; charset=utf-8"),
                    F("Invalid price for the selected display format. Please use one of the examples shown on the form."));
    return;
  }

  displayFormat = newFormat;
  line1Price = newLine1;
  line2Price = newLine2;
  line3Price = newLine3;
  line4Price = newLine4;

  if (!savePrices()) {
    String message = F("The prices could not be saved permanently.");
    if (lastStorageError.length() > 0) {
      message += F("\nReason: ");
      message += lastStorageError;
    }
    Serial.print(F("Saving failed: "));
    Serial.println(message);
    webServer->send(500, F("text/plain; charset=utf-8"), message);
    return;
  }

  showPrices();
  webServer->sendHeader(F("Location"), F("/?saved=1"));
  webServer->send(303, F("text/plain"), "");
}

void handleWiFiReset() {
  webServer->send(200, F("text/html; charset=utf-8"),
                  F("<!doctype html><html><head><meta charset='utf-8'></head><body>"
                    "<h1>Wi-Fi is being reset</h1><p>After restart, connect to RailCraft-Setup-XXXXXX.</p>"
                    "</body></html>"));
  delay(750);
  wifiManager.resetSettings();
  ESP.restart();
}

void startWebServer() {
  wifiManager.stopConfigPortal();
  delay(750);

  webServer = new WebServer(80);
  webServer->on("/", HTTP_GET, handleHomePage);
  webServer->on("/save", HTTP_POST, handleSavePrices);
  webServer->on("/wifi-reset", HTTP_POST, handleWiFiReset);
  webServer->onNotFound([]() {
    webServer->sendHeader(F("Location"), F("/"));
    webServer->send(302, F("text/plain"), "");
  });
  webServer->begin();
  Serial.println(F("Price web server started on TCP port 80."));
}

void startMdns() {
  mdnsStarted = MDNS.begin(networkHostname.c_str());
  if (mdnsStarted) {
    MDNS.addService("http", "tcp", 80);
    Serial.print(F("Web interface: http://"));
    Serial.print(networkHostname);
    Serial.println(F(".local/"));
  }
}

void onPortalStarted(WiFiManager *manager) {
  (void)manager;
  showPrices();
  Serial.print(F("Setup Wi-Fi: "));
  Serial.println(setupAccessPoint);
  Serial.println(F("Browser: http://192.168.4.1"));
}

void setup() {
  Serial.begin(115200);
  delay(50);

  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
    Serial.println(F("OLED not found. Check wiring and I2C address."));
    while (true) delay(1000);
  }

  const String chipSuffix = makeChipSuffix();
  setupAccessPoint = String(F("RailCraft-Setup-")) + chipSuffix;
  networkHostname = String(F("RailCraft-Gasstation-")) + chipSuffix;

  storageReady = startStorage();
  if (storageReady) {
    loadPrices();
  } else {
    Serial.println(F("Persistent storage could not be started."));
  }

  showPrices();

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(networkHostname.c_str());
  WiFi.setAutoReconnect(true);
  WiFi.persistent(true);

  wifiManager.setHostname(networkHostname.c_str());
  wifiManager.setAPCallback(onPortalStarted);
  wifiManager.setConfigPortalTimeout(0);
  wifiManager.setConnectTimeout(20);
  wifiManager.setMinimumSignalQuality(8);
  wifiManager.setTitle("RailCraft Wi-Fi Setup");
  wifiManager.setCustomHeadElement(
    "<style>:root{--railcraft-dark:#1e1e1e;--railcraft-teal:#00b8a9;"
    "--railcraft-white:#ffffff;--railcraft-light:#eceff1;"
    "--railcraft-yellow:#ffc107;--railcraft-soft-text:#cbd3d7}"
    "body{background:var(--railcraft-dark)!important;color:var(--railcraft-white)!important}"
    "button{background:var(--railcraft-teal)!important;color:var(--railcraft-dark)!important}"
    "input:focus,button:focus{outline:2px solid var(--railcraft-yellow)!important}"
    "a{color:var(--railcraft-teal)!important}</style>");

  if (!wifiManager.autoConnect(setupAccessPoint.c_str())) {
    delay(1500);
    ESP.restart();
  }

  startWebServer();
  startMdns();
  showPrices();

  Serial.print(F("Hostname: "));
  Serial.println(networkHostname);
  Serial.print(F("IP address: "));
  Serial.println(WiFi.localIP());
}

void loop() {
  if (webServer != nullptr) webServer->handleClient();
  delay(10);
}




