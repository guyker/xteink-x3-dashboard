#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <SPI.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <sys/time.h>
#include <time.h>
#include "hebrew_font.h"
#include "news_text.h"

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
static const char *MARKETWATCH_NEWS_URL =
    "https://feeds.content.dowjones.io/public/rss/mw_topstories";
static const char *GOOGLE_FINANCE_NEWS_URL =
    "https://news.google.com/rss/search?q=finance"
    "&hl=en-US&gl=US&ceid=US:en";
static const char *GENERAL_NEWS_URL =
    "https://www.ynet.co.il/Integration/StoryRss2.xml";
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
  bool stale = false;
};

struct StockQuote {
  const char *name;
  const char *currency;
  const char *url;
  float price;
  float changePercent;
  bool available = false;
  bool stale = false;
};

struct NewsFeed {
  String headlines[2];
  uint8_t count = 0;
  bool available = false;
  bool stale = false;
};

struct NewsSource {
  const char *label;
  const char *url;
  bool hebrew;
  NewsFeed feed;
};

struct NewsCategory {
  const char *label;
  NewsSource sources[2];
  uint8_t sourceCount;
};

struct Dashboard {
  WeatherReport weather;
  StockQuote sp500 = {"S&P 500", "USD", SP500_URL};
  StockQuote nasdaq = {"NASDAQ", "USD", NASDAQ_URL};
  StockQuote nasdaq100 = {"NASDAQ 100", "USD", NASDAQ100_URL};
  StockQuote ta125 = {"TA-125", "ILS", TA125_URL};
  NewsCategory newsCategories[2] = {
      {"FINANCE",
       {{"MW", MARKETWATCH_NEWS_URL, false},
        {"GOOGLE", GOOGLE_FINANCE_NEWS_URL, false}}, 2},
      {"NEWS", {{"YNET", GENERAL_NEWS_URL, true}}, 1},
  };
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

static void appendUtf8(String &text, uint32_t codepoint) {
  if (codepoint < 0x80) {
    text += static_cast<char>(codepoint);
  } else if (codepoint < 0x800) {
    text += static_cast<char>(0xC0 | (codepoint >> 6));
    text += static_cast<char>(0x80 | (codepoint & 0x3F));
  } else if (codepoint < 0x10000) {
    text += static_cast<char>(0xE0 | (codepoint >> 12));
    text += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
    text += static_cast<char>(0x80 | (codepoint & 0x3F));
  } else {
    text += static_cast<char>(0xF0 | (codepoint >> 18));
    text += static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F));
    text += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
    text += static_cast<char>(0x80 | (codepoint & 0x3F));
  }
}

static String cleanHeadline(const String &raw, bool preserveHebrew) {
  String decoded;
  size_t cdataStart, cdataEnd;
  if (NewsText::cdataBounds(raw.c_str(), raw.length(), cdataStart, cdataEnd)) {
    decoded = raw.substring(cdataStart, cdataEnd);
  } else {
    decoded.reserve(raw.length());
    for (size_t i = 0; i < raw.length();) {
      uint32_t value;
      size_t consumed;
      if (NewsText::xmlEntity(raw.c_str() + i, raw.length() - i,
                              value, consumed)) {
        appendUtf8(decoded, value);
        i += consumed;
      } else {
        decoded += raw[i++];
      }
    }
  }
  if (preserveHebrew) {
    decoded.trim();
    return decoded;
  }

  decoded.replace("\xE2\x80\x98", "'");
  decoded.replace("\xE2\x80\x99", "'");
  decoded.replace("\xE2\x80\x9C", "\"");
  decoded.replace("\xE2\x80\x9D", "\"");
  decoded.replace("\xE2\x80\x93", "-");
  decoded.replace("\xE2\x80\x94", "-");
  decoded.replace("\xE2\x80\xA6", "...");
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
    if (titleStart < 0 || titleEnd < 0 ||
        (itemEnd >= 0 && titleEnd > itemEnd)) {
      break;
    }

    const int textStart = titleStart + 7;
    String headline =
        cleanHeadline(xml.substring(textStart, titleEnd), preserveHebrew);
    feed.headlines[feed.count++] =
        preserveHebrew ? headline : shortenHeadline(headline, 80);
    if (itemEnd < 0) break;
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
  updated.stale = false;
  quote = updated;
  Serial.printf("Stocks: %s %.2f %s (%+.2f%%).\n", quote.name, quote.price,
                quote.currency, quote.changePercent);
  return true;
}

