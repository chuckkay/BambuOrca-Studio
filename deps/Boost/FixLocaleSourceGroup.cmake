# BAMBUORCA: Boost 1.84.0 libs/locale/CMakeLists.txt calls
#   source_group(TREE .../include/boost/locale ... FILES ${sources_inc})
# while ${sources_inc} also holds include/boost/locale.hpp, which is not under
# that tree. CMake 4.x turned this into a hard configure error (Visual Studio
# 2026 runners ship CMake 4.5). Drop locale.hpp from the TREE list; it is still
# grouped by the separate source_group("headers" FILES "include/boost/locale.hpp").
# Run with the Boost source dir as the working directory (ExternalProject PATCH step).
set(_f "libs/locale/CMakeLists.txt")
file(READ "${_f}" _txt)
set(_needle "list(FILTER sources_inc EXCLUDE REGEX \"^src/\")\n")
set(_fix "list(FILTER sources_inc EXCLUDE REGEX \"include/boost/locale\\\\.hpp$\")\n")
string(FIND "${_txt}" "${_fix}" _done)
if (NOT _done EQUAL -1)
    message(STATUS "Boost locale source_group fix already applied")
else ()
    string(FIND "${_txt}" "${_needle}" _pos)
    if (_pos EQUAL -1)
        message(FATAL_ERROR "FixLocaleSourceGroup: anchor line not found in ${_f}")
    endif ()
    string(REPLACE "${_needle}" "${_needle}${_fix}" _txt "${_txt}")
    file(WRITE "${_f}" "${_txt}")
    message(STATUS "Boost locale source_group fix applied")
endif ()
