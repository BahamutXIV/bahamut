# PCG Random

This directory vendors the header-only PCG C++ implementation at commit
`428802d1a5634f96bcd0705fab379ff0113bcf13` from
https://github.com/imneme/pcg-cpp.

Bahamut uses only the `pcg32` engine through the Lua host's private random
stream implementation. The rest of the upstream API is not exposed to Lua.

The upstream Apache 2.0 and MIT license texts are preserved beside the
headers.
