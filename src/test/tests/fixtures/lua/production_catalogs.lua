-- Production Map startup requires these catalogs even with scoped behavior fixtures.
dofile('scripts/enum/item.lua')
dofile('scripts/enum/grand_company.lua')
dofile('scripts/enum/quest.lua')
package.loaded['data/shops'] = dofile('scripts/data/shops.lua')
package.loaded['data/gc_seal_shop_items'] = dofile('scripts/data/gc_seal_shop_items.lua')
package.loaded['globals/shop'] = dofile('scripts/globals/shop.lua')
-- The Guildleve base class requires the content framework, which the fixture
-- scripts root does not carry; load it from the repository scripts first.
local fixturePath = package.path
package.path = 'scripts/?.lua;' .. fixturePath
require('globals/interaction/content')
package.path = fixturePath
package.loaded['globals/guildleve'] = dofile('scripts/globals/guildleve.lua')
