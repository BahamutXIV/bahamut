#pragma once

#include <atomic>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace efsw
{

class FileWatcher;

}

namespace bahamut::lua
{

enum class FileChangeKind
{
    Added,
    Modified,
    Removed
};

struct FileChangeEvent
{
    std::filesystem::path path;
    FileChangeKind        kind = FileChangeKind::Modified;
};

// watchAllFiles includes manifest and module data changes.
struct WatchRoot
{
    std::filesystem::path path;
    bool                  watchAllFiles = false;
};

// Filesystem callbacks only enqueue events.
// The main thread drains and dispatches them.
class LuaFilewatcher
{
public:
    explicit LuaFilewatcher(std::vector<WatchRoot> roots);
    explicit LuaFilewatcher(std::vector<std::filesystem::path> roots);
    ~LuaFilewatcher();

    LuaFilewatcher(const LuaFilewatcher&)            = delete;
    LuaFilewatcher& operator=(const LuaFilewatcher&) = delete;

    void Start();
    void Stop();

    // Drains events in arrival order, deduplicated by path and kind.
    [[nodiscard]] std::vector<FileChangeEvent> DrainEvents();

    // Runs a synchronous mtime scan. Do not mix with Start().
    void PollOnce();

private:
    void Poll();
    void EnqueueEvent(FileChangeEvent event);

    class EfswListener;

    std::vector<WatchRoot> roots_;
    std::atomic<bool>      running_{ false };

    std::mutex                   eventMutex_;
    std::vector<FileChangeEvent> events_;

    // PollOnce-only state.
    std::map<std::filesystem::path, std::filesystem::file_time_type> mtimes_;

    std::unique_ptr<EfswListener> listener_;
    // Copies each root filter for callback lookup by watch id.
    std::map<long, bool> watchAllFilesByWatchId_;

    // Declared last so its thread joins before referenced members are destroyed.
    std::unique_ptr<efsw::FileWatcher> watcher_;
};

} // namespace bahamut::lua
