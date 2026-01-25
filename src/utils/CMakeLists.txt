set(GFC_UTILS_NAME gfc_utils)

add_library(${GFC_UTILS_NAME})

set(GFC_LOG_PATH "${CMAKE_INSTALL_PREFIX}/log/" CACHE STRING "Default log files path for GFC")
message(STATUS "[${CMAKE_PROJECT_NAME}] -> GFC_LOG_PATH set to: ${GFC_LOG_PATH}")

include(cmake/GenerateFile.cmake)

generate_file("version.hpp")
generate_file("env_constants.hpp")

target_sources(${GFC_UTILS_NAME}
    PUBLIC
        FILE_SET CXX_MODULES FILES
            utils.cpp
            logger.cppm
            logger_macros.cppm
            environment.cppm
            timestamp.cppm
)

target_compile_features(${GFC_UTILS_NAME} PUBLIC
    cxx_std_23
)

target_link_libraries(${GFC_UTILS_NAME} PRIVATE
    spdlog::spdlog
)

install(
    TARGETS ${GFC_UTILS_NAME}
    ARCHIVE DESTINATION lib
)
