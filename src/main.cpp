#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>

#include <ESP32Video.h>
#include <Ressources/CodePage437_8x14.h>
#include <Ressources/CodePage437_8x16.h>
#include <Ressources/CodePage437_8x19.h>
#include <Ressources/CodePage437_8x8.h>

#include "index_html.h"

namespace {

constexpr int kVideoPin = 25;
constexpr unsigned long kFrameIntervalMs = 120;
constexpr unsigned long kNewsFrameIntervalMs = 260;
constexpr unsigned long kWeatherIntervalMs = 10UL * 60UL * 1000UL;
constexpr unsigned long kMarketsIntervalMs = 12UL * 60UL * 1000UL;
constexpr unsigned long kNewsIntervalMs = 15UL * 60UL * 1000UL;
constexpr unsigned long kFetchRetryBackoffMs = 90UL * 1000UL;
constexpr unsigned long kReconnectIntervalMs = 30UL * 1000UL;
constexpr unsigned long kWifiConnectTimeoutMs = 18000UL;
constexpr int kNewsLaneCount = 10;
constexpr int kMaxHeadlines = 30;
constexpr int kChartPointCount = 24;

constexpr char kPrefsNs[] = "dvd-display";
constexpr char kApSsid[] = "DVD-Display-Setup";
constexpr char kApPass[] = "composite25";
constexpr char kHostname[] = "dvd";
constexpr char kDefaultSsid[] = "";
constexpr char kDefaultPass[] = "";
constexpr char kWeatherLocationName[] = "Bucharest";
constexpr char kWeatherTimezoneParam[] = "Europe%2FBucharest";
constexpr float kWeatherLatitude = 44.4268f;
constexpr float kWeatherLongitude = 26.1025f;
constexpr bool kUseVoltageDivider = true;

CompositeColorDAC display;
WebServer server(80);
Preferences prefs;

enum class AppMode : uint8_t {
  Weather = 0,
  Markets = 1,
  News = 2,
  Showcase = 3
};

struct WeatherData {
  bool valid = false;
  bool isDay = true;
  int weatherCode = -1;
  int humidity = 0;
  int cloud = 0;
  int windDir = 0;
  float temp = 0.0f;
  float feels = 0.0f;
  float wind = 0.0f;
  float precip = 0.0f;
  float dayHigh[3] = {0.0f, 0.0f, 0.0f};
  float dayLow[3] = {0.0f, 0.0f, 0.0f};
  float hourlyTemp[12] = {0.0f};
  float hourlyRain[12] = {0.0f};
  int hourlyCount = 0;
  int dailyCount = 0;
  String condition;
  String sunrise[3];
  String sunset[3];
  unsigned long fetchedAt = 0;
};

struct AssetData {
  const char *ticker = "";
  const char *name = "";
  const char *coinRankingId = "";
  bool valid = false;
  float price = 0.0f;
  float change = 0.0f;
  float history[kChartPointCount] = {0.0f};
  int historyCount = 0;

  AssetData() = default;
  AssetData(const char *tickerIn, const char *nameIn, const char *idIn)
      : ticker(tickerIn), name(nameIn), coinRankingId(idIn) {}
};

struct MarketData {
  bool valid = false;
  bool assetsValid = false;
  bool sp500Valid = false;
  AssetData assets[3] = {
    {"BTC", "Bitcoin", "Qwsogvtv82FCd"},
    {"BCH", "Bitcoin Cash", "ZlZpzOJo43mIo"},
    {"DGB", "DigiByte", "q9yo3-QDbH-lM"},
  };
  float sp500 = 0.0f;
  float sp500History[kChartPointCount] = {0.0f};
  int sp500Count = 0;
  unsigned long fetchedAt = 0;
};

struct NewsData {
  bool valid = false;
  int count = 0;
  String sources[kMaxHeadlines];
  String headlines[kMaxHeadlines];
  String lanes[kNewsLaneCount];
  int offsets[kNewsLaneCount] = {0};
  int speeds[kNewsLaneCount] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
  unsigned long fetchedAt = 0;
};

struct AppState {
  String savedSsid;
  String savedPassword;
  AppMode mode = AppMode::Weather;
  bool staConnected = false;
  bool apActive = false;
  bool mdnsActive = false;
  bool forceWeather = true;
  bool forceMarkets = true;
  bool forceNews = true;
  bool screenDirty = true;
  unsigned long bootAt = 0;
  unsigned long lastRender = 0;
  unsigned long lastReconnectAttempt = 0;
  unsigned long lastWeatherAttempt = 0;
  unsigned long lastMarketsAttempt = 0;
  unsigned long lastNewsAttempt = 0;
  unsigned long frameCount = 0;
  String ip = "-";
  String notice = "Connect to the setup hotspot or use saved Wi-Fi credentials.";
  String lastError;
} app;

WeatherData weather;
MarketData markets;
NewsData newsData;
ModeComposite videoMode;

uint32_t rngSeed = 0;

uint32_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return display.RGB(r, g, b);
}

const char *modeName(AppMode mode) {
  switch (mode) {
    case AppMode::Weather: return "weather";
    case AppMode::Markets: return "markets";
    case AppMode::News: return "news";
    case AppMode::Showcase: return "showcase";
  }
  return "weather";
}

AppMode modeFromString(String value) {
  value.toLowerCase();
  if (value == "markets") return AppMode::Markets;
  if (value == "news") return AppMode::News;
  if (value == "showcase") return AppMode::Showcase;
  return AppMode::Weather;
}

String ageString(unsigned long fetchedAt) {
  if (!fetchedAt) return "never";
  unsigned long delta = millis() - fetchedAt;
  if (delta < 1000UL) return "now";
  if (delta < 60000UL) return String(delta / 1000UL) + "s ago";
  if (delta < 3600000UL) return String(delta / 60000UL) + "m ago";
  return String(delta / 3600000UL) + "h ago";
}

String uptimeString() {
  unsigned long seconds = millis() / 1000UL;
  unsigned long days = seconds / 86400UL;
  seconds %= 86400UL;
  unsigned long hours = seconds / 3600UL;
  seconds %= 3600UL;
  unsigned long minutes = seconds / 60UL;
  seconds %= 60UL;
  char buf[32];
  if (days > 0) {
    snprintf(buf, sizeof(buf), "%lud %02lu:%02lu:%02lu", days, hours, minutes, seconds);
  } else {
    snprintf(buf, sizeof(buf), "%02lu:%02lu:%02lu", hours, minutes, seconds);
  }
  return String(buf);
}

String formatFloat(float value, uint8_t decimals = 1) {
  char buf[32];
  dtostrf(value, 0, decimals, buf);
  String out(buf);
  out.trim();
  return out;
}

String formatUsd(float value) {
  if (value >= 1000.0f) {
    return "$" + formatFloat(value, 0);
  }
  if (value >= 1.0f) {
    return "$" + formatFloat(value, 2);
  }
  return "$" + formatFloat(value, 6);
}

String mdnsUrl() {
  return String("http://") + kHostname + ".local";
}

String commonTimePart(const String &iso) {
  int t = iso.indexOf('T');
  if (t >= 0 && t + 6 <= static_cast<int>(iso.length())) {
    return iso.substring(t + 1, t + 6);
  }
  return iso;
}

