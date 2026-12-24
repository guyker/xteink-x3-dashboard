#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <SPI.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <sys/time.h>
#include <time.h>
#include "hebrew_font.h"

// Xteink X3 panel (UC8253, 792x528 glass), pins from the eink-qemu X3 machine.
static const int PIN_CS = 21, PIN_DC = 4, PIN_RST = 5, PIN_BUSY = 6;
static const int PIN_SCK = 8, PIN_MOSI = 10;
static const int GLASS_W = 792, GLASS_H = 528;

static const uint8_t BLACK_DRIVE = 1, WHITE_DRIVE = 2;
static const uint8_t FORECAST_DAYS = 7;
static const uint32_t DASHBOARD_REFRESH_INTERVAL_MS = 15UL * 60UL * 1000UL;
static const char *WIFI_SSID = "PICSimLabWifi";
static const char *WEATHER_URL =
    "http://api.open-meteo.com/v1/forecast?latitude=32.175&longitude=34.907"
    "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,"
    "precipitation,weather_code,wind_speed_10m,wind_direction_10m"
    "&daily=weather_code,temperature_2m_max,temperature_2m_min&forecast_days=7"
    "&timezone=Asia%2FJerusalem";
static const char *SP500_URL =
    "https://query1.finance.yahoo.com/v8/finance/chart/%5EGSPC?range=1d&interval=1d";
static const char *NASDAQ_URL =
    "https://query1.finance.yahoo.com/v8/finance/chart/%5EIXIC?range=1d&interval=1d";
static const char *NASDAQ100_URL =
    "https://query1.finance.yahoo.com/v8/finance/chart/%5ENDX?range=1d&interval=1d";
static const char *TA125_URL =
    "https://query1.finance.yahoo.com/v8/finance/chart/%5ETA125.TA?range=1d&interval=1d";
static const char *BARRONS_NEWS_URL =
    "https://news.google.com/rss/search?q=site%3Abarrons.com"
    "&hl=en-US&gl=US&ceid=US:en";
static const char *LOCAL_NEWS_URL =
    "https://news.google.com/rss?hl=he&gl=IL&ceid=IL:he";
static const size_t HTTP_BODY_LIMIT = 8192;

static SPIClass panelSpi(FSPI);
static GFXcanvas1 canvas(GLASS_H, GLASS_W);  // portrait 528x792

static void showCanvas();

struct WidgetRegion {
  int16_t y;
  int16_t height;
};

static const WidgetRegion WEATHER_REGION = {0, 264};
static const WidgetRegion NEWS_REGION = {264, 264};
static const WidgetRegion STOCKS_REGION = {528, 264};

struct ForecastDay {
  String date;
  float highC;
  float lowC;
  int weatherCode;
};

struct WeatherReport {
  float temperatureC;
  float feelsLikeC;
  float highC;
  float lowC;
  float windSpeedKmh;
  float windDirection;
  float precipitationMm;
  int humidity;
  int weatherCode;
  bool isDay;
  String observedAt;
  int32_t utcOffsetSeconds;
  ForecastDay forecast[FORECAST_DAYS];
  bool available = false;
};

struct StockQuote {
  const char *name;
  const char *currency;
  const char *url;
  float price;
  float changePercent;
  bool available = false;
};

struct NewsFeed {
  String headlines[2];
  uint8_t count = 0;
  bool available = false;
};

struct Dashboard {
  WeatherReport weather;
  StockQuote sp500 = {"S&P 500", "USD", SP500_URL};
  StockQuote nasdaq = {"NASDAQ", "USD", NASDAQ_URL};
  StockQuote nasdaq100 = {"NASDAQ 100", "USD", NASDAQ100_URL};
  StockQuote ta125 = {"TA-125", "ILS", TA125_URL};
  NewsFeed barrons;
  NewsFeed localNews;
};

static Dashboard dashboard;
static uint32_t lastRefreshMillis = 0;

struct HttpResponse {
  String body;
};

static esp_err_t collectHttpData(esp_http_client_event_t *event) {
  if (event->event_id != HTTP_EVENT_ON_DATA || event->data == nullptr ||
      event->data_len <= 0) {
    return ESP_OK;
  }

  HttpResponse *response = static_cast<HttpResponse *>(event->user_data);
  const size_t remaining = HTTP_BODY_LIMIT - response->body.length();
  const size_t length =
      static_cast<size_t>(event->data_len) < remaining
          ? static_cast<size_t>(event->data_len)
          : remaining;
  if (length > 0) {
    response->body.concat(static_cast<const char *>(event->data), length);
  }
  return ESP_OK;
}

