#include "mob/enmity_container.h"

#include <algorithm>

namespace bahamut::map
{

void EnmityContainer::AddEnmity(const std::uint32_t entityId, const double amount)
{
    if (amount <= 0.0)
    {
        return;
    }

    for (EnmityEntry& entry : entries_)
    {
        if (entry.entityId == entityId)
        {
            entry.enmity += amount;
            ApplySpreadCap();
            return;
        }
    }
    entries_.push_back(EnmityEntry{ entityId, amount });
    ApplySpreadCap();
}

void EnmityContainer::ReduceEnmity(const std::uint32_t entityId, const std::uint32_t amount)
{
    for (EnmityEntry& entry : entries_)
    {
        if (entry.entityId == entityId)
        {
            entry.enmity = std::max(0.0, entry.enmity - static_cast<double>(amount));
            ApplySpreadCap();
            return;
        }
    }
}

void EnmityContainer::ApplySpreadCap()
{
    if (entries_.size() < 2U)
    {
        return;
    }

    const auto lowest = std::min_element(
        entries_.begin(), entries_.end(), [](const EnmityEntry& left, const EnmityEntry& right)
        {
            return left.enmity < right.enmity;
        });
    const double cap = lowest->enmity + 27000.0;
    for (EnmityEntry& entry : entries_)
    {
        entry.enmity = std::min(entry.enmity, cap);
    }
}

void EnmityContainer::RemoveEntity(const std::uint32_t entityId)
{
    if (lockTarget_ == entityId)
    {
        ClearEnmityLock();
    }
    entries_.erase(
        std::remove_if(
            entries_.begin(),
            entries_.end(),
            [entityId](const EnmityEntry& entry)
            {
                return entry.entityId == entityId;
            }),
        entries_.end());
}

std::optional<std::uint32_t> EnmityContainer::TopTarget() const
{
    const EnmityEntry* top       = nullptr;
    double             topEnmity = 0.0;
    for (const EnmityEntry& entry : entries_)
    {
        const double enmity = entry.enmity + (lockTarget_ == entry.entityId ? lockPadding_ : 0.0);
        if (top == nullptr || enmity > topEnmity)
        {
            top       = &entry;
            topEnmity = enmity;
        }
    }
    if (top == nullptr)
    {
        return std::nullopt;
    }
    return top->entityId;
}

std::optional<double> EnmityContainer::EnmityForEntity(const std::uint32_t entityId) const
{
    for (const EnmityEntry& entry : entries_)
    {
        if (entry.entityId == entityId)
        {
            return entry.enmity + (lockTarget_ == entityId ? lockPadding_ : 0.0);
        }
    }
    return std::nullopt;
}

void EnmityContainer::Reset()
{
    ClearEnmityLock();
    entries_.clear();
}

void EnmityContainer::LockEnmity(const std::uint32_t entityId)
{
    ClearEnmityLock();
    const bool wasEmpty = entries_.empty();
    if (!EnmityForEntity(entityId))
    {
        entries_.push_back(EnmityEntry{ entityId, 0.0 });
    }
    lockTarget_ = entityId;
    if (wasEmpty)
    {
        // With no leader to exceed, the lock still starts one point ahead.
        lockPadding_ = 1.0;
        return;
    }
    RefreshEnmityLock();
}

void EnmityContainer::RefreshEnmityLock()
{
    if (!lockTarget_)
    {
        return;
    }
    const auto top = TopTarget();
    if (top && top != lockTarget_)
    {
        lockPadding_ += EnmityForEntity(*top).value() + 1.0 - EnmityForEntity(*lockTarget_).value();
    }
}

void EnmityContainer::ClearEnmityLock()
{
    for (EnmityEntry& entry : entries_)
    {
        if (lockTarget_ == entry.entityId)
        {
            entry.enmity = std::max(1.0, entry.enmity);
            break;
        }
    }
    lockTarget_.reset();
    lockPadding_ = 0.0;
}

std::optional<std::uint32_t> EnmityContainer::EnmityLockTarget() const
{
    return lockTarget_;
}

std::size_t EnmityContainer::Size() const
{
    return entries_.size();
}

} // namespace bahamut::map
