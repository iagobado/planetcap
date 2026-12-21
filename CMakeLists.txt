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

# Ejecutable principal (UI Qt: preview OpenGL + paneles). Se omite si Qt5 no
# está disponible o si PLANETCAP_BUILD_UI=OFF, para no romper builds de core.
option(PLANETCAP_BUILD_UI "Construir la interfaz gráfica Qt (preview OpenGL)" ON)

set(PLANETCAP_UI_FOUND OFF)
if(PLANETCAP_BUILD_UI)
    find_package(Qt5 COMPONENTS Widgets QUIET)
    if(Qt5_FOUND)
        set(PLANETCAP_UI_FOUND ON)
    endif()
endif()

if(PLANETCAP_UI_FOUND)
    # Embebe las hojas de estilo QSS (temas Dark / NightRed) en el ejecutable.
    qt5_add_resources(PLANETCAP_UI_RESOURCES src/ui/resources.qrc)

    add_executable(planetcap
        src/ui/main.cpp
        src/ui/preview_widget.cpp
        src/ui/preview_controller.cpp
        src/ui/histogram_widget.cpp
        src/ui/control_panel.cpp
        src/ui/grab_panel.cpp
        src/ui/focus_graph.cpp
        src/ui/focus_panel.cpp
        src/ui/adc_indicator.cpp
        src/ui/adc_panel.cpp
        src/ui/guide_panel.cpp
        src/ui/main_window.cpp
        src/ui/theme_manager.cpp
        ${PLANETCAP_UI_RESOURCES}
    )
    target_include_directories(planetcap PRIVATE src/ui)
    target_compile_options(planetcap PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(planetcap PRIVATE planetcap_core Qt5::Widgets Qt5::Gui)
else()
    message(STATUS "PlanetCap: UI Qt omitida (PLANETCAP_BUILD_UI=${PLANETCAP_BUILD_UI}, Qt5_FOUND=${Qt5_FOUND})")
endif()

# Benchmark local del pipeline de captura (no forma parte de planetcap_core)
add_executable(planetcap_bench src/bench/capture_bench.cpp)
target_link_libraries(planetcap_bench PRIVATE planetcap_core)
target_compile_options(planetcap_bench PRIVATE -Wall -Wextra -Wpedantic)

# Tests unitarios
enable_testing()
add_subdirectory(tests)