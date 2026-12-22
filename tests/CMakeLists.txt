find_package(GTest REQUIRED)

set(PLANETCAP_TEST_SOURCES
    test_ring_buffer.cpp
    test_mock_camera.cpp
    test_ser_writer.cpp
    test_frame_writer.cpp
    test_preview_buffer.cpp
    test_histogram.cpp
    test_focus_metric.cpp
    test_centroid.cpp
    test_guider.cpp
    test_capture_engine.cpp
    test_sequence.cpp
    test_mount_profile.cpp
    test_asi_camera.cpp
)
if(PLANETCAP_HAS_INDI)
    list(APPEND PLANETCAP_TEST_SOURCES test_indi_mount_guider.cpp)
endif()

add_executable(planetcap_tests ${PLANETCAP_TEST_SOURCES})
target_include_directories(planetcap_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/asi)
target_compile_options(planetcap_tests PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(planetcap_tests PRIVATE planetcap_core GTest::gtest_main)
if(PLANETCAP_HAS_INDI)
    target_link_libraries(planetcap_tests PRIVATE planetcap_indi)
endif()
if(PLANETCAP_HAS_ZWO_ASI)
    target_compile_definitions(planetcap_tests PRIVATE PLANETCAP_HAS_ZWO_ASI=1)
    target_link_libraries(planetcap_tests PRIVATE planetcap_asi)
endif()

include(GoogleTest)
gtest_discover_tests(planetcap_tests)

add_test(NAME capture_bench_smoke
    COMMAND planetcap_bench --seconds 0.2 --width 32 --height 32 --ring-frames 8 --target-fps 200
            --output bench_smoke.ser)
set_tests_properties(capture_bench_smoke PROPERTIES PASS_REGULAR_EXPRESSION "FPS captura: [0-9]")

# Smoke test headless de la UI Qt (offscreen + render software).
if(TARGET planetcap)
    add_test(NAME ui_smoke COMMAND planetcap --smoke)
    set_tests_properties(ui_smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LIBGL_ALWAYS_SOFTWARE=1")

    # Smoke del tema rojo nocturno: valida que el QSS embebido en recursos carga.
    add_test(NAME ui_smoke_nightred COMMAND planetcap --smoke --theme nightred)
    set_tests_properties(ui_smoke_nightred PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LIBGL_ALWAYS_SOFTWARE=1")
endif()
