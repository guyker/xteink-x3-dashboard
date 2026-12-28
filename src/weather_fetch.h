#pragma once

#include <Arduino.h>
#include "dashboard.h"

bool fetchUrl(const char *url, String &body, bool setClock = false, int *status = nullptr);
bool connectNetwork();
bool fetchWeather(WeatherReport &weather);
bool fetchHourly(HourlyReport &hourly);
bool fetchAir(HourlyReport *hourly, const String &weatherTime, bool &dusty, AirReport &air);
void fetchEvents(const WeatherReport &weather, Calendar::Events &events);
