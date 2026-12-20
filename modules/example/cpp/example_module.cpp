// -----------------------------------
// EXAMPLE C++ CONTENT MODULE
// -----------------------------------
// Enabling or disabling a C++ module requires a rebuild. Packet hooks observe
// only.

#include "cpp_module.h"

#include <iostream>

namespace
{

class ExampleModule final : public bahamut::map::CppModule
{
public:
    void OnInit(bahamut::map::MapRuntime&) override
    {
        std::cout << "example cpp module initialized\n";
    }
};

} // namespace

BAHAMUT_REGISTER_CPP_MODULE(ExampleModule)
