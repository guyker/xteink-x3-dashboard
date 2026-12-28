// Xteink X3 dashboard firmware: boot, wake plan, buttons, the draw loop and
// deep sleep. Feeds are fetched by the worker in refresh.cpp, views are drawn by
// views.cpp, and the panel is driven by display.cpp; AGENTS.md has the map.
#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_sleep.h>
#include <esp_attr.h>
#include <esp_system.h>
#include <driver/gpio.h>
#include <freertos/queue.h>
#include "app_state.h"
#include "battery.h"
#include "config.h"
#include "dashboard.h"
#include "display.h"
#include "draw_common.h"
#include "navigation.h"
#include "refresh.h"
#include "retained_dashboard.h"
#include "retained_value.h"
#include "retained_weather.h"
#include "schedule.h"
#include "storage.h"
#include "sport.h"
#include "surf.h"
#include "trends.h"
#include "views.h"
#include "wake_plan.h"

// --- Shared state (declared in app_state.h) --------------------------------

SemaphoreHandle_t dashboardMutex;
Dashboard dashboard;
Dashboard refreshData;
uint32_t dashboardGeneration = 0;
bool refreshComplete = false;
bool forceRefresh = false;
RTC_DATA_ATTR FetchStatus fetchState;
RTC_DATA_ATTR int scheduleOffset = 120;

// --- Kept across deep sleep -------------------------------------------------
// No initialization on reset: the checksum guards the retained RTC contents.
// NoInit keeps boot-time constructors from overwriting them (see retained_value.h).
RTC_NOINIT_ATTR static RetainedValue::NoInit<Retained::Snapshot> retainedStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<RetainedValue::Snapshot<WeatherFetchTime>> weatherFetchStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<Sport::Snapshot> sportStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<Surf::Snapshot> surfStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<RetainedValue::Snapshot<Trends::Report>> trendsStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<Prediction::Snapshot> predictionStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<RetainedValue::Snapshot<FeedProblems>> feedProblemsStorage;
// The view last shown, so every deep-sleep wake returns to it.
RTC_NOINIT_ATTR static RetainedValue::NoInit<RetainedValue::Snapshot<Navigation::State>> navigationStorage;
static Retained::Snapshot &retainedSnapshot = retainedStorage.value;
static RetainedValue::Snapshot<WeatherFetchTime> &weatherFetchSnapshot = weatherFetchStorage.value;
static Sport::Snapshot &sportSnapshot = sportStorage.value;
static Surf::Snapshot &surfSnapshot = surfStorage.value;
static RetainedValue::Snapshot<Trends::Report> &trendsSnapshot = trendsStorage.value;
static RetainedValue::Snapshot<FeedProblems> &feedProblemsSnapshot = feedProblemsStorage.value;
static RetainedValue::Snapshot<Navigation::State> &navigationSnapshot = navigationStorage.value;
// The same snapshots on the microSD card (storage.h). The ids are stored on the
// card: give a new or re-laid-out snapshot a new id instead of reusing one.
static const Storage::Slot STORAGE_SLOTS[] = {
    {1, &retainedStorage.value, sizeof(retainedStorage.value)},
    {2, &weatherFetchStorage.value, sizeof(weatherFetchStorage.value)},
    {3, &sportStorage.value, sizeof(sportStorage.value)},
    {4, &surfStorage.value, sizeof(surfStorage.value)},
    {5, &trendsStorage.value, sizeof(trendsStorage.value)},
    {6, &predictionStorage.value, sizeof(predictionStorage.value)},
    {7, &feedProblemsStorage.value, sizeof(feedProblemsStorage.value)},
    {8, &navigationStorage.value, sizeof(navigationStorage.value)},
};
static constexpr uint16_t STORAGE_SLOT_COUNT = sizeof(STORAGE_SLOTS) / sizeof(STORAGE_SLOTS[0]);

// --- Loop and button state --------------------------------------------------

static Navigation::State navigation;
static Navigation::State shownNavigation;
static bool hasShownNavigation = false;
static Navigation::Debouncer primaryButton, secondaryButton;
static QueueHandle_t buttonQueue;
static bool redrawPending = true;
static uint32_t renderedGeneration = 0;
static bool interactiveSession = false;
static uint32_t lastInteractionMillis = 0;
static uint32_t lastSleepErrorMillis = 0;
static bool sleepError = false;
static bool refreshStarted = false;  // This wake fetched (or tried to).
// A cold boot restored from the card draws that state once before the refresh ends.
static bool showSavedFirst = false;

