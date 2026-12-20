cmake_minimum_required(VERSION 3.22)
project(planetcap LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Exporta compile_commands.json para Cursor, VS Code (Cline) y clang-tidy
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Librería core (independiente de la UI para poder testearla fácilmente)
add_library(planetcap_core
    # Añade aquí tus .cpp de core, camera y guiding
    src/core/dummy.cpp
)

target_include_directories(planetcap_core PUBLIC include)
target_compile_options(planetcap_core PRIVATE -Wall -Wextra -Wpedantic)

find_package(Threads REQUIRED)
target_link_libraries(planetcap_core PUBLIC Threads::Threads)

# Ejecutable principal
add_executable(planetcap src/main.cpp)
target_link_libraries(planetcap PRIVATE planetcap_core)

# Tests unitarios
enable_testing()
add_subdirectory(tests)