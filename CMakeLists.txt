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
    src/core/mount_profile.cpp
)

target_include_directories(planetcap_core PUBLIC include)
target_compile_options(planetcap_core PRIVATE -Wall -Wextra -Wpedantic)

find_package(Threads REQUIRED)
target_link_libraries(planetcap_core PUBLIC Threads::Threads)

# Soporte INDI opcional (libindi): se detecta vía pkg-config para cabeceras y
# versión, pero el enlace se hace explícito con libindiclient porque el
# libindi.pc de Debian 12 (libindi 2.0.3) no declara -lindiclient en Libs.
option(PLANETCAP_WITH_INDI "Compilar soporte INDI (libindi) si está disponible" ON)
set(PLANETCAP_HAS_INDI OFF)
if(PLANETCAP_WITH_INDI)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(INDI_PC QUIET libindi)
    endif()
    find_library(INDI_CLIENT_LIBRARY NAMES indiclient)
    if(INDI_PC_FOUND AND INDI_CLIENT_LIBRARY)
        set(PLANETCAP_HAS_INDI ON)
    endif()
endif()

if(PLANETCAP_HAS_INDI)
    add_library(planetcap_indi STATIC
        src/indi/indi_mount_guider.cpp
    )
    target_include_directories(planetcap_indi PUBLIC src/indi ${INDI_PC_INCLUDE_DIRS})
    target_compile_options(planetcap_indi PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(planetcap_indi PUBLIC planetcap_core PRIVATE ${INDI_CLIENT_LIBRARY})
    message(STATUS "PlanetCap: soporte INDI habilitado (libindi ${INDI_PC_VERSION})")
else()
    message(STATUS "PlanetCap: soporte INDI omitido (libindi no encontrado o PLANETCAP_WITH_INDI=OFF)")
endif()

# Soporte nativo ZWO ASI (opcional): SDK C del fabricante (ASICamera2.h +
# libASICamera2). Se aísla en la biblioteca estática planetcap_asi para que
# planetcap_core siga sin dependencias de hardware/SDK. En Debian el SDK suele
# instalar la cabecera en /usr/include/libasi y la librería en
# /usr/lib/x86_64-linux-gnu/libASICamera2.so.
option(PLANETCAP_WITH_ZWO_ASI "Compilar soporte nativo ZWO ASI si el SDK está disponible" ON)
set(PLANETCAP_HAS_ZWO_ASI OFF)
if(PLANETCAP_WITH_ZWO_ASI)
    find_path(ZWO_ASI_INCLUDE_DIR ASICamera2.h PATH_SUFFIXES libasi)
    find_library(ZWO_ASI_LIBRARY NAMES ASICamera2)
    if(ZWO_ASI_INCLUDE_DIR AND ZWO_ASI_LIBRARY)
        set(PLANETCAP_HAS_ZWO_ASI ON)
    endif()
endif()

if(PLANETCAP_HAS_ZWO_ASI)
    add_library(planetcap_asi STATIC
        src/asi/asi_camera.cpp
        src/asi/asi_st4_guider.cpp
    )
    target_include_directories(planetcap_asi PUBLIC src/asi PRIVATE ${ZWO_ASI_INCLUDE_DIR})
    target_compile_options(planetcap_asi PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(planetcap_asi PUBLIC planetcap_core PRIVATE ${ZWO_ASI_LIBRARY})
    message(STATUS "PlanetCap: soporte ZWO ASI habilitado (${ZWO_ASI_LIBRARY})")
else()
    message(STATUS "PlanetCap: soporte ZWO ASI omitido (SDK no encontrado o PLANETCAP_WITH_ZWO_ASI=OFF)")
endif()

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
        src/ui/indi_server_manager.cpp
        src/ui/mount_profile_dialog.cpp
        src/ui/mount_profile_store.cpp
        src/ui/camera_manager.cpp
        src/ui/main_window.cpp
        src/ui/theme_manager.cpp
        ${PLANETCAP_UI_RESOURCES}
    )
    target_include_directories(planetcap PRIVATE src/ui)
    target_compile_options(planetcap PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(planetcap PRIVATE planetcap_core Qt5::Widgets Qt5::Gui)
    if(PLANETCAP_HAS_INDI)
        target_compile_definitions(planetcap PRIVATE PLANETCAP_HAS_INDI=1)
        target_include_directories(planetcap PRIVATE src/indi)
        target_link_libraries(planetcap PRIVATE planetcap_indi)
    endif()
    if(PLANETCAP_HAS_ZWO_ASI)
        target_compile_definitions(planetcap PRIVATE PLANETCAP_HAS_ZWO_ASI=1)
        target_include_directories(planetcap PRIVATE src/asi)
        target_link_libraries(planetcap PRIVATE planetcap_asi)
    endif()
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