add_executable(test_temperature
    test_temperature.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/ADS1015_Driver.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/TemperatureReader.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/SafetyMonitor.cpp
)
target_link_libraries(test_temperature unity)
add_test(NAME test_temperature COMMAND test_temperature)
