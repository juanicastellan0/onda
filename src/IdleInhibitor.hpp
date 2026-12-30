#pragma once
#include <condition_variable>
#include <mutex>
#include <thread>

namespace onda {
// Keeps the screen on while a film plays. D-Bus calls wait for an answer, so they run on their
// own thread; if Onda dies, the desktop drops the request together with the connection.
class IdleInhibitor {
public:
    IdleInhibitor() = default;
    ~IdleInhibitor();
    IdleInhibitor(const IdleInhibitor&) = delete;
    IdleInhibitor& operator=(const IdleInhibitor&) = delete;
    void set(bool active);
private:
    std::mutex mutex_;
    std::condition_variable changed_;
    bool wanted_{}, stopping_{};
    std::thread thread_;
    void run();
};
} // namespace onda
