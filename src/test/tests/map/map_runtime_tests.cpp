#include <catch2/catch_test_macros.hpp>

// Defined in map_runtime_tests_inventory.cpp and map_runtime_tests_trade.cpp.
void TestLoginRuntimeRoutesLuaItemPackageAddItemAction();
void TestLoginRuntimeGroupsLuaItemPackageOperationActions();
void TestRuntimeTradeUsesDistinctItemIdNamespaces();

TEST_CASE("Legacy inventory allocations use saved namespace floors", "[map][inventory][database][map-runtime]")
{
    TestLoginRuntimeRoutesLuaItemPackageAddItemAction();
    TestLoginRuntimeGroupsLuaItemPackageOperationActions();
    TestRuntimeTradeUsesDistinctItemIdNamespaces();
}