static bool fetchUrl(const char *url, String &body) {
  HttpResponse response;
  esp_http_client_config_t config = {};
  config.url = url;
  config.timeout_ms = 15000;
  config.buffer_size = 1024;
  config.buffer_size_tx = 512;
  config.user_agent = "hello-x3-dashboard/1.0";
  config.user_data = &response;
  config.event_handler = collectHttpData;
  config.crt_bundle_attach = esp_crt_bundle_attach;
  config.max_redirection_count = 3;

  esp_http_client_handle_t client = esp_http_client_init(&config);
  if (client == nullptr) {
    Serial.println("HTTP error: client initialization failed.");
    return false;
  }

  const esp_err_t requestResult = esp_http_client_perform(client);
  const int statusCode = esp_http_client_get_status_code(client);
  esp_http_client_cleanup(client);

  if (requestResult != ESP_OK || statusCode != 200) {
    Serial.printf("HTTP error: request=%d, status=%d.\n", requestResult,
                  statusCode);
    return false;
  }

  body = response.body;
  return body.length() > 0;
}

static bool connectNetwork() {
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.begin(WIFI_SSID);

    const uint32_t wifiStart = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < 30000) {
      delay(500);
    }
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Network error: Wi-Fi connection timed out.");
    return false;
  }
  Serial.println("Wi-Fi connected.");
  return true;
}

static bool setClockFromWeather(const WeatherReport &report) {
  if (time(nullptr) >= 1700000000) return true;
  if (report.observedAt.length() < 16) return false;

  struct tm localTime = {};
  localTime.tm_year = report.observedAt.substring(0, 4).toInt() - 1900;
  localTime.tm_mon = report.observedAt.substring(5, 7).toInt() - 1;
  localTime.tm_mday = report.observedAt.substring(8, 10).toInt();
  localTime.tm_hour = report.observedAt.substring(11, 13).toInt();
  localTime.tm_min = report.observedAt.substring(14, 16).toInt();
  localTime.tm_isdst = 0;

  setenv("TZ", "UTC0", 1);
  tzset();
  const time_t localAsUtc = mktime(&localTime);
  if (localAsUtc < 1700000000) return false;

  struct timeval currentTime = {};
  currentTime.tv_sec = localAsUtc - report.utcOffsetSeconds;
  return settimeofday(&currentTime, nullptr) == 0;
}

static bool extractObject(const String &json, const char *key, String &object) {
  const String keyToken = String("\"") + key + "\"";
  int keyPos = json.indexOf(keyToken);
  if (keyPos < 0) return false;

  const int objectStart = json.indexOf('{', keyPos + keyToken.length());
  if (objectStart < 0) return false;
  const int objectEnd = json.indexOf('}', objectStart);
  if (objectEnd < 0) return false;

  object = json.substring(objectStart, objectEnd + 1);
  return true;
}

static int findValueStart(const String &json, const char *key) {
  const String keyToken = String("\"") + key + "\"";
  const int keyPos = json.indexOf(keyToken);
  if (keyPos < 0) return -1;

  int valueStart = json.indexOf(':', keyPos + keyToken.length());
  if (valueStart < 0) return -1;
  valueStart++;
  while (valueStart < json.length() && isspace(json[valueStart])) valueStart++;
  return valueStart;
}

static bool parseNumberAt(const String &json, int valueStart, float &value) {
  if (valueStart < 0 || valueStart >= json.length()) return false;

  int valueEnd = valueStart;
  while (valueEnd < json.length()) {
    const char c = json[valueEnd];
    if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' ||
        c == 'e' || c == 'E') {
      valueEnd++;
    } else {
      break;
    }
  }
  if (valueEnd == valueStart) return false;

  value = json.substring(valueStart, valueEnd).toFloat();
  return true;
}

static bool parseNumber(const String &json, const char *key, float &value) {
  return parseNumberAt(json, findValueStart(json, key), value);
}

static bool parseArrayNumber(const String &json, const char *key, uint8_t index,
                             float &value) {
  int valueStart = findValueStart(json, key);
  if (valueStart < 0 || json[valueStart] != '[') return false;
  valueStart++;
  for (uint8_t item = 0; item <= index; item++) {
    while (valueStart < json.length() &&
           (isspace(json[valueStart]) || json[valueStart] == ',')) {
      valueStart++;
    }
    if (!parseNumberAt(json, valueStart, value)) return false;

    while (valueStart < json.length()) {
      const char c = json[valueStart];
      if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' ||
          c == 'e' || c == 'E') {
        valueStart++;
      } else {
        break;
      }
    }
  }
  return true;
}

