# Embedded Python for the Orca-derived local plugin engine.
# Included from the top-level CMakeLists before add_subdirectory(src).
# The Windows dependency build installs CPython under <dep-root>/libpython
# (see deps/python3/python3.cmake). Bambu's app configure points
# CMAKE_PREFIX_PATH at <dep-root>/usr/local, so libpython is the sibling of usr.

option(BAMBUORCA_PYTHON_PLUGINS "Embed the local Python plugin engine (no Orca Cloud hub)" ON)

set(_bambuorca_python_root "")
if (BAMBUORCA_PYTHON_PLUGINS)
    set(_prefix_candidates "")
    if (CMAKE_PREFIX_PATH)
        list(APPEND _prefix_candidates ${CMAKE_PREFIX_PATH})
    endif()
    foreach(_prefix IN LISTS _prefix_candidates)
        if (EXISTS "${_prefix}/libpython/include/Python.h" OR EXISTS "${_prefix}/libpython/include/python3.12/Python.h")
            set(_bambuorca_python_root "${_prefix}/libpython")
            break()
        endif()
        # Bambu Studio's Windows prefix is <deps>/BambuStudio_dep/usr/local.
        get_filename_component(_prefix_parent "${_prefix}" DIRECTORY)
        get_filename_component(_prefix_grand "${_prefix_parent}" DIRECTORY)
        foreach(_candidate "${_prefix_parent}/libpython" "${_prefix_grand}/libpython" "${_prefix}/../libpython")
            if (EXISTS "${_candidate}/include/Python.h" OR EXISTS "${_candidate}/include/python3.12/Python.h")
                set(_bambuorca_python_root "${_candidate}")
                break()
            endif()
        endforeach()
        if (_bambuorca_python_root)
            break()
        endif()
    endforeach()

    if (NOT _bambuorca_python_root)
        message(STATUS "BambuOrca: bundled CPython not found. Local Python plugins are compiled out. "
                       "Build deps (dep_python3) and reconfigure to enable them.")
        set(BAMBUORCA_PYTHON_PLUGINS OFF CACHE BOOL "Embed the local Python plugin engine (no Orca Cloud hub)" FORCE)
    endif()
endif()

if (BAMBUORCA_PYTHON_PLUGINS)
    set(_bundled_python_version "3.12.13")
    set(_bundled_python_abi "312")
    string(REGEX REPLACE "^([0-9]+\\.[0-9]+)\\..*$" "\\1" _bundled_python_version_short "${_bundled_python_version}")
    set(Python3_ROOT_DIR "${_bambuorca_python_root}" CACHE PATH "Bundled Python for BambuOrca plugins" FORCE)
    set(Python3_USE_STATIC_LIBS OFF)
    set(Python3_FIND_STRATEGY LOCATION)
    set(Python3_FIND_IMPLEMENTATIONS CPython)
    if (WIN32)
        set(Python3_FIND_REGISTRY NEVER)
        set(Python3_EXECUTABLE "${_bambuorca_python_root}/python.exe" CACHE FILEPATH "" FORCE)
        set(Python3_INCLUDE_DIR "${_bambuorca_python_root}/include" CACHE PATH "" FORCE)
        set(Python3_LIBRARY "${_bambuorca_python_root}/libs/python${_bundled_python_abi}.lib" CACHE FILEPATH "" FORCE)
    endif()
    find_package(Python3 ${_bundled_python_version} EXACT REQUIRED COMPONENTS Interpreter Development.Embed)

    set(PYBIND11_SOURCE_DIR "${CMAKE_SOURCE_DIR}/deps_src/pybind11")
    if (NOT EXISTS "${PYBIND11_SOURCE_DIR}/include/pybind11/pybind11.h")
        message(FATAL_ERROR "pybind11 headers missing at ${PYBIND11_SOURCE_DIR}")
    endif()
    if (NOT TARGET pybind11::embed)
        add_library(pybind11_headers INTERFACE)
        target_include_directories(pybind11_headers INTERFACE "${PYBIND11_SOURCE_DIR}/include")
        add_library(pybind11::headers ALIAS pybind11_headers)
        add_library(pybind11::pybind11 ALIAS pybind11_headers)
        add_library(pybind11_embed INTERFACE)
        target_link_libraries(pybind11_embed INTERFACE pybind11_headers Python3::Python)
        target_compile_definitions(pybind11_embed INTERFACE PYBIND11_SIMPLE_GIL_MANAGEMENT)
        add_library(pybind11::embed ALIAS pybind11_embed)
    endif()

    set(_bundled_python_root "${_bambuorca_python_root}")
    set(ORCA_BUNDLED_UV_EXECUTABLE_CONFIG "")
    set(ORCA_UPDATER_SIG_KEY_B64 "")
    set(ORCA_UPDATER_SIG_KEY_AVAILABLE 0)
    configure_file("${CMAKE_SOURCE_DIR}/src/slic3r/GeneratedConfig.hpp.in"
                   "${CMAKE_BINARY_DIR}/bambuorca_generated/GeneratedConfig.hpp" @ONLY)
    message(STATUS "BambuOrca: Python plugins ON (${_bambuorca_python_root})")
else()
    message(STATUS "BambuOrca: Python plugins OFF")
endif()

if (BAMBUORCA_PYTHON_PLUGINS)
    add_compile_definitions(BAMBUORCA_PYTHON_PLUGINS=1)
else()
    add_compile_definitions(BAMBUORCA_PYTHON_PLUGINS=0)
endif()

# Called from src/slic3r/CMakeLists.txt before add_library(libslic3r_gui).
function(bambuorca_attach_gui_sources)
    set(extra
        ${CMAKE_SOURCE_DIR}/src/bambuorca/gui/BambuOrcaPluginsDialog.cpp
        ${CMAKE_SOURCE_DIR}/src/bambuorca/gui/BambuOrcaPluginsDialog.hpp
        ${CMAKE_SOURCE_DIR}/src/bambuorca/gui/BambuConnectHandoff.cpp
        ${CMAKE_SOURCE_DIR}/src/bambuorca/gui/BambuConnectHandoff.hpp
    )
    if (BAMBUORCA_PYTHON_PLUGINS)
        file(GLOB_RECURSE plugin_sources CONFIGURE_DEPENDS
            ${CMAKE_SOURCE_DIR}/src/slic3r/plugin/*.cpp)
        # HTML page tabs depend on Orca-only LazyPage / WebPanel widgets.
        list(FILTER plugin_sources EXCLUDE REGEX "PluginPages\\.cpp$")
        list(APPEND extra ${plugin_sources})
    endif()
    set(SLIC3R_GUI_SOURCES ${SLIC3R_GUI_SOURCES} ${extra} PARENT_SCOPE)
endfunction()
