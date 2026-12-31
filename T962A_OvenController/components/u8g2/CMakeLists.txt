file(GLOB U8G2_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/*.c"
)

idf_component_register(
    SRCS ${U8G2_SOURCES}
    INCLUDE_DIRS "."
    REQUIRES driver
)

# Must be the same for the library and everything that includes u8g2.h, because it changes the
# layout of its data structures
target_compile_definitions(${COMPONENT_LIB} PUBLIC U8X8_USE_PINS)
