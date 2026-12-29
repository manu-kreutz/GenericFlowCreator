# ==================================================================================================
# Hardening.cmake - security hardening for every target (LNG-010)
# ==================================================================================================
# Purpose  : Makes memory errors fail loudly instead of silently corrupting data, and makes exploits
#            of remaining bugs harder. Active in every build type, not only in release builds.
# Inputs   : GFC_ENABLE_HARDENING  option, default ON (top-level CMakeLists.txt)
# Provides : global compile and link options. They are global on purpose: third-party code and the
#            `std` module must be built with the same flags (see top-level CMakeLists.txt).
# Usage    : include(Hardening) in the top-level CMakeLists.txt
# ==================================================================================================

if (NOT GFC_ENABLE_HARDENING)
    return()
endif ()

# --- Compile options: all architectures -----------------------------------------------------------
add_compile_options(
    # libstdc++ checks the preconditions of its containers and algorithms at run time, e.g. an out-of-
    # range operator[], front() on an empty vector or an invalid iterator range. Cheap enough to keep
    # in release builds; a violation aborts with a message instead of reading foreign memory.
    -D_GLIBCXX_ASSERTIONS
    # Places a canary value before the return address of every function that has local arrays or
    # locals whose address is taken; a stack buffer overflow is detected when the function returns.
    -fstack-protector-strong
    # Checks buffer sizes of memcpy, strcpy, sprintf, ... at compile time and at run time, level 3 also
    # for sizes only known at run time. It needs optimisation, hence only for optimised builds. The
    # -U first removes a level that a distribution compiler may already define by default.
    $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-U_FORTIFY_SOURCE>
    $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-D_FORTIFY_SOURCE=3>
)

# --- Compile options: all but Windows on ARM64 -----------------------------------------------------
if (NOT (WIN32 AND CMAKE_SYSTEM_PROCESSOR STREQUAL "ARM64"))
    # Touches every page when the stack grows by more than one page, so a large allocation cannot
    # jump over the guard page into another memory region ("stack clash"). For Windows on ARM64, GCC always
    # does this in its own way (-fstack-check). The two exclude each other, and this option would assume
    # guard pages of 64 KiB, while those of Windows have 4 KiB: a function with much data could crash.
    add_compile_options(-fstack-clash-protection)
endif ()

# --- Compile options: x86_64 only -----------------------------------------------------------------
if (CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    # Intel Control-flow Enforcement Technology: indirect jumps/calls may only land on marked
    # instructions (IBT) and return addresses are checked against a shadow stack (SHSTK). Blocks
    # return- and jump-oriented programming on CPUs that support it; a no-op on older CPUs.
    add_compile_options(-fcf-protection=full)
endif ()

# --- Compile options: ARM64 Linux only ------------------------------------------------------------
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    # The counterpart on ARM64: return addresses are signed and checked before the return (PAC), and
    # functions are marked as targets of indirect jumps and calls (BTI). The system enforces BTI only
    # for a program in which every object file has the marks, including those of the C++ runtime. A
    # no-op on older CPUs.
    add_compile_options(-mbranch-protection=standard)
endif ()

# --- Link options: Linux (ELF) only ---------------------------------------------------------------
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # -z,relro      : the relocation tables (e.g. the GOT) become read-only after start-up.
    # -z,now        : resolves all symbols at start-up, so relro can cover the whole GOT ("full RELRO").
    # -z,noexecstack: the stack is never executable, so code injected into it cannot run.
    add_link_options(-Wl,-z,relro,-z,now,-z,noexecstack)
endif ()

# --- Link options: Windows (PE) only --------------------------------------------------------------
if (WIN32)
    # --dynamicbase, --high-entropy-va: the program is loaded at a random 64-bit address (ASLR), so an
    #                                   attacker cannot know where its code is.
    # --nxcompat                      : data and stack are never executable (DEP).
    add_link_options(-Wl,--dynamicbase,--high-entropy-va,--nxcompat)
endif ()
