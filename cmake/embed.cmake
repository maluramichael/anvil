# SPDX-License-Identifier: Apache-2.0
# Turns a file into a C++ source with its bytes, so that a launcher is one exe with its fonts and pictures inside.
#
# In a CMakeLists.txt (anvil_embed comes with anvil):
#   anvil_embed(my-launcher my_title art/title.png)
# and in the code:
#   extern const unsigned char my_title[];
#   extern const unsigned int my_title_size;
#
# Run as a script by the build: cmake -DIN=<file> -DOUT=<source> -DNAME=<symbol> -P embed.cmake
if(CMAKE_SCRIPT_MODE_FILE)
  file(READ "${IN}" hex HEX)
  string(LENGTH "${hex}" digits)
  math(EXPR size "${digits} / 2")
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
  # Short lines: MSVC refuses very long ones.
  string(REPEAT "0x..," 20 line)
  string(REGEX REPLACE "(${line})" "\\1\n" bytes "${bytes}")
  file(WRITE "${OUT}" "// Generated from ${NAME} by cmake/embed.cmake.\n"
    "extern const unsigned char ${NAME}[];\nextern const unsigned int ${NAME}_size;\n"
    "const unsigned char ${NAME}[] = {\n${bytes}\n};\nconst unsigned int ${NAME}_size = ${size};\n")
  return()
endif()

set(ANVIL_EMBED_SCRIPT "${CMAKE_CURRENT_LIST_FILE}" CACHE INTERNAL "anvil_embed")

function(anvil_embed target name file)
  get_filename_component(input "${file}" ABSOLUTE)
  set(output "${CMAKE_CURRENT_BINARY_DIR}/embed/${target}_${name}.cpp")
  add_custom_command(OUTPUT "${output}"
    COMMAND ${CMAKE_COMMAND} -DIN=${input} -DOUT=${output} -DNAME=${name} -P "${ANVIL_EMBED_SCRIPT}"
    DEPENDS "${input}" "${ANVIL_EMBED_SCRIPT}" VERBATIM)
  target_sources(${target} PRIVATE "${output}")
endfunction()
