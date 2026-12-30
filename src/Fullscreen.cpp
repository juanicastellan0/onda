#include "Fullscreen.hpp"
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <algorithm>

namespace onda {
namespace {
Display* connection() {
    static Display* display = XOpenDisplay(nullptr); // Kept until exit; separate from JUCE's.
    return display;
}
}
void setWindowFullscreen(void* window, bool fullscreen) {
    auto* display = connection();
    if (!display || !window) return;
    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.window = reinterpret_cast<Window>(window);
    event.xclient.message_type = XInternAtom(display, "_NET_WM_STATE", False);
    event.xclient.format = 32;
    event.xclient.data.l[0] = fullscreen;
    event.xclient.data.l[1] = static_cast<long>(XInternAtom(display, "_NET_WM_STATE_FULLSCREEN", False));
    event.xclient.data.l[3] = 1;
    XSendEvent(display, DefaultRootWindow(display), False, SubstructureRedirectMask | SubstructureNotifyMask, &event);
    XFlush(display);
}
bool isWindowFullscreen(void* window) {
    auto* display = connection();
    if (!display || !window) return false;
    Atom type = None;
    int format = 0;
    unsigned long count = 0, remaining = 0;
    unsigned char* data = nullptr;
    if (XGetWindowProperty(display, reinterpret_cast<Window>(window), XInternAtom(display, "_NET_WM_STATE", False), 0, 64, False, XA_ATOM,
            &type, &format, &count, &remaining, &data) != Success || !data) return false;
    const auto* atoms = reinterpret_cast<const Atom*>(data);
    const bool found = type == XA_ATOM && format == 32 && std::find(atoms, atoms + count, XInternAtom(display, "_NET_WM_STATE_FULLSCREEN", False)) != atoms + count;
    XFree(data);
    return found;
}
}
