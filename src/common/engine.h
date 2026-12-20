#pragma once

namespace bahamut::common
{

class Engine
{
public:
    Engine()          = default;
    virtual ~Engine() = default;

    Engine(const Engine&)            = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&)                 = delete;
    Engine& operator=(Engine&&)      = delete;

    virtual int Run() = 0;
};

} // namespace bahamut::common
