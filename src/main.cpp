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
#include "diary_store.h"
#include "display.h"
#include "draw_common.h"
#include "navigation.h"
#include "refresh.h"
#include "retained_dashboard.h"
#include "retained_value.h"
#include "retained_weather.h"
#include "schedule.h"
#include "sport.h"
#include "surf.h"
#include "then_here_store.h"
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
Diary::Session diarySession;

// --- Kept across deep sleep -------------------------------------------------
// No initialization on reset: the checksum guards the retained RTC contents.
// NoInit keeps boot-time constructors from overwriting them (see retained_value.h).
RTC_NOINIT_ATTR static RetainedValue::NoInit<Retained::Snapshot> retainedStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<RetainedValue::Snapshot<WeatherFetchTime>> weatherFetchStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<Sport::Snapshot> sportStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<Surf::Snapshot> surfStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<RetainedValue::Snapshot<Trends::Report>> trendsStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<Prediction::Snapshot> predictionStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<Markets::Snapshot> marketsStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<Tech::Snapshot> techStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<Wsl::Snapshot> wslStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<RetainedValue::Snapshot<FeedProblems>> feedProblemsStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<RetainedValue::Snapshot<int64_t>> steadyWakeStorage;
RTC_NOINIT_ATTR static RetainedValue::NoInit<RetainedValue::Snapshot<uint32_t>> profileStorage;
// The view last shown, so every deep-sleep wake returns to it.
RTC_NOINIT_ATTR static RetainedValue::NoInit<RetainedValue::Snapshot<Navigation::State>> navigationStorage;
static Retained::Snapshot &retainedSnapshot = retainedStorage.value;
static RetainedValue::Snapshot<WeatherFetchTime> &weatherFetchSnapshot = weatherFetchStorage.value;
static Sport::Snapshot &sportSnapshot = sportStorage.value;
static Surf::Snapshot &surfSnapshot = surfStorage.value;
static RetainedValue::Snapshot<Trends::Report> &trendsSnapshot = trendsStorage.value;
static RetainedValue::Snapshot<FeedProblems> &feedProblemsSnapshot = feedProblemsStorage.value;
static RetainedValue::Snapshot<Navigation::State> &navigationSnapshot = navigationStorage.value;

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
    xSemaphoreTake(dashboardMutex, portMAX_DELAY);
    const uint8_t pages = viewPages(dashboard, navigation.view);
    xSemaphoreGive(dashboardMutex);
    const Navigation::View before = navigation.view;
    const bool changed = Navigation::apply(navigation, action, pages);
    Serial.printf("Navigation: action %u at %lu ms -> %s.\n", static_cast<unsigned>(action),
                  static_cast<unsigned long>(lastInteractionMillis), viewName(navigation.view));
    if (changed) {
      if (navigation.view != before) DiaryStore::opened(navigation.view);
      else Serial.printf("Navigation: page %u of %u.\n", navigation.page + 1U, pages);
      redrawPending = true;
    }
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

static void holdPowerLatchAwake() {
#if X3_HOLD_POWER_LATCH
  // Set the level before releasing the hold kept from sleep, so the pad never dips.
  gpio_set_level(PIN_POWER_LATCH, 1);
  gpio_set_direction(PIN_POWER_LATCH, GPIO_MODE_OUTPUT);
  gpio_hold_dis(PIN_POWER_LATCH);
#endif
}

static void holdPowerLatchAsleep() {
#if X3_HOLD_POWER_LATCH
  gpio_set_level(PIN_POWER_LATCH, 1);
  gpio_hold_en(PIN_POWER_LATCH);
  gpio_deep_sleep_hold_en();
#endif
}

