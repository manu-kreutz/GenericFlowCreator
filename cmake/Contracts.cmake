# ==================================================================================================
# Contracts.cmake - C++26 contracts (LNG-003, LNG-004)
# ==================================================================================================
# Purpose  : Enables the native C++26 contract checks (pre, post, contract_assert) of GCC and selects
#            what happens when a contract is violated.
# Inputs   : GFC_CONTRACT_SEMANTIC  cache string: ignore | observe | enforce | quick_enforce
# Provides : global compile options and the contract run-time library for every target
# Usage    : include(Contracts) in the top-level CMakeLists.txt
# ==================================================================================================

# --- Validation -----------------------------------------------------------------------------------
set(_gfc_contract_semantics ignore observe enforce quick_enforce)
if (NOT GFC_CONTRACT_SEMANTIC IN_LIST _gfc_contract_semantics)
    message(FATAL_ERROR "GFC_CONTRACT_SEMANTIC must be one of: ${_gfc_contract_semantics}")
endif ()

# --- Compile options ------------------------------------------------------------------------------
# Only for C++: C sources of dependencies (GLFW) do not know these flags.
add_compile_options(
    # Enables C++26 contracts (P2900) in GCC 16; without it `pre`/`post` do not compile.
    $<$<COMPILE_LANGUAGE:CXX>:-fcontracts>
    # What a violated contract does:
    #   ignore        - the check is not evaluated
    #   observe       - the violation handler runs, then the program continues
    #   enforce       - the violation handler runs, then the program terminates (default)
    #   quick_enforce - terminates immediately, without calling the handler
    $<$<COMPILE_LANGUAGE:CXX>:-fcontract-evaluation-semantic=${GFC_CONTRACT_SEMANTIC}>
)

# --- Link libraries -------------------------------------------------------------------------------
# GCC 16 ships the default contract violation handler in the experimental library libstdc++exp.
link_libraries(stdc++exp)

message(STATUS "[GFC] Contracts enabled, evaluation semantic: ${GFC_CONTRACT_SEMANTIC}")
