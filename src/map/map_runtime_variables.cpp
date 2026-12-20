#include "map_runtime.h"

#include "db/database.h"
#include "map_runtime_internal.h"
#include "utils/charutils.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::FindNormalVar;
using runtime_detail::ReplaceNormalVar;
using runtime_detail::SameNormalVar;

namespace runtime_detail
{

std::optional<CharacterVar> FindNormalVar(const std::vector<CharacterVar>& vars, const std::string& name)
{
    const auto found = std::find_if(vars.begin(), vars.end(), [&](const auto& var)
                                    {
                                        return var.name == name;
                                    });
    return found == vars.end() ? std::nullopt : std::optional(*found);
}

bool SameNormalVar(const std::optional<CharacterVar>& a, const std::optional<CharacterVar>& b)
{
    return a.has_value() == b.has_value() && (!a || (a->name == b->name && a->value == b->value && a->expiry == b->expiry));
}

void ReplaceNormalVar(std::vector<CharacterVar>& vars, const std::string& name, const std::optional<CharacterVar>& value)
{
    if (IsNativeInventoryReceiptName(name))
    {
        return;
    }
    std::erase_if(vars, [&](const auto& var)
                  {
                      return var.name == name && !IsNativeInventoryReceiptName(var.name);
                  });
    if (value)
    {
        vars.push_back(*value);
    }
}

} // namespace runtime_detail

CharacterVar* MapRuntime::FindCharacterVar(
    CharacterCore&   character,
    std::string_view name)
{
    const auto found = std::find_if(
        character.vars.begin(),
        character.vars.end(),
        [name](const CharacterVar& var)
        {
            return var.name == name;
        });
    if (found == character.vars.end())
    {
        return nullptr;
    }

    return &*found;
}

std::vector<CharacterVar>& MapRuntime::GenericVarView(MapSession& session)
{
    if (!outerGenericVars_)
    {
        return session.character->vars;
    }
    auto [it, inserted] = outerGenericVars_->caches.try_emplace(session.sessionId);
    auto& cache         = it->second;
    if (inserted)
    {
        cache.characterId     = session.character->id;
        cache.mapGeneration   = session.registrationGeneration;
        cache.worldGeneration = session.worldRegistrationGeneration;
        cache.vars            = session.character->vars;
    }
    else if (cache.characterId != session.character->id || cache.mapGeneration != session.registrationGeneration ||
             cache.worldGeneration != session.worldRegistrationGeneration)
    {
        outerGenericVars_->transaction.failed = true;
    }
    return cache.vars;
}

bool MapRuntime::RecoverGenericVars(MapSession& session)
{
    if (!session.genericVarsUnknown)
    {
        return true;
    }
    if (outerGenericVars_)
    {
        return false;
    }
    const auto id        = session.sessionId;
    const auto character = session.character->id;
    const auto map       = session.registrationGeneration;
    const auto world     = session.worldRegistrationGeneration;
    const auto affected  = session.unknownGenericVarNames;
    const auto read      = ReadNormalCharacterVarsFenced(character, affected);
    auto*      current   = sessions_.GetSession(id);
    if (!read.result.Succeeded() || !current || !current->character || current->character->id != character ||
        current->registrationGeneration != map || current->worldRegistrationGeneration != world)
    {
        return false;
    }
    for (const auto& name : affected)
    {
        ReplaceNormalVar(current->character->vars, name, FindNormalVar(read.vars, name));
    }
    current->genericVarsUnknown = false;
    current->unknownGenericVarNames.clear();
    luaPlayersInWorldStale_ = true;
    return true;
}

bool MapRuntime::ApplyGenericVarChange(
    MapRuntimeResult& result, const MapLuaRuntimeStatus& status, const MapLuaRuntimeAction& action, GenericVarOperation operation, std::int32_t value, std::uint32_t expiry, const std::function<void(std::vector<CharacterVar>&)>& change)
{
    auto* session = sessions_.GetSession(status.sessionId);
    // A trust has no variable rows.
    if (!session || !session->character || session->isClientless || action.varName.empty() ||
        (operation != GenericVarOperation::ClearPrefix && IsNativeInventoryReceiptName(action.varName)))
    {
        result.characterRepositoryError = CharacterRepositoryError::InvalidRow;
        SetLuaActionFailure(result, status, "generic character variable refused");
        return false;
    }
    const auto            id        = session->sessionId;
    const auto            character = session->character->id;
    const auto            map       = session->registrationGeneration;
    const auto            world     = session->worldRegistrationGeneration;
    auto&                 view      = GenericVarView(*session);
    std::set<std::string> names{ action.varName };
    if (operation == GenericVarOperation::ClearPrefix)
    {
        names.clear();
        for (const auto& var : view)
        {
            if (!IsNativeInventoryReceiptName(var.name) && var.name.rfind(action.varName, 0) == 0)
            {
                names.insert(var.name);
            }
        }
    }
    if (outerGenericVars_)
    {
        auto& cache = outerGenericVars_->caches.at(id);
        for (const auto& name : names)
        {
            cache.names.insert(name);
            cache.previous[name] = FindNormalVar(session->character->vars, name);
        }
    }
    const auto save = ApplyGenericCharacterVar(character, action.varName, operation, value, expiry, outerGenericVars_ ? &outerGenericVars_->transaction : nullptr);
    session         = sessions_.GetSession(id);
    if (!session || !session->character || session->character->id != character ||
        session->registrationGeneration != map || session->worldRegistrationGeneration != world)
    {
        SetLuaActionFailure(result, status, "generic character variable registration ended");
        return false;
    }
    if (!save.Succeeded() && !save.Pending())
    {
        if (save.resultCode == GenericVarResultCode::Unknown)
        {
            session->genericVarsUnknown = true;
            session->unknownGenericVarNames.insert(session->unknownGenericVarNames.end(), names.begin(), names.end());
        }
        result.characterRepositoryError = save.error;
        SetLuaActionFailure(result, status, "generic character variable repository refused");
        return false;
    }
    if (save.Pending())
    {
        auto& cache = outerGenericVars_->caches.at(id);
        for (const auto& name : names)
        {
            cache.nativeWrites.erase(name);
        }
        change(cache.vars);
    }
    else
    {
        change(session->character->vars);
        luaPlayersInWorldStale_ = true;
    }
    return true;
}

