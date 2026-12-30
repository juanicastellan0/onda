#pragma once
namespace onda {
// JUCE only resizes the window to cover the screen; the desktop has to be asked for real full
// screen, which also hides its bars. "window" is the native handle of the JUCE peer.
void setWindowFullscreen(void* window, bool fullscreen);
bool isWindowFullscreen(void* window);
}
