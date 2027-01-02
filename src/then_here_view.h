#pragma once

#include "dashboard.h"

namespace ThenHereView {
// photo: the loaded bitmap of data.thenHere.photo, or nullptr. page: the
// Confirm steps taken on this view, added to the section the time of day shows.
void draw(const Dashboard &data, const uint8_t *photo, uint8_t page, int64_t now);
}
