# The sample launcher of the invented game "Lantern Harbor" (only when anvil is the root project):
#   cmake -S . -B build && cmake --build build --config Release
#   build/samples/launcher/Release/lantern-launcher        (without a multi config generator: build/samples/launcher)
add_library(anvil_lantern STATIC EXCLUDE_FROM_ALL lantern.cpp)
target_include_directories(anvil_lantern PUBLIC .)
target_link_libraries(anvil_lantern PUBLIC anvil::launcher_ui)
anvil_embed(anvil_lantern lantern_title art/title.png)
anvil_embed(anvil_lantern lantern_lettering art/lettering.png)
anvil_embed(anvil_lantern lantern_icon art/icon.png)
anvil_warnings(anvil_lantern)

add_executable(lantern-launcher WIN32 main.cpp)
target_link_libraries(lantern-launcher PRIVATE anvil_lantern)
anvil_warnings(lantern-launcher)

add_executable(lantern-engine engine.cpp)
anvil_warnings(lantern-engine)

# Launcher, game, data and mods side by side, as in a release.
set_target_properties(lantern-launcher lantern-engine PROPERTIES RUNTIME_OUTPUT_DIRECTORY
  "${CMAKE_CURRENT_BINARY_DIR}/$<$<BOOL:${CMAKE_CONFIGURATION_TYPES}>:$<CONFIG>>")
add_dependencies(lantern-launcher lantern-engine)
add_custom_command(TARGET lantern-launcher POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:lantern-launcher>")