static bool fetchNewsFeed(NewsSource &source) {
  String response;
  if (!fetchUrl(source.url, response)) return false;

  NewsFeed updated;
  parseRssHeadlines(response, updated, source.hebrew);
  if (updated.count == 0) {
    Serial.printf("News error: %s feed contained no readable headlines.\n",
                  source.label);
    return false;
  }
  source.feed = updated;
  Serial.printf("News: %s received %u headlines.\n", source.label,
                source.feed.count);
  return true;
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

static void drawSunIcon(GFXcanvas1 &target, int16_t x, int16_t y) {
  target.fillCircle(x + 12, y + 11, 4, 0);
  target.drawLine(x + 12, y + 1, x + 12, y + 4, 0);
  target.drawLine(x + 12, y + 18, x + 12, y + 22, 0);
  target.drawLine(x + 2, y + 11, x + 5, y + 11, 0);
  target.drawLine(x + 19, y + 11, x + 22, y + 11, 0);
  target.drawLine(x + 5, y + 4, x + 7, y + 6, 0);
  target.drawLine(x + 17, y + 16, x + 20, y + 19, 0);
  target.drawLine(x + 5, y + 19, x + 7, y + 16, 0);
  target.drawLine(x + 17, y + 6, x + 20, y + 3, 0);
}

static void drawCloudIcon(GFXcanvas1 &target, int16_t x, int16_t y) {
  target.drawCircle(x + 7, y + 14, 4, 0);
  target.drawCircle(x + 13, y + 11, 6, 0);
  target.drawCircle(x + 19, y + 14, 4, 0);
  target.drawFastHLine(x + 4, y + 17, 19, 0);
}

static void drawWeatherIcon(GFXcanvas1 &target, int code, int16_t x, int16_t y) {
  if (code == 0) {
    drawSunIcon(target, x, y);
    return;
  }
  if (code == 1 || code == 2) drawSunIcon(target, x - 2, y - 2);

  if (code == 45 || code == 48) {
    target.drawFastHLine(x + 2, y + 7, 20, 0);
    target.drawFastHLine(x + 2, y + 12, 20, 0);
    target.drawFastHLine(x + 2, y + 17, 20, 0);
    return;
  }

  drawCloudIcon(target, x, y);
  if (code >= 95) {
    target.drawLine(x + 13, y + 18, x + 9, y + 23, 0);
    target.drawLine(x + 9, y + 23, x + 14, y + 23, 0);
    target.drawLine(x + 14, y + 23, x + 11, y + 27, 0);
  } else if ((code >= 71 && code <= 77) || code == 85 || code == 86) {
    target.drawLine(x + 8, y + 20, x + 8, y + 24, 0);
    target.drawLine(x + 6, y + 22, x + 10, y + 22, 0);
    target.drawLine(x + 16, y + 20, x + 16, y + 24, 0);
    target.drawLine(x + 14, y + 22, x + 18, y + 22, 0);
  } else if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
    target.drawLine(x + 8, y + 20, x + 6, y + 24, 0);
    target.drawLine(x + 16, y + 20, x + 14, y + 24, 0);
  }
}

static void drawLargeWeatherIcon(int code, int16_t x, int16_t y) {
  GFXcanvas1 icon(32, 32);
  if (icon.getBuffer() == nullptr) {
    Serial.println("Weather error: cannot allocate icon buffer.");
    return;
  }
  icon.fillScreen(1);
  drawWeatherIcon(icon, code, 3, 2);
  for (int16_t row = 0; row < 32; row++) {
    for (int16_t column = 0; column < 32; column++) {
      if (!icon.getPixel(column, row)) {
        canvas.fillRect(x + column * 2, y + row * 2, 2, 2, 0);
      }
    }
  }
}

