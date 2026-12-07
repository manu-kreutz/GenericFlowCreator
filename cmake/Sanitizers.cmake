# ==================================================================================================
# Sanitizers.cmake - run-time error detectors (LNG-009)
# ==================================================================================================
# Purpose  : Instruments the whole build with GCC sanitizers, so the test suite detects memory errors,
#            undefined behaviour and data races. Used by the presets gcc-asan-ubsan and gcc-tsan.
# Inputs   : GFC_SANITIZERS  cache list, e.g. "address;undefined" or "thread"; empty = disabled
# Provides : global compile and link options (global, so that third-party code is instrumented too)
# Usage    : include(Sanitizers) in the top-level CMakeLists.txt
# ==================================================================================================

if (NOT GFC_SANITIZERS)
    return()
endif ()

# --- Validation -----------------------------------------------------------------------------------
# ThreadSanitizer and AddressSanitizer both replace the memory allocator and cannot run together.
if ("thread" IN_LIST GFC_SANITIZERS AND "address" IN_LIST GFC_SANITIZERS)
    message(FATAL_ERROR "The thread and address sanitizers cannot be combined.")
endif ()

# --- Compile and link options ---------------------------------------------------------------------
list(JOIN GFC_SANITIZERS "," _gfc_sanitizers)
add_compile_options(
    # The selected sanitizers, e.g. -fsanitize=address,undefined:
    #   address   - out-of-bounds accesses, use-after-free, double free, leaks (AddressSanitizer)
    #   undefined - signed overflow, invalid shifts, misaligned or null accesses, bad casts (UBSan)
    #   thread    - data races between threads (ThreadSanitizer)
    -fsanitize=${_gfc_sanitizers}
    # Keeps the frame pointer, so the sanitizer reports show complete and exact stack traces.
    -fno-omit-frame-pointer
    # Aborts at the first finding. UBSan otherwise only prints a message and continues, and the
    # test would still pass.
    -fno-sanitize-recover=all
)
# The sanitizer run-time libraries must be linked as well.
add_link_options(-fsanitize=${_gfc_sanitizers})

message(STATUS "[GFC] Sanitizers enabled: ${_gfc_sanitizers}")
