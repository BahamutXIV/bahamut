#include "cpp_module.h"

#include "log/log.h"
#include "protocol/sub_packet.h"

#include <vector>

namespace bahamut::map
{
namespace
{

std::vector<CppModule*>& cppModuleRegistry()
{
    static std::vector<CppModule*> modules;
    return modules;
}

} // namespace

void RegisterCppModule(CppModule* module)
{
    if (module != nullptr)
    {
        cppModuleRegistry().push_back(module);
    }
}

void RunCppModuleInit(MapRuntime& runtime)
{
    std::vector<CppModule*>& modules = cppModuleRegistry();
    for (CppModule* module : modules)
    {
        module->OnInit(runtime);
    }

    if (!modules.empty())
    {
        ShowInfoFmt("cpp modules: {}", modules.size());
    }
}

void RunCppModuleTick(MapRuntime& runtime, std::uint64_t nowMillis)
{
    for (CppModule* module : cppModuleRegistry())
    {
        module->OnMapTick(runtime, nowMillis);
    }
}

void NotifyCppModulesIncoming(std::span<const protocol::SubPacket> packets)
{
    std::vector<CppModule*>& modules = cppModuleRegistry();
    if (modules.empty())
    {
        return;
    }

    for (const protocol::SubPacket& packet : packets)
    {
        for (CppModule* module : modules)
        {
            module->OnIncomingSubPacket(packet);
        }
    }
}

void NotifyCppModulesOutgoing(std::span<const protocol::SubPacket> packets)
{
    std::vector<CppModule*>& modules = cppModuleRegistry();
    if (modules.empty())
    {
        return;
    }

    for (const protocol::SubPacket& packet : packets)
    {
        for (CppModule* module : modules)
        {
            module->OnOutgoingSubPacket(packet);
        }
    }
}

bool HasCppModules()
{
    return !cppModuleRegistry().empty();
}

} // namespace bahamut::map
