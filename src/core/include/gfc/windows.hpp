#pragma once

/// @file
/// The Windows interface as GFC needs it; empty on other systems. Belongs into the global module fragment,
/// before every other header that includes windows.h itself, such as those of spdlog.

#ifdef _WIN32

// windows.h defines ERROR as a macro unless NOGDI is set, and min and max unless NOMINMAX is set.
#    ifndef NOGDI
#        define NOGDI
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif

// windows.h declares functions of this header as extern "C", which contradicts `import std;` if it comes first.
#    ifdef __x86_64__
#        include <x86intrin.h>
#    endif

#    include <windows.h>

#endif
