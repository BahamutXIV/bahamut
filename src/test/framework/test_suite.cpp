#include "framework/test_suite.h"

#include <iostream>
#include <utility>

namespace bahamut::test
{

TestSuite::TestSuite(const std::string& name, const std::string& fullPath, TestSuite* parent)
: name_(name)
, fullPath_(fullPath.empty() ? name : fullPath)
, parent_(parent)
{
}

TestSuite& TestSuite::AddChildSuite(const std::string& name)
{
    const std::string childFullPath = parent_ ? fullPath_ + "::" + name : name;
    childSuites_.emplace_back(name, childFullPath, this);
    return childSuites_.back();
}

TestCase& TestSuite::AddTestCase(
    const std::string&                     name,
    std::optional<sol::protected_function> func,
    std::string                            failureMessage)
{
    testCases_.emplace_back(name, std::move(func), fullPath_, std::move(failureMessage));
    return testCases_.back();
}

void TestSuite::SetHookFunction(sol::protected_function& target, sol::protected_function func, const std::string& hookName)
{
    if (target.valid())
    {
        std::cerr << "Test suite '" << fullPath_ << "' already has a " << hookName
                  << " function defined. Only one " << hookName << " function is allowed per suite.\n";
        return;
    }
    target = std::move(func);
}

void TestSuite::SetSetupFunc(sol::protected_function func)
{
    SetHookFunction(setupFunc_, std::move(func), "setup");
}

void TestSuite::SetTeardownFunc(sol::protected_function func)
{
    SetHookFunction(teardownFunc_, std::move(func), "teardown");
}

void TestSuite::SetBeforeEachFunc(sol::protected_function func)
{
    SetHookFunction(beforeEachFunc_, std::move(func), "before_each");
}

void TestSuite::SetAfterEachFunc(sol::protected_function func)
{
    SetHookFunction(afterEachFunc_, std::move(func), "after_each");
}

void TestSuite::SetEnvironment(sol::environment env)
{
    environment_ = std::move(env);
}

TestSuite* TestSuite::Parent() const
{
    return parent_;
}

void TestSuite::SetSourceFile(const std::string& filePath)
{
    sourceFile_ = filePath;
}

const std::string& TestSuite::SourceFile() const
{
    return sourceFile_;
}

std::string TestSuite::FullName() const
{
    return fullPath_;
}

std::string TestSuite::Name() const
{
    return name_;
}

const std::vector<TestSuite>& TestSuite::ChildSuites() const
{
    return childSuites_;
}

const std::vector<TestCase>& TestSuite::TestCases() const
{
    return testCases_;
}

sol::protected_function TestSuite::SetupFunc() const
{
    return setupFunc_;
}

sol::protected_function TestSuite::TeardownFunc() const
{
    return teardownFunc_;
}

sol::protected_function TestSuite::BeforeEachFunc() const
{
    return beforeEachFunc_;
}

sol::protected_function TestSuite::AfterEachFunc() const
{
    return afterEachFunc_;
}

} // namespace bahamut::test
