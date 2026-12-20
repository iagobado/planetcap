find_package(GTest REQUIRED)

add_executable(planetcap_tests
    test_ring_buffer.cpp
    test_mock_camera.cpp
    test_ser_writer.cpp
    test_capture_engine.cpp
)
target_compile_options(planetcap_tests PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(planetcap_tests PRIVATE planetcap_core GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(planetcap_tests)