String sanitizeText(String text) {
  text.replace("&amp;", "&");
  text.replace("&quot;", "\"");
  text.replace("&#039;", "'");
  text.replace("&#8217;", "'");
  text.replace("&#8216;", "'");
  text.replace("&#8211;", "-");
  text.replace("&#8212;", "-");
  text.replace("&#8220;", "\"");
  text.replace("&#8221;", "\"");
  text.replace("&gt;", ">");
  text.replace("&lt;", "<");
  text.replace("&nbsp;", " ");
  text.replace("&#160;", " ");
  text.replace("&#8230;", "...");
  text.replace("\n", " ");
  text.replace("\r", " ");
  String ascii;
  ascii.reserve(text.length());
  for (size_t i = 0; i < text.length(); ++i) {
    unsigned char ch = static_cast<unsigned char>(text[i]);
    if (ch >= 32 && ch <= 126) {
      ascii += static_cast<char>(ch);
    } else {
      ascii += ' ';
    }
  }
  text = ascii;
  while (text.indexOf("  ") >= 0) {
    text.replace("  ", " ");
  }
  text.trim();
  return text;
}

String headlineText(String source, String title) {
  source = sanitizeText(source);
  title = sanitizeText(title);
  title.toUpperCase();
  title.replace("LIVE UPDATES:", "");
  title.replace("LIVE:", "");
  title.replace("BREAKING:", "");
  title.trim();
  if (title.length() > 96) {
    title = title.substring(0, 93) + "...";
  }
  String line = source + ": " + title;
  return sanitizeText(line);
}

ModeComposite makeCompactColorMode(const ModeComposite &base, int targetWidth) {
  targetWidth = max(320, targetWidth);
  targetWidth = min(base.hRes, targetWidth);
  targetWidth = (targetWidth + 3) & ~3;
  float f = float(targetWidth) / float(base.hRes);
  int hs = (int(base.hSync * f + 3) & ~3);
  int hb = (int((base.hSync + base.hBack - hs / f) * f + 3) & ~3);
  int hr = targetWidth;
  int hf = (int((base.pixelsPerLine() - (hs + hb + hr) / f) * f + 3) & ~3);
  unsigned long pixelClock = static_cast<unsigned long>(base.pixelClock * f);
  int burstStart = max(6, int(base.burstStart * f));
  int burstLength = max(16, int(base.burstLength * f));
  return ModeComposite(
    hf, hs, hb, hr,
    base.vFront, base.vPreEqHL, base.vSyncHL, base.vPostEqHL, base.vBack, base.vActive,
    base.vOPreRegHL, base.vOPostRegHL, base.vEPreRegHL, base.vEPostRegHL, base.vDiv,
    pixelClock, burstStart, burstLength, base.colorClock, base.phaseAlternating, base.aspect
  );
}

ModeComposite makeInterlacedPalColorMode(int vDiv) {
  const ModeComposite &colorBase = CompMode::MODEPALColor288Pmid;
  const ModeComposite &syncBase = CompMode::MODEPAL576I;
  constexpr int hTrim = 16;
  constexpr int vTrim = 12;
  return ModeComposite(
    colorBase.hFront + hTrim / 2, colorBase.hSync, colorBase.hBack + hTrim / 2, colorBase.hRes - hTrim,
    syncBase.vFront + 4, syncBase.vPreEqHL, syncBase.vSyncHL, syncBase.vPostEqHL, syncBase.vBack + (vTrim - 4), syncBase.vActive - vTrim,
    syncBase.vOPreRegHL, syncBase.vOPostRegHL, syncBase.vEPreRegHL, syncBase.vEPostRegHL,
    vDiv,
    colorBase.pixelClock, colorBase.burstStart, colorBase.burstLength, colorBase.colorClock, colorBase.phaseAlternating, colorBase.aspect
  );
}

const char *weatherDescription(int code) {
  switch (code) {
    case 0: return "Clear";
    case 1: return "Mostly clear";
    case 2: return "Partly cloudy";
    case 3: return "Overcast";
    case 45:
    case 48: return "Fog";
    case 51:
    case 53:
    case 55: return "Drizzle";
    case 56:
    case 57: return "Freezing drizzle";
    case 61:
    case 63:
    case 65: return "Rain";
    case 66:
    case 67: return "Freezing rain";
    case 71:
    case 73:
    case 75:
    case 77: return "Snow";
    case 80:
    case 81:
    case 82: return "Rain showers";
    case 85:
    case 86: return "Snow showers";
    case 95: return "Thunderstorm";
    case 96:
    case 99: return "Storm and hail";
    default: return "Weather";
  }
}

uint32_t mixColor(uint32_t a, uint32_t b, float t) {
  t = constrain(t, 0.0f, 1.0f);
  uint8_t ar = display.R(a);
  uint8_t ag = display.G(a);
  uint8_t ab = display.B(a);
  uint8_t br = display.R(b);
  uint8_t bg = display.G(b);
  uint8_t bb = display.B(b);
  return rgb(
    static_cast<uint8_t>(ar + (br - ar) * t),
    static_cast<uint8_t>(ag + (bg - ag) * t),
    static_cast<uint8_t>(ab + (bb - ab) * t)
  );
}

void drawGradient(int y0, int y1, uint32_t top, uint32_t bottom) {
  if (y1 <= y0) return;
  for (int y = y0; y < y1; ++y) {
    float t = float(y - y0) / float(y1 - y0 - 1);
    display.line(0, y, display.xres - 1, y, mixColor(top, bottom, t));
  }
}

void drawText(const Font &font, int x, int y, uint32_t fg, const String &text, uint32_t bg = 0) {
  display.setFont(const_cast<Font &>(font));
  display.setTextColor(fg, bg);
  display.setCursor(x, y);
  display.print(text.c_str());
}

int textWidth(const Font &font, const String &text, int scale = 1) {
  return static_cast<int>(text.length()) * font.charWidth * scale;
}

String fitText(const Font &font, const String &text, int maxWidth) {
  if (maxWidth <= 0) return "";
  if (textWidth(font, text) <= maxWidth) return text;
  int maxChars = maxWidth / font.charWidth;
  if (maxChars <= 0) return "";
  if (maxChars <= 3) return text.substring(0, maxChars);
  return text.substring(0, maxChars - 3) + "...";
}

void drawTextScaled(const Font &font, int x, int y, const String &text, int scale, uint32_t fg, bool transparent = true, uint32_t bg = 0) {
  if (scale <= 1) {
    drawText(font, x, y, fg, text, transparent ? 0 : bg);
    return;
  }
  int cursor = x;
  for (size_t idx = 0; idx < text.length(); ++idx) {
    char ch = text[idx];
    if (!font.valid(ch)) {
      cursor += font.charWidth * scale;
      continue;
    }
    const unsigned char *pix = &font.pixels[font.charWidth * font.charHeight * (ch - font.firstChar)];
    for (int py = 0; py < font.charHeight; ++py) {
      for (int px = 0; px < font.charWidth; ++px) {
        bool on = *(pix++) != 0;
        if (on) {
          display.fillRect(cursor + px * scale, y + py * scale, scale, scale, fg);
        } else if (!transparent) {
          display.fillRect(cursor + px * scale, y + py * scale, scale, scale, bg);
        }
      }
    }
    cursor += font.charWidth * scale;
  }
}

void drawPanel(int x, int y, int w, int h, uint32_t border, uint32_t fill) {
  display.fillRect(x, y, w, h, border);
  if (w > 4 && h > 4) {
    display.fillRect(x + 2, y + 2, w - 4, h - 4, fill);
  }
}