static bool parseString(const String &json, const char *key, String &value) {
  int valueStart = findValueStart(json, key);
  if (valueStart < 0 || json[valueStart] != '"') return false;

  valueStart++;
  const int valueEnd = json.indexOf('"', valueStart);
  if (valueEnd < 0) return false;
  value = json.substring(valueStart, valueEnd);
  return true;
}

static bool parseArrayString(const String &json, const char *key,
                             uint8_t index, String &value) {
  int valueStart = findValueStart(json, key);
  if (valueStart < 0 || json[valueStart] != '[') return false;
  valueStart++;
  for (uint8_t item = 0; item <= index; item++) {
    while (valueStart < json.length() &&
           (isspace(json[valueStart]) || json[valueStart] == ',')) {
      valueStart++;
    }
    if (valueStart >= json.length() || json[valueStart] != '"') return false;
    valueStart++;
    const int valueEnd = json.indexOf('"', valueStart);
    if (valueEnd < 0) return false;
    if (item == index) {
      value = json.substring(valueStart, valueEnd);
      return true;
    }
    valueStart = valueEnd + 1;
  }
  return false;
}

static bool parseWeather(const String &json, WeatherReport &report) {
  String current, daily;
  if (!extractObject(json, "current", current) ||
      !extractObject(json, "daily", daily)) {
    return false;
  }

  float humidity, code, isDay, windDirection, utcOffsetSeconds;
  if (!parseNumber(current, "temperature_2m", report.temperatureC) ||
      !parseNumber(current, "apparent_temperature", report.feelsLikeC) ||
      !parseNumber(current, "relative_humidity_2m", humidity) ||
      !parseNumber(current, "is_day", isDay) ||
      !parseNumber(current, "weather_code", code) ||
      !parseNumber(current, "wind_speed_10m", report.windSpeedKmh) ||
      !parseNumber(current, "wind_direction_10m", windDirection) ||
      !parseNumber(current, "precipitation", report.precipitationMm) ||
      !parseNumber(json, "utc_offset_seconds", utcOffsetSeconds) ||
      !parseString(current, "time", report.observedAt)) {
    return false;
  }

  for (uint8_t i = 0; i < FORECAST_DAYS; i++) {
    float forecastCode;
    if (!parseArrayString(daily, "time", i, report.forecast[i].date) ||
        !parseArrayNumber(daily, "weather_code", i, forecastCode) ||
        !parseArrayNumber(daily, "temperature_2m_max", i,
                          report.forecast[i].highC) ||
        !parseArrayNumber(daily, "temperature_2m_min", i,
                          report.forecast[i].lowC)) {
      return false;
    }
    report.forecast[i].weatherCode = static_cast<int>(forecastCode);
  }

  report.humidity = static_cast<int>(humidity);
  report.weatherCode = static_cast<int>(code);
  report.isDay = isDay != 0;
  report.windDirection = windDirection;
  report.utcOffsetSeconds = static_cast<int32_t>(utcOffsetSeconds);
  report.highC = report.forecast[0].highC;
  report.lowC = report.forecast[0].lowC;
  return true;
}

static String cleanHeadline(const String &raw, bool preserveHebrew) {
  String decoded = raw;
  decoded.replace("&amp;", "&");
  decoded.replace("&quot;", "\"");
  decoded.replace("&apos;", "'");
  decoded.replace("&#39;", "'");
  decoded.replace("&#x27;", "'");
  decoded.replace("&lt;", "<");
  decoded.replace("&gt;", ">");
  if (preserveHebrew) {
    decoded.trim();
    return decoded;
  }

  String clean;
  clean.reserve(decoded.length());
  for (size_t i = 0; i < decoded.length(); i++) {
    const unsigned char c = static_cast<unsigned char>(decoded[i]);
    if (c >= 32 && c <= 126) clean += static_cast<char>(c);
  }
  clean.trim();
  return clean;
}

static String shortenHeadline(const String &headline, size_t maxCharacters) {
  if (headline.length() <= maxCharacters) return headline;
  return headline.substring(0, maxCharacters - 3) + "...";
}

