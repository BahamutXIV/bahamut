#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

struct lua_State;

namespace bahamut::lua
{

enum class LuaHandleKind
{
    Entity,
    Quest,
    Zone,
    Status
};

struct LuaEntityKey
{
    std::uint64_t actorId                                              = 0;
    friend bool   operator==(const LuaEntityKey&, const LuaEntityKey&) = default;
};

struct LuaQuestKey
{
    std::uint64_t characterId                                        = 0;
    std::uint64_t questId                                            = 0;
    friend bool   operator==(const LuaQuestKey&, const LuaQuestKey&) = default;
};

struct LuaZoneKey
{
    std::uint64_t zoneId                                           = 0;
    std::uint64_t instanceId                                       = 0;
    friend bool   operator==(const LuaZoneKey&, const LuaZoneKey&) = default;
};

struct LuaStatusKey
{
    std::uint64_t ownerActorId                                         = 0;
    std::uint64_t statusEffectId                                       = 0;
    friend bool   operator==(const LuaStatusKey&, const LuaStatusKey&) = default;
};

struct LuaHandleKey
{
    LuaHandleKind kind = LuaHandleKind::Entity;
    LuaEntityKey  entity;
    LuaQuestKey   quest;
    LuaZoneKey    zone;
    LuaStatusKey  status;

    [[nodiscard]] static LuaHandleKey Entity(LuaEntityKey key)
    {
        LuaHandleKey result;
        result.kind   = LuaHandleKind::Entity;
        result.entity = key;
        return result;
    }

    [[nodiscard]] static LuaHandleKey Quest(LuaQuestKey key)
    {
        LuaHandleKey result;
        result.kind  = LuaHandleKind::Quest;
        result.quest = key;
        return result;
    }

    [[nodiscard]] static LuaHandleKey Zone(LuaZoneKey key)
    {
        LuaHandleKey result;
        result.kind = LuaHandleKind::Zone;
        result.zone = key;
        return result;
    }

    [[nodiscard]] static LuaHandleKey Status(LuaStatusKey key)
    {
        LuaHandleKey result;
        result.kind   = LuaHandleKind::Status;
        result.status = key;
        return result;
    }

    friend bool operator==(const LuaHandleKey&, const LuaHandleKey&) = default;
};

struct LuaHandleTable;
struct LuaHandleIterator;
using LuaHandlePathKey = std::variant<std::string, std::int64_t>;

struct LuaHandleReference
{
    LuaHandleKey                  key;
    std::vector<LuaHandlePathKey> path;
    // Resolver-owned identity captured outside the Lua-visible key.
    std::uint64_t identity = 0;
};

struct LuaHandleMethod
{
    std::string name;
};

// Resolver values are immutable snapshots. A table is represented by a shared
// immutable map so a Lua proxy can safely retain it without retaining a domain
// object or a generation-specific pointer.
struct LuaHandleValue
{
    using TablePtr    = std::shared_ptr<const LuaHandleTable>;
    using IteratorPtr = std::shared_ptr<const LuaHandleIterator>;
    using Storage     = std::variant<std::monostate, bool, double, std::string, TablePtr, IteratorPtr, LuaHandleMethod, LuaHandleReference>;

    Storage value;

    LuaHandleValue() = default;

    LuaHandleValue(std::nullptr_t)
    : value(std::monostate{})
    {
    }

    LuaHandleValue(bool valueIn)
    : value(valueIn)
    {
    }

    LuaHandleValue(double valueIn)
    : value(valueIn)
    {
    }

    LuaHandleValue(std::string valueIn)
    : value(std::move(valueIn))
    {
    }

    LuaHandleValue(const char* valueIn)
    : value(std::string(valueIn != nullptr ? valueIn : ""))
    {
    }

    LuaHandleValue(TablePtr valueIn)
    : value(std::move(valueIn))
    {
    }

    LuaHandleValue(LuaHandleTable table);

