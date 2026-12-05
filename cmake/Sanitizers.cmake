# Sanitizers (LNG-009)
if(NOT GFC_SANITIZERS)
    return()
endif()

if("thread" IN_LIST GFC_SANITIZERS AND "address" IN_LIST GFC_SANITIZERS)
    message(FATAL_ERROR "The thread and address sanitizers cannot be combined.")
endif()

list(JOIN GFC_SANITIZERS "," _gfc_sanitizers)
add_compile_options(-fsanitize=${_gfc_sanitizers} -fno-omit-frame-pointer -fno-sanitize-recover=all)
add_link_options(-fsanitize=${_gfc_sanitizers})
message(STATUS "[GFC] Sanitizers enabled: ${_gfc_sanitizers}")