static void parseRssHeadlines(const String &xml, NewsFeed &feed,
                              bool preserveHebrew) {
  feed.count = 0;
  feed.available = true;
  int searchFrom = 0;
  while (feed.count < 2) {
    const int itemStart = xml.indexOf("<item>", searchFrom);
    if (itemStart < 0) break;
    const int itemEnd = xml.indexOf("</item>", itemStart);
    const int titleStart = xml.indexOf("<title>", itemStart);
    const int titleEnd = titleStart < 0 ? -1 : xml.indexOf("</title>", titleStart);
    if (itemEnd < 0 || titleStart < 0 || titleEnd < 0 || titleEnd > itemEnd) {
      break;
    }

    const int textStart = titleStart + 7;
    String headline =
        cleanHeadline(xml.substring(textStart, titleEnd), preserveHebrew);
    feed.headlines[feed.count++] =
        preserveHebrew ? headline : shortenHeadline(headline, 80);
    searchFrom = itemEnd + 7;
  }
}

static const char *weatherDescription(int code);

static bool fetchWeather(WeatherReport &weather) {
  String response;
  if (!fetchUrl(WEATHER_URL, response)) return false;

  WeatherReport updated;
  if (!parseWeather(response, updated)) {
    Serial.println("Weather error: response was missing expected fields.");
    return false;
  }
  if (!setClockFromWeather(updated)) {
    Serial.println("Weather error: could not initialize system time.");
  }
  updated.available = true;
  weather = updated;
  Serial.printf("Weather: %.1f C, %s, humidity %d%%.\n",
                weather.temperatureC, weatherDescription(weather.weatherCode),
                weather.humidity);
  return true;
}

static bool fetchStockQuote(StockQuote &quote) {
  String response;
  if (!fetchUrl(quote.url, response)) return false;

  StockQuote updated = quote;
  if (!parseNumber(response, "regularMarketPrice", updated.price) ||
      !parseNumber(response, "regularMarketChangePercent",
                   updated.changePercent)) {
    Serial.printf("Stocks error: %s quote was missing expected fields.\n",
                  quote.name);
    return false;
  }
  updated.available = true;
  quote = updated;
  Serial.printf("Stocks: %s %.2f %s (%+.2f%%).\n", quote.name, quote.price,
                quote.currency, quote.changePercent);
  return true;
}

static bool fetchNewsFeed(const char *url, NewsFeed &feed,
                          bool preserveHebrew) {
  String response;
  if (!fetchUrl(url, response)) return false;

  NewsFeed updated;
  parseRssHeadlines(response, updated, preserveHebrew);
  feed = updated;
  Serial.printf("News: received %u headlines.\n", feed.count);
  return feed.count > 0;
}

static const char *weatherDescription(int code) {
  switch (code) {
    case 0: return "Clear";
    case 1: return "Mostly clear";
    case 2: return "Partly cloudy";
    case 3: return "Overcast";
    case 45:
    case 48: return "Fog";
    case 51:
    case 53:
    case 55:
    case 56:
    case 57: return "Drizzle";
    case 61:
    case 63:
    case 65:
    case 66:
    case 67: return "Rain";
    case 71:
    case 73:
    case 75:
    case 77: return "Snow";
    case 80:
    case 81:
    case 82: return "Rain showers";
    case 85:
    case 86: return "Snow showers";
    case 95:
    case 96:
    case 99: return "Thunderstorm";
    default: return "Unknown";
  }
}

