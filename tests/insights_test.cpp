#include <cassert>
#include <cmath>
#include <cstring>
#include "../src/insights.h"

using namespace Insights;

static void testAqiDriver() {
  float subindices[AQI_POLLUTANTS] = {106, 34, 55, NAN, 2, 1};
  assert(aqiDriver(106, subindices) == AqiPollutant::Pm25);
  assert(aqiDriver(NAN, subindices) == AqiPollutant::None);
  assert(aqiDriver(105, subindices) == AqiPollutant::None);
  assert(aqiDriver(107, subindices) == AqiPollutant::None);
  subindices[2] = 106;
  assert(aqiDriver(106, subindices) == AqiPollutant::None);
  subindices[2] = 155;
  assert(aqiDriver(155, subindices) == AqiPollutant::Ozone);
}

static bool has(const Alerts &alerts, const char *text) {
  for (uint8_t i = 0; i < alerts.count; i++)
    if (strcmp(alerts.text[i], text) == 0) return true;
  return false;
}

static void testAlerts() {
  Alerts out;
  Conditions calm;
  calm.outlookKnown = true;
  calm.dustKnown = true;
  calm.humidity = 50;
  alerts(calm, out);
  assert(out.count == 0);

  Conditions c = calm;
  c.temperatureTag = "Hot";
  c.wetBulb = 27;
  c.capeMax = 1200;
  c.rain24h = 24.4f;
  c.wetNow = true;
  c.visibilityM = 800;
  c.gust = 55;
  c.dusty = true;
  c.aqi = 160;
  c.pollen[1] = 60;  // Grass over its limit; olive below.
  c.pollen[0] = 10;
  c.uvNow = 5;
  c.uvNext = 8.2f;
  c.dewPoint = 23;
  c.humidity = 20;
  alerts(c, out);
  // Severe alerts come first; each level keeps its priority order.
  const char *expected[] = {"Fog 800 m", "Gusts 55 km/h", "Unhealthy air", "UV very high",
                            "Hot", "Heat stress", "Storm risk", "Heavy rain 24 mm", "Wet",
                            "Dusty", "Grass pollen", "Muggy", "Dry air"};
  assert(out.count == sizeof(expected) / sizeof(expected[0]));
  for (uint8_t i = 0; i < out.count; i++) {
    assert(strcmp(out.text[i], expected[i]) == 0);
    assert(out.severe[i] == (i < 4));
  }
  c.temperatureSevere = true;
  alerts(c, out);
  assert(strcmp(out.text[0], "Hot") == 0 && out.severe[0]);
  // With a known concentration the dust pill names its level.
  assert(strcmp(dustLevel(50), "Light dust") == 0 && strcmp(dustLevel(100), "Moderate dust") == 0);
  assert(strcmp(dustLevel(499), "Heavy dust") == 0 && strcmp(dustLevel(500), "Severe dust") == 0);

  // Upper bands, alternatives and boundaries.
  c = calm;
  c.wetBulb = 28;
  c.storm = true;  // The verdict already says so.
  c.capeMax = 3000;
  c.rain24h = 50;
  c.visibilityM = 1500;
  c.aqi = 101;
  c.uvNow = 6;
  c.humidity = 26;
  alerts(c, out);
  assert(has(out, "Heat danger") && !has(out, "Storm risk"));
  assert(has(out, "Very heavy rain 50 mm") && has(out, "Visibility 1.5 km"));
  // UV 6-7 no longer raises an alert.
  assert(has(out, "Poor air") && !has(out, "UV high") && !has(out, "Dry air"));

  c = calm;
  c.rain24h = 19.9f;
  c.rainNextHour = 8;
  c.visibilityM = 2000;
  c.aqi = 100;
  alerts(c, out);
  assert(out.count == 1 && has(out, "Downpour"));

  // Kfar Saba tuning: dew point 22.9 C is not muggy; hot and dry is a sharav.
  c = calm;
  c.dewPoint = 22.9f;
  c.rainNextHour = 7.9f;
  c.humidity = 20;
  c.feelsLike = 30;
  alerts(c, out);
  assert(out.count == 1 && has(out, "Sharav"));
  c.feelsLike = 29.9f;
  alerts(c, out);
  assert(out.count == 1 && has(out, "Dry air"));

  // Rapid changes: a 4 C swing within the hour, a 3 hPa fall over three hours.
  c = calm;
  c.temperatureChange = -4;
  c.pressureChange = -3;
  alerts(c, out);
  assert(out.count == 2 && has(out, "Cooling fast") && has(out, "Pressure falling fast"));
  c.temperatureChange = 4;
  c.pressureChange = 3;
  alerts(c, out);
  assert(out.count == 1 && has(out, "Warming fast"));
  c.temperatureChange = -3.9f;
  c.pressureChange = -2.9f;
  alerts(c, out);
  assert(out.count == 0);

  // "Air ?" only when the outlook is known and dust could not be checked.
  c = calm;
  c.dustKnown = false;
  alerts(c, out);
  assert(out.count == 1 && has(out, "Air ?"));
  c.outlookKnown = false;
  alerts(c, out);
  assert(out.count == 0);

  // Bounded list and text.
  Alerts full;
  for (int i = 0; i < MAX_ALERTS + 3; i++) full.add("Alert %d with a deliberately long label", i);
  assert(full.count == MAX_ALERTS && strlen(full.text[0]) == ALERT_TEXT - 1);
}

