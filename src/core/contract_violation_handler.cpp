// gfc-lint: gcc-only (uses the native contracts API, which the Clang tooling does not know yet)
#include <contracts>

// libstdc++ does not declare the replaceable handler in <contracts>, hence the declaration here.
void handle_contract_violation(const std::contracts::contract_violation & violation);

/// @brief Reports a contract violation like the default handler of libstdc++; then the program ends (LNG-004).
/// @details Only for Windows on ARM64 (CMakeLists.txt): libstdc++ defines its default handler as a weak symbol,
///          which the linker does not find in a library there. The function behind it has an ordinary symbol.
/// @param[in] violation  the violated contract.
void handle_contract_violation(const std::contracts::contract_violation & violation)
{
    std::contracts::invoke_default_contract_violation_handler(violation);
}