// --- Buttons, battery and sleep ---------------------------------------------

static void sampleButtons(QueueHandle_t queue) {
  const uint32_t now = millis();
  const Navigation::Action actions[] = {
      primaryButton.update(Navigation::decodePrimary(analogRead(1)), now),
      secondaryButton.update(Navigation::decodeSecondary(analogRead(2)), now)};
  for (Navigation::Action action : actions) {
    if (action != Navigation::Action::None && xQueueSend(queue, &action, 0) != pdPASS)
      Serial.println("Navigation warning: button queue full; action dropped.");
  }
}

static void buttonTask(void *) {
  // Sleep between samples so SPI and network work can run on the same core.
  for (;;) {
    sampleButtons(buttonQueue);
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

static bool buttonsSampledInBackground = false;

static void pollButtons() {
  if (!buttonsSampledInBackground) sampleButtons(buttonQueue);
  Navigation::Action action;
  while (xQueueReceive(buttonQueue, &action, 0) == pdPASS) {
    interactiveSession = true;
    lastInteractionMillis = millis();
    const bool changed = Navigation::apply(navigation, action);
    Serial.printf("Navigation: action %u at %lu ms -> %s.\n", static_cast<unsigned>(action),
                  static_cast<unsigned long>(lastInteractionMillis), viewName(navigation.view));
    if (changed) redrawPending = true;
  }
}

static bool readGaugeWord(uint8_t reg, uint16_t &value) {
  Wire.beginTransmission(Battery::GAUGE_ADDRESS);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(Battery::GAUGE_ADDRESS, static_cast<uint8_t>(2)) < 2) {
    while (Wire.available()) Wire.read();
    return false;
  }
  const uint8_t low = Wire.read();
  value = low | static_cast<uint16_t>(Wire.read()) << 8;
  return true;
}

static Battery::Reading readBattery() {
  Battery::Reading reading;
  if (!Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000)) {
    Serial.println("Battery: I2C bus unavailable.");
    return reading;
  }
  Wire.setTimeOut(6);
  uint16_t charge = 0, current = 0;
  if (readGaugeWord(Battery::REG_STATE_OF_CHARGE, charge) &&
      readGaugeWord(Battery::REG_CURRENT, current))
    reading = Battery::decode(charge, current);
  Wire.end();
  if (Battery::known(reading))
    Serial.printf("Battery: %d%%, %d mA%s.\n", reading.percent,
                  static_cast<int16_t>(current), reading.charging ? ", charging" : "");
  else
    Serial.println("Battery: fuel gauge unavailable.");
  return reading;
}

static void enterDeepSleep() {
  if (digitalRead(PIN_POWER) == LOW) return;
  if (sleepError && millis() - lastSleepErrorMillis < 5000) return;
  sleepError = false;
  const uint64_t seconds = sleepSeconds(refreshStarted);
  esp_err_t result = esp_sleep_enable_timer_wakeup(seconds * 1000000ULL);
  if (result == ESP_OK)
    result = esp_deep_sleep_enable_gpio_wakeup(1ULL << PIN_POWER,
                                                ESP_GPIO_WAKEUP_GPIO_LOW);
  if (result != ESP_OK) {
    Serial.printf("Sleep error: could not configure wake sources: %s.\n",
                  esp_err_to_name(result));
    sleepError = true;
    lastSleepErrorMillis = millis();
    return;
  }
  if (dashboardMutex != nullptr) {
    xSemaphoreTake(dashboardMutex, portMAX_DELAY);
    saveRetainedDashboard(dashboard, retainedSnapshot, weatherFetchSnapshot);
    Sport::save(sportSnapshot, dashboard.sport);
    Surf::save(surfSnapshot, dashboard.surf);
    RetainedValue::save(trendsSnapshot, dashboard.trends);
    RetainedValue::save(predictionStorage.value, dashboard.prediction);
    RetainedValue::save(feedProblemsSnapshot, dashboard.feedProblems);
    xSemaphoreGive(dashboardMutex);
  }
  if (buttonQueue && uxQueueMessagesWaiting(buttonQueue) != 0) return;
  if (hasShownNavigation) RetainedValue::save(navigationSnapshot, shownNavigation);
  if (dashboardMutex != nullptr) Storage::save(STORAGE_SLOTS, STORAGE_SLOT_COUNT);
  if (WiFi.getMode() != WIFI_OFF && !WiFi.mode(WIFI_OFF))
    Serial.println("Sleep warning: Wi-Fi shutdown failed.");
  Serial.printf("Sleeping for %u seconds; Power wakes the dashboard.\n",
                static_cast<unsigned>(seconds));
  Serial.flush();
  esp_deep_sleep_start();
}