static const char *windDirectionName(float degrees) {
  static const char *directions[] = {
      "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
      "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
  int index = static_cast<int>((degrees + 11.25f) / 22.5f) % 16;
  return directions[index];
}

static const char *weekdayAbbreviation(const String &date) {
  if (date.length() < 10) return "---";
  int year = date.substring(0, 4).toInt();
  int month = date.substring(5, 7).toInt();
  const int day = date.substring(8, 10).toInt();
  if (month < 1 || month > 12 || day < 1 || day > 31) return "---";

  if (month < 3) {
    month += 12;
    year--;
  }
  const int centuryYear = year % 100;
  const int century = year / 100;
  const int zeller =
      (day + (13 * (month + 1)) / 5 + centuryYear + centuryYear / 4 +
       century / 4 + 5 * century) %
      7;
  static const char *days[] = {"Sun", "Mon", "Tue", "Wed",
                               "Thu", "Fri", "Sat"};
  return days[(zeller + 6) % 7];
}

static void drawSunIcon(int16_t x, int16_t y) {
  canvas.fillCircle(x + 12, y + 11, 4, 0);
  canvas.drawLine(x + 12, y + 1, x + 12, y + 4, 0);
  canvas.drawLine(x + 12, y + 18, x + 12, y + 22, 0);
  canvas.drawLine(x + 2, y + 11, x + 5, y + 11, 0);
  canvas.drawLine(x + 19, y + 11, x + 22, y + 11, 0);
  canvas.drawLine(x + 5, y + 4, x + 7, y + 6, 0);
  canvas.drawLine(x + 17, y + 16, x + 20, y + 19, 0);
  canvas.drawLine(x + 5, y + 19, x + 7, y + 16, 0);
  canvas.drawLine(x + 17, y + 6, x + 20, y + 3, 0);
}

static void drawCloudIcon(int16_t x, int16_t y) {
  canvas.drawCircle(x + 7, y + 14, 4, 0);
  canvas.drawCircle(x + 13, y + 11, 6, 0);
  canvas.drawCircle(x + 19, y + 14, 4, 0);
  canvas.drawFastHLine(x + 4, y + 17, 19, 0);
}

static void drawWeatherIcon(int code, int16_t x, int16_t y) {
  if (code == 0) {
    drawSunIcon(x, y);
    return;
  }
  if (code == 1 || code == 2) drawSunIcon(x - 2, y - 2);

  if (code == 45 || code == 48) {
    canvas.drawFastHLine(x + 2, y + 7, 20, 0);
    canvas.drawFastHLine(x + 2, y + 12, 20, 0);
    canvas.drawFastHLine(x + 2, y + 17, 20, 0);
    return;
  }

  drawCloudIcon(x, y);
  if (code >= 95) {
    canvas.drawLine(x + 13, y + 18, x + 9, y + 23, 0);
    canvas.drawLine(x + 9, y + 23, x + 14, y + 23, 0);
    canvas.drawLine(x + 14, y + 23, x + 11, y + 27, 0);
  } else if ((code >= 71 && code <= 77) || code == 85 || code == 86) {
    canvas.drawLine(x + 8, y + 20, x + 8, y + 24, 0);
    canvas.drawLine(x + 6, y + 22, x + 10, y + 22, 0);
    canvas.drawLine(x + 16, y + 20, x + 16, y + 24, 0);
    canvas.drawLine(x + 14, y + 22, x + 18, y + 22, 0);
  } else if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
    canvas.drawLine(x + 8, y + 20, x + 6, y + 24, 0);
    canvas.drawLine(x + 16, y + 20, x + 14, y + 24, 0);
  }
}

static void drawWeatherWidget(const WeatherReport &report,
                              const WidgetRegion &region) {
  canvas.setTextSize(2);
  canvas.setCursor(20, region.y + 8);
  canvas.print("WEATHER | KFAR SABA");
  if (!report.available) {
    canvas.setTextSize(1);
    canvas.setCursor(20, region.y + 50);
    canvas.print("Weather unavailable");
    return;
  }

  canvas.setTextSize(4);
  canvas.setCursor(20, region.y + 30);
  canvas.print(report.temperatureC, 1);
  canvas.print(" C");
  canvas.setTextSize(2);
  canvas.setCursor(20, region.y + 72);
  canvas.print(weatherDescription(report.weatherCode));
  canvas.setTextSize(1);
  canvas.setCursor(20, region.y + 100);
  canvas.print("Feels ");
  canvas.print(report.feelsLikeC, 1);
  canvas.print(" C | Humidity ");
  canvas.print(report.humidity);
  canvas.print("%");
  canvas.setCursor(20, region.y + 116);
  canvas.print("Wind ");
  canvas.print(report.windSpeedKmh, 1);
  canvas.print(" km/h ");
  canvas.print(windDirectionName(report.windDirection));
  canvas.print(" | Rain ");
  canvas.print(report.precipitationMm, 1);
  canvas.print(" mm");

  canvas.drawFastHLine(20, region.y + 136, GLASS_H - 40, 0);
  const int16_t forecastY = region.y + 144;
  for (uint8_t i = 0; i < FORECAST_DAYS; i++) {
    const int16_t x = 12 + i * 72;
    canvas.setCursor(x + 26, forecastY);
    canvas.print(weekdayAbbreviation(report.forecast[i].date));
    drawWeatherIcon(report.forecast[i].weatherCode, x + 24, forecastY + 13);
    canvas.setCursor(x + 12, forecastY + 43);
    canvas.print("H");
    canvas.print(report.forecast[i].highC, 0);
    canvas.print(" L");
    canvas.print(report.forecast[i].lowC, 0);
  }

  canvas.setCursor(20, region.y + 232);
  canvas.print("Open-Meteo | Updated ");
  canvas.print(report.observedAt.substring(11, 16));
}

