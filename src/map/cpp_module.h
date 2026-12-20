#pragma once

#include <cstdint>
#include <span>

namespace bahamut::protocol
{

struct SubPacket;

} // namespace bahamut::protocol

namespace bahamut::map
{

class MapRuntime;

// Compiled-in module hooks are observe-only and must not mutate runtime or packets.
class CppModule
{
public:
    virtual ~CppModule() = default;

    virtual void OnInit(MapRuntime&)
    {
    }

    virtual void OnMapTick(MapRuntime&, std::uint64_t)
    {
    }

    virtual void OnIncomingSubPacket(const protocol::SubPacket&)
    {
    }

    virtual void OnOutgoingSubPacket(const protocol::SubPacket&)
    {
    }
};

// Registration is safe across translation-unit initialization order.
void RegisterCppModule(CppModule* module);

void RunCppModuleInit(MapRuntime& runtime);
void RunCppModuleTick(MapRuntime& runtime, std::uint64_t nowMillis);
void NotifyCppModulesIncoming(std::span<const protocol::SubPacket> packets);
void NotifyCppModulesOutgoing(std::span<const protocol::SubPacket> packets);

[[nodiscard]] bool HasCppModules();

} // namespace bahamut::map

#define BAHAMUT_REGISTER_CPP_MODULE(ClassName)            \
    namespace                                             \
    {                                                     \
                                                          \
    struct ClassName##Registrar                           \
    {                                                     \
        ClassName##Registrar()                            \
        {                                                 \
            static ClassName instance;                    \
            ::bahamut::map::RegisterCppModule(&instance); \
        }                                                 \
    };                                                    \
    const ClassName##Registrar k##ClassName##Registrar;   \
                                                          \
    }