static void enterDeepSleep() {
  if (digitalRead(PIN_POWER) == LOW) return;
  if (sleepError && millis() - lastSleepErrorMillis < 5000) return;
  sleepError = false;
  int64_t steadyWakeAt = 0;
  if (dashboardMutex != nullptr) {
    xSemaphoreTake(dashboardMutex, portMAX_DELAY);
    if (!redrawPending && dashboardGeneration == renderedGeneration)
      steadyWakeAt = dashboard.steadyWakeAt;
    saveRetainedDashboard(dashboard, retainedSnapshot, weatherFetchSnapshot);
    Sport::save(sportSnapshot, dashboard.sport);
    Surf::save(surfSnapshot, dashboard.surf);
    RetainedValue::save(trendsSnapshot, dashboard.trends);
    RetainedValue::save(predictionStorage.value, dashboard.prediction);
    RetainedValue::save(marketsStorage.value, dashboard.markets);
    RetainedValue::save(techStorage.value, dashboard.tech);
    RetainedValue::save(wslStorage.value, dashboard.wsl);
    RetainedValue::save(feedProblemsSnapshot, dashboard.feedProblems);
    RetainedValue::save(profileStorage.value, DeviceProfile::ID);
    xSemaphoreGive(dashboardMutex);
  }
  if (buttonQueue && uxQueueMessagesWaiting(buttonQueue) != 0) return;
  const uint64_t seconds = sleepSeconds(refreshStarted, steadyWakeAt);
  esp_err_t result = esp_sleep_enable_timer_wakeup(seconds * 1000000ULL);
  if (result == ESP_OK)
    result = esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(
        1ULL << PIN_POWER, ESP_GPIO_WAKEUP_GPIO_LOW);
  if (result != ESP_OK) {
    Serial.printf("Sleep error: could not configure wake sources: %s.\n",
                  esp_err_to_name(result));
    sleepError = true;
    lastSleepErrorMillis = millis();
    return;
  }
  RetainedValue::save(steadyWakeStorage.value, steadyWakeAt);
  if (hasShownNavigation) RetainedValue::save(navigationSnapshot, shownNavigation);
  if (WiFi.getMode() != WIFI_OFF && !WiFi.mode(WIFI_OFF))
    Serial.println("Sleep warning: Wi-Fi shutdown failed.");
  if (dashboardMutex) DiaryStore::finish(dashboard.battery, diarySession);
  Serial.printf("Sleeping for %u seconds; Power wakes the dashboard.\n",
                static_cast<unsigned>(seconds));
  Serial.flush();
  holdPowerLatchAsleep();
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
  holdPowerLatchAwake();
  Serial.begin(115200);
#ifdef X3_EMULATOR_IMAGE
  Serial.println("X3 stock emulator image");
#endif
  const uint32_t wakeCauses = esp_sleep_get_wakeup_causes();
  // Keep the old single-cause API's timer priority when both sources fired.
  auto wake = ESP_SLEEP_WAKEUP_UNDEFINED;
  if (wakeCauses & (1UL << ESP_SLEEP_WAKEUP_TIMER))
    wake = ESP_SLEEP_WAKEUP_TIMER;
  else if (wakeCauses & (1UL << ESP_SLEEP_WAKEUP_GPIO))
    wake = ESP_SLEEP_WAKEUP_GPIO;
  Serial.printf("X3 landscape dashboard boot; reset reason %d, wake cause %d.\n",
                static_cast<int>(esp_reset_reason()), static_cast<int>(wake));
  pinMode(PIN_POWER, INPUT_PULLUP);
  analogReadResolution(12);
  initializeDisplay();
  dashboardMutex = xSemaphoreCreateMutex();
  if (dashboardMutex == nullptr) {
    Serial.println("Fatal: could not create dashboard mutex.");
    return;
  }
  uint32_t retainedProfile;
  const bool deepWake = wake != ESP_SLEEP_WAKEUP_UNDEFINED &&
      RetainedValue::restore(profileStorage.value, retainedProfile) &&
      retainedProfile == DeviceProfile::ID;
  if (!deepWake) {
    fetchState = {};
    showStartingScreen();
  }
  const bool restored = deepWake &&
      restoreRetainedDashboard(dashboard, retainedSnapshot, weatherFetchSnapshot);
  const bool usableCache = restored && WakePlan::usableWeather(
      dashboard.weather.available, dashboard.hourly.available, dashboard.hourly.count);
  const bool sportRestored = deepWake && Sport::restore(sportSnapshot, dashboard.sport);
  const bool surfRestored = deepWake && Surf::restore(surfSnapshot, dashboard.surf);
  const bool trendsRestored = deepWake &&
      RetainedValue::restore(trendsSnapshot, dashboard.trends) &&
      Trends::valid(dashboard.trends);
  if (!trendsRestored) dashboard.trends = {};
  const bool predictionRestored = deepWake &&
      RetainedValue::restore(predictionStorage.value, dashboard.prediction) &&
      Prediction::valid(dashboard.prediction);
  if (!predictionRestored) dashboard.prediction = {};
  const bool marketsRestored = deepWake &&
      RetainedValue::restore(marketsStorage.value, dashboard.markets) &&
      Markets::valid(dashboard.markets);
  if (!marketsRestored) dashboard.markets = {};
  const bool techRestored = deepWake &&
      RetainedValue::restore(techStorage.value, dashboard.tech) && Tech::valid(dashboard.tech);
  if (!techRestored) dashboard.tech = {};
  const bool wslRestored = deepWake &&
      RetainedValue::restore(wslStorage.value, dashboard.wsl) && Wsl::valid(dashboard.wsl);
  if (!wslRestored) dashboard.wsl = {};
  FeedProblems savedProblems;
  if (deepWake && RetainedValue::restore(feedProblemsSnapshot, savedProblems) &&
      savedProblems.sport <= Sport::Problem::BadData &&
      savedProblems.surf <= Sport::Problem::BadData &&
      savedProblems.trends <= Sport::Problem::BadData &&
      savedProblems.prediction <= Sport::Problem::BadData &&
      savedProblems.markets <= Sport::Problem::BadData &&
      savedProblems.tech <= Sport::Problem::BadData &&
      savedProblems.wsl <= Sport::Problem::BadData)
    dashboard.feedProblems = savedProblems;
  Navigation::State savedView;
  const bool viewRestored = deepWake && RetainedValue::restore(navigationSnapshot, savedView) &&
                            Navigation::valid(savedView);
  if (viewRestored) {
    navigation = shownNavigation = savedView;
    hasShownNavigation = true;
  }
  if (deepWake)
    Serial.printf("Wake: %s; retained dashboard %s; sport %s; surf %s; trends %s; prediction %s; "
                  "markets %s; tech %s; wsl %s; view %s.\n",
                  wake == ESP_SLEEP_WAKEUP_TIMER ? "timer" : "Power",
                  restored ? "restored" : "unavailable",
                  sportRestored ? "restored" : "unavailable",
                  surfRestored ? "restored" : "unavailable",
                  trendsRestored ? "restored" : "unavailable",
                  predictionRestored ? "restored" : "unavailable",
                  marketsRestored ? "restored" : "unavailable",
                  techRestored ? "restored" : "unavailable",
                  wslRestored ? "restored" : "unavailable",
                  viewRestored ? "restored" : "unavailable");
  dashboard.battery = readBattery();
  ThenHereStore::restore(dashboard.thenHere);
  const auto reset = esp_reset_reason();
  DiaryStore::begin(deepWake, wake == ESP_SLEEP_WAKEUP_TIMER, wake == ESP_SLEEP_WAKEUP_GPIO,
                    reset == ESP_RST_PANIC || reset == ESP_RST_INT_WDT ||
                    reset == ESP_RST_TASK_WDT || reset == ESP_RST_WDT || reset == ESP_RST_BROWNOUT);
  dashboard.fetch = fetchState;
  interactiveSession = wake == ESP_SLEEP_WAKEUP_GPIO;
  lastInteractionMillis = millis();
  const WakePlan::Wake kind = !deepWake ? WakePlan::Wake::Boot :
                              wake == ESP_SLEEP_WAKEUP_TIMER ? WakePlan::Wake::Timer :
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
  const WakePlan::Plan plan = WakePlan::plan(kind, usableCache, Schedule::REFRESH_ON_POWER);
  Serial.printf("Refresh: %s.\n", !plan.refresh ? "none (retained data)" :
                                  plan.forceAll ? "all dashboards" : "scheduled");
  refreshStarted = plan.refresh;
  if (!plan.refresh) {
    int64_t plannedWake = 0;
    if (dashboard.weather.available && !dashboard.weather.stale &&
        fetchState.status == Schedule::Status::Ok &&
        RetainedValue::restore(steadyWakeStorage.value, plannedWake) &&
        Schedule::keepPlannedWake(time(nullptr), plannedWake))
      dashboard.steadyWakeAt = plannedWake;
    refreshComplete = true;
    return;
  }
  forceRefresh = plan.forceAll;
  // No cached content to show yet: draw on navigation or when the worker finishes.
  if (interactiveSession && !usableCache && !dashboard.sport.available &&
      !dashboard.surf.available && !dashboard.trends.available && !dashboard.prediction.available &&
      !dashboard.markets.available && !dashboard.tech.available && !dashboard.wsl.available &&
      !dashboard.thenHere.edition)
    redrawPending = false;
  refreshData = dashboard;
  if (xTaskCreate(refreshTask, "dashboard-fetch", 12288, nullptr, 1, nullptr) != pdPASS) {
    Serial.println("Refresh error: could not start dashboard refresh task.");
    markDashboardStale(dashboard);
    recordRefresh(Schedule::Status::WorkerUnavailable, dashboard.fetch);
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
  if (interactiveSession && Serial.available()) {
    xSemaphoreTake(dashboardMutex, portMAX_DELAY);
    const auto battery = dashboard.battery;
    const auto session = diarySession;
    xSemaphoreGive(dashboardMutex);
    DiaryStore::pollExport(battery, session);
  }
  const bool panelReady = displayReady();
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  const bool dataChanged = dashboardGeneration != renderedGeneration;
  // Each panel update is a slow full refresh, so a refresh started by Power
  // redraws once when it finishes, not after every feed; buttons still redraw.
  if (panelReady && (refreshComplete || interactiveSession) &&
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
    drawView(dashboard, navigation.view, navigation.page);
    xSemaphoreGive(dashboardMutex);
    if (showCanvas()) {
      renderedGeneration = generation;
      redrawPending = false;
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
      (!interactiveSession || millis() - lastInteractionMillis >= Schedule::INTERACTIVE_IDLE_MS);
  xSemaphoreGive(dashboardMutex);
  if (ready) enterDeepSleep();
  delay(10);
}
