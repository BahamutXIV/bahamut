#include "lua/lua_filewatcher.h"

#include <algorithm>
#include <utility>

#include <efsw/efsw.hpp>

namespace bahamut::lua
{

// Watcher-thread callbacks only translate and enqueue their arguments.
class LuaFilewatcher::EfswListener : public efsw::FileWatchListener
{
public:
    explicit EfswListener(LuaFilewatcher& owner)
    : owner_(owner)
    {
    }

    void handleFileAction(
        efsw::WatchID      watchId,
        const std::string& dir,
        const std::string& filename,
        efsw::Action       action,
        std::string        oldFilename) override
    {
        FileChangeKind kind;
        switch (action)
        {
            case efsw::Actions::Add:
                kind = FileChangeKind::Added;
                break;
            case efsw::Actions::Modified:
                kind = FileChangeKind::Modified;
                break;
            case efsw::Actions::Delete:
                kind = FileChangeKind::Removed;
                break;
            case efsw::Actions::Moved:
                // Report a move as removal plus addition.
                kind = FileChangeKind::Added;
                break;
            default:
                return;
        }

        const auto watchAllFilesIt = owner_.watchAllFilesByWatchId_.find(watchId);
        const bool watchAllFiles =
            watchAllFilesIt != owner_.watchAllFilesByWatchId_.end() && watchAllFilesIt->second;

        if (action == efsw::Actions::Moved && !oldFilename.empty())
        {
            const std::filesystem::path oldPath = std::filesystem::path(dir) / oldFilename;
            if (watchAllFiles || oldPath.extension() == ".lua")
            {
                owner_.EnqueueEvent(FileChangeEvent{ oldPath, FileChangeKind::Removed });
            }
        }

        const std::filesystem::path fullPath = std::filesystem::path(dir) / filename;
        if (!watchAllFiles && fullPath.extension() != ".lua")
        {
            return;
        }

        owner_.EnqueueEvent(FileChangeEvent{ fullPath, kind });
    }

private:
    LuaFilewatcher& owner_;
};

LuaFilewatcher::LuaFilewatcher(std::vector<WatchRoot> roots)
: roots_(std::move(roots))
{
}

LuaFilewatcher::LuaFilewatcher(std::vector<std::filesystem::path> roots)
{
    roots_.reserve(roots.size());
    for (std::filesystem::path& root : roots)
    {
        roots_.push_back(WatchRoot{ std::move(root), false });
    }
}

LuaFilewatcher::~LuaFilewatcher()
{
    Stop();
}

void LuaFilewatcher::Start()
{
    bool expected = false;
    if (!running_.compare_exchange_strong(expected, true))
    {
        return;
    }

    listener_ = std::make_unique<EfswListener>(*this);
    watcher_  = std::make_unique<efsw::FileWatcher>();
    watchAllFilesByWatchId_.clear();

    for (const WatchRoot& root : roots_)
    {
        std::error_code errorCode;
        if (!std::filesystem::is_directory(root.path, errorCode))
        {
            continue;
        }

        const efsw::WatchID watchId =
            watcher_->addWatch(root.path.string(), listener_.get(), true);
        if (watchId >= 0)
        {
            watchAllFilesByWatchId_[watchId] = root.watchAllFiles;
        }
    }

    watcher_->watch();
}

void LuaFilewatcher::Stop()
{
    bool expected = true;
    if (!running_.compare_exchange_strong(expected, false))
    {
        return;
    }

    // Join the watcher thread before destroying its listener.
    watcher_.reset();
    listener_.reset();
    watchAllFilesByWatchId_.clear();
}

std::vector<FileChangeEvent> LuaFilewatcher::DrainEvents()
{
    std::vector<FileChangeEvent> drained;
    {
        std::lock_guard<std::mutex> lock(eventMutex_);
        drained.swap(events_);
    }

    std::vector<FileChangeEvent> deduped;
    deduped.reserve(drained.size());
    for (FileChangeEvent& event : drained)
    {
        const bool alreadySeen = std::any_of(
            deduped.begin(), deduped.end(), [&event](const FileChangeEvent& seen)
            {
                return seen.kind == event.kind && seen.path == event.path;
            });
        if (!alreadySeen)
        {
            deduped.push_back(std::move(event));
        }
    }
    return deduped;
}

void LuaFilewatcher::EnqueueEvent(FileChangeEvent event)
{
    std::lock_guard<std::mutex> lock(eventMutex_);
    events_.push_back(std::move(event));
}

void LuaFilewatcher::PollOnce()
{
    Poll();
}

void LuaFilewatcher::Poll()
{
    std::map<std::filesystem::path, std::filesystem::file_time_type> snapshot;
    for (const WatchRoot& root : roots_)
    {
        std::error_code errorCode;
        if (!std::filesystem::is_directory(root.path, errorCode))
        {
            continue;
        }

        for (const std::filesystem::directory_entry& entry :
             std::filesystem::recursive_directory_iterator(root.path, errorCode))
        {
            if (!entry.is_regular_file(errorCode))
            {
                continue;
            }
            if (!root.watchAllFiles && entry.path().extension() != ".lua")
            {
                continue;
            }
            const std::filesystem::file_time_type mtime =
                std::filesystem::last_write_time(entry.path(), errorCode);
            if (errorCode)
            {
                errorCode.clear();
                continue;
            }
            snapshot[entry.path()] = mtime;
        }
    }

    std::vector<FileChangeEvent> pending;
    for (const auto& [path, mtime] : snapshot)
    {
        auto previous = mtimes_.find(path);
        if (previous == mtimes_.end())
        {
            pending.push_back({ path, FileChangeKind::Added });
        }
        else if (previous->second != mtime)
        {
            pending.push_back({ path, FileChangeKind::Modified });
        }
    }
    for (const auto& [path, mtime] : mtimes_)
    {
        if (!snapshot.contains(path))
        {
            pending.push_back({ path, FileChangeKind::Removed });
        }
    }
    mtimes_ = std::move(snapshot);

    if (pending.empty())
    {
        return;
    }
    std::lock_guard<std::mutex> lock(eventMutex_);
    events_.insert(
        events_.end(),
        std::make_move_iterator(pending.begin()),
        std::make_move_iterator(pending.end()));
}

} // namespace bahamut::lua