static void showStartingScreen() {
  canvas.fillScreen(1);
  canvas.setFont(nullptr);
  canvas.setTextColor(0);
  canvas.setTextWrap(false);
  canvas.setTextSize(3);
  canvas.setCursor(30, 80);
  canvas.println("X3 DASHBOARD");
  canvas.setTextSize(2);
  canvas.setCursor(30, 130);
  canvas.println("Starting...");
  if (showCanvas()) {
    // The retained dashboard is no longer on the glass after a cold start.
    navigationSnapshot.magic = 0;
  }
}

void setup() {
  Serial.begin(115200);
  Serial.printf("X3 landscape dashboard boot; reset reason %d, wake cause %d.\n",
                static_cast<int>(esp_reset_reason()),
                static_cast<int>(esp_sleep_get_wakeup_cause()));
  pinMode(PIN_POWER, INPUT_PULLUP);
  analogReadResolution(12);
  initializeDisplay();
  dashboardMutex = xSemaphoreCreateMutex();
  if (dashboardMutex == nullptr) {
    Serial.println("Fatal: could not create dashboard mutex.");
    return;
  }
  const esp_sleep_wakeup_cause_t wake = esp_sleep_get_wakeup_cause();
  const bool deepWake = wake == ESP_SLEEP_WAKEUP_TIMER || wake == ESP_SLEEP_WAKEUP_GPIO;
  // After a cold boot or power loss, the card's copy replaces the lost RTC snapshots.
  const bool fromCard = !deepWake && Storage::load(STORAGE_SLOTS, STORAGE_SLOT_COUNT);
  const bool retained = deepWake || fromCard;
  if (!retained) showStartingScreen();
  const bool restored = retained &&
      restoreRetainedDashboard(dashboard, retainedSnapshot, weatherFetchSnapshot);
  const bool usableCache = restored && WakePlan::usableWeather(
      dashboard.weather.available, dashboard.hourly.available, dashboard.hourly.count);
  const bool sportRestored = retained && Sport::restore(sportSnapshot, dashboard.sport);
  const bool surfRestored = retained && Surf::restore(surfSnapshot, dashboard.surf);
  const bool trendsRestored = retained &&
      RetainedValue::restore(trendsSnapshot, dashboard.trends) &&
      Trends::valid(dashboard.trends);
  if (!trendsRestored) dashboard.trends = {};
  const bool predictionRestored = retained &&
      RetainedValue::restore(predictionStorage.value, dashboard.prediction) &&
      Prediction::valid(dashboard.prediction);
  if (!predictionRestored) dashboard.prediction = {};
  FeedProblems savedProblems;
  if (retained && RetainedValue::restore(feedProblemsSnapshot, savedProblems) &&
      savedProblems.sport <= Sport::Problem::BadData &&
      savedProblems.surf <= Sport::Problem::BadData &&
      savedProblems.trends <= Sport::Problem::BadData &&
      savedProblems.prediction <= Sport::Problem::BadData)
    dashboard.feedProblems = savedProblems;
  Navigation::State savedView;
  const bool viewRestored = retained && RetainedValue::restore(navigationSnapshot, savedView) &&
                            Navigation::valid(savedView);
  if (viewRestored) {
    navigation = shownNavigation = savedView;
    hasShownNavigation = true;
  }
  if (retained)
    Serial.printf("Wake: %s; retained dashboard %s; sport %s; surf %s; trends %s; prediction %s; view %s.\n",
                  !deepWake ? "boot, from the card" :
                  wake == ESP_SLEEP_WAKEUP_TIMER ? "timer" : "Power",
                  restored ? "restored" : "unavailable",
                  sportRestored ? "restored" : "unavailable",
                  surfRestored ? "restored" : "unavailable",
                  trendsRestored ? "restored" : "unavailable",
                  predictionRestored ? "restored" : "unavailable",
                  viewRestored ? "restored" : "unavailable");
  if (fromCard) {
    // Its age is unknown until the first fetch sets the clock.
    markDashboardStale(dashboard);
    showSavedFirst = true;
  }
  dashboard.battery = readBattery();
  dashboard.fetch = fetchState;
  interactiveSession = wake == ESP_SLEEP_WAKEUP_GPIO;
  lastInteractionMillis = millis();
  const WakePlan::Wake kind = wake == ESP_SLEEP_WAKEUP_TIMER ? WakePlan::Wake::Timer :
                              wake == ESP_SLEEP_WAKEUP_GPIO ? WakePlan::Wake::Power :
                                                              WakePlan::Wake::Boot;
  static StaticQueue_t buttonQueueStorage;
  constexpr UBaseType_t BUTTON_QUEUE_LENGTH = 32;
  static uint8_t queuedButtons[BUTTON_QUEUE_LENGTH * sizeof(Navigation::Action)];
  buttonQueue = xQueueCreateStatic(BUTTON_QUEUE_LENGTH, sizeof(Navigation::Action),
                                  queuedButtons, &buttonQueueStorage);
  buttonsSampledInBackground =
      xTaskCreate(buttonTask, "dashboard-input", 3072, nullptr, 2, nullptr) == pdPASS;
  if (!buttonsSampledInBackground)
    Serial.println("Navigation error: input task unavailable; sampling between refreshes.");
  const WakePlan::Plan plan = WakePlan::plan(kind, usableCache, X3_REFRESH_ON_POWER != 0);
  Serial.printf("Refresh: %s.\n", !plan.refresh ? "none (retained data)" :
                                  plan.forceAll ? "all dashboards" : "scheduled");
  refreshStarted = plan.refresh;
  if (!plan.refresh) {
    refreshComplete = true;
    return;
  }
  forceRefresh = plan.forceAll;
  // No cached content to show yet: draw on navigation or when the worker finishes.
  if (interactiveSession && !usableCache && !dashboard.sport.available &&
      !dashboard.surf.available && !dashboard.trends.available && !dashboard.prediction.available)
    redrawPending = false;
  refreshData = dashboard;
  if (xTaskCreate(refreshTask, "dashboard-fetch", 12288, nullptr, 1, nullptr) != pdPASS) {
    Serial.println("Refresh error: could not start dashboard refresh task.");
    markDashboardStale(dashboard);
    recordRefresh(Schedule::Status::WorkerUnavailable, dashboard.fetch, scheduleOffset);
    fetchState = dashboard.fetch;
    redrawPending = true;
    refreshComplete = true;
  }
}