static void drawWeatherWidget(const WeatherReport &report,
                              const WidgetRegion &region) {
  canvas.setTextSize(2);
  canvas.setCursor(20, region.y + 10);
  canvas.print("WEATHER");
  canvas.setCursor(340, region.y + 10);
  canvas.print(report.stale ? "STALE" : "KFAR SABA");
  if (!report.available) {
    canvas.setCursor(20, region.y + 54);
    canvas.print("Weather unavailable");
    return;
  }

  canvas.setTextSize(4);
  canvas.setCursor(20, region.y + 37);
  canvas.print(report.temperatureC, 1);
  canvas.print(" C");
  drawLargeWeatherIcon(report.weatherCode, 423, region.y + 34);
  canvas.setTextSize(2);
  canvas.setCursor(20, region.y + 78);
  canvas.print(weatherDescription(report.weatherCode));
  canvas.setCursor(20, region.y + 103);
  canvas.print("Feels ");
  canvas.print(report.feelsLikeC, 0);
  canvas.print("C   Hum ");
  canvas.print(report.humidity);
  canvas.print("%");
  canvas.setCursor(20, region.y + 122);
  canvas.print("Wind ");
  canvas.print(report.windSpeedKmh, 0);
  canvas.print("km/h ");
  canvas.print(windDirectionName(report.windDirection));
  canvas.print("  Rain ");
  canvas.print(report.precipitationMm, 0);
  canvas.print("mm");

  canvas.drawFastHLine(20, region.y + 144, GLASS_H - 40, 0);
  const int16_t forecastY = region.y + 150;
  for (uint8_t i = 0; i < FORECAST_DAYS; i++) {
    const int16_t x = 16 + i * 71;
    canvas.setTextSize(2);
    canvas.setCursor(x + 17, forecastY);
    canvas.print(weekdayAbbreviation(report.forecast[i].date));
    drawWeatherIcon(canvas, report.forecast[i].weatherCode, x + 22,
                    forecastY + 20);
    String temperatures = String(report.forecast[i].highC, 0) + "/" +
                          String(report.forecast[i].lowC, 0);
    const uint8_t size = temperatures.length() <= 5 ? 2 : 1;
    canvas.setTextSize(size);
    canvas.setCursor(x + (71 - temperatures.length() * 6 * size) / 2,
                     forecastY + 52);
    canvas.print(temperatures);
  }

  canvas.setTextSize(2);
  canvas.setCursor(20, region.y + 239);
  canvas.print("OBS ");
  canvas.print(report.observedAt.substring(5, 10));
  canvas.print(" ");
  canvas.print(report.observedAt.substring(11, 16));
  canvas.setCursor(394, region.y + 239);
  canvas.print("HI/LO C");
}

static void drawRightText(const String &text, int16_t right, int16_t y) {
  canvas.setTextSize(2);
  canvas.setCursor(right - text.length() * 12, y);
  canvas.print(text);
}

static void drawStockQuote(const StockQuote &quote, int16_t y) {
  canvas.setTextSize(2);
  canvas.setCursor(20, y);
  canvas.print(quote.name);
  if (!quote.available) {
    drawRightText("unavailable", GLASS_H - 20, y);
    return;
  }
  if (quote.stale) {
    canvas.setCursor(162, y);
    canvas.print("!");
  }
  drawRightText(String(quote.price, 2), 340, y);
  const int16_t arrowX = 363;
  if (quote.changePercent > 0) {
    canvas.fillTriangle(arrowX, y + 12, arrowX + 6, y + 2,
                        arrowX + 12, y + 12, 0);
  } else if (quote.changePercent < 0) {
    canvas.fillTriangle(arrowX, y + 3, arrowX + 6, y + 13,
                        arrowX + 12, y + 3, 0);
  } else {
    canvas.drawFastHLine(arrowX, y + 8, 12, 0);
  }
  const String change = (quote.changePercent > 0 ? "+" : "") +
                        String(quote.changePercent, 2) + "%";
  drawRightText(change, GLASS_H - 20, y);
}

static void drawStocksWidget(const Dashboard &data,
                             const WidgetRegion &region) {
  canvas.setTextSize(2);
  canvas.setCursor(20, region.y + 10);
  canvas.print("MARKETS");
  if (data.sp500.stale || data.nasdaq.stale || data.nasdaq100.stale ||
      data.ta125.stale) {
    drawRightText("! STALE", GLASS_H - 20, region.y + 10);
  }
  drawStockQuote(data.sp500, region.y + 48);
  drawStockQuote(data.nasdaq, region.y + 92);
  drawStockQuote(data.nasdaq100, region.y + 136);
  drawStockQuote(data.ta125, region.y + 180);
  canvas.setTextSize(1);
  canvas.setCursor(20, region.y + 239);
  canvas.print("Yahoo Finance | USD except TA-125 (ILS)");
}

