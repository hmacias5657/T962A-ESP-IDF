# The real display library, without its ESP32 driver, which the test includes itself
file(GLOB U8G2_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/../../components/u8g2/*.c)
list(FILTER U8G2_SOURCES EXCLUDE REGEX "u8x8_esp32")
add_library(u8g2 STATIC ${U8G2_SOURCES})
target_include_directories(u8g2 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../../components/u8g2)
target_compile_definitions(u8g2 PUBLIC U8X8_USE_PINS)
target_compile_options(u8g2 PRIVATE -w)

# Lets the test check every text before it is drawn
set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/../../main/DisplayRenderer.cpp
    PROPERTIES COMPILE_DEFINITIONS "u8g2_DrawStr=checkedDrawStr")

add_executable(test_display
    test_display.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/DisplayRenderer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/SafetyMonitor.cpp
)
target_link_libraries(test_display unity u8g2)
add_test(NAME test_display COMMAND test_display)
