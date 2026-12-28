// The X3 panel: controller detection, full refreshes of the shared canvas and
// the retry rule after a failed refresh.
#include "display.h"

#include <EInkDisplay.h>
#include <XteinkDetect.h>
#include "config.h"
#include "draw_common.h"
#include "landscape.h"

static EInkDisplay panel(PIN_SCK, PIN_MOSI, PIN_CS, PIN_DC, PIN_RST, PIN_BUSY);
static constexpr uint32_t DISPLAY_RETRY_MS = 5000;
static constexpr uint8_t MAX_DISPLAY_FAILURES = 2;
static uint8_t displayFailures = 0;
static uint32_t lastDisplayFailureMillis = 0;

bool displayExhausted() { return displayFailures >= MAX_DISPLAY_FAILURES; }

bool displayReady() {
  return !displayExhausted() &&
         (displayFailures == 0 || millis() - lastDisplayFailureMillis >= DISPLAY_RETRY_MS);
}

bool displayRetrying() { return displayFailures != 0; }

void resetDisplayAfterFailure() {
  panel.begin();  // Reset the controller before retrying a failed waveform.
  if (!panel.framebufferReady()) haltDiagnostic("Display framebuffer unavailable after reset.");
  canvas.useBuffer(panel.getFrameBuffer());
}

bool showCanvas() {
  static_assert(GLASS_W % 8 == 0, "Canvas rows must be whole bytes");
  uint8_t *frame = panel.getFrameBuffer();
  const size_t size = GLASS_W / 8 * GLASS_H;
  if (X3_ROTATE_CLOCKWISE) Landscape::rotate180(frame, size);
  Serial.printf("Display: full refresh starting; free heap %u.\n", ESP.getFreeHeap());
  const bool shown = panel.displayBufferChecked(EInkDisplay::FULL_REFRESH, true);
  if (X3_ROTATE_CLOCKWISE) Landscape::rotate180(frame, size);
  if (shown) {
    Serial.println("Display: refresh call completed.");
    displayFailures = 0;
  } else {
    Serial.println("Display error: refresh failed; frame not marked shown.");
    lastDisplayFailureMillis = millis();
    if (++displayFailures >= MAX_DISPLAY_FAILURES)
      Serial.println("Display error: retry limit reached; retrying on the next wake.");
  }
  return shown;
}

void haltDiagnostic(const char *error) {
  for (;;) {
    Serial.printf("Diagnostic halted: %s\n", error);
    delay(5000);
  }
}

void initializeDisplay() {
  if (!BoardConfig::selectDevice(BoardConfig::Board::XteinkX3))
    haltDiagnostic("X3 board profile unavailable.");
  uint8_t version[5] = {};
  const auto verdict = freeink::detectXteinkDisplayController(version);
  Serial.printf("Display probe: VER %02X %02X %02X; verdict %u; BUSY timeout %s.\n",
                version[0], version[1], version[2], static_cast<unsigned>(verdict),
                freeink::getXteinkDisplayProbeDiag().busyTimedOut ? "yes" : "no");
  if (verdict == freeink::DisplayControllerVerdict::Inconclusive)
    haltDiagnostic("Display controller probe inconclusive; no waveform sent.");
  if (verdict == freeink::DisplayControllerVerdict::Uc81xxConfirmed &&
      !BoardConfig::selectDevice(BoardConfig::Board::XteinkX3Uc8279))
    haltDiagnostic("UC8279 X3 board profile unavailable.");
  panel.setDisplayX3();
  panel.begin();
  if (!panel.framebufferReady())
    haltDiagnostic("Display framebuffer allocation failed.");
  canvas.useBuffer(panel.getFrameBuffer());
  Serial.printf("Display driver: %s; free heap %u.\n",
                panel.getControllerName(), ESP.getFreeHeap());
}
