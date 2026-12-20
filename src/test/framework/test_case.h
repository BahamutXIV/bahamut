#pragma once

#include <sol/sol.hpp>

#include <optional>
#include <string>

namespace bahamut::test
{

class TestCase
{
public:
    TestCase(
        std::string                            name,
        std::optional<sol::protected_function> func,
        std::string                            parentPath,
        std::string                            failureMessage);

    [[nodiscard]] std::string                                   FullName() const;
    [[nodiscard]] const std::string&                            Name() const;
    [[nodiscard]] const std::optional<sol::protected_function>& TestFunc() const;
    [[nodiscard]] const std::string&                            FailureMessage() const;
    [[nodiscard]] bool                                          IsSkipped() const;
    void                                                        MarkAsSkipped();

private:
    std::string                            name_;
    std::optional<sol::protected_function> testFunc_;
    std::string                            parentPath_;
    std::string                            failureMessage_;
    bool                                   skipped_ = false;
};

} // namespace bahamut::test