void drawSparkline(const float *values, int count, int x, int y, int w, int h, uint32_t color, uint32_t fillColor = 0) {
  if (count < 2) return;
  float minV = values[0];
  float maxV = values[0];
  for (int i = 1; i < count; ++i) {
    minV = min(minV, values[i]);
    maxV = max(maxV, values[i]);
  }
  if (fabs(maxV - minV) < 0.001f) {
    maxV += 1.0f;
    minV -= 1.0f;
  }
  int prevX = x;
  int prevY = y + h - 1 - int((values[0] - minV) * (h - 1) / (maxV - minV));
  for (int i = 1; i < count; ++i) {
    int px = x + (w - 1) * i / (count - 1);
    int py = y + h - 1 - int((values[i] - minV) * (h - 1) / (maxV - minV));
    display.line(prevX, prevY, px, py, color);
    if (fillColor != 0) {
      display.line(px, py, px, y + h - 1, fillColor);
    }
    prevX = px;
    prevY = py;
  }
}

void drawWindArrow(int cx, int cy, int angleDeg, int len, uint32_t color) {
  float angle = (angleDeg - 90) * DEG_TO_RAD;
  int x2 = cx + int(cosf(angle) * len);
  int y2 = cy + int(sinf(angle) * len);
  display.line(cx, cy, x2, y2, color);
  int hx1 = x2 + int(cosf(angle + 2.6f) * (len / 4));
  int hy1 = y2 + int(sinf(angle + 2.6f) * (len / 4));
  int hx2 = x2 + int(cosf(angle - 2.6f) * (len / 4));
  int hy2 = y2 + int(sinf(angle - 2.6f) * (len / 4));
  display.line(x2, y2, hx1, hy1, color);
  display.line(x2, y2, hx2, hy2, color);
}

void drawCloud(int x, int y, int scale, uint32_t color) {
  display.fillCircle(x, y, 10 * scale, color);
  display.fillCircle(x + 14 * scale, y - 4 * scale, 14 * scale, color);
  display.fillCircle(x + 30 * scale, y, 12 * scale, color);
  display.fillRect(x - 2 * scale, y, 36 * scale, 12 * scale, color);
}

void drawSun(int x, int y, int radius, uint32_t core, uint32_t rays) {
  for (int i = 0; i < 12; ++i) {
    float a = i * TWO_PI / 12.0f;
    int x1 = x + int(cosf(a) * (radius + 5));
    int y1 = y + int(sinf(a) * (radius + 5));
    int x2 = x + int(cosf(a) * (radius + 14));
    int y2 = y + int(sinf(a) * (radius + 14));
    display.line(x1, y1, x2, y2, rays);
  }
  display.fillCircle(x, y, radius, core);
}

void drawMoon(int x, int y, int radius, uint32_t outer, uint32_t bg) {
  display.fillCircle(x, y, radius, outer);
  display.fillCircle(x + radius / 3, y - radius / 4, radius, bg);
}

void drawRain(int x, int y, int drops, uint32_t color) {
  for (int i = 0; i < drops; ++i) {
    int dx = x + i * 12;
    display.line(dx, y, dx - 4, y + 10, color);
  }
}

void drawWeatherIcon(int code, bool isDay, int x, int y) {
  uint32_t sky = isDay ? rgb(28, 115, 195) : rgb(6, 16, 38);
  if (code == 0 || code == 1) {
    if (isDay) {
      drawSun(x, y, 18, rgb(250, 210, 64), rgb(255, 165, 0));
    } else {
      drawMoon(x, y, 18, rgb(220, 230, 255), sky);
    }
    return;
  }

  if (code == 2 || code == 3 || code == 45 || code == 48) {
    if (isDay) {
      drawSun(x - 18, y - 8, 12, rgb(248, 205, 68), rgb(255, 170, 0));
    } else {
      drawMoon(x - 18, y - 8, 12, rgb(220, 230, 255), sky);
    }
    drawCloud(x - 18, y, 1, rgb(190, 205, 220));
    drawCloud(x + 10, y + 4, 1, rgb(150, 165, 182));
    return;
  }

  if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
    drawCloud(x - 12, y - 2, 1, rgb(190, 205, 220));
    drawCloud(x + 12, y + 3, 1, rgb(150, 165, 182));
    drawRain(x - 8, y + 18, 4, rgb(80, 200, 255));
    return;
  }

  if ((code >= 71 && code <= 77) || code == 85 || code == 86) {
    drawCloud(x - 10, y - 2, 1, rgb(220, 230, 242));
    for (int i = 0; i < 5; ++i) {
      display.fillCircle(x - 14 + i * 10, y + 24 + ((i % 2) * 3), 2, rgb(255, 255, 255));
    }
    return;
  }

  if (code >= 95) {
    drawCloud(x - 8, y - 2, 1, rgb(175, 185, 198));
    display.line(x - 2, y + 12, x + 8, y + 18, rgb(255, 230, 60));
    display.line(x + 8, y + 18, x + 1, y + 24, rgb(255, 230, 60));
    display.line(x + 1, y + 24, x + 14, y + 30, rgb(255, 230, 60));
    return;
  }

  drawCloud(x, y, 1, rgb(180, 190, 205));
}

void savePrefs() {
  prefs.putString("ssid", app.savedSsid);
  prefs.putString("pass", app.savedPassword);
  prefs.putUChar("mode", static_cast<uint8_t>(app.mode));
}

void loadPrefs() {
  prefs.begin(kPrefsNs, false);
  app.savedSsid = prefs.getString("ssid", kDefaultSsid);
  app.savedPassword = prefs.getString("pass", kDefaultPass);
  app.mode = static_cast<AppMode>(prefs.getUChar("mode", static_cast<uint8_t>(AppMode::Weather)));
}

bool startStation() {
  if (app.savedSsid.isEmpty()) {
    return false;
  }

  Serial.println("Connecting to saved Wi-Fi...");
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setHostname(kHostname);
  WiFi.begin(app.savedSsid.c_str(), app.savedPassword.c_str());

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < kWifiConnectTimeoutMs) {
    delay(250);
    Serial.print('.');
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    app.staConnected = true;
    app.apActive = false;
    app.ip = WiFi.localIP().toString();
    configTime(0, 0, "pool.ntp.org", "time.cloudflare.com", "time.google.com");
    app.notice = "Connected on Wi-Fi at " + app.ip + " / " + mdnsUrl();
    app.screenDirty = true;
    Serial.printf("Wi-Fi connected: %s\n", app.ip.c_str());
    return true;
  }

  app.staConnected = false;
  if (app.mdnsActive) {
    MDNS.end();
    app.mdnsActive = false;
  }
  app.notice = "Station connect failed. AP fallback active.";
  WiFi.disconnect(true, true);
  delay(200);
  return false;
}

bool ensureMdns() {
  if (WiFi.status() != WL_CONNECTED) {
    if (app.mdnsActive) {
      MDNS.end();
      app.mdnsActive = false;
    }
    return false;
  }

  if (app.mdnsActive) {
    return true;
  }

  if (!MDNS.begin(kHostname)) {
    Serial.println("mDNS start failed.");
    return false;
  }

  MDNS.addService("http", "tcp", 80);
  app.mdnsActive = true;
  Serial.printf("mDNS active: %s\n", mdnsUrl().c_str());
  return true;
}

void startAccessPoint() {
  if (app.mdnsActive) {
    MDNS.end();
    app.mdnsActive = false;
  }
  WiFi.mode(app.staConnected ? WIFI_AP_STA : WIFI_AP);
  WiFi.softAP(kApSsid, kApPass);
  app.apActive = true;
  if (!app.staConnected) {
    app.ip = WiFi.softAPIP().toString();
  }
  app.screenDirty = true;
  Serial.printf("AP active: %s\n", WiFi.softAPIP().toString().c_str());
}