static void testAirQuality() {
  assert(strcmp(aqiCategory(50), "good") == 0);
  assert(strcmp(aqiCategory(51), "moderate") == 0);
  assert(strcmp(aqiCategory(150), "poor") == 0);
  assert(strcmp(aqiCategory(200), "unhealthy") == 0);
  assert(strcmp(aqiCategory(300), "very unhealthy") == 0);
  assert(strcmp(aqiCategory(301), "hazardous") == 0);
  assert(strcmp(aqiCategory(NAN), "") == 0);

  assert(strcmp(uvCategory(2.4f), "low") == 0);
  assert(strcmp(uvCategory(2.5f), "moderate") == 0);
  assert(strcmp(uvCategory(7), "high") == 0);
  assert(strcmp(uvCategory(10.4f), "very high") == 0);
  assert(strcmp(uvCategory(11), "extreme") == 0);
  assert(strcmp(uvCategory(NAN), "") == 0);

  float hours[24];
  for (float &h : hours) h = 60;
  assert(aqiTrendIndex(60, hours, 24) == -1);
  hours[5] = 79;
  assert(aqiTrendIndex(60, hours, 24) == -1);
  hours[5] = 85;
  hours[9] = 30;  // Larger move down wins.
  assert(aqiTrendIndex(60, hours, 24) == 9);
  hours[20] = 200;  // Beyond the 18-hour window.
  assert(aqiTrendIndex(60, hours, 24) == 9);
  hours[9] = NAN;
  assert(aqiTrendIndex(60, hours, 24) == 5);
  assert(aqiTrendIndex(NAN, hours, 24) == -1);
}

static void testNextHourTrends() {
  assert(trend(70, 40, CHANCE_TREND_POINTS) == Trend::Down);
  assert(trend(30, 40, CHANCE_TREND_POINTS) == Trend::Up);
  assert(trend(35, 40, CHANCE_TREND_POINTS) == Trend::Steady);
  assert(trend(NAN, 40, CHANCE_TREND_POINTS) == Trend::Steady);
  Trend t;
  assert(rainIntensity(0, 0.05f, t) == nullptr);
  assert(strcmp(rainIntensity(0, 0.4f, t), "Rain starting") == 0 && t == Trend::Up);
  assert(strcmp(rainIntensity(0.5f, 0, t), "Rain ending") == 0 && t == Trend::Down);
  assert(strcmp(rainIntensity(0.4f, 1.2f, t), "Heavier rain") == 0 && t == Trend::Up);
  assert(strcmp(rainIntensity(1.2f, 0.4f, t), "Lighter rain") == 0 && t == Trend::Down);
  assert(strcmp(rainIntensity(0.2f, 0.3f, t), "Steady rain") == 0 && t == Trend::Steady);
  assert(rainIntensity(NAN, 1, t) == nullptr);

  bool sunset = false;
  int minutes = 0;
  assert(sunCountdown(16 * 60, 6 * 60, 17 * 60, sunset, minutes) && sunset && minutes == 60);
  assert(!sunCountdown(16 * 60, 6 * 60, 17 * 60 + 1, sunset, minutes));
  assert(sunCountdown(5 * 60 + 33, 6 * 60, 17 * 60, sunset, minutes) && !sunset && minutes == 27);
  assert(!sunCountdown(17 * 60, 6 * 60, 17 * 60, sunset, minutes));
  assert(!sunCountdown(-1, 6 * 60, 17 * 60, sunset, minutes));
}

