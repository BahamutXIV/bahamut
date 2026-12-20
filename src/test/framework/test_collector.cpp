#include "framework/test_collector.h"

#include "framework/reporters/reporter_container.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <utility>

namespace bahamut::test
{

using namespace std::chrono_literals;

namespace
{

bool IsFrameworkHelper(const std::filesystem::path& relativePath)
{
    const std::string path = relativePath.generic_string();
    return path == "helpers/dispatch_fixtures.lua" || path == "helpers/msq_sandbox.lua" ||
           path == "helpers/expected_stats.lua" || path == "helpers/walkthrough.lua";
}

void PushCallerEnv(lua_State* L)
{
    for (int level = 1; level <= 10; ++level)
    {
        lua_Debug callerInfo;
        if (lua_getstack(L, level, &callerInfo) == 0)
        {
            break;
        }
        if (lua_getinfo(L, "f", &callerInfo) == 0 || !lua_isfunction(L, -1))
        {
            lua_pop(L, 1);
            break;
        }
        if (lua_iscfunction(L, -1))
        {
            lua_pop(L, 1);
            continue;
        }
        lua_getfenv(L, -1);
        lua_remove(L, -2);
        return;
    }
    lua_pushvalue(L, LUA_GLOBALSINDEX);
}

int DofileInCallerEnv(lua_State* L)
{
    const char* path = luaL_checkstring(L, 1);

    PushCallerEnv(L);
    const int environmentIndex = lua_gettop(L);
    if (luaL_loadfile(L, path) != 0)
    {
        return lua_error(L);
    }
    lua_pushvalue(L, environmentIndex);
    lua_setfenv(L, -2);
    lua_call(L, 0, LUA_MULTRET);
    return lua_gettop(L) - environmentIndex;
}

int LoadfileInCallerEnv(lua_State* L)
{
    const char* path = luaL_checkstring(L, 1);

    if (luaL_loadfile(L, path) != 0)
    {
        lua_pushnil(L);
        lua_insert(L, -2);
        return 2;
    }
    PushCallerEnv(L);
    lua_setfenv(L, -2);
    return 1;
}

} // namespace

TestCollector::TestCollector(
    sol::state&           lua,
    std::filesystem::path suitesPath,
    const FilterConfig&   filters,
    ReporterContainer&    reporters)
: lua_(lua)
, suitesPath_(std::move(suitesPath))
, rootSuite_("root", "")
, currentSuite_(&rootSuite_)
, matcher_(filters)
, reporters_(reporters)
, luaFiles_(filters.luaFiles)
{
    RegisterTestFramework();

    const auto testFiles = CollectTestFiles();
    for (const auto& filePath : testFiles)
    {
        LoadTestFile(filePath);
    }

    CountTestsAndSuites();
    std::cout << "Collected " << totalTests_ << " tests in " << totalSuites_ << " suites\n";
}

std::size_t TestCollector::TotalTests() const
{
    return totalTests_;
}

std::size_t TestCollector::TotalSuites() const
{
    return totalSuites_;
}

const TestSuite& TestCollector::RootSuite() const
{
    return rootSuite_;
}

bool TestCollector::HasErrors() const
{
    return hasErrors_;
}

bool TestCollector::ShouldLoadTests(const std::filesystem::path& filePath) const
{
    if (matcher_.ShouldSkipFile(filePath))
    {
        return false;
    }
    const std::string relative = std::filesystem::relative(filePath, suitesPath_).generic_string();
    return !luaFiles_ || std::ranges::find(*luaFiles_, relative) != luaFiles_->end();
}

std::vector<std::filesystem::path> TestCollector::CollectTestFiles() const
{
    std::vector<std::filesystem::path> luaFiles;

    if (!std::filesystem::exists(suitesPath_))
    {
        std::cerr << "Test suites path does not exist: " << suitesPath_.string() << '\n';
        return luaFiles;
    }

    for (const auto& entry : std::filesystem::recursive_directory_iterator(suitesPath_))
    {
        if (entry.is_regular_file())
        {
            if (const auto& path = entry.path(); path.extension() == ".lua" &&
                                                 (IsFrameworkHelper(std::filesystem::relative(path, suitesPath_)) || ShouldLoadTests(path)))
            {
                luaFiles.push_back(path);
            }
        }
    }

    // helpers/ sorts after actions/ and commands/ but must load first, so partition it ahead of
    // the sorted rest (stable keeps each group alphabetical).
    std::ranges::sort(luaFiles);
    std::ranges::stable_partition(luaFiles, [this](const std::filesystem::path& path)
                                  {
                                      return std::filesystem::relative(path, suitesPath_).generic_string().starts_with("helpers/");
                                  });

    return luaFiles;
}

void TestCollector::LoadTestFile(const std::filesystem::path& filePath)
{
    registerTests_                           = ShouldLoadTests(filePath);
    currentFile_                             = filePath.generic_string();
    const std::filesystem::path relativePath = std::filesystem::relative(filePath, suitesPath_);
    std::string                 pathSuiteName;

    std::vector<std::string> pathComponents;
    for (const auto& component : relativePath)
    {
        pathComponents.push_back(component.string());
    }

    for (std::size_t i = 0; i + 1 < pathComponents.size(); ++i)
    {
        if (!pathSuiteName.empty())
        {
            pathSuiteName += "::";
        }
        pathSuiteName += pathComponents[i];
    }

    if (!pathSuiteName.empty())
    {
        currentSuite_ = &rootSuite_.AddChildSuite(pathSuiteName);
    }
    else
    {
        currentSuite_ = &rootSuite_;
    }
    currentSuite_->SetSourceFile(currentFile_);

    sol::environment fileEnv(lua_, sol::create, lua_.globals());
    currentEnvironment_ = fileEnv;

    if (const auto result = lua_.safe_script_file(filePath.string(), fileEnv, &sol::script_pass_on_error); !result.valid())
    {
        const sol::error err = result;
        hasErrors_           = true;
        std::cerr << "Failed to load test file '" << filePath.string() << "': " << err.what() << '\n';

        auto& failedSuite = currentSuite_->AddChildSuite(filePath.stem().string());
        failedSuite.SetSourceFile(currentFile_);
        failedSuite.AddTestCase("File Loading", std::nullopt, err.what());

        reporters_.OnSuiteStart(failedSuite);
        reporters_.OnSuiteEnd(failedSuite, 0ms);
    }

    currentEnvironment_.reset();
    currentSuite_ = &rootSuite_;
}

void TestCollector::RegisterTestFramework()
{
    lua_.set_function(
        "describe",
        [this](const std::string& name, const sol::protected_function& callback)
        {
            if (!registerTests_)
            {
                return;
            }
            TestSuite& newSuite = currentSuite_->AddChildSuite(name);
            newSuite.SetSourceFile(currentFile_);

            TestSuite* const previousSuite = currentSuite_;
            currentSuite_                  = &newSuite;

            sol::environment describeEnv;
            if (currentEnvironment_.has_value())
            {
                describeEnv = sol::environment(lua_, sol::create, *currentEnvironment_);
            }
            else
            {
                describeEnv = sol::environment(lua_, sol::create, lua_.globals());
            }

            newSuite.SetEnvironment(describeEnv);
            sol::set_environment(describeEnv, callback);

            const auto previousEnvironment = currentEnvironment_;
            currentEnvironment_            = describeEnv;

            if (const auto result = callback(); !result.valid())
            {
                const sol::error err = result;
                hasErrors_           = true;
                std::cerr << "Failed to execute describe block '" << name << "': " << err.what() << '\n';
                newSuite.AddTestCase("Describe Setup", std::nullopt, err.what());
            }

            currentEnvironment_ = previousEnvironment;
            currentSuite_       = previousSuite;
        });

    lua_.set_function(
        "it",
        [this](const std::string& name, const sol::protected_function& testFunc)
        {
            auto& testCase = currentSuite_->AddTestCase(name, testFunc);
            if (matcher_.ShouldSkipTest(currentSuite_->FullName() + "::" + name))
            {
                testCase.MarkAsSkipped();
            }
        });

    lua_.set_function(
        "before_each",
        [this](const sol::protected_function& fn)
        {
            currentSuite_->SetBeforeEachFunc(fn);
        });

    lua_.set_function(
        "after_each",
        [this](const sol::protected_function& fn)
        {
            currentSuite_->SetAfterEachFunc(fn);
        });

    lua_.set_function(
        "setup",
        [this](const sol::protected_function& fn)
        {
            currentSuite_->SetSetupFunc(fn);
        });

    lua_.set_function(
        "teardown",
        [this](const sol::protected_function& fn)
        {
            currentSuite_->SetTeardownFunc(fn);
        });

    lua_register(lua_.lua_state(), "dofile", DofileInCallerEnv);
    lua_register(lua_.lua_state(), "loadfile", LoadfileInCallerEnv);
}

void TestCollector::CountTestsAndSuites()
{
    CountSuite(rootSuite_, 0);
}

void TestCollector::CountSuite(const TestSuite& suite, int depth)
{
    if (depth > 0)
    {
        totalSuites_++;
    }

    totalTests_ += suite.TestCases().size();
    for (const auto& child : suite.ChildSuites())
    {
        CountSuite(child, depth + 1);
    }
}

} // namespace bahamut::test