void ensureWifi() {
  if (!startStation()) {
    startAccessPoint();
  }
}

bool httpGetText(const String &url, String &out);

bool httpGetJson(const String &url, JsonDocument &doc) {
  String payload;
  if (!httpGetText(url, payload)) {
    return false;
  }
  DeserializationError err = deserializeJson(doc, payload);
  if (err) {
    app.lastError = String("JSON parse failed: ") + err.c_str();
    return false;
  }
  return true;
}

bool httpGetText(const String &url, String &out) {
  if (WiFi.status() != WL_CONNECTED) {
    app.lastError = "No Wi-Fi";
    return false;
  }

  HTTPClient http;
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  http.setConnectTimeout(15000);
  http.setTimeout(15000);
  http.useHTTP10(true);

  const bool isHttps = url.startsWith("https://");
  bool begun = false;
  if (isHttps) {
    WiFiClientSecure client;
    client.setInsecure();
    client.setHandshakeTimeout(20);
    client.setTimeout(20);
    begun = http.begin(client, url);
    if (!begun) {
      app.lastError = "HTTPS begin failed";
      return false;
    }
    http.addHeader("Accept-Encoding", "identity");
    http.addHeader("Connection", "close");
    http.addHeader("User-Agent", "dvd-esp-display/1.1");
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
      app.lastError = "HTTP " + String(code) + " " + HTTPClient::errorToString(code);
      http.end();
      return false;
    }
    out = http.getString();
    http.end();
    return true;
  }

  WiFiClient client;
  begun = http.begin(client, url);
  if (!begun) {
    app.lastError = "HTTP begin failed";
    return false;
  }
  http.addHeader("Accept-Encoding", "identity");
  http.addHeader("Connection", "close");
  http.addHeader("User-Agent", "dvd-esp-display/1.1");
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    app.lastError = "HTTP " + String(code) + " " + HTTPClient::errorToString(code);
    http.end();
    return false;
  }
  out = http.getString();
  http.end();
  return true;
}

bool fetchWeather() {
  DynamicJsonDocument doc(16384);
  const String url =
    "http://api.open-meteo.com/v1/forecast"
    "?latitude=" + String(kWeatherLatitude, 4) +
    "&longitude=" + String(kWeatherLongitude, 4) +
    "&current=temperature_2m,relative_humidity_2m,apparent_temperature,precipitation,cloud_cover,wind_speed_10m,wind_direction_10m,weather_code,is_day"
    "&hourly=temperature_2m,precipitation_probability"
    "&daily=temperature_2m_max,temperature_2m_min,sunrise,sunset"
    "&forecast_days=3&timezone=" + String(kWeatherTimezoneParam);

  if (!httpGetJson(url, doc)) {
    Serial.printf("Weather fetch failed: %s\n", app.lastError.c_str());
    return false;
  }

  JsonObject current = doc["current"];
  JsonObject hourly = doc["hourly"];
  JsonObject daily = doc["daily"];

  weather.valid = true;
  weather.temp = current["temperature_2m"] | 0.0f;
  weather.humidity = current["relative_humidity_2m"] | 0;
  weather.feels = current["apparent_temperature"] | 0.0f;
  weather.precip = current["precipitation"] | 0.0f;
  weather.cloud = current["cloud_cover"] | 0;
  weather.wind = current["wind_speed_10m"] | 0.0f;
  weather.windDir = current["wind_direction_10m"] | 0;
  weather.weatherCode = current["weather_code"] | -1;
  weather.isDay = (current["is_day"] | 1) == 1;
  weather.condition = weatherDescription(weather.weatherCode);

  String currentTime = current["time"] | "";
  JsonArray hourlyTimes = hourly["time"].as<JsonArray>();
  JsonArray hourlyTemps = hourly["temperature_2m"].as<JsonArray>();
  JsonArray hourlyRain = hourly["precipitation_probability"].as<JsonArray>();
  weather.hourlyCount = 0;
  int startIndex = 0;
  for (JsonVariant t : hourlyTimes) {
    String timeValue = t.as<String>();
    if (timeValue >= currentTime) {
      break;
    }
    ++startIndex;
  }
  for (int i = startIndex; i < static_cast<int>(hourlyTemps.size()) && weather.hourlyCount < 12; ++i) {
    weather.hourlyTemp[weather.hourlyCount] = hourlyTemps[i] | 0.0f;
    weather.hourlyRain[weather.hourlyCount] = hourlyRain[i] | 0.0f;
    ++weather.hourlyCount;
  }

  JsonArray maxTemps = daily["temperature_2m_max"].as<JsonArray>();
  JsonArray minTemps = daily["temperature_2m_min"].as<JsonArray>();
  JsonArray sunrises = daily["sunrise"].as<JsonArray>();
  JsonArray sunsets = daily["sunset"].as<JsonArray>();
  weather.dailyCount = min(3, static_cast<int>(maxTemps.size()));
  for (int i = 0; i < weather.dailyCount; ++i) {
    weather.dayHigh[i] = maxTemps[i] | 0.0f;
    weather.dayLow[i] = minTemps[i] | 0.0f;
    weather.sunrise[i] = commonTimePart(sunrises[i].as<String>());
    weather.sunset[i] = commonTimePart(sunsets[i].as<String>());
  }

  weather.fetchedAt = millis();
  app.lastError = "";
  app.screenDirty = true;
  Serial.println("Weather updated.");
  return true;
}

bool fetchCoinRankingAsset(AssetData &asset) {
  DynamicJsonDocument doc(16384);
  String url = "http://api.coinranking.com/v2/coin/" + String(asset.coinRankingId);
  if (!httpGetJson(url, doc)) {
    Serial.printf("Coin fetch failed for %s: %s\n", asset.ticker, app.lastError.c_str());
    return false;
  }

  JsonObject coin = doc["data"]["coin"];
  if (coin.isNull()) {
    return false;
  }

  AssetData fresh = asset;
  fresh.price = String((const char *)(coin["price"] | "0")).toFloat();
  fresh.change = String((const char *)(coin["change"] | "0")).toFloat();
  fresh.historyCount = 0;

  JsonArray sparkline = coin["sparkline"].as<JsonArray>();
  int sparkSize = static_cast<int>(sparkline.size());
  int step = max(1, sparkSize / kChartPointCount);
  for (int i = 0; i < sparkSize && fresh.historyCount < kChartPointCount; i += step) {
    fresh.history[fresh.historyCount++] = String((const char *)(sparkline[i] | "0")).toFloat();
  }

  if (fresh.historyCount < 2 || fresh.price <= 0.0f) {
    return false;
  }

  fresh.valid = true;
  asset = fresh;
  app.lastError = "";
  return true;
}

bool fetchSp500FromYahoo() {
  DynamicJsonDocument doc(24576);
  if (!httpGetJson("http://query1.finance.yahoo.com/v8/finance/chart/%5EGSPC?interval=1d&range=1mo", doc)) {
    return false;
  }

  JsonObject result = doc["chart"]["result"][0];
  if (result.isNull()) {
    return false;
  }

  JsonArray closes = result["indicators"]["quote"][0]["close"].as<JsonArray>();
  if (closes.isNull()) {
    return false;
  }

  float values[kChartPointCount] = {0.0f};
  int count = 0;
  int total = static_cast<int>(closes.size());
  int start = max(0, total - kChartPointCount);
  for (int i = start; i < total; ++i) {
    if (closes[i].isNull()) {
      continue;
    }
    values[count++] = closes[i] | 0.0f;
  }

  if (count < 2) {
    return false;
  }

  markets.sp500Count = count;
  for (int i = 0; i < count; ++i) {
    markets.sp500History[i] = values[i];
  }
  markets.sp500 = values[count - 1];
  app.lastError = "";
  return true;
}

