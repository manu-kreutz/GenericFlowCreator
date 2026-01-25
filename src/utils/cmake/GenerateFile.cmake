function(generate_file file_name)
    set(template_path "${CMAKE_CURRENT_SOURCE_DIR}/cmake/templates/${file_name}.in")
    set(output_path "${CMAKE_CURRENT_SOURCE_DIR}/${file_name}")

    message(STATUS "[${CMAKE_PROJECT_NAME}] -> Generating file: ${file_name}")

    configure_file(
        ${template_path}
        ${output_path}
        @ONLY
    )

endfunction(generate_file file_name)
