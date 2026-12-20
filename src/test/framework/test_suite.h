#pragma once

#include "framework/test_case.h"

#include <sol/sol.hpp>

#include <optional>
#include <string>
#include <vector>

namespace bahamut::test
{

class TestSuite
{
public:
    explicit TestSuite(const std::string& name, const std::string& fullPath = "", TestSuite* parent = nullptr);

    TestSuite& AddChildSuite(const std::string& name);
    TestCase&  AddTestCase(
        const std::string&                     name,
        std::optional<sol::protected_function> func,
        std::string                            failureMessage = {});

    void SetSetupFunc(sol::protected_function func);
    void SetTeardownFunc(sol::protected_function func);
    void SetBeforeEachFunc(sol::protected_function func);
    void SetAfterEachFunc(sol::protected_function func);

    [[nodiscard]] std::string                   FullName() const;
    [[nodiscard]] std::string                   Name() const;
    [[nodiscard]] const std::vector<TestSuite>& ChildSuites() const;
    [[nodiscard]] const std::vector<TestCase>&  TestCases() const;

    [[nodiscard]] sol::protected_function SetupFunc() const;
    [[nodiscard]] sol::protected_function TeardownFunc() const;
    [[nodiscard]] sol::protected_function BeforeEachFunc() const;
    [[nodiscard]] sol::protected_function AfterEachFunc() const;

    void                     SetEnvironment(sol::environment env);
    [[nodiscard]] TestSuite* Parent() const;

    void                             SetSourceFile(const std::string& filePath);
    [[nodiscard]] const std::string& SourceFile() const;

private:
    void SetHookFunction(sol::protected_function& target, sol::protected_function func, const std::string& hookName);

    std::string            name_;
    std::string            fullPath_;
    std::string            sourceFile_;
    std::vector<TestCase>  testCases_;
    std::vector<TestSuite> childSuites_;

    sol::protected_function setupFunc_;
    sol::protected_function teardownFunc_;
    sol::protected_function beforeEachFunc_;
    sol::protected_function afterEachFunc_;

    TestSuite*       parent_;
    sol::environment environment_;
};

} // namespace bahamut::test
