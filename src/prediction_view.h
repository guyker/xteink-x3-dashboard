#pragma once
#include <Adafruit_GFX.h>
#include "prediction.h"

namespace PredictionView {
void draw(Adafruit_GFX &g, const Prediction::Report &report, Sport::Problem problem,
          int64_t now, int offset);
}
