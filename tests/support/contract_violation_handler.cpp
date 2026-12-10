// gfc-lint: gcc-only (uses the native contracts API, which the Clang tooling does not know yet)
#include "contract_violation.hpp"

#include <contracts>

// Replaces the default contract violation handler for all test executables (TST-005):
// instead of terminating, a violation throws gfc::test::ContractViolation, so tests can use EXPECT_THROW.
//
// libstdc++ does not declare the replaceable handler in <contracts>, hence the declaration here.
void handle_contract_violation(const std::contracts::contract_violation & violation);

/// @brief Reports a contract violation by throwing instead of terminating.
/// @param[in] violation  the violated contract.
/// @throws gfc::test::ContractViolation always, with the text of the violated condition.
void handle_contract_violation(const std::contracts::contract_violation & violation)
{
    throw gfc::test::ContractViolation{ violation.comment() };
}
