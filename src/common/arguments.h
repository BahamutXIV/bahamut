#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::common
{

enum class ArgumentType
{
    Flag,
    Single,
};

struct ArgumentDefinition
{
    std::string  name;
    std::string  description;
    ArgumentType type = ArgumentType::Flag;
};

class Arguments
{
public:
    Arguments(std::vector<ArgumentDefinition> definitions, int argc, char** argv);

    [[nodiscard]] bool                            Has(std::string_view name) const noexcept;
    [[nodiscard]] std::optional<std::string_view> Value(std::string_view name) const noexcept;

    [[nodiscard]] const std::vector<std::string>&        Raw() const noexcept;
    [[nodiscard]] const std::vector<std::string>&        Unknown() const noexcept;
    [[nodiscard]] const std::vector<ArgumentDefinition>& Definitions() const noexcept;

private:
    std::vector<ArgumentDefinition> definitions_;
    std::vector<std::string>        rawArgs_;
    std::vector<std::string>        unknown_;
};

} // namespace bahamut::common
