cmake_minimum_required(VERSION 3.22)
project(CabbirdElementHunt VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(ELEMENT_HUNT_EMBED_HEADER "${CMAKE_BINARY_DIR}/generated/azur/embedded_data.hpp")
file(GLOB_RECURSE ELEMENT_HUNT_DATA CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/package/assets/data/*.tsv")

add_custom_command(
    OUTPUT "${ELEMENT_HUNT_EMBED_HEADER}"
    COMMAND "${CMAKE_COMMAND}"
        "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/package/assets/data"
        "-DOUTPUT=${ELEMENT_HUNT_EMBED_HEADER}"
        "-DPATTERN=*.tsv"
        "-DNAMESPACE=data_sources"
        -P "${CMAKE_SOURCE_DIR}/cmake/EmbedRouteCaptureSources.cmake"
    DEPENDS ${ELEMENT_HUNT_DATA} "${CMAKE_SOURCE_DIR}/cmake/EmbedRouteCaptureSources.cmake"
    COMMENT "Embedding the monster spawn catalog"
    VERBATIM
)
add_custom_target(element_hunt_data DEPENDS "${ELEMENT_HUNT_EMBED_HEADER}")

find_package(nlohmann_json CONFIG QUIET)
if(NOT nlohmann_json_FOUND)
    include(FetchContent)
    FetchContent_Declare(
        nlohmann_json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.11.3
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(nlohmann_json)
endif()

add_library(cabbird_element_hunt SHARED
    src/plugin.cpp
    src/route/common/src/kibo_points.cpp
    src/route/common/src/managed.cpp
    src/route/common/src/teleport.cpp
)
add_dependencies(cabbird_element_hunt element_hunt_data)

target_include_directories(cabbird_element_hunt PRIVATE
    "${CMAKE_SOURCE_DIR}/src/route"
    "${CMAKE_SOURCE_DIR}/src/route/common/include"
    "${CMAKE_SOURCE_DIR}/compat"
    "${CMAKE_BINARY_DIR}/generated"
)
target_compile_definitions(cabbird_element_hunt PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
)
target_compile_features(cabbird_element_hunt PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(cabbird_element_hunt PRIVATE /utf-8 /W4 /EHsc /permissive- /Zc:threadSafeInit-)
endif()
target_link_libraries(cabbird_element_hunt PRIVATE nlohmann_json::nlohmann_json advapi32)

set_target_properties(cabbird_element_hunt PROPERTIES
    PREFIX ""
    OUTPUT_NAME "plugin"
    RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}/packages/ElementHunt>"
    LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}/packages/ElementHunt>"
    ARCHIVE_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}/packages/ElementHunt>"
)

# The package directory is the plugin folder Cabbird loads: manifest, locales, profile and assets next to plugin.dll.
add_custom_command(TARGET cabbird_element_hunt POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_SOURCE_DIR}/package"
        "$<TARGET_FILE_DIR:cabbird_element_hunt>"
    COMMENT "Syncing the Cabbird plugin package"
    VERBATIM
)

install(TARGETS cabbird_element_hunt RUNTIME DESTINATION .)