std::function<void()> MapRuntime::OverlayGenericVarsForHook(std::uint32_t id)
{
    if (!outerGenericVars_)
    {
        return []
        {
        };
    }
    const auto found   = outerGenericVars_->caches.find(id);
    auto*      session = sessions_.GetSession(id);
    if (found == outerGenericVars_->caches.end() || !session || !session->character)
    {
        return []
        {
        };
    }
    const auto& cache = found->second;
    if (session->character->id != cache.characterId || session->registrationGeneration != cache.mapGeneration ||
        session->worldRegistrationGeneration != cache.worldGeneration)
    {
        return []
        {
        };
    }
    std::unordered_map<std::string, std::optional<CharacterVar>> previous, installed;
    for (const auto& name : cache.names)
    {
        previous[name]  = FindNormalVar(session->character->vars, name);
        installed[name] = FindNormalVar(cache.vars, name);
        ReplaceNormalVar(session->character->vars, name, installed.at(name));
    }
    const auto character = cache.characterId;
    const auto map       = cache.mapGeneration;
    const auto world     = cache.worldGeneration;
    return [this, id, character, map, world, previous = std::move(previous), installed = std::move(installed)]
    {
        auto* current = sessions_.GetSession(id);
        if (!current || !current->character || current->character->id != character ||
            current->registrationGeneration != map || current->worldRegistrationGeneration != world)
        {
            return;
        }
        for (const auto& [name, value] : previous)
        {
            if (SameNormalVar(FindNormalVar(current->character->vars, name), installed.at(name)))
            {
                ReplaceNormalVar(current->character->vars, name, value);
            }
        }
    };
}

void MapRuntime::RecordNativeVarWrite(MapSession& session, const std::string& name)
{
    if (!outerGenericVars_)
    {
        return;
    }
    const auto cache = outerGenericVars_->caches.find(session.sessionId);
    if (cache == outerGenericVars_->caches.end() || !cache->second.names.contains(name))
    {
        return;
    }
    if (!session.character || cache->second.characterId != session.character->id ||
        cache->second.mapGeneration != session.registrationGeneration ||
        cache->second.worldGeneration != session.worldRegistrationGeneration)
    {
        outerGenericVars_->transaction.failed = true;
        return;
    }
    ReplaceNormalVar(cache->second.vars, name, FindNormalVar(session.character->vars, name));
    cache->second.nativeWrites.insert(name);
}

void MapRuntime::FinishOuterGenericVars(bool committed, bool unknown)
{
    if (!outerGenericVars_)
    {
        return;
    }
    auto scope = std::move(*outerGenericVars_);
    outerGenericVars_.reset();
    for (const auto& [id, cache] : scope.caches)
    {
        auto* session = sessions_.GetSession(id);
        if (!session || !session->character || session->character->id != cache.characterId ||
            session->registrationGeneration != cache.mapGeneration || session->worldRegistrationGeneration != cache.worldGeneration)
        {
            continue;
        }
        if (unknown)
        {
            session->genericVarsUnknown = true;
            session->unknownGenericVarNames.insert(session->unknownGenericVarNames.end(), cache.names.begin(), cache.names.end());
        }
        else if (committed && !scope.transaction.failed)
        {
            for (const auto& name : cache.names)
            {
                // Keep literal RAM clear semantics and the actual later native
                // writer, including a write of the unchanged original value.
                if (!cache.nativeWrites.contains(name) &&
                    SameNormalVar(FindNormalVar(session->character->vars, name), cache.previous.at(name)))
                {
                    ReplaceNormalVar(session->character->vars, name, FindNormalVar(cache.vars, name));
                }
            }
        }
    }
    if (committed && !scope.transaction.failed)
    {
        luaPlayersInWorldStale_ = false;
        RefreshLuaPlayersInWorld();
    }
}

