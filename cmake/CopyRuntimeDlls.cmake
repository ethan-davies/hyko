# Copies non-system runtime DLLs (libc++, ASan, and anything they need) next to
# an executable so it starts from a terminal that does not have the compiler on PATH.
if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
endif()

if(NOT EXE OR NOT DEST)
    message(FATAL_ERROR "CopyRuntimeDlls.cmake requires EXE and DEST")
endif()

file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${EXE}"
    RESOLVED_DEPENDENCIES_VAR hyko_resolved
    UNRESOLVED_DEPENDENCIES_VAR hyko_unresolved
    DIRECTORIES ${DIRS}
    PRE_EXCLUDE_REGEXES
        "api-ms-win-"
        "ext-ms-"
    POST_EXCLUDE_REGEXES
        ".*[\\\\/][Ss]ystem32[\\\\/].*"
        ".*[\\\\/][Ss]ys[Ww][Oo][Ww]64[\\\\/].*"
)

foreach(dll IN LISTS hyko_resolved)
    cmake_path(GET dll FILENAME hyko_dll_name)
    file(COPY_FILE "${dll}" "${DEST}/${hyko_dll_name}" ONLY_IF_DIFFERENT)
endforeach()

foreach(dll IN LISTS hyko_unresolved)
    message(WARNING "Runtime DLL not found for ${EXE}: ${dll}")
endforeach()
