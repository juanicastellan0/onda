#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace onda {
// JUCE does not deliver command lines between processes on Linux (broadcastMessage is a
// stub), so Onda hands files over through a Unix socket private to the user's session.
class SingleInstance {
public:
    using Paths = std::vector<std::string>;
    enum class Role { primary, forwarded, unresponsive };
    // Called on the listener thread, once per launch; the list is empty when no files were given.
    using Handler = std::function<void(Paths)>;

    explicit SingleInstance(std::filesystem::path directory);
    ~SingleInstance();
    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;
    // Become the primary instance, or deliver absolute paths to the one already running.
    Role claim(const Paths& paths, Handler handler);
    static std::filesystem::path defaultDirectory();
private:
    std::filesystem::path directory_;
    int lock_{-1}, listener_{-1}, wake_{-1};
    std::jthread thread_;
    bool listen(Handler handler);
    bool forward(const std::string& message) const;
};
} // namespace onda
