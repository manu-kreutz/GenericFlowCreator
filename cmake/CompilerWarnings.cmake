# ==================================================================================================
# CompilerWarnings.cmake - strict warnings for GFC's own code (LNG-010)
# ==================================================================================================
# Purpose  : Turns on GCC warnings that find real bugs (conversions, shadowing, dangling cases, ...)
#            and treats them as errors. Third-party code is not affected: it is added as SYSTEM.
# Inputs   : GFC_WARNINGS_AS_ERRORS  option, default ON
# Provides : INTERFACE target gfc_project_warnings, alias gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::project_warnings)
# Notes    : Deliberately NOT enabled:
#            -Wmissing-declarations  fires for every exported function of a module interface unit
#                                    (GCC 16); modules already make non-exported functions invisible.
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_project_warnings INTERFACE)
add_library(gfc::project_warnings ALIAS gfc_project_warnings)

# --- Warnings -------------------------------------------------------------------------------------
target_compile_options(
    gfc_project_warnings
    INTERFACE
        # Basic sets
        -Wall # the commonly useful warnings
        -Wextra # further useful warnings, e.g. unused parameters, missing initialisers
        -Wpedantic # code that is not standard C++ (compiler extensions)
        -pedantic-errors # ... and make those errors, independent of -Werror
        # Conversions and casts
        -Wconversion # implicit conversions that may change a value (e.g. double -> int)
        -Wsign-conversion # implicit conversions between signed and unsigned
        -Warith-conversion # ... also when the operands of an arithmetic operation are converted
        -Wdouble-promotion # float silently promoted to double (hidden cost, unintended precision)
        -Wfloat-equal # == and != on floating point values (usually a rounding bug)
        -Wold-style-cast # C casts (Type)value; use static_cast & co.
        -Wuseless-cast # casts to the type the value already has
        -Wcast-align=strict # casts that increase the required alignment, on every architecture
        -Wcast-qual # casts that remove const or volatile
        -Wzero-as-null-pointer-constant # 0 or NULL instead of nullptr
        # Declarations and names
        -Wshadow # a local name hides another variable, parameter or member
        -Wunused # unused variables, functions, parameters, values
        -Wredundant-decls # the same declaration twice in one scope
        -Wextra-semi # stray semicolons, e.g. after a function body
        -Wundef # an undefined macro is used in #if (silently 0)
        -Wmismatched-tags # class/struct used inconsistently for the same type
        -Wredundant-tags # unnecessary class/struct/enum keywords before a type name
        # Classes
        -Woverloaded-virtual # a function hides a virtual function of a base class
        -Wnon-virtual-dtor # polymorphic class without virtual destructor
        -Wsuggest-override # overriding function without `override`
        -Wdeprecated-copy-dtor # implicit copy operations of a class with a user-provided destructor
        -Wctad-maybe-unsupported # class template argument deduction for a type not designed for it
        # Control flow and logic
        -Wimplicit-fallthrough=5 # switch case falls through without [[fallthrough]]
        -Wswitch-enum # switch over an enum that does not list every enumerator
        -Wmisleading-indentation # indentation suggests a block that does not exist
        -Wduplicated-cond # the same condition twice in an if-else-if chain
        -Wduplicated-branches # if and else do the same
        -Wlogical-op # suspicious logical operators, e.g. `a == 1 && a == 1`
        -Wnull-dereference # paths that dereference a null pointer (needs optimisation to see most)
        # Formatting (printf-style functions)
        -Wformat=2 # non-literal format strings and argument type mismatches
        -Wformat-overflow=2 # output that may overflow the destination buffer
        -Wformat-truncation=2 # output that may be truncated
        -Wformat-signedness # signed/unsigned mismatch between format and argument
        # Language features that are deprecated or risky
        -Wcomma-subscript # a comma inside [] (deprecated, means something else since C++23)
        -Wvolatile # deprecated uses of volatile
        -Wstrict-null-sentinel # uncasted NULL as sentinel of a variadic function
        -Wtrampolines # code that needs an executable stack (nested function trampolines)
        -Wvla # variable-length arrays (not C++, unbounded stack use)
        -Wstack-usage=65536 # a function needs more than 64 KiB of stack (or an unbounded amount)
        -Wtrivial-auto-var-init # an automatic variable cannot be initialised automatically
        # Make all of the above errors (GFC_WARNINGS_AS_ERRORS, default ON)
        $<$<BOOL:${GFC_WARNINGS_AS_ERRORS}>:-Werror>
)