static void testSeries() {
  const float values[] = {NAN, 1, 3.5f, NAN, 3.5f, 0};
  assert(peakIndex(values, 6) == 2);
  assert(peakIndex(values, 1) == -1);
  assert(fabsf(total(values, 6) - 8) < 1e-6f);
  assert(std::isnan(total(values, 1)));
  assert(maximum(values, 6) == 3.5f);
  assert(std::isnan(maximum(values, 1)));
}

static void testRainSummary() {
  const char clocks[6][6] = {"12:00", "13:00", "14:00", "15:00", "16:00", "17:00"};
  char out[64];
  float rain[] = {90, 10, 20, 30, 10, 0};  // The current hour does not count as a peak.
  rainSummary(rain, clocks, 6, out, sizeof(out));
  assert(strcmp(out, "Mostly dry for the next 24 hours") == 0);
  // A dry window names the first later day with likely rain, if any.
  rainSummary(rain, clocks, 6, out, sizeof(out), "Mon", 100);
  assert(strcmp(out, "Dry for 24 h, rain Mon 100%") == 0);
  rainSummary(rain, clocks, 6, out, sizeof(out), "Mon", 30);
  assert(strcmp(out, "Mostly dry for the next 24 hours") == 0);
  float later[] = {0, 10, 45, 80, 30, NAN};
  rainSummary(later, clocks, 6, out, sizeof(out));
  assert(strcmp(out, "Rain from 14:00, peak 80% at 15:00") == 0);
  float single[] = {0, 10, 20, 70, NAN, 0};
  rainSummary(single, clocks, 6, out, sizeof(out));
  assert(strcmp(out, "Rain likely around 15:00 (70%)") == 0);
  float now[] = {NAN, 60, 75, 20, 0, 0};
  rainSummary(now, clocks, 6, out, sizeof(out));
  assert(strcmp(out, "Rain now, peak 75% at 14:00") == 0);
}

static void testDaylightAndTrend() {
  char out[48];
  assert(daylightText(36180, 36191, false, out, sizeof(out)));
  assert(strcmp(out, "Daylight 10 h 03 min, +11 s") == 0);
  assert(daylightText(36180, 36060, true, out, sizeof(out)));
  assert(strcmp(out, "Day 10 h 03, -2 min") == 0);
  assert(!daylightText(NAN, 36000, false, out, sizeof(out)));

  assert(notableChange(20, 18) && notableChange(20, 22.4f));
  assert(!notableChange(20, 21.9f) && !notableChange(NAN, 25));

  assert(!sunshineTomorrow(600, 1000, true));
  assert(sunshineTomorrow(1001, 1000, false));
  assert(!sunshineTomorrow(300, 1000, false));  // Before sunrise: still today.
  assert(sunshineTomorrow(-1, -1, false) && !sunshineTomorrow(-1, -1, true));
}

static void testFitRow() {
  auto plus = [](uint8_t) { return static_cast<int16_t>(40); };
  const int16_t widths[] = {100, 100, 100};
  assert(fitRow(widths, 3, 316, 8, plus) == 3);    // 100+8+100+8+100.
  assert(fitRow(widths, 3, 315, 8, plus) == 2);    // "+1" fits after two.
  assert(fitRow(widths, 3, 256, 8, plus) == 2);    // 216 + 40 = 256.
  assert(fitRow(widths, 3, 255, 8, plus) == 1);    // Drop one to fit "+2".
  assert(fitRow(widths, 0, 100, 8, plus) == 0);
  const int16_t wide[] = {300};
  assert(fitRow(wide, 1, 100, 8, plus) == 0);
}

int main() {
  testAqiDriver();
  testAlerts();
  testAirQuality();
  testNextHourTrends();
  testSeries();
  testRainSummary();
  testDaylightAndTrend();
  testFitRow();
}