bool fetchSp500() {
  String csv;
  if (!httpGetText("https://fred.stlouisfed.org/graph/fredgraph.csv?id=SP500", csv)) {
    Serial.printf("S&P FRED fetch failed: %s\n", app.lastError.c_str());
    return fetchSp500FromYahoo();
  }

  float values[kChartPointCount] = {0.0f};
  int count = 0;
  int lineStart = 0;
  while (lineStart >= 0 && lineStart < static_cast<int>(csv.length())) {
    int lineEnd = csv.indexOf('\n', lineStart);
    if (lineEnd < 0) lineEnd = csv.length();
    String line = csv.substring(lineStart, lineEnd);
    int comma = line.indexOf(',');
    if (comma > 0) {
      String value = line.substring(comma + 1);
      value.trim();
      if (value.length() > 0 && value != ".") {
        if (count < kChartPointCount) {
          values[count++] = value.toFloat();
        } else {
          memmove(values, values + 1, sizeof(float) * (kChartPointCount - 1));
          values[kChartPointCount - 1] = value.toFloat();
        }
      }
    }
    if (lineEnd >= static_cast<int>(csv.length())) break;
    lineStart = lineEnd + 1;
  }

  if (count == 0) {
    return false;
  }

  markets.sp500Count = count;
  for (int i = 0; i < count; ++i) {
    markets.sp500History[i] = values[i];
  }
  markets.sp500 = values[count - 1];
  app.lastError = "";
  return true;
}

bool fetchMarkets() {
  bool assetsOk = true;
  for (int i = 0; i < 3; ++i) {
    bool ok = fetchCoinRankingAsset(markets.assets[i]);
    if (ok) {
      markets.assets[i].valid = true;
    }
    assetsOk = assetsOk && markets.assets[i].valid;
    delay(120);
  }

  bool spOk = fetchSp500();
  if (spOk) {
    markets.sp500Valid = true;
  }
  markets.assetsValid = assetsOk;
  markets.valid = assetsOk || markets.sp500Valid;
  markets.fetchedAt = millis();
  if (markets.valid) app.screenDirty = true;
  Serial.println("Markets updated.");
  return markets.valid;
}

void addHeadline(NewsData &target, const String &source, const String &headline) {
  if (target.count >= kMaxHeadlines) return;
  if (headline.length() < 18) return;
  for (int i = 0; i < target.count; ++i) {
    if (target.headlines[i] == headline) return;
  }
  target.sources[target.count] = source;
  target.headlines[target.count] = headline;
  ++target.count;
}

void parseTitles(const String &sourceName, const String &xml, int skipTitles, NewsData &target) {
  int cursor = 0;
  int seen = 0;
  while (cursor >= 0 && cursor < static_cast<int>(xml.length()) && target.count < kMaxHeadlines) {
    int start = xml.indexOf("<title>", cursor);
    if (start < 0) break;
    int end = xml.indexOf("</title>", start);
    if (end < 0) break;
    String title = sanitizeText(xml.substring(start + 7, end));
    cursor = end + 8;
    if (seen++ < skipTitles) continue;
    addHeadline(target, sourceName, title);
  }
}

void rebuildNewsLanes() {
  for (int lane = 0; lane < kNewsLaneCount; ++lane) {
    String stream = "  ";
    int added = 0;
    for (int idx = lane; idx < newsData.count; idx += kNewsLaneCount) {
      stream += newsData.headlines[idx] + "   ";
      if (++added >= 2) {
        break;
      }
    }
    if (stream.length() < 12) {
      stream += "WORLD: WAITING FOR HEADLINES   ";
    }
    newsData.lanes[lane] = sanitizeText(stream);
    newsData.offsets[lane] = display.xres + (lane * 11);
  }
}

bool fetchNews() {
  struct Feed {
    const char *source;
    const char *encodedUrl;
  };

  const Feed feeds[] = {
    {"BBC", "https%3A%2F%2Ffeeds.bbci.co.uk%2Fnews%2Fworld%2Frss.xml"},
    {"NYT", "https%3A%2F%2Frss.nytimes.com%2Fservices%2Fxml%2Frss%2Fnyt%2FWorld.xml"},
    {"GUARD", "https%3A%2F%2Fwww.theguardian.com%2Fworld%2Frss"},
    {"NPR", "https%3A%2F%2Ffeeds.npr.org%2F1004%2Frss.xml"},
  };

  NewsData fresh;
  for (const auto &feed : feeds) {
    DynamicJsonDocument doc(32768);
    String url = "http://api.rss2json.com/v1/api.json?rss_url=" + String(feed.encodedUrl);
    if (!httpGetJson(url, doc)) {
      Serial.printf("News feed failed (%s): %s\n", feed.source, app.lastError.c_str());
      continue;
    }
    JsonArray items = doc["items"].as<JsonArray>();
    int added = 0;
    for (JsonObject item : items) {
      if (added >= 5 || fresh.count >= kMaxHeadlines) {
        break;
      }
      String title = headlineText(feed.source, item["title"] | "");
      addHeadline(fresh, feed.source, title);
      ++added;
    }
    delay(120);
  }

  if (fresh.count == 0) {
    return false;
  }

  newsData = fresh;
  newsData.valid = true;
  rebuildNewsLanes();
  newsData.fetchedAt = millis();
  app.lastError = "";
  app.screenDirty = true;
  Serial.printf("News updated with %d headlines.\n", newsData.count);
  return true;
}

void refreshDataForMode(AppMode mode) {
  app.screenDirty = true;
  switch (mode) {
    case AppMode::Weather:
      if (!weather.valid) app.forceWeather = true;
      break;
    case AppMode::Markets:
      if (!markets.valid) app.forceMarkets = true;
      break;
    case AppMode::News:
      if (!newsData.valid) app.forceNews = true;
      break;
    case AppMode::Showcase:
      if (!weather.valid) app.forceWeather = true;
      if (!markets.valid) app.forceMarkets = true;
      if (!newsData.valid) app.forceNews = true;
      break;
  }
}

void refreshEverything() {
  app.screenDirty = true;
  app.forceWeather = true;
  app.forceMarkets = true;
  app.forceNews = true;
}

void maybeFetchData() {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  unsigned long now = millis();

  bool dueWeather = app.forceWeather ||
                    (weather.valid ? (now - weather.fetchedAt > kWeatherIntervalMs)
                                   : (now - app.lastWeatherAttempt > kFetchRetryBackoffMs));
  if (dueWeather) {
    app.forceWeather = false;
    app.lastWeatherAttempt = now;
    fetchWeather();
  }

  bool dueMarkets = app.forceMarkets ||
                    (markets.valid ? (now - markets.fetchedAt > kMarketsIntervalMs)
                                   : (now - app.lastMarketsAttempt > kFetchRetryBackoffMs));
  if (dueMarkets) {
    app.forceMarkets = false;
    app.lastMarketsAttempt = now;
    fetchMarkets();
  }

  bool dueNews = app.forceNews ||
                 (newsData.valid ? (now - newsData.fetchedAt > kNewsIntervalMs)
                                 : (now - app.lastNewsAttempt > kFetchRetryBackoffMs));
  if (dueNews) {
    app.forceNews = false;
    app.lastNewsAttempt = now;
    fetchNews();
  }
}