static void drawStockQuote(const StockQuote &quote, int16_t y) {
  canvas.setTextSize(2);
  canvas.setCursor(20, y);
  canvas.print(quote.name);
  canvas.print(" ");
  if (!quote.available) {
    canvas.print("unavailable");
    return;
  }

  canvas.print(quote.price, 2);
  canvas.print(" ");
  canvas.print(quote.currency);
  canvas.setTextSize(1);
  canvas.setCursor(20, y + 26);
  canvas.print("Change ");
  if (quote.changePercent > 0) canvas.print("+");
  canvas.print(quote.changePercent, 2);
  canvas.print("%");
}

static void drawStocksWidget(const Dashboard &data,
                             const WidgetRegion &region) {
  canvas.setTextSize(2);
  canvas.setCursor(20, region.y + 8);
  canvas.print("STOCKS | MARKET INDICES");
  drawStockQuote(data.sp500, region.y + 42);
  drawStockQuote(data.nasdaq, region.y + 84);
  drawStockQuote(data.nasdaq100, region.y + 126);
  drawStockQuote(data.ta125, region.y + 168);
  canvas.setTextSize(1);
  canvas.setCursor(20, region.y + 232);
  canvas.print("Yahoo Finance | latest available quotes");
}

static bool isAsciiWordCharacter(uint16_t codepoint) {
  return (codepoint >= 'A' && codepoint <= 'Z') ||
         (codepoint >= 'a' && codepoint <= 'z') ||
         (codepoint >= '0' && codepoint <= '9');
}

static bool isBidiControl(uint16_t codepoint) {
  return codepoint == 0x200E || codepoint == 0x200F ||
         (codepoint >= 0x202A && codepoint <= 0x202E);
}

static uint8_t newsCodepointWidth(uint16_t codepoint) {
  if (isBidiControl(codepoint)) return 0;
  if (codepoint >= 0x05D0 && codepoint <= 0x05EA) return 16;
  return codepoint == ' ' ? 8 : 12;
}

static size_t decodeUtf8(const String &text, uint16_t *codepoints,
                         size_t capacity) {
  size_t count = 0;
  for (size_t i = 0; i < text.length() && count < capacity;) {
    const uint8_t first = static_cast<uint8_t>(text[i++]);
    if (first < 0x80) {
      codepoints[count++] = first;
    } else if ((first & 0xE0) == 0xC0 && i < text.length()) {
      const uint8_t second = static_cast<uint8_t>(text[i++]);
      codepoints[count++] =
          static_cast<uint16_t>(((first & 0x1F) << 6) | (second & 0x3F));
    } else if ((first & 0xF0) == 0xE0 && i + 1 < text.length()) {
      const uint8_t second = static_cast<uint8_t>(text[i++]);
      const uint8_t third = static_cast<uint8_t>(text[i++]);
      codepoints[count++] = static_cast<uint16_t>(
          ((first & 0x0F) << 12) | ((second & 0x3F) << 6) | (third & 0x3F));
    }
  }
  return count;
}

static int16_t drawHebrewLine(const uint16_t *codepoints, size_t start,
                              size_t end, int16_t right, int16_t y) {
  int16_t cursorX = right;
  size_t index = start;

  while (index < end) {
    if (isAsciiWordCharacter(codepoints[index])) {
      const size_t runStart = index;
      while (index < end && isAsciiWordCharacter(codepoints[index])) index++;
      const int16_t width = static_cast<int16_t>((index - runStart) * 12);
      cursorX -= width;
      canvas.setTextSize(2);
      canvas.setCursor(cursorX, y);
      for (size_t i = runStart; i < index; i++) {
        canvas.write(static_cast<uint8_t>(codepoints[i]));
      }
      continue;
    }

    const uint16_t codepoint = codepoints[index++];
    if (isBidiControl(codepoint)) continue;
    if (codepoint >= 0x05D0 && codepoint <= 0x05EA) {
      cursorX -= 16;
      const HebrewGlyph &glyph = HEBREW_GLYPHS[codepoint - 0x05D0];
      for (uint8_t row = 0; row < 18; row++) {
        for (uint8_t column = 0; column < 16; column++) {
          if (glyph.rows[row] & (0x8000 >> column)) {
            canvas.drawPixel(cursorX + column, y + row, 0);
          }
        }
      }
    } else {
      const uint8_t character =
          codepoint >= 32 && codepoint <= 126 ? codepoint : '?';
      cursorX -= newsCodepointWidth(codepoint);
      if (character != ' ') {
        canvas.setTextSize(2);
        canvas.setCursor(cursorX, y);
        canvas.write(character);
      }
    }
  }
  return cursorX;
}

