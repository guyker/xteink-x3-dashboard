#pragma once

#if __has_include("wifi_config.local.h")
#include "wifi_config.local.h"
#else
static const char *WIFI_SSID = "PICSimLabWifi";
static const char *WIFI_PASSWORD = "";
#endif
