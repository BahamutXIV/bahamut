#pragma once

#include "log/log.h"

#include <spdlog/sinks/ostream_sink.h>

#include <memory>
#include <sstream>
#include <string>

namespace bahamut::test
{

class LogCapture
{
public:
    LogCapture()
    : sink_(std::make_shared<spdlog::sinks::ostream_sink_mt>(stream_, /*force_flush=*/true))
    {
        sink_->set_pattern("%v");
        bahamut::common::AttachExtraSink(sink_);
    }

    ~LogCapture()
    {
        bahamut::common::DetachExtraSink(sink_);
    }

    LogCapture(const LogCapture&)            = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    [[nodiscard]] std::string Text() const
    {
        sink_->flush();
        return stream_.str();
    }

private:
    std::ostringstream                              stream_;
    std::shared_ptr<spdlog::sinks::ostream_sink_mt> sink_;
};

} // namespace bahamut::test
