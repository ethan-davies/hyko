function(hyko_copy_runtime_dlls target)
    if(NOT WIN32)
        return()
    endif()

    get_filename_component(hyko_compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -D "EXE=$<TARGET_FILE:${target}>"
            -D "DEST=$<TARGET_FILE_DIR:${target}>"
            -D "DIRS=${hyko_compiler_dir}"
            -P "${CMAKE_SOURCE_DIR}/cmake/CopyRuntimeDlls.cmake"
        VERBATIM
    )
endfunction()