void maybeReconnect() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!app.staConnected) {
      app.screenDirty = true;
    }
    app.staConnected = true;
    app.ip = WiFi.localIP().toString();
    ensureMdns();
    return;
  }

  if (app.staConnected) {
    app.screenDirty = true;
  }
  app.staConnected = false;
  if (app.mdnsActive) {
    MDNS.end();
    app.mdnsActive = false;
  }
  if (app.savedSsid.isEmpty()) {
    if (!app.apActive) {
      startAccessPoint();
    }
    return;
  }

  if (millis() - app.lastReconnectAttempt > kReconnectIntervalMs) {
    app.lastReconnectAttempt = millis();
    if (startStation()) {
      return;
    }
    if (!app.apActive) {
      startAccessPoint();
    }
  }
}

void drawFooterBar(uint32_t bg, uint32_t fg, const String &left, const String &right) {
  int y = display.yres - 14;
  String rightText = fitText(CodePage437_8x8, right, display.xres / 2 - 10);
  int rightW = textWidth(CodePage437_8x8, rightText);
  int leftMax = max(32, display.xres - rightW - 22);
  String leftText = fitText(CodePage437_8x8, left, leftMax);
  display.fillRect(0, y, display.xres, 14, bg);
  drawText(CodePage437_8x8, 6, y + 3, fg, leftText, bg);
  drawText(CodePage437_8x8, display.xres - rightW - 6, y + 3, fg, rightText, bg);
}

void renderWeather() {
  const uint32_t bg = rgb(7, 10, 16);
  const uint32_t top = weather.isDay ? rgb(24, 52, 96) : rgb(16, 24, 46);
  const uint32_t border = rgb(124, 136, 154);
  const uint32_t panel = rgb(14, 18, 28);
  const uint32_t accent = rgb(255, 214, 102);
  const uint32_t text = rgb(232, 236, 242);
  const uint32_t soft = rgb(150, 174, 194);

  display.fillRect(0, 0, display.xres, display.yres, bg);
  drawGradient(0, 28, top, bg);
  String header = String(kWeatherLocationName) + " / WEATHER";
  header.toUpperCase();
  drawText(CodePage437_8x8, 12, 8, accent, header);

  const int margin = 12;
  const int gap = 8;
  const int fullW = display.xres - margin * 2;
  const int heroY = 24;
  const int heroH = 88;
  const int heroW = 170;
  const int sideX = margin + heroW + gap;
  const int sideW = display.xres - margin - sideX;

  drawPanel(margin, heroY, heroW, heroH, border, panel);
  drawText(CodePage437_8x8, margin + 10, heroY + 10, soft, "Weather station");
  drawTextScaled(CodePage437_8x19, margin + 10, heroY + 24, formatFloat(weather.temp, 1) + "C", 2, text);
  drawText(CodePage437_8x8, margin + 10, heroY + 68, accent, fitText(CodePage437_8x8, sanitizeText(weather.condition), heroW - 20));

  drawPanel(sideX, heroY, sideW, heroH, border, panel);
  drawText(CodePage437_8x8, sideX + 10, heroY + 10, accent, "Feels " + formatFloat(weather.feels, 1) + "C");
  drawText(CodePage437_8x8, sideX + 10, heroY + 28, text, "Wind " + formatFloat(weather.wind, 1) + " km/h");
  drawText(CodePage437_8x8, sideX + 10, heroY + 44, text, "Humidity " + String(weather.humidity) + "%");
  drawText(CodePage437_8x8, sideX + 10, heroY + 60, text, "Rain " + formatFloat(weather.precip, 1) + " mm");
  drawText(CodePage437_8x8, sideX + 10, heroY + 76, soft, "Cloud " + String(weather.cloud) + "%");
  drawWeatherIcon(weather.weatherCode, weather.isDay, sideX + sideW - 40, heroY + 42);

  const int rowY = 120;
  const int rowH = 46;
  const int boxW = (fullW - gap * 2) / 3;

  drawPanel(margin, rowY, boxW, rowH, border, panel);
  drawText(CodePage437_8x8, margin + 8, rowY + 8, accent, "WIND");
  drawText(CodePage437_8x8, margin + 8, rowY + 22, text, fitText(CodePage437_8x8, formatFloat(weather.wind, 1) + " km/h", boxW - 24));
  drawText(CodePage437_8x8, margin + 8, rowY + 34, soft, "Dir " + String(weather.windDir));

  int sunX = margin + boxW + gap;
  drawPanel(sunX, rowY, boxW, rowH, border, panel);
  drawText(CodePage437_8x8, sunX + 8, rowY + 8, accent, "SUN");
  drawText(CodePage437_8x8, sunX + 8, rowY + 22, text, fitText(CodePage437_8x8, "Rise " + weather.sunrise[0], boxW - 16));
  drawText(CodePage437_8x8, sunX + 8, rowY + 34, soft, fitText(CodePage437_8x8, "Set  " + weather.sunset[0], boxW - 16));

  int nextX = sunX + boxW + gap;
  int nextW = display.xres - margin - nextX;
  drawPanel(nextX, rowY, nextW, rowH, border, panel);
  drawText(CodePage437_8x8, nextX + 8, rowY + 8, accent, "3-DAY");
  if (weather.dailyCount > 0) {
    drawText(CodePage437_8x8, nextX + 8, rowY + 22, text,
             fitText(CodePage437_8x8, "Today " + formatFloat(weather.dayHigh[0], 0) + "/" + formatFloat(weather.dayLow[0], 0) + "C", nextW - 16));
  }
  if (weather.dailyCount > 1) {
    drawText(CodePage437_8x8, nextX + 8, rowY + 34, soft,
             fitText(CodePage437_8x8, "Tomorrow " + formatFloat(weather.dayHigh[1], 0) + "/" + formatFloat(weather.dayLow[1], 0) + "C", nextW - 16));
  }

  drawFooterBar(rgb(10, 12, 18), soft, "WEATHER " + ageString(weather.fetchedAt),
                app.staConnected ? String(kHostname) + ".local" : String("AP"));
}

