#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::map
{

struct EnmityEntry
{
    std::uint32_t entityId = 0U;
    double        enmity   = 0.0;
};

class EnmityContainer
{
public:
    void                                       AddEnmity(std::uint32_t entityId, double amount);
    void                                       ReduceEnmity(std::uint32_t entityId, std::uint32_t amount);
    void                                       RemoveEntity(std::uint32_t entityId);
    void                                       LockEnmity(std::uint32_t entityId);
    void                                       RefreshEnmityLock();
    void                                       ClearEnmityLock();
    [[nodiscard]] std::optional<std::uint32_t> EnmityLockTarget() const;
    [[nodiscard]] std::optional<std::uint32_t> TopTarget() const;
    [[nodiscard]] std::optional<double>        EnmityForEntity(std::uint32_t entityId) const;
    void                                       Reset();
    [[nodiscard]] std::size_t                  Size() const;

private:
    void ApplySpreadCap();

    // FFXIV 1.20 testing found no time-decay component of enmity.
    // xivl-captures:studies/bluegartr-stat-tests/derived/enmity.csv:5
    std::vector<EnmityEntry> entries_;
    // Padding affects targeting and ratios; only earned enmity sets the spread cap.
    std::optional<std::uint32_t> lockTarget_;
    double                       lockPadding_ = 0.0;
};

} // namespace bahamut::map
