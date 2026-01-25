set(GFC_NAME GenericFlowCreator)

add_executable(${GFC_NAME}
    main.cpp
)

target_link_libraries(${GFC_NAME} PRIVATE
    gfc_utils
)

target_compile_features(${GFC_NAME} PUBLIC
    cxx_std_23
)

install(TARGETS ${GFC_NAME} DESTINATION bin)