static void drawHebrewTextRightAligned(const String &text, int16_t right,
                                      int16_t y, uint8_t maxLines) {
  uint16_t codepoints[160];
  const size_t count = decodeUtf8(text, codepoints, 160);
  size_t lineStart = 0;
  const int16_t maxWidth = GLASS_H - 40;

  for (uint8_t line = 0; line < maxLines && lineStart < count; line++) {
    size_t index = lineStart;
    size_t lastSpace = count;
    int16_t lineWidth = 0;
    while (index < count) {
      const int16_t characterWidth = newsCodepointWidth(codepoints[index]);
      if (lineWidth + characterWidth > maxWidth) break;
      lineWidth += characterWidth;
      if (codepoints[index] == ' ') lastSpace = index;
      index++;
    }

    size_t lineEnd = index;
    size_t nextStart = index;
    if (index < count && lastSpace != count && lastSpace >= lineStart) {
      lineEnd = lastSpace;
      nextStart = lastSpace + 1;
    }
    while (lineEnd > lineStart && codepoints[lineEnd - 1] == ' ') lineEnd--;

    const int16_t lineY = y + line * 20;
    const int16_t left = drawHebrewLine(codepoints, lineStart, lineEnd, right,
                                        lineY);
    if (line + 1 == maxLines && nextStart < count && left - 36 >= 18) {
      canvas.setTextSize(2);
      canvas.setCursor(left - 36, lineY);
      canvas.print("...");
    }

    while (nextStart < count && codepoints[nextStart] == ' ') nextStart++;
    if (nextStart <= lineStart) break;
    lineStart = nextStart;
  }
}

static void drawEnglishHeadline(const NewsFeed &feed, uint8_t index,
                               int16_t y, uint8_t maxLines) {
  canvas.setTextSize(2);
  if (!feed.available) {
    canvas.setCursor(20, y);
    canvas.print("Feed unavailable");
    return;
  }
  if (index >= feed.count) {
    canvas.setCursor(20, y);
    canvas.print("No recent headlines");
    return;
  }

  const String &headline = feed.headlines[index];
  size_t start = 0;
  const size_t maxCharacters = 40;
  for (uint8_t line = 0; line < maxLines && start < headline.length(); line++) {
    size_t end = start + maxCharacters;
    if (end > headline.length()) end = headline.length();
    if (end < headline.length()) {
      size_t split = end;
      while (split > start && headline[split] != ' ') split--;
      if (split > start) end = split;
    }

    String lineText = headline.substring(start, end);
    lineText.trim();
    size_t nextStart = end;
    while (nextStart < headline.length() && headline[nextStart] == ' ') {
      nextStart++;
    }
    if (line + 1 == maxLines && nextStart < headline.length()) {
      if (lineText.length() > maxCharacters - 3) {
        lineText = lineText.substring(0, maxCharacters - 3);
      }
      lineText += "...";
    }
    canvas.setCursor(20, y + line * 18);
    canvas.print(lineText);
    start = nextStart;
  }
}

static void drawNewsLine(const NewsFeed &feed, uint8_t index, int16_t y,
                         bool hebrew) {
  if (hebrew && feed.available && index < feed.count) {
    drawHebrewTextRightAligned(feed.headlines[index], GLASS_H - 20, y, 2);
  } else {
    drawEnglishHeadline(feed, index, y, 2);
  }
}

static void drawNewsWidget(const Dashboard &data,
                           const WidgetRegion &region) {
  canvas.setTextSize(2);
  canvas.setCursor(20, region.y + 8);
  canvas.print("NEWS | BARRON'S + ISRAEL");

  canvas.setTextSize(1);
  canvas.setCursor(20, region.y + 34);
  canvas.print("BARRON'S");
  drawNewsLine(data.barrons, 0, region.y + 49, false);

  canvas.setCursor(20, region.y + 94);
  canvas.print("ISRAEL | HEBREW");
  drawNewsLine(data.localNews, 0, region.y + 108, true);
  drawNewsLine(data.localNews, 1, region.y + 152, true);

  canvas.setTextSize(1);
  canvas.setCursor(20, region.y + 232);
  canvas.print("Barron's | Google News Israel");
}

static void drawDashboard(const Dashboard &data) {
  canvas.fillScreen(1);
  canvas.setTextColor(0);
  canvas.setTextWrap(false);
  drawWeatherWidget(data.weather, WEATHER_REGION);
  drawNewsWidget(data, NEWS_REGION);
  drawStocksWidget(data, STOCKS_REGION);
  canvas.drawFastHLine(8, WEATHER_REGION.height - 1, GLASS_H - 16, 0);
  canvas.drawFastHLine(8, NEWS_REGION.y + NEWS_REGION.height - 1,
                       GLASS_H - 16, 0);
  showCanvas();
}

