#pragma once

#include <string>

#ifdef _WIN32
namespace modmenu::compat { struct Observation; }
#endif

// Thread-safe requests into the menu; the render thread applies them on its next frame.
namespace modmenu::ui {

void requestOpen(std::string mod = {}, bool openConfig = false);
#ifdef _WIN32
// Internal native-button route. The frame validates this exact origin again.
void requestNativeOpen(compat::Observation origin);
#endif
void requestClose(char const* reason = "api");
void requestToggle(char const* reason = "api");
void requestRescan();
bool isOpen();

} // namespace modmenu::ui
