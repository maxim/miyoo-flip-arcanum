# Our layer for the Miyoo Flip. A new file in this folder is built by itself.
file(GLOB FLIP_SRCS CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/*.c")

# The font travels inside the engine, as an array of bytes.
set(FLIP_FONT "${CMAKE_CURRENT_LIST_DIR}/fonts/BesleyNarrow-Medium.ttf")
set(FLIP_FONT_C "${CMAKE_CURRENT_BINARY_DIR}/generated/flip_font_data.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${FLIP_FONT}")

if("${FLIP_FONT}" IS_NEWER_THAN "${FLIP_FONT_C}")
    file(READ "${FLIP_FONT}" FLIP_FONT_BYTES HEX)
    string(REGEX REPLACE "(..)" "0x\\1," FLIP_FONT_BYTES "${FLIP_FONT_BYTES}")
    file(WRITE "${FLIP_FONT_C}" "extern const unsigned char flip_font_data[];\nconst unsigned char flip_font_data[] = { ${FLIP_FONT_BYTES} };\n")
endif()

list(APPEND SRCS ${FLIP_SRCS} "${FLIP_FONT_C}")