static uint8_t newsCodepointWidth(uint16_t codepoint) {
  if (NewsText::isControl(codepoint) ||
      NewsText::isCombiningMark(codepoint)) return 0;
  if (codepoint >= 0x05D0 && codepoint <= 0x05EA) return 16;
  return 12;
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
    const size_t runEnd = NewsText::ltrRunEnd(codepoints, index, end);
    if (runEnd > index) {
      const size_t runStart = index;
      index = runEnd;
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
    if (NewsText::isControl(codepoint) ||
        NewsText::isCombiningMark(codepoint)) continue;
    if (codepoint >= 0x05D0 && codepoint <= 0x05EA) {
      cursorX -= 16;
      const HebrewGlyph &glyph = HEBREW_GLYPHS[codepoint - 0x05D0];
      for (uint8_t row = 0; row < 22; row++) {
        for (uint8_t column = 0; column < 16; column++) {
          if (glyph.rows[row] & (0x8000 >> column)) {
            canvas.drawPixel(cursorX + column, y + row, 0);
          }
        }
      }
    } else {
      const uint16_t mapped = NewsText::displayPunctuation(codepoint);
      const uint8_t character = mapped >= 32 && mapped <= 126 ? mapped : '?';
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

    if (line + 1 == maxLines && nextStart < count) {
      int16_t width = 0;
      for (size_t i = lineStart; i < lineEnd; i++) {
        width += newsCodepointWidth(codepoints[i]);
      }
      while (lineEnd > lineStart && width + 36 > maxWidth) {
        width -= newsCodepointWidth(codepoints[--lineEnd]);
      }
    }
    const int16_t lineY = y + line * 23;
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
                                int16_t y, uint8_t maxLines,
                                const char *sourceLabel = nullptr) {
  canvas.setTextSize(2);
  String headline;
  if (sourceLabel != nullptr) {
    headline = sourceLabel;
    if (feed.stale) headline += "!";
    headline += ": ";
  }
  if (!feed.available) {
    headline += "Feed unavailable";
  } else if (index >= feed.count) {
    headline += "No recent headlines";
  } else {
    headline += feed.headlines[index];
  }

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

static void drawNewsLine(const NewsSource &source, uint8_t index, int16_t y,
                         bool showSource = false) {
  if (source.hebrew && source.feed.available && index < source.feed.count) {
    drawHebrewTextRightAligned(source.feed.headlines[index], GLASS_H - 20, y, 2);
  } else {
    drawEnglishHeadline(source.feed, index, y, 2,
                        showSource ? source.label : nullptr);
  }
}

static void drawNewsWidget(const Dashboard &data,
                           const WidgetRegion &region) {
  const NewsCategory &finance = data.newsCategories[0];
  const NewsCategory &news = data.newsCategories[1];
  const NewsSource &ynet = news.sources[0];
  canvas.setTextSize(2);
  canvas.setCursor(20, region.y + 10);
  canvas.print(finance.label);
  if (finance.sources[0].feed.stale || finance.sources[1].feed.stale) {
    drawRightText("! STALE", GLASS_H - 20, region.y + 10);
  }
  drawNewsLine(finance.sources[0], 0, region.y + 30, true);
  drawNewsLine(finance.sources[1], 0, region.y + 68, true);

  canvas.setTextSize(2);
  canvas.setCursor(20, region.y + 110);
  canvas.print(news.label);
  if (ynet.feed.stale) drawRightText("STALE", GLASS_H - 20, region.y + 110);
  drawNewsLine(ynet, 0, region.y + 130);
  canvas.drawFastHLine(20, region.y + 179, GLASS_H - 40, 0);
  drawNewsLine(ynet, 1, region.y + 184);

  canvas.setTextSize(1);
  canvas.setCursor(20, region.y + 247);
  canvas.print("MarketWatch | Google News | Ynet");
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
  dashboard.weather.stale = dashboard.weather.available;
  dashboard.sp500.stale = dashboard.sp500.available;
  dashboard.nasdaq.stale = dashboard.nasdaq.available;
  dashboard.nasdaq100.stale = dashboard.nasdaq100.available;
  dashboard.ta125.stale = dashboard.ta125.available;
  for (NewsCategory &category : dashboard.newsCategories) {
    for (uint8_t i = 0; i < category.sourceCount; i++) {
      NewsFeed &feed = category.sources[i].feed;
      feed.stale = feed.available;
    }
  }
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
    for (NewsCategory &category : dashboard.newsCategories) {
      for (uint8_t i = 0; i < category.sourceCount; i++) {
        fetchNewsFeed(category.sources[i]);
      }
    }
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

