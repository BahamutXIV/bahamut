#include "arguments.h"

namespace bahamut::common
{

Arguments::Arguments(std::vector<ArgumentDefinition> definitions, int argc, char** argv)
: definitions_(std::move(definitions))
{
    rawArgs_.reserve(static_cast<std::size_t>(std::max(0, argc - 1)));
    for (int index = 1; index < argc; ++index)
    {
        rawArgs_.emplace_back(argv[index]);
    }

    for (const std::string& raw : rawArgs_)
    {
        bool                   recognized = false;
        const std::string_view rawView(raw);

        for (const ArgumentDefinition& definition : definitions_)
        {
            if (definition.type == ArgumentType::Flag)
            {
                if (rawView == definition.name)
                {
                    recognized = true;
                    break;
                }
            }
            else
            {
                if (rawView.size() > definition.name.size() && rawView.substr(0, definition.name.size()) == definition.name && rawView[definition.name.size()] == '=')
                {
                    recognized = true;
                    break;
                }
            }
        }

        if (!recognized)
        {
            unknown_.push_back(raw);
        }
    }
}

bool Arguments::Has(std::string_view name) const noexcept
{
    for (const std::string& raw : rawArgs_)
    {
        if (std::string_view(raw) == name)
        {
            return true;
        }
    }
    return false;
}

std::optional<std::string_view> Arguments::Value(std::string_view name) const noexcept
{
    for (const std::string& raw : rawArgs_)
    {
        const std::string_view rawView(raw);
        if (rawView.size() > name.size() && rawView.substr(0, name.size()) == name && rawView[name.size()] == '=')
        {
            return rawView.substr(name.size() + 1);
        }
    }
    return std::nullopt;
}

const std::vector<std::string>& Arguments::Raw() const noexcept
{
    return rawArgs_;
}

const std::vector<std::string>& Arguments::Unknown() const noexcept
{
    return unknown_;
}

const std::vector<ArgumentDefinition>& Arguments::Definitions() const noexcept
{
    return definitions_;
}

} // namespace bahamut::common
