include(CheckCXXSourceCompiles)

# MSYS2's UCRT64 GCC accepts -fsanitize=address,undefined and then fails at
# link time, because that toolchain does not ship the runtimes. CLANG64 does.
# Probe once so a GCC debug build still configures, and a Clang debug build
# is actually sanitized.
if(HYKO_ENABLE_SANITIZERS)
    if(NOT HYKO_SANITIZER_COMPILER STREQUAL "${CMAKE_CXX_COMPILER}")
        unset(HYKO_SANITIZERS_WORK CACHE)
        set(HYKO_SANITIZER_COMPILER "${CMAKE_CXX_COMPILER}" CACHE INTERNAL
            "Compiler last probed for ASan and UBSan")
    endif()

    set(CMAKE_REQUIRED_FLAGS "-fsanitize=address,undefined")
    set(CMAKE_REQUIRED_LINK_OPTIONS "-fsanitize=address,undefined")
    check_cxx_source_compiles("int main() { return 0; }" HYKO_SANITIZERS_WORK)
    unset(CMAKE_REQUIRED_FLAGS)
    unset(CMAKE_REQUIRED_LINK_OPTIONS)

    if(NOT HYKO_SANITIZERS_WORK)
        message(WARNING
            "ASan/UBSan were requested, but ${CMAKE_CXX_COMPILER} cannot link "
            "-fsanitize=address,undefined. Debug builds will not be sanitized. "
            "MSYS2 CLANG64 (clang/clang++) provides these runtimes; UCRT64 GCC does not.")
    endif()
endif()

function(hyko_set_sanitizers target)
    if(NOT HYKO_ENABLE_SANITIZERS OR NOT HYKO_SANITIZERS_WORK)
        return()
    endif()

    target_compile_options(${target} PRIVATE
        $<$<CONFIG:Debug>:-fsanitize=address,undefined>
    )
    target_link_options(${target} PRIVATE
        $<$<CONFIG:Debug>:-fsanitize=address,undefined>
    )
endfunction()
