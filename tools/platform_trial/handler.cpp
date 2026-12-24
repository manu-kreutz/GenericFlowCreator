#include <contracts>
#include <cstdio>

/// @brief Replaces the default handler, which the library of one compiler of the trial does not contain.
/// @param[in] violation  the violated contract.
void handle_contract_violation(const std::contracts::contract_violation & violation)
{
    static_cast<void>(std::fprintf(stderr, "contract violated: %s\n", violation.comment()));
}