static void drawLoadingScreen() {
  canvas.fillScreen(1);
  canvas.setTextColor(0);
  canvas.setTextWrap(false);
  canvas.setTextSize(3);
  canvas.setCursor(20, 340);
  canvas.print("Loading dashboard...");
  showCanvas();
}

static void refreshDashboard() {
  if (!connectNetwork()) {
    drawDashboard(dashboard);
    return;
  }

  fetchWeather(dashboard.weather);
  if (time(nullptr) >= 1700000000) {
    fetchStockQuote(dashboard.sp500);
    fetchStockQuote(dashboard.nasdaq);
    fetchStockQuote(dashboard.nasdaq100);
    fetchStockQuote(dashboard.ta125);
    fetchNewsFeed(BARRONS_NEWS_URL, dashboard.barrons, false);
    fetchNewsFeed(LOCAL_NEWS_URL, dashboard.localNews, true);
  } else {
    Serial.println("Network error: secure market/news feeds skipped.");
  }
  drawDashboard(dashboard);
}

static void waitIdle() {
  uint32_t start = millis();
  while (digitalRead(PIN_BUSY) == LOW && millis() - start < 10000) delay(5);
}

static void command(uint8_t c) {
  digitalWrite(PIN_DC, LOW);
  digitalWrite(PIN_CS, LOW);
  panelSpi.transfer(c);
  digitalWrite(PIN_CS, HIGH);
}

static void data(const uint8_t *d, size_t n) {
  digitalWrite(PIN_DC, HIGH);
  digitalWrite(PIN_CS, LOW);
  panelSpi.writeBytes(d, n);
  digitalWrite(PIN_CS, HIGH);
}

static void showCanvas() {
  digitalWrite(PIN_RST, LOW);
  delay(10);
  digitalWrite(PIN_RST, HIGH);
  delay(10);
  waitIdle();

  command(0x61);  // TRES
  const uint8_t res[] = {GLASS_W >> 8, GLASS_W & 0xff, GLASS_H >> 8, GLASS_H & 0xff};
  data(res, sizeof(res));

  command(0x10);  // OLD plane: all white
  const size_t stride = GLASS_W / 8;
  uint8_t white[stride];
  memset(white, 0xff, sizeof(white));
  for (int y = 0; y < GLASS_H; y++) data(white, stride);

  command(0x13);  // NEW plane: bit 1 = white
  // The panel shows glass pixel (gx, gy) at portrait (gy, gx), so transpose.
  uint8_t row[stride];
  for (int gy = 0; gy < GLASS_H; gy++) {
    memset(row, 0, sizeof(row));
    for (int gx = 0; gx < GLASS_W; gx++) {
      if (canvas.getPixel(gy, gx)) row[gx / 8] |= 0x80 >> (gx & 7);
    }
    data(row, stride);
  }

  // One six-byte group per LUT: phase-0 level (2 bits), four frame counts, repeat.
  const uint8_t luts[5][6] = {
      {0x00, 20, 0, 0, 0, 1},  // VCOM
      {0x00, 20, 0, 0, 0, 1},  // WW
      {WHITE_DRIVE << 6, 20, 0, 0, 0, 1},  // BW
      {BLACK_DRIVE << 6, 20, 0, 0, 0, 1},  // WB
      {0x00, 20, 0, 0, 0, 1},  // BB
  };
  for (int i = 0; i < 5; i++) {
    command(0x20 + i);
    data(luts[i], sizeof(luts[i]));
  }

  command(0x04);  // PON
  waitIdle();
  command(0x12);  // DRF
  delay(10);
  waitIdle();
  command(0x02);  // POF
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_CS, OUTPUT);
  digitalWrite(PIN_CS, HIGH);
  pinMode(PIN_DC, OUTPUT);
  pinMode(PIN_RST, OUTPUT);
  pinMode(PIN_BUSY, INPUT);
  panelSpi.begin(PIN_SCK, -1, PIN_MOSI, -1);
  panelSpi.beginTransaction(SPISettings(10000000, MSBFIRST, SPI_MODE0));

  drawLoadingScreen();
  refreshDashboard();
  lastRefreshMillis = millis();
}

void loop() {
  if (millis() - lastRefreshMillis >= DASHBOARD_REFRESH_INTERVAL_MS) {
    refreshDashboard();
    lastRefreshMillis = millis();
  }
  delay(1000);
}

