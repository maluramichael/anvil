# The setup of the sample launcher (samples/launcher), Windows only:
#   cmake -S . -B build && cmake --build build --config Release
#   build/samples/setup/Release/lantern-setup.exe /testroot <empty folder>
anvil_add_setup(lantern_setup NAME lantern VERSION ${PROJECT_VERSION}
  ENGINE lantern-engine ENGINE_NAME lantern-engine.exe
  LAUNCHER lantern-launcher LAUNCHER_NAME lantern-launcher.exe
  FILES "${PROJECT_SOURCE_DIR}/LICENSE=LICENSE.txt"
  SOURCES main.cpp)
anvil_warnings(lantern_setup)