void renderMarkets() {
  const uint32_t bg = rgb(8, 8, 10);
  const uint32_t border = rgb(118, 112, 74);
  const uint32_t panel = rgb(14, 14, 18);
  const uint32_t label = rgb(255, 194, 88);
  const uint32_t soft = rgb(166, 172, 182);

  display.fillRect(0, 0, display.xres, display.yres, bg);
  drawText(CodePage437_8x8, 10, 8, label, "MARKETS / USD / BTC BCH DGB");

  const int margin = 10;
  const int gap = 8;
  const int fullW = display.xres - margin * 2;
  const int topY = 18;
  const int topH = 72;
  const int boxW = (fullW - gap * 2) / 3;

  for (int i = 0; i < 3; ++i) {
    int x = margin + i * (boxW + gap);
    int w = i == 2 ? display.xres - x - margin : boxW;
    drawPanel(x, topY, w, topH, border, panel);
    const AssetData &asset = markets.assets[i];
    uint32_t accent = asset.change >= 0.0f ? rgb(96, 212, 148) : rgb(255, 120, 108);
    drawText(CodePage437_8x14, x + 10, topY + 8, label, asset.ticker);
    if (asset.valid) {
      drawTextScaled(CodePage437_8x16, x + 10, topY + 26, fitText(CodePage437_8x16, formatUsd(asset.price), w - 20), 1, rgb(242, 244, 246));
      String ch = (asset.change >= 0.0f ? "+" : "") + formatFloat(asset.change, 2) + "%";
      drawText(CodePage437_8x8, x + 10, topY + 48, accent, ch);
      if (asset.historyCount > 1) {
        drawSparkline(asset.history, asset.historyCount, x + 8, topY + 56, w - 16, 10, accent);
      }
    } else {
      drawText(CodePage437_8x8, x + 10, topY + 30, soft, "NO FEED");
      drawText(CodePage437_8x8, x + 10, topY + 44, soft, "Waiting...");
    }
  }

  const int bottomY = 98;
  const int bottomH = 68;
  drawPanel(margin, bottomY, fullW, bottomH, border, panel);
  drawText(CodePage437_8x8, margin + 10, bottomY + 8, label, "S&P 500");
  if (markets.sp500Valid && markets.sp500Count > 1) {
    drawTextScaled(CodePage437_8x16, margin + 10, bottomY + 22, fitText(CodePage437_8x16, formatFloat(markets.sp500, 2), 130), 1, rgb(242, 244, 246));
    drawText(CodePage437_8x8, margin + 10, bottomY + 44, soft, "Large-cap proxy");
    drawSparkline(markets.sp500History, markets.sp500Count, margin + 136, bottomY + 16, fullW - 148, bottomH - 24, rgb(91, 192, 235));
  } else {
    drawText(CodePage437_8x14, margin + 10, bottomY + 22, soft, "FEED OFFLINE");
    drawText(CodePage437_8x8, margin + 10, bottomY + 42, soft, "Crypto cards are live.");
    drawText(CodePage437_8x8, margin + 10, bottomY + 54, soft, "S&P retry on next refresh.");
  }

  drawFooterBar(rgb(10, 10, 12), soft, "MARKETS " + ageString(markets.fetchedAt),
                app.staConnected ? String(kHostname) + ".local" : String("offline"));
}

void renderNews() {
  const uint32_t bg = rgb(4, 4, 6);
  const uint32_t line = rgb(34, 36, 40);
  const uint32_t amber = rgb(255, 204, 92);
  const uint32_t white = rgb(228, 232, 236);

  display.fillRect(0, 0, display.xres, display.yres, bg);
  drawText(CodePage437_8x8, 8, 4, amber, "WORLDWIRE");

  const int headerH = 12;
  const int footerH = 14;
  const int laneHeight = (display.yres - headerH - footerH) / kNewsLaneCount;
  for (int lane = 0; lane < kNewsLaneCount; ++lane) {
    int y = headerH + lane * laneHeight;
    display.fillRect(0, y, display.xres, laneHeight, lane % 2 == 0 ? rgb(8, 8, 10) : rgb(12, 12, 14));
    display.line(0, y, display.xres - 1, y, line);

    String &stream = newsData.lanes[lane];
    if (stream.isEmpty()) {
      stream = "WORLD: WAITING FOR HEADLINES   ";
    }
    int fullWidth = textWidth(CodePage437_8x8, stream);
    int x = newsData.offsets[lane];
    uint32_t laneColor = lane % 3 == 0 ? amber : white;
    drawText(CodePage437_8x8, x, y + 4, laneColor, stream);
    drawText(CodePage437_8x8, x + fullWidth + 32, y + 4, laneColor, stream);
    newsData.offsets[lane] -= newsData.speeds[lane];
    if (newsData.offsets[lane] < -fullWidth - 32) {
      newsData.offsets[lane] = display.xres;
    }
  }

  drawFooterBar(rgb(6, 6, 8), white, "NEWS " + ageString(newsData.fetchedAt),
                String(newsData.count) + " lines");
}

void renderShowcase() {
  display.fillRect(0, 0, display.xres, display.yres, rgb(8, 9, 16));
  drawGradient(0, 44, rgb(18, 26, 48), rgb(8, 9, 16));
  drawTextScaled(CodePage437_8x16, 14, 16, "DVD AV DISPLAY", 2, rgb(255, 214, 102));
  drawText(CodePage437_8x8, 16, 56, rgb(196, 214, 255), fitText(CodePage437_8x8, "Portable DVD player reborn as an ESP32 composite dashboard", display.xres - 32));

  const int margin = 12;
  const int gap = 8;
  const int fullW = display.xres - margin * 2;
  const int leftW = (fullW - gap) / 2;
  const int rightW = fullW - leftW - gap;
  const int topY = 72;
  const int cardH = 84;

  drawPanel(margin, topY, leftW, cardH, rgb(91, 192, 235), rgb(12, 18, 34));
  drawText(CodePage437_8x14, margin + 12, topY + 10, rgb(255, 214, 102), "Signal path");
  drawText(CodePage437_8x8, margin + 12, topY + 28, rgb(235, 244, 248), fitText(CodePage437_8x8, "Example build: Toshiba SD-P1707SE", leftW - 24));
  drawText(CodePage437_8x8, margin + 12, topY + 40, rgb(235, 244, 248), fitText(CodePage437_8x8, "12V into original player board", leftW - 24));
  drawText(CodePage437_8x8, margin + 12, topY + 52, rgb(235, 244, 248), fitText(CodePage437_8x8, "ESP32 on 5V buck rail", leftW - 24));
  drawText(CodePage437_8x8, margin + 12, topY + 64, rgb(235, 244, 248), fitText(CodePage437_8x8, "GPIO25 -> AV IN composite", leftW - 24));

  int rightX = margin + leftW + gap;
  drawPanel(rightX, topY, rightW, cardH, rgb(96, 212, 148), rgb(12, 18, 34));
  drawText(CodePage437_8x14, rightX + 12, topY + 10, rgb(96, 212, 148), "Installed modes");
  drawText(CodePage437_8x8, rightX + 12, topY + 28, rgb(235, 244, 248), fitText(CodePage437_8x8, "1. Configurable weather mode", rightW - 24));
  drawText(CodePage437_8x8, rightX + 12, topY + 40, rgb(235, 244, 248), fitText(CodePage437_8x8, "2. Crypto + S&P terminal", rightW - 24));
  drawText(CodePage437_8x8, rightX + 12, topY + 52, rgb(235, 244, 248), fitText(CodePage437_8x8, "3. 10-line global ticker", rightW - 24));
  drawText(CodePage437_8x8, rightX + 12, topY + 64, rgb(235, 244, 248), fitText(CodePage437_8x8, "4. Spec sheet showcase", rightW - 24));

  drawPanel(margin, 164, fullW, 18, rgb(255, 255, 255), rgb(18, 18, 24));
  drawText(CodePage437_8x8, margin + 8, 170, rgb(255, 220, 120),
           fitText(CodePage437_8x8, "Web UI remote / composite color on GPIO25 / shared ground / live data", fullW - 16));

  int sweep = (millis() / 6) % display.xres;
  display.line(sweep, 0, sweep - 60, display.yres, rgb(30, 66, 120));

  drawFooterBar(rgb(6, 8, 14), rgb(210, 220, 235),
                "Showcase / build stats",
                String("heap ") + ESP.getFreeHeap() / 1024 + " KB");
}