bool MapRuntime::ApplyLuaPlayerSetVar(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    auto* session = sessions_.GetSession(status.sessionId);
    if (!session || !session->character || action.varName.empty())
    {
        SetLuaActionFailure(result, status, "generic character variable missing session/name");
        return false;
    }
    if (!RecoverGenericVars(*session))
    {
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        SetLuaActionFailure(result, status, "generic character variable reload held");
        return false;
    }

    return ApplyGenericVarChange(result, status, action, GenericVarOperation::Set, action.varValue, action.varExpiry, [&](auto& vars)
                                 {
                                     ReplaceNormalVar(vars, action.varName, action.varValue == 0 ? std::nullopt : std::optional(CharacterVar{ action.varName, action.varValue, action.varExpiry }));
                                 });
}

bool MapRuntime::ApplyLuaPlayerIncrementVar(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    auto* session = sessions_.GetSession(status.sessionId);
    if (!session || !session->character || action.varName.empty())
    {
        SetLuaActionFailure(result, status, "generic character variable missing session/name");
        return false;
    }
    if (!RecoverGenericVars(*session))
    {
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        SetLuaActionFailure(result, status, "generic character variable reload held");
        return false;
    }

    const auto var       = FindNormalVar(GenericVarView(*session), action.varName);
    const bool lapsed    = var && var->expiry != 0 && var->expiry <= CurrentSecondsUtc();
    const auto candidate = (var && !lapsed ? std::int64_t(var->value) : 0) + std::int64_t(action.varValue);
    if (candidate < std::numeric_limits<std::int32_t>::min() || candidate > std::numeric_limits<std::int32_t>::max())
    {
        return ApplyGenericVarChange(result, status, action, GenericVarOperation::Validate, 0, 0, [](auto&)
                                     {
                                     });
    }
    return ApplyGenericVarChange(result, status, action, lapsed ? GenericVarOperation::Set : GenericVarOperation::Increment, action.varValue, 0, [&](auto& vars)
                                 {
                                     ReplaceNormalVar(vars, action.varName, CharacterVar{ action.varName, std::int32_t(candidate), var && !lapsed ? var->expiry : 0 });
                                 });
}

bool MapRuntime::ApplyLuaPlayerSetVarExpiration(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    auto* session = sessions_.GetSession(status.sessionId);
    if (!session || !session->character || action.varName.empty())
    {
        SetLuaActionFailure(result, status, "generic character variable missing session/name");
        return false;
    }
    if (!RecoverGenericVars(*session))
    {
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        SetLuaActionFailure(result, status, "generic character variable reload held");
        return false;
    }

    const auto var = FindNormalVar(GenericVarView(*session), action.varName);
    const auto now = CurrentSecondsUtc();
    if (!var)
    {
        return ApplyGenericVarChange(result, status, action, GenericVarOperation::Validate, 0, 0, [](auto&)
                                     {
                                     });
    }
    if (var->expiry != 0 && var->expiry <= now)
    {
        return ApplyGenericVarChange(result, status, action, GenericVarOperation::Validate, 0, 0, [&](auto& vars)
                                     {
                                         ReplaceNormalVar(vars, action.varName, std::nullopt);
                                     });
    }
    if (action.varExpiry != 0 && action.varExpiry <= now)
    {
        return ApplyGenericVarChange(result, status, action, GenericVarOperation::Validate, 0, 0, [](auto&)
                                     {
                                     });
    }
    return ApplyGenericVarChange(result, status, action, GenericVarOperation::Set, var->value, action.varExpiry, [&](auto& vars)
                                 {
                                     ReplaceNormalVar(vars, action.varName, CharacterVar{ action.varName, var->value, action.varExpiry });
                                 });
}

bool MapRuntime::ApplyLuaPlayerClearVarsWithPrefix(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    auto* session = sessions_.GetSession(status.sessionId);
    if (!session || !session->character || action.varName.empty())
    {
        SetLuaActionFailure(result, status, "generic character variable missing session/name");
        return false;
    }
    if (!RecoverGenericVars(*session))
    {
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        SetLuaActionFailure(result, status, "generic character variable reload held");
        return false;
    }

    return ApplyGenericVarChange(result, status, action, GenericVarOperation::ClearPrefix, 0, 0, [&](auto& vars)
                                 {
                                     std::erase_if(vars, [&](const auto& var)
                                                   {
                                                       return !IsNativeInventoryReceiptName(var.name) && var.name.rfind(action.varName, 0) == 0;
                                                   });
                                 });
}

bool MapRuntime::ApplyLuaPlayerSetLocalVar(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || action.varName.empty())
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action PlayerSetLocalVar");
        return false;
    }

    session->localVars[action.varName] = action.localVarValue;
    luaPlayersInWorldStale_            = true;
    return true;
}

} // namespace bahamut::map
