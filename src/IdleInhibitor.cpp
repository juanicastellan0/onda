#include "IdleInhibitor.hpp"
#include <gio/gio.h>

namespace onda {
namespace {
GVariant* call(GDBusConnection* bus, const char* method, GVariant* arguments, const char* reply) {
    return g_dbus_connection_call_sync(bus, "org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver", "org.freedesktop.ScreenSaver",
        method, arguments, reply ? G_VARIANT_TYPE(reply) : nullptr, G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, nullptr);
}
}
IdleInhibitor::~IdleInhibitor() {
    if (!thread_.joinable()) return;
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    changed_.notify_one();
    thread_.join();
}
void IdleInhibitor::set(bool active) {
    {
        std::lock_guard lock(mutex_);
        if (wanted_ == active) return;
        wanted_ = active;
    }
    if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
    changed_.notify_one();
}
void IdleInhibitor::run() {
    GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    bool active = false;
    guint32 cookie = 0;
    std::unique_lock lock(mutex_);
    while (true) {
        changed_.wait(lock, [&] { return stopping_ || wanted_ != active; });
        const bool next = wanted_ && !stopping_;
        lock.unlock();
        if (bus && next != active) {
            if (next) {
                GVariant* reply = call(bus, "Inhibit", g_variant_new("(ss)", "Onda", "Reproduciendo un video"), "(u)");
                cookie = 0;
                if (reply) { g_variant_get(reply, "(u)", &cookie); g_variant_unref(reply); }
            } else if (cookie != 0) {
                if (GVariant* reply = call(bus, "UnInhibit", g_variant_new("(u)", cookie), nullptr)) g_variant_unref(reply);
            }
        }
        active = next;
        lock.lock();
        if (stopping_) break;
    }
    lock.unlock();
    if (bus) g_object_unref(bus);
}
} // namespace onda
