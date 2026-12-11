#pragma once

/// @file
/// Contract annotations (requirements LNG-003, decision D-2).
///
/// The build compiler (GCC >= 16) supports C++26 contracts natively, so these macros expand to the
/// native `pre`, `post` and `contract_assert` syntax. The Clang based tooling (clangd, clang-tidy, mrdocs)
/// cannot parse contracts yet; for it the macros expand to nothing.
/// Remove this header once the tooling understands contracts.
///
/// Usage:
/// @code
/// int divide(int a, int b) GFC_PRE(b != 0) GFC_POST(r: r * b <= a)
/// {
///     GFC_ASSERT(a >= 0);
///     return a / b;
/// }
/// @endcode
///
/// @note Functions with preconditions must not be `noexcept` (narrow contract), otherwise a throwing
///       violation handler (as used in the tests, TST-005) terminates the program.
///
/// @warning GCC 16.2 drops `pre` and `post` of templated functions (function templates, member templates,
///          members of class templates) that a module exports, when an importing translation unit
///          instantiates them; `contract_assert` in the body is still checked. In templates exported from
///          modules, check preconditions with GFC_ASSERT at the start of the body and postconditions with
///          GFC_ASSERT before each return, and keep `@pre`/`@post` in the documentation:
/// @code
/// template<std::regular T>
/// const T & History<T>::undo()
/// {
///     GFC_ASSERT(canUndo()); // precondition; GFC_PRE is not checked in templates (see above)
///     ...
/// }
/// @endcode

/// @warning GCC 16.2 also needs contract support in every translation unit that instantiates such a
///          template: a module unit that never uses a contract itself fails to link
///          (`__tu_has_violation` is undefined). Instantiate the template in a unit that uses contracts,
///          e.g. behind a non-template function there (see gfc::gui::Workbench::run).

#if defined(__cpp_contracts)
/// @brief Precondition of a function: `pre(...)`.
/// @param ...  the condition that must hold when the function is called.
#    define GFC_PRE(...) pre(__VA_ARGS__)
/// @brief Postcondition of a function: `post(...)`, optionally naming the result (`GFC_POST(r: r > 0)`).
/// @param ...  the condition that must hold when the function returns, optionally prefixed by `name:`.
#    define GFC_POST(...) post(__VA_ARGS__)
/// @brief Assertion inside a function body: `contract_assert(...)`.
/// @param ...  the condition that must hold at this point.
#    define GFC_ASSERT(...) contract_assert(__VA_ARGS__)
#else
/// @brief Precondition of a function (no-op for tools without contract support).
/// @param ...  the condition that must hold when the function is called.
#    define GFC_PRE(...)
/// @brief Postcondition of a function (no-op for tools without contract support).
/// @param ...  the condition that must hold when the function returns, optionally prefixed by `name:`.
#    define GFC_POST(...)
/// @brief Assertion inside a function body (no-op for tools without contract support).
/// @param ...  the condition that must hold at this point.
#    define GFC_ASSERT(...) static_cast<void>(0)
#endif
