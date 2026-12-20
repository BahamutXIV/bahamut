#pragma once

// Must be included before any project header that could transitively include
// <windows.h>: mysql.h needs NOMINMAX/WIN32_LEAN_AND_MEAN defined first.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#endif

#include <mysql.h>
