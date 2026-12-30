#include "SingleInstance.hpp"
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace onda {
namespace {
constexpr std::size_t maximumMessage = 16 * 1024 * 1024;
constexpr char acknowledged = 'K';

void closeFd(int& fd) { if (fd >= 0) ::close(fd); fd = -1; }
bool address(const std::filesystem::path& path, sockaddr_un& out) {
    const auto text = path.string();
    out = {};
    out.sun_family = AF_UNIX;
    if (text.size() >= sizeof(out.sun_path)) return false;
    std::memcpy(out.sun_path, text.c_str(), text.size() + 1);
    return true;
}
void setTimeouts(int fd, int seconds) {
    const timeval limit{seconds, 0};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
}
bool sendAll(int fd, const char* data, std::size_t size) {
    while (size > 0) {
        const auto sent = ::send(fd, data, size, MSG_NOSIGNAL);
        if (sent < 0 && errno == EINTR) continue;
        if (sent <= 0) return false;
        data += sent;
        size -= static_cast<std::size_t>(sent);
    }
    return true;
}
// Paths may contain any byte except NUL, so NUL terminates each one. The sender closes its
// writing side when done; a timeout or an oversized message is rejected as a whole.
bool receive(int fd, SingleInstance::Paths& paths) {
    std::string message;
    char chunk[8192];
    for (;;) {
        const auto count = ::recv(fd, chunk, sizeof(chunk), 0);
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) return false;
        if (count == 0) break;
        message.append(chunk, static_cast<std::size_t>(count));
        if (message.size() > maximumMessage) return false;
    }
    if (!message.empty() && message.back() != '\0') return false;
    for (std::size_t start = 0; start < message.size();) {
        const auto end = message.find('\0', start);
        paths.push_back(message.substr(start, end - start));
        start = end + 1;
    }
    return true;
}
}
SingleInstance::SingleInstance(std::filesystem::path directory) : directory_(std::move(directory)) {}
SingleInstance::~SingleInstance() {
    if (thread_.joinable()) {
        const std::uint64_t one = 1;
        [[maybe_unused]] const auto written = ::write(wake_, &one, sizeof(one));
        thread_.join();
    }
    // Remove the socket while still holding the lock, so a successor's socket is never deleted.
    if (listener_ >= 0) {
        std::error_code ignored;
        std::filesystem::remove(directory_ / "onda.sock", ignored);
    }
    closeFd(listener_);
    closeFd(wake_);
    closeFd(lock_);
}
std::filesystem::path SingleInstance::defaultDirectory() {
    if (const char* runtime = std::getenv("XDG_RUNTIME_DIR"); runtime && *runtime) return runtime;
    const char* home = std::getenv("HOME");
    return std::filesystem::path(home ? home : "/tmp") / ".cache/onda";
}
SingleInstance::Role SingleInstance::claim(const Paths& paths, Handler handler) {
    std::error_code ignored;
    std::filesystem::create_directories(directory_, ignored);
    lock_ = ::open((directory_ / "onda.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock_ < 0) return Role::primary; // No usable directory: play music anyway.
    std::string message;
    for (const auto& path : paths) message.append(path).push_back('\0');
    // The kernel drops the lock if the primary crashes. Retrying covers a primary that is
    // still starting (locked, not listening yet) and one that is closing.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do {
        if (::flock(lock_, LOCK_EX | LOCK_NB) == 0) {
            listen(std::move(handler));
            return Role::primary;
        }
        if (forward(message)) return Role::forwarded;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    } while (std::chrono::steady_clock::now() < deadline);
    return Role::unresponsive;
}
bool SingleInstance::forward(const std::string& message) const {
    sockaddr_un target;
    if (!address(directory_ / "onda.sock", target)) return false;
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    setTimeouts(fd, 3);
    char reply = 0;
    const bool ok = ::connect(fd, reinterpret_cast<const sockaddr*>(&target), sizeof(target)) == 0 &&
        sendAll(fd, message.data(), message.size()) && ::shutdown(fd, SHUT_WR) == 0 &&
        ::recv(fd, &reply, 1, 0) == 1 && reply == acknowledged;
    closeFd(fd);
    return ok;
}
bool SingleInstance::listen(Handler handler) {
    const auto path = directory_ / "onda.sock";
    sockaddr_un own;
    if (!address(path, own)) return false;
    std::error_code ignored;
    std::filesystem::remove(path, ignored); // Left by a crash; the lock proves nobody uses it.
    listener_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    wake_ = ::eventfd(0, EFD_CLOEXEC);
    if (listener_ < 0 || wake_ < 0 || ::bind(listener_, reinterpret_cast<const sockaddr*>(&own), sizeof(own)) != 0 ||
        ::chmod(path.c_str(), 0600) != 0 || ::listen(listener_, 16) != 0) {
        closeFd(listener_);
        closeFd(wake_);
        return false;
    }
    thread_ = std::jthread([listener = listener_, wake = wake_, handler = std::move(handler)] {
        for (;;) {
            pollfd events[] = {{listener, POLLIN, 0}, {wake, POLLIN, 0}};
            if (::poll(events, 2, -1) < 0) { if (errno == EINTR) continue; return; }
            if (events[1].revents) return;
            int client = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
            if (client < 0) continue;
            setTimeouts(client, 1);
            Paths paths;
            if (receive(client, paths)) {
                handler(std::move(paths));
                sendAll(client, &acknowledged, 1);
            }
            closeFd(client);
        }
    });
    return true;
}
} // namespace onda
