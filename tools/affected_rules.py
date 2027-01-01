"""Table and settings of tools/affected.py for anvil. The engine is a copy of re-playbook templates/tools/affected.py;
this file is the project's own. anvil has no game data: every case runs through ctest, one process per case, with the
locks of cmake/test_cases.cmake."""

import re
from pathlib import Path

EVERYTHING = "*"

SOURCES = r"(include|src|win32|sdl|samples|tests|third_party)/.+\.(cpp|c|h)$"  # the C and C++ read for the graph
INCLUDE_DIRS = ("include", "src", "win32", "sdl", "samples", "samples/launcher", "third_party", "third_party/lua",
                "third_party/stb", "third_party/dr_libs", "")  # after the folder of the including file
TESTS = r"tests/test_[^/]+\.cpp$"  # the test sources, each with its cases
CASE = r"^(?:RE_TEST|RE_TEST_DATA|RE_TEST_NEEDS)\((\w+)"  # a case and its name
# Tests that start a program need all its code: the stand-in game, the setup programs and what they pack.
STARTS = {
    r"tests/test_launcher_start\.cpp$": ("tests/launcher_start_game.cpp",),
    r"tests/test_setup\.cpp$": ("tests/setup_program.cpp", "samples/setup/ferry.cpp", "samples/launcher/engine.cpp",
                                "samples/launcher/main.cpp"),
    r"tests/test_setup_run\.cpp$": ("samples/setup/main.cpp", "samples/launcher/engine.cpp",
                                    "samples/launcher/main.cpp"),
}
SMOKE: tuple[str, ...] = ()

# The normal build (the warm build folder of the work tree) and how its cases run: ctest, 4 at once.
PROGRAM = {"win32": "build/tests/Debug/anvil_test.exe", "darwin": "build/tests/anvil_test",
           "linux": "build/tests/anvil_test"}
BUILD = {"win32": [["cmake", "--build", "build", "--config", "Debug", "--target", "anvil_test", "--", "/nologo",
                    "/v:minimal", "/m:4"]],
         "darwin": [["cmake", "--build", "build", "--target", "anvil_test", "-j", "4"]],
         "linux": [["cmake", "--build", "build", "--target", "anvil_test", "-j", "4"]]}
CACHE = "build/CMakeCache.txt"


def RUN_CASES(cases: list[str] | None) -> list[str]:  # noqa: N802 (a setting of the engine)
    """The ctest command for these cases (None: all). ctest keeps cases of one group apart (cmake/test_cases.cmake)."""
    chosen = ["-R", "^(" + "|".join(cases) + ")$"] if cases is not None else []
    return ["ctest", "--test-dir", "build", "-C", "Debug", "-j", "4", "--output-on-failure", "--timeout", "300",
            *chosen]


# --record, Windows only: a Release build of its own with a linker map, which tells what each case ran.
RECORD_DIR = ".local/build-record"
RECORD_PROGRAM = f"{RECORD_DIR}/bin/Release/anvil_test.exe"
RECORD_BUILD = [["cmake", "-S", ".", "-B", RECORD_DIR, "-G", "Visual Studio 17 2022", "-A", "Win32",
                 "-DCMAKE_EXE_LINKER_FLAGS_RELEASE=/INCREMENTAL:NO /MAP /OPT:REF /OPT:NOICF",
                 f"-DCMAKE_RUNTIME_OUTPUT_DIRECTORY={Path(__file__).resolve().parent.parent.as_posix()}/{RECORD_DIR}/bin"],
                ["cmake", "--build", RECORD_DIR, "--config", "Release", "--target", "anvil_test", "--", "/nologo",
                 "/v:minimal", "/m:4"]]
SERIAL = (".",)  # one case at a time: those of one group share folders and ports, and only ctest keeps them apart
GAME = ".local/game"  # anvil has none; two cases skip themselves without it
GAME_FILE = "vorhanden.txt"
ENV: dict[str, str] = {}  # the test program sets PROBE_BACKGROUND itself
CASE_TIMEOUT_S = 1800

LAUNCHER_VIEW = ("tests/test_launcher.cpp", "tests/test_launcher_standard.cpp", "tests/test_launcher_start.cpp",
                 "tests/test_launcher_ui.cpp", "tests/test_match_report.cpp")  # they draw with the sample launcher


def readers(root: Path, match: re.Match) -> tuple[str, ...]:
    """The test sources that name the file."""
    name = match[1]
    return tuple(f"tests/{p.name}" for p in sorted((root / "tests").glob("test_*.cpp"))
                 if name in p.read_text(encoding="utf-8", errors="replace"))


# (pattern at the start of the path, tests, reason); the first match wins. Tests: EVERYTHING, or a tuple of test
# sources and patterns of case names, or a function (root, match) giving one. A C or C++ source also selects by the
# record or the include graph.
RULES = (
    (r"docs/|[^/]+\.md$|NOTICE$|\.github/|\.githooks/|(.*/)?\.clang-format$|\.clang-tidy$|"
     r"\.gitignore$|third_party/.*(LICENSE|OFL\.txt)$", (), "documentation and settings of the checks"),
    (r"(.*/)?CMakeLists\.txt$|cmake/|(.*/)?\.gitattributes$", EVERYTHING, "build system"),
    (r"tools/(affected|affected_rules)\.py$", EVERYTHING, "the selector"),
    (r"src/test_main(_posix)?\.cpp$|include/re/test\.h$", EVERYTHING, "the test frame"),
    (r"tools/", (), "tool, its own tests are tools/test_*.py"),
    (r"LICENSE$", ("tests/test_setup.cpp", "tests/test_setup_run.cpp"), "packed into the setups the tests install"),
    (r"src/setup/setup\.(rc|manifest)$", ("tests/test_setup.cpp", "tests/test_setup_run.cpp"),
     "resources of the setup programs the tests run"),
    (r"tests/data/([^/]+)$", readers, "read by the tests that name it"),
    (r"tests/pictures/", ("tests/test_launcher_ui.cpp",), "the pictures the launcher view is compared with"),
    (r"samples/launcher/art/[^/]+\.png$|third_party/archivo/[^/]+\.ttf$", LAUNCHER_VIEW,
     "built into the launcher view the tests draw"),
    (r"samples/launcher/art/make_art\.py$", (), "makes the pictures of the sample, no test runs it"),
    (r"samples/launcher/data/", (), "data of the sample launcher, the tests write their own"),
    (r"tests/lobby_linux\.sh$", (), "the container check of the CI, no local test"),
)
