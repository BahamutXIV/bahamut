#include "framework/test_case.h"

#include <utility>

namespace bahamut::test
{

TestCase::TestCase(
    std::string                            name,
    std::optional<sol::protected_function> func,
    std::string                            parentPath,
    std::string                            failureMessage)
: name_(std::move(name))
, testFunc_(std::move(func))
, parentPath_(std::move(parentPath))
, failureMessage_(std::move(failureMessage))
{
}

std::string TestCase::FullName() const
{
    return parentPath_.empty() ? name_ : parentPath_ + " > " + name_;
}

const std::string& TestCase::Name() const
{
    return name_;
}

const std::optional<sol::protected_function>& TestCase::TestFunc() const
{
    return testFunc_;
}

const std::string& TestCase::FailureMessage() const
{
    return failureMessage_;
}

bool TestCase::IsSkipped() const
{
    return skipped_;
}

void TestCase::MarkAsSkipped()
{
    skipped_ = true;
}

} // namespace bahamut::test
