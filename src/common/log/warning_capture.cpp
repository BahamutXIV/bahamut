#include "log/warning_capture.h"

#include "log/log.h"

#include <spdlog/common.h>
#include <spdlog/details/log_msg.h>
#include <spdlog/sinks/base_sink.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

namespace bahamut::common
{
namespace
{

constexpr std::size_t kFirstLineCapCharacters = 200;

class WarningCaptureSink final : public spdlog::sinks::base_sink<std::mutex>
{
public:
    void Reset()
    {
        seen_.store(false, std::memory_order_relaxed);
        writeCount_.store(0, std::memory_order_relaxed);

        std::scoped_lock lock(firstLineMutex_);
        firstLine_.clear();
    }

    [[nodiscard]] bool Seen() const
    {
        return seen_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] std::size_t WriteCount() const
    {
        return writeCount_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] std::string FirstLine()
    {
        std::scoped_lock lock(firstLineMutex_);
        return firstLine_;
    }

protected:
    void sink_it_(const spdlog::details::log_msg& msg) override
    {
        if (msg.level < spdlog::level::warn)
        {
            return;
        }

        // firstLine_ is captured before the atomics publish, so a reader that
        // polls Seen()/WriteCount() and then reads FirstLine() never observes
        // a nonzero count with an empty line.
        {
            std::scoped_lock lock(firstLineMutex_);
            if (firstLine_.empty())
            {
                const std::size_t take = msg.payload.size() < kFirstLineCapCharacters
                                             ? msg.payload.size()
                                             : kFirstLineCapCharacters;
                firstLine_.assign(msg.payload.data(), take);
            }
        }

        seen_.store(true, std::memory_order_relaxed);
        writeCount_.fetch_add(1, std::memory_order_relaxed);
    }

    void flush_() override
    {
    }

private:
    std::atomic<bool>        seen_{ false };
    std::atomic<std::size_t> writeCount_{ 0 };
    std::mutex               firstLineMutex_;
    std::string              firstLine_;
};

std::shared_ptr<WarningCaptureSink>& InstalledSink()
{
    static std::shared_ptr<WarningCaptureSink> installed;
    return installed;
}

} // namespace

void InstallWarningCapture()
{
    if (InstalledSink() != nullptr)
    {
        return;
    }
    auto sink = std::make_shared<WarningCaptureSink>();
    AttachExtraSink(sink);
    InstalledSink() = sink;
}

void UninstallWarningCapture()
{
    std::shared_ptr<WarningCaptureSink> sink = InstalledSink();
    if (sink == nullptr)
    {
        return;
    }
    DetachExtraSink(sink);
    InstalledSink() = nullptr;
}

void ResetWarningCapture()
{
    std::shared_ptr<WarningCaptureSink> sink = InstalledSink();
    if (sink == nullptr)
    {
        return;
    }
    sink->Reset();
}

bool SeenWarningOrError()
{
    std::shared_ptr<WarningCaptureSink> sink = InstalledSink();
    return sink != nullptr && sink->Seen();
}

std::size_t WarningOrErrorWriteCount()
{
    std::shared_ptr<WarningCaptureSink> sink = InstalledSink();
    return sink == nullptr ? 0 : sink->WriteCount();
}

std::string FirstCapturedLine()
{
    std::shared_ptr<WarningCaptureSink> sink = InstalledSink();
    return sink == nullptr ? "" : sink->FirstLine();
}

} // namespace bahamut::common