    [[nodiscard]] static LuaHandleValue Table(std::map<std::string, LuaHandleValue> fields);
    [[nodiscard]] static LuaHandleValue Table(
        std::map<std::string, LuaHandleValue>  fields,
        std::map<std::int64_t, LuaHandleValue> indexedFields);
    [[nodiscard]] static LuaHandleValue Iterator(std::vector<LuaHandleValue> values);
    [[nodiscard]] static LuaHandleValue Method(std::string name);
    [[nodiscard]] static LuaHandleValue Reference(LuaHandleKey key);
    [[nodiscard]] static LuaHandleValue Reference(LuaHandleKey                  key,
                                                  std::vector<LuaHandlePathKey> path);
    [[nodiscard]] static LuaHandleValue Reference(LuaHandleKey                  key,
                                                  std::vector<LuaHandlePathKey> path,
                                                  std::uint64_t                 identity);
    [[nodiscard]] bool                  IsNil() const;
    [[nodiscard]] const LuaHandleTable* AsTable() const;
};

struct LuaHandleTable
{
    std::map<std::string, LuaHandleValue>  fields;
    std::map<std::int64_t, LuaHandleValue> indexedFields;
};

// A method may return a fresh iterator closure while retaining typed values.
// This preserves callback-table iterator semantics without exposing mutable
// domain state through the Lua handle value.
struct LuaHandleIterator
{
    std::vector<LuaHandleValue> values;
};

class LuaHandleResolver
{
public:
    virtual ~LuaHandleResolver() = default;

    [[nodiscard]] virtual std::optional<LuaHandleValue> ResolveEntity(LuaEntityKey key) const = 0;
    [[nodiscard]] virtual std::optional<LuaHandleValue> ResolveQuest(LuaQuestKey key) const   = 0;
    [[nodiscard]] virtual std::optional<LuaHandleValue> ResolveZone(LuaZoneKey key) const     = 0;
    [[nodiscard]] virtual std::optional<LuaHandleValue> ResolveStatus(LuaStatusKey key) const = 0;

    [[nodiscard]] virtual std::optional<LuaHandleValue> CallEntityMethod(
        LuaEntityKey, std::string_view, std::span<const LuaHandleValue>) const
    {
        return std::nullopt;
    }

    // Existing handle methods keep their single-result behavior. Resolvers
    // that need a Lua pair can override this narrow method entry point.
    [[nodiscard]] virtual std::optional<std::vector<LuaHandleValue>> CallEntityMethodResults(
        LuaEntityKey key, std::string_view name, std::span<const LuaHandleValue> arguments) const
    {
        const std::optional<LuaHandleValue> value = CallEntityMethod(key, name, arguments);
        if (!value.has_value())
        {
            return std::nullopt;
        }
        return std::vector<LuaHandleValue>{ *value };
    }

    [[nodiscard]] virtual std::optional<LuaHandleValue> CallQuestMethod(
        LuaQuestKey, std::string_view, std::span<const LuaHandleValue>) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual std::optional<LuaHandleValue> CallZoneMethod(
        LuaZoneKey, std::string_view, std::span<const LuaHandleValue>) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual std::optional<LuaHandleValue> CallStatusMethod(
        LuaStatusKey, std::string_view, std::span<const LuaHandleValue>) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual bool HasMethod(LuaHandleKey, std::string_view) const
    {
        return false;
    }

    [[nodiscard]] virtual bool SetField(LuaHandleKey, std::span<const LuaHandlePathKey>, std::string_view, const LuaHandleValue&) const
    {
        return false;
    }

    [[nodiscard]] virtual std::optional<LuaHandleValue> CallGlobalMethod(
        std::string_view, std::span<const LuaHandleValue>) const
    {
        return std::nullopt;
    }

    // Optional resolver-owned identity for ABA protection. The identity is
    // never exposed through Lua and zero means that no token is available.
    [[nodiscard]] virtual std::optional<std::uint64_t> HandleIdentity(LuaHandleKey) const
    {
        return std::nullopt;
    }
};

class LuaHandleResolverSlot
{
public:
    explicit LuaHandleResolverSlot(std::shared_ptr<const LuaHandleResolver> resolver = {});

