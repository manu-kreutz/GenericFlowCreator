# C++26 contracts (LNG-003, LNG-004)
set(_gfc_contract_semantics ignore observe enforce quick_enforce)
if(NOT GFC_CONTRACT_SEMANTIC IN_LIST _gfc_contract_semantics)
    message(FATAL_ERROR "GFC_CONTRACT_SEMANTIC must be one of: ${_gfc_contract_semantics}")
endif()

add_compile_options(-fcontracts -fcontract-evaluation-semantic=${GFC_CONTRACT_SEMANTIC})
message(STATUS "[GFC] Contracts enabled, evaluation semantic: ${GFC_CONTRACT_SEMANTIC}")

# GCC 16 ships the default contract violation handler in libstdc++exp.
link_libraries(stdc++exp)
