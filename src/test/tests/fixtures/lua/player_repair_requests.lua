-----------------------------------
-- Spec: player repair requests and Bazaar repair
-- The native Catch2 fixture runs these commands through real sol2 and SQL.
-----------------------------------

local fixture = repairFixture

local function fresh(equipped, gil, eligible, level, setup)
    fixture.newWorld(equipped or false, gil or 1000, eligible ~= false, level or 50, setup or '')
end

local function unchanged(before, after)
    assert(after.mode == before.mode)
    assert(after.listings == before.listings)
    assert(after.ownerGil == before.ownerGil)
    assert(after.workerGil == before.workerGil)
    assert(after.workerMaterial == before.workerMaterial)
    assert(after.durability == before.durability)
end

fresh(true)
for _, mode in ipairs({ 1, 2, 3, 0 }) do
    local published = fixture.mode(mode, false, false)
    local state = fixture.snapshot()
    assert(state.mode == mode, string.format('24243 mode %d must persist and publish, including Operate 0; observed mode %s', mode, tostring(state.mode)))
    assert(published.workPackets > 0, string.format('24243 mode %d must publish work', mode))
    assert(published.repairTypePackets == 1, 'publication must contain the repairType property hash and requested byte')
    assert(state.ownerGil == 1000 and state.workerGil == 10, string.format('24243 mode %d posting consumes no payment', mode))
    local duplicate = fixture.mode(mode, false, false)
    assert(duplicate.workPackets == 0, string.format('24243 duplicate mode %d must not publish work again', mode))
end

-- 1069547520 is an integer whose bits also encode float 1.5, not a fractional wire number.
for _, bad in ipairs({ -1, 4, 255, 1069547520 }) do
    local before = fixture.snapshot()
    fixture.mode(bad, false, false)
    unchanged(before, fixture.snapshot())
end

fixture.mode(1, true, false)
assert(fixture.snapshot().mode == 0, 'numeric strings are not bound modes')
fixture.mode(1, false, true)
assert(fixture.snapshot().mode == 0, 'unexpected request operands must be refused')

for _, setup in ipairs({ 'armor_only', 'no_material', 'poor' }) do
    fresh(true, setup == 'poor' and 50 or 1000, true, 50, setup)
    local before = fixture.snapshot()
    local refused = fixture.mode(1, false, false)
    assert(refused.error == 'unfunded_request', setup .. ' must reach the native funding refusal')
    assert(refused.workPackets == 0)
    unchanged(before, fixture.snapshot())
end

fresh(false, 50)
local poor = fixture.snapshot()
fixture.list(100, false, false)
unchanged(poor, fixture.snapshot())

fresh()
local original = fixture.snapshot()
fixture.list(100, false, true)
unchanged(original, fixture.snapshot())
fixture.list(100, false, false)
local listed = fixture.snapshot()
assert(listed.listings == 2 and listed.ownerGil == 900)
assert(listed.durability == original.durability and listed.workerMaterial == original.workerMaterial)
fixture.withdraw()
local withdrawn = fixture.snapshot()
assert(withdrawn.listings == 0 and withdrawn.ownerGil == 1000)
assert(withdrawn.durability == original.durability, 'withdrawal never repairs equipment')
fixture.withdraw()
unchanged(withdrawn, fixture.snapshot())

fresh()
fixture.list(100, false, false)
listed = fixture.snapshot()
fixture.badReady()
unchanged(listed, fixture.snapshot())
fixture.ready(true, false)
unchanged(listed, fixture.snapshot())
fixture.ready(false, true)
local failed = fixture.snapshot()
assert(failed.failedSaveReached, 'the failure must reach the saved condition write')
unchanged(listed, failed)
fixture.ready(false, false)
local settled = fixture.snapshot()
assert(settled.listings == 0 and settled.ownerGil == 900 and settled.workerGil == 110)
assert(settled.durability == settled.maximum)
assert(settled.workerMaterial == listed.workerMaterial - settled.materialCost)
fixture.ready(false, false)
unchanged(settled, fixture.snapshot())

fresh(false, 1000, false)
fixture.list(100, false, false)
listed = fixture.snapshot()
fixture.ready(false, false)
unchanged(listed, fixture.snapshot())

fresh(false, 1000, true, 1)
fixture.list(100, false, false)
listed = fixture.snapshot()
fixture.ready(false, false)
unchanged(listed, fixture.snapshot())

fresh()
fixture.list(2, true, false)
listed = fixture.snapshot()
assert(listed.listings == 2 and listed.ownerGil == 1000)
fixture.ready(false, false)
settled = fixture.snapshot()
assert(settled.listings == 0 and settled.workerReward == 2)
assert(settled.workerGil == 10 and settled.ownerGil == 1000)
assert(settled.durability == settled.maximum)
