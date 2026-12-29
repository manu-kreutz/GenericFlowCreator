#include "gfc/contracts.hpp"

namespace {
/// @brief Halves an even number.
/// @param[in] number  the number; must be even.
/// @return half of the number.
int half(int number) GFC_PRE(number % 2 == 0)
{
    return number / 2;
}
} // namespace

/// @brief Violates a contract on purpose, to test what a program without a handler of its own does (LNG-004).
/// @param[in] argument_count  number of arguments; 1 without any, which is odd.
/// @return never, if contracts are enforced.
int main(int argument_count, char * /*arguments*/[])
{
    return half(argument_count);
}
