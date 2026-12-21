# Ninja parses the compiler's /showIncludes text verbatim. CMake can transcode a
# localized prefix twice when the Windows system code page differs from cl.exe.
if(NOT MSVC OR NOT CMAKE_GENERATOR MATCHES "Ninja")
    return()
endif()
set(probe "${PROJECT_BINARY_DIR}/CMakeFiles/include-probe")
file(MAKE_DIRECTORY "${probe}")
file(WRITE "${probe}/marker.h" "#pragma once\n")
file(WRITE "${probe}/probe.cpp" "#include \"marker.h\"\n")
execute_process(
    COMMAND "${CMAKE_CXX_COMPILER}" /nologo /Zs /showIncludes "${probe}/probe.cpp"
    OUTPUT_VARIABLE includes ERROR_VARIABLE errors ENCODING NONE
)
string(CONCAT includes "${includes}" "${errors}")
if(includes MATCHES "([^\r\n]+: +)[a-zA-Z]:[/\\][^\r\n]*marker.h")
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "${CMAKE_MATCH_1}")
endif()
