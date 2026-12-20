// Runs tests/trust_rules_tests.lua in a bare LuaJIT state. The script prints one
// line per named case and returns its failure count.
#include "lua.hpp"

#include <cstdio>
#include <string>

int main(int argc, char** argv)
{
    if (argc != 3)
    {
        std::fprintf(stderr, "usage: trust_rules_tests <module dir> <test script>\n");
        return 2;
    }

    lua_State* state = luaL_newstate();
    luaL_openlibs(state);

    std::string directory = argv[1];
    if (!directory.empty() && directory.back() != '/' && directory.back() != '\\')
    {
        directory += '/';
    }
    lua_pushstring(state, directory.c_str());
    lua_setglobal(state, "TRUST_DIR");

    int failures = 1;
    if (luaL_dofile(state, argv[2]) != 0)
    {
        std::fprintf(stderr, "trust tests did not run: %s\n", lua_tostring(state, -1));
    }
    else
    {
        failures = static_cast<int>(lua_tointeger(state, -1));
    }

    lua_close(state);
    return failures == 0 ? 0 : 1;
}
