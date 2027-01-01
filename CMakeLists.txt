cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(FilipHovFC VERSION 1.3.0)

add_library(${PROJECT_NAME} SHARED src/main.cpp)

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Set the GEODE_SDK environment variable to your Geode SDK folder")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)
setup_geode_mod(${PROJECT_NAME})

# Signs the daily keys. Same value as SECRET on the website; kept out of the source.
string(LENGTH "$ENV{FC_SECRET}" fc_secret_length)
if (fc_secret_length LESS 32 OR NOT "$ENV{FC_SECRET}" MATCHES "^[A-Za-z0-9]+$")
    message(FATAL_ERROR "Set FC_SECRET to at least 32 letters and digits (GitHub: Settings > Secrets > Actions)")
endif()
target_compile_definitions(${PROJECT_NAME} PRIVATE FC_SECRET="$ENV{FC_SECRET}")

# MessagePack and JSON for .gdr macros.
# Named explicitly: Geode already has a CPM package called "json".
CPMAddPackage(NAME nlohmann_json VERSION 3.12.0 GITHUB_REPOSITORY nlohmann/json)
target_link_libraries(${PROJECT_NAME} nlohmann_json::nlohmann_json)