void renderOffline() {
  drawGradient(0, display.yres, rgb(20, 12, 18), rgb(6, 4, 10));
  int margin = max(18, display.xres / 12);
  int panelY = 34;
  int panelW = display.xres - margin * 2;
  int panelH = 118;
  drawPanel(margin, panelY, panelW, panelH, rgb(255, 89, 94), rgb(16, 10, 14));
  drawTextScaled(CodePage437_8x16, margin + 18, panelY + 16, "NO NETWORK", 2, rgb(255, 240, 240));
  drawText(CodePage437_8x8, margin + 18, panelY + 58, rgb(255, 186, 186), fitText(CodePage437_8x8, app.notice, panelW - 36));
  drawText(CodePage437_8x8, margin + 18, panelY + 74, rgb(226, 226, 226), fitText(CodePage437_8x8, "Connect to AP: " + String(kApSsid), panelW - 36));
  drawText(CodePage437_8x8, margin + 18, panelY + 90, rgb(226, 226, 226), fitText(CodePage437_8x8, "Password: " + String(kApPass), panelW - 36));
  drawText(CodePage437_8x8, margin + 18, panelY + 106, rgb(226, 226, 226), fitText(CodePage437_8x8, "Open: http://" + WiFi.softAPIP().toString(), panelW - 36));
  drawFooterBar(rgb(8, 4, 10), rgb(255, 190, 190), "Waiting for Wi-Fi", "GPIO25 composite live");
}

void renderFrame() {
  if (!app.staConnected && !app.apActive) {
    renderOffline();
  } else {
    switch (app.mode) {
      case AppMode::Weather: renderWeather(); break;
      case AppMode::Markets: renderMarkets(); break;
      case AppMode::News: renderNews(); break;
      case AppMode::Showcase: renderShowcase(); break;
    }
  }
  if (app.mode != AppMode::News) {
    app.screenDirty = false;
  }
  app.frameCount++;
}

String currentMessage() {
  switch (app.mode) {
    case AppMode::Weather:
      return weather.valid ? ("Weather age: " + ageString(weather.fetchedAt))
                           : (app.lastError.isEmpty() ? "Loading weather data." : "Weather feed: " + app.lastError);
    case AppMode::Markets:
      return markets.valid ? ("Markets age: " + ageString(markets.fetchedAt))
                           : (app.lastError.isEmpty() ? "Loading crypto and S&P data." : "Markets feed: " + app.lastError);
    case AppMode::News:
      return newsData.valid ? ("Headline count: " + String(newsData.count))
                            : (app.lastError.isEmpty() ? "Loading world headlines." : "News feed: " + app.lastError);
    case AppMode::Showcase:
      return "Project card on screen.";
  }
  return "Ready";
}

void sendJsonResponse(const JsonDocument &doc) {
  String payload;
  serializeJson(doc, payload);
  server.send(200, "application/json", payload);
}

void handleState() {
  DynamicJsonDocument doc(2048);
  doc["mode"] = modeName(app.mode);
  doc["online"] = WiFi.status() == WL_CONNECTED;
  doc["wifi"] = app.staConnected ? "STA connected" : (app.apActive ? "Setup hotspot active" : "offline");
  doc["ip"] = app.staConnected ? WiFi.localIP().toString() : (app.apActive ? WiFi.softAPIP().toString() : "-");
  doc["mdns"] = app.mdnsActive ? (String(kHostname) + ".local") : "-";
  doc["lan_url"] = app.mdnsActive ? mdnsUrl() : (app.staConnected ? String("http://") + WiFi.localIP().toString() : String("http://") + WiFi.softAPIP().toString());
  doc["rssi"] = app.staConnected ? String(WiFi.RSSI()) + " dBm" : "-";
  doc["heap"] = String(ESP.getFreeHeap() / 1024) + " KB";
  doc["uptime"] = uptimeString();
  doc["frames"] = app.frameCount;
  doc["weather_age"] = ageString(weather.fetchedAt);
  doc["markets_age"] = ageString(markets.fetchedAt);
  doc["news_age"] = ageString(newsData.fetchedAt);
  doc["weather_ok"] = weather.valid;
  doc["markets_ok"] = markets.valid;
  doc["news_ok"] = newsData.valid;
  doc["wifi_configured"] = !app.savedSsid.isEmpty();
  doc["message"] = currentMessage();
  doc["notice"] = app.notice;
  doc["last_error"] = app.lastError;
  sendJsonResponse(doc);
}

void handleMode() {
  DynamicJsonDocument req(256);
  deserializeJson(req, server.arg("plain"));
  app.mode = modeFromString(req["mode"] | "weather");
  savePrefs();
  refreshDataForMode(app.mode);
  app.notice = String("Mode set to ") + modeName(app.mode);

  DynamicJsonDocument res(256);
  res["ok"] = true;
  res["mode"] = modeName(app.mode);
  sendJsonResponse(res);
}

void handleRefresh() {
  refreshEverything();
  DynamicJsonDocument res(128);
  res["ok"] = true;
  res["status"] = "refresh scheduled";
  sendJsonResponse(res);
}

void handleRestart() {
  DynamicJsonDocument res(128);
  res["ok"] = true;
  res["status"] = "restarting";
  sendJsonResponse(res);
  delay(300);
  ESP.restart();
}

void handleWifi() {
  DynamicJsonDocument req(512);
  deserializeJson(req, server.arg("plain"));
  app.savedSsid = (const char *)(req["ssid"] | "");
  app.savedPassword = (const char *)(req["password"] | "");
  savePrefs();
  app.notice = app.savedSsid.isEmpty() ? "Cleared saved Wi-Fi settings." : "Saved Wi-Fi settings. Reconnecting.";
  if (!app.savedSsid.isEmpty()) {
    startStation();
  }
  if (!app.staConnected) {
    startAccessPoint();
  }
  refreshEverything();

  DynamicJsonDocument res(256);
  res["ok"] = true;
  res["wifi"] = app.savedSsid;
  sendJsonResponse(res);
}

void startWebServer() {
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html", INDEX_HTML);
  });
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/mode", HTTP_POST, handleMode);
  server.on("/api/refresh", HTTP_POST, handleRefresh);
  server.on("/api/restart", HTTP_POST, handleRestart);
  server.on("/api/wifi", HTTP_POST, handleWifi);
  server.onNotFound([]() {
    server.sendHeader("Location", "/");
    server.send(302, "text/plain", "");
  });
  server.begin();
  ensureMdns();
}

void initVideo() {
  videoMode = makeInterlacedPalColorMode(3);
  display.init(videoMode, kVideoPin, kUseVoltageDivider);
  display.fillRect(0, 0, display.xres, display.yres, rgb(0, 0, 0));
  Serial.printf("Video mode: %dx%d, pixel clock %lu, PAL color interlaced vDiv=%d, divider=%s\n",
                display.xres, display.yres, videoMode.pixelClock, videoMode.vDiv,
                kUseVoltageDivider ? "on" : "off");
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("DVD composite display booting...");

  app.bootAt = millis();
  rngSeed = micros();
  randomSeed(rngSeed);

  initVideo();
  loadPrefs();
  ensureWifi();
  startWebServer();
  refreshEverything();
}

void loop() {
  server.handleClient();
  maybeReconnect();
  maybeFetchData();

  unsigned long now = millis();
  bool needRender = false;
  if (app.mode == AppMode::News) {
    needRender = now - app.lastRender >= kNewsFrameIntervalMs;
  } else if (app.screenDirty && now - app.lastRender >= kFrameIntervalMs) {
    needRender = true;
  }

  if (needRender) {
    app.lastRender = now;
    renderFrame();
  }

  delay(2);
}