    void                                                   SetResolver(std::shared_ptr<const LuaHandleResolver> resolver);
    [[nodiscard]] std::shared_ptr<const LuaHandleResolver> Resolver() const;

private:
    std::shared_ptr<const LuaHandleResolver> resolver_;
};

enum class LuaHandleWaitKind
{
    None,
    Time,
    Signal,
    Event
};

struct LuaCoroutineOwnership
{
    std::uint64_t     sessionId         = 0;
    std::uint64_t     sessionGeneration = 0;
    std::uint64_t     playerId          = 0;
    std::uint64_t     zoneId            = 0;
    std::uint64_t     instanceId        = 0;
    std::uint64_t     scriptGeneration  = 0;
    LuaHandleWaitKind waitKind          = LuaHandleWaitKind::None;

    friend bool operator==(const LuaCoroutineOwnership&, const LuaCoroutineOwnership&) = default;
};

struct LuaHandleCoroutineState
{
    std::shared_ptr<LuaHandleResolverSlot> resolverSlot;
    LuaCoroutineOwnership                  ownership;
};

// Owns Lua metatables and the replaceable resolver slots used by handles.
// LuaHandleRuntime does not own domain objects: all fields are resolved on
// every access, including accesses through a nested table proxy.
class LuaHandleRuntime
{
public:
    LuaHandleRuntime();
    ~LuaHandleRuntime();
    LuaHandleRuntime(const LuaHandleRuntime&)            = delete;
    LuaHandleRuntime& operator=(const LuaHandleRuntime&) = delete;

    void                                                   Install(lua_State* state);
    void                                                   SetResolver(std::shared_ptr<const LuaHandleResolver> resolver);
    [[nodiscard]] std::shared_ptr<const LuaHandleResolver> Resolver() const;
    [[nodiscard]] std::shared_ptr<LuaHandleResolverSlot>   CreateResolverSlot();
    void                                                   SetActiveResolverSlot(std::shared_ptr<LuaHandleResolverSlot> slot);
    [[nodiscard]] std::shared_ptr<LuaHandleResolverSlot>   ActiveResolverSlot() const;

    // Pushes a stable-id proxy. The resolver is consulted only when Lua reads
    // a value, never when the proxy is created.
    void PushHandle(lua_State* state, LuaHandleKey key, std::shared_ptr<LuaHandleResolverSlot> slot = {});

    void                                                 RegisterCoroutine(std::uint64_t                          id,
                                                                           std::shared_ptr<LuaHandleResolverSlot> slot,
                                                                           LuaCoroutineOwnership                  ownership);
    bool                                                 SetCoroutineOwnership(std::uint64_t id, LuaCoroutineOwnership ownership);
    bool                                                 SetCoroutineResolver(std::uint64_t                            id,
                                                                              std::shared_ptr<const LuaHandleResolver> resolver);
    void                                                 UnregisterCoroutine(std::uint64_t id);
    [[nodiscard]] std::optional<LuaHandleCoroutineState> Coroutine(std::uint64_t id) const;
    [[nodiscard]] bool                                   ValidateResume(std::uint64_t                id,
                                                                        const LuaCoroutineOwnership* owner,
                                                                        std::uint64_t                currentGeneration,
                                                                        std::string&                 message) const;
    std::size_t                                          CancelCoroutinesBeforeGeneration(
        std::uint64_t                                               generation,
        const std::function<void(std::uint64_t, std::string_view)>& callback);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

void                                            PushLuaHandle(lua_State* state, LuaHandleKey key, std::shared_ptr<LuaHandleResolverSlot> slot = {});
void                                            PushLuaHandleReference(lua_State* state, LuaHandleReference reference, std::shared_ptr<LuaHandleResolverSlot> slot = {});
[[nodiscard]] std::optional<LuaHandleReference> ReadLuaHandleReference(lua_State* state,
                                                                       int        index);
void                                            PushLuaHandleValue(lua_State* state, const LuaHandleValue& value, std::shared_ptr<LuaHandleResolverSlot> slot = {});
[[nodiscard]] LuaHandleValue                    ReadLuaHandleValue(lua_State* state, int index);

[[nodiscard]] const char* LuaHandleKindName(LuaHandleKind kind);

} // namespace bahamut::lua
