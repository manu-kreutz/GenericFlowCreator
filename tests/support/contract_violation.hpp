#pragma once

#include <stdexcept>

namespace gfc::test {

/// Thrown by the test contract violation handler; the message is the violated predicate.
class ContractViolation : public std::logic_error
{
public:
    using std::logic_error::logic_error;
};

} // namespace gfc::test

/// @brief Expects that @p statement violates a contract.
/// @param statement  the statement to execute; it must throw `ContractViolation`.
#define EXPECT_CONTRACT_VIOLATION(statement) EXPECT_THROW(statement, ::gfc::test::ContractViolation)
