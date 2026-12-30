# The setups of two invented games, Windows only. Both pack the programs of samples/launcher:
#   cmake -S . -B build && cmake --build build --config Release
#   build/samples/setup/Release/lantern-setup.exe /testroot <empty folder>
anvil_add_setup(lantern_setup NAME lantern VERSION ${PROJECT_VERSION}
  ENGINE lantern-engine ENGINE_NAME lantern-engine.exe
  LAUNCHER lantern-launcher LAUNCHER_NAME lantern-launcher.exe
  FILES "${PROJECT_SOURCE_DIR}/LICENSE=LICENSE.txt"
  SOURCES main.cpp)
anvil_warnings(lantern_setup)

# One file as the game, a choice, and a long step with a progress bar.
anvil_add_setup(ferry_setup NAME ferry VERSION ${PROJECT_VERSION}
  ENGINE lantern-engine ENGINE_NAME ferry-engine.exe
  LAUNCHER lantern-launcher LAUNCHER_NAME ferry-launcher.exe
  FILES "${PROJECT_SOURCE_DIR}/LICENSE=LICENSE.txt"
  SOURCES ferry.cpp)
anvil_warnings(ferry_setup)
