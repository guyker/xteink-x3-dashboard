#pragma once

// Detects the panel controller and attaches the canvas to the panel's frame
// buffer; halts with a serial diagnostic when the panel is unusable.
void initializeDisplay();
// Shows the canvas with a full refresh. A failure is counted for the retry rule.
bool showCanvas();
// After a failed refresh: wait DISPLAY_RETRY_MS, retry once, then give up
// until the next wake.
bool displayReady();
bool displayExhausted();
// True after a failed refresh: reset the controller before the next one.
bool displayRetrying();
void resetDisplayAfterFailure();
// Logs the error every 5 s forever; used when the panel cannot be driven safely.
void haltDiagnostic(const char *error);