void loop() {
  if (dashboardMutex == nullptr) {
    enterDeepSleep();
    delay(1000);
    return;
  }
  pollButtons();
  const bool panelReady = displayReady();
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  const bool dataChanged = dashboardGeneration != renderedGeneration;
  // Each panel update is a slow full refresh, so a refresh started by Power
  // redraws once when it finishes, not after every feed; buttons still redraw.
  if (panelReady && (refreshComplete || interactiveSession || showSavedFirst) &&
      (redrawPending || (dataChanged && refreshComplete))) {
    if (displayRetrying()) {
      xSemaphoreGive(dashboardMutex);
      resetDisplayAfterFailure();
      xSemaphoreTake(dashboardMutex, portMAX_DELAY);
    }
    const uint32_t generation = dashboardGeneration;
    canvas.setFont(nullptr);
    canvas.setTextSize(1);
    canvas.setTextWrap(false);
    canvas.fillScreen(1);
    Serial.printf("Display: rendering %s.\n", viewName(navigation.view));
    drawView(dashboard, navigation.view);
    xSemaphoreGive(dashboardMutex);
    if (showCanvas()) {
      renderedGeneration = generation;
      redrawPending = false;
      showSavedFirst = false;
      shownNavigation = navigation;
      hasShownNavigation = true;
    } else {
      redrawPending = true;
    }
  } else {
    xSemaphoreGive(dashboardMutex);
  }
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  const bool current = !redrawPending && dashboardGeneration == renderedGeneration;
  const bool ready = refreshComplete && (current || displayExhausted()) &&
      uxQueueMessagesWaiting(buttonQueue) == 0 &&
      (!interactiveSession || millis() - lastInteractionMillis >= X3_INTERACTIVE_IDLE_MS);
  xSemaphoreGive(dashboardMutex);
  if (ready) enterDeepSleep();
  delay(10);
}
