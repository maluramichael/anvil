// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The folder for files that cannot lie beside the program. The variables of the environment are set by the cases, so
// nothing is written into the real user folder.
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "re/clock.h"
#include "re/file.h"
#include "re/launcher/system.h"
#include "re/test.h"
#include "re/user_dir.h"

using re::test::check;

namespace {

using re::join_path;

void same(const std::string& got, const std::string& want, const std::string& what) {
    check(got == want, what + " (\"" + got + "\", wanted \"" + want + "\")");
}

std::string fresh(const std::string& name) {
    const std::string dir =
        join_path(join_path(re::executable_dir(), "user dir test"), name + std::to_string(re::high_res_counter()));
    check(re::make_dirs(dir), "create " + dir);
    return dir;
}

// Sets variables and puts the old values back at the end.
class Environment {
public:
    Environment() = default;
    Environment(const Environment&) = delete;
    Environment& operator=(const Environment&) = delete;
    ~Environment() {
        for (auto old = old_.rbegin(); old != old_.rend(); ++old) re::launcher::set_env(old->first, old->second);
    }
    void set(const std::string& name, const std::string& value) {
        old_.emplace_back(name, re::launcher::env_value(name));
        re::launcher::set_env(name, value);
    }

private:
    std::vector<std::pair<std::string, std::string>> old_;
};

// Makes `home` the home folder of the person and returns the folder the documentation names for "app".
std::string use_home(Environment& env, const std::string& home) {
#ifdef _WIN32
    env.set("APPDATA", home);
    return home + "\\app";
#else
    env.set("HOME", home);
    env.set("XDG_CONFIG_HOME", "");
#ifdef __APPLE__
    return home + "/Library/Application Support/app";
#else
    return home + "/.config/app";
#endif
#endif
}

}  // namespace

RE_TEST(user_dir_choice) {
    same(re::choose_data_dir("program", "user", true), "program", "a folder that can be written is kept");
    same(re::choose_data_dir("program", "user", false), "user", "else the user folder");
}

RE_TEST(user_dir_documented_paths) {
#ifdef _WIN32
    const std::string root = "C:\\Users\\";
#else
    const std::string root = "/home/";
#endif
    for (const char* person : {"plain", "J\xC3\xB6rg M\xC3\xBCller", "\xD0\x98\xD0\xB2\xD0\xB0\xD0\xBD"}) {
        Environment env;
        const std::string want = use_home(env, root + person);
        same(re::user_dir("app"), want, "user folder");
        same(re::launcher::user_dir("app"), want, "the launcher means the same folder");
    }
#ifndef _WIN32
    Environment env;
    const std::string without = use_home(env, "/home/plain");
    env.set("XDG_CONFIG_HOME", "/etc/my config");
#ifdef __APPLE__
    same(re::user_dir("app"), without, "XDG_CONFIG_HOME has no meaning on macOS");
#else
    same(re::user_dir("app"), "/etc/my config/app", "XDG_CONFIG_HOME comes before " + without);
#endif
#endif
}

RE_TEST(user_dir_writable) {
    const std::string dir = fresh("\xC3\xBC\xD0\x98 ");
    check(re::dir_writable(dir), "a fresh folder can be written");
    check(re::list_dir(dir, false).empty(), "nothing is left there");
    check(!re::dir_writable(join_path(dir, "missing")), "a missing folder");
    check(!re::dir_exists(join_path(dir, "missing")), "is not created");
    check(!re::dir_writable(""), "no folder");
}

RE_TEST(user_dir_read_only_program_folder) {
#ifndef _WIN32
    if (geteuid() == 0) return;  // root may write everywhere
    Environment env;
    const std::string program = fresh("program"), user = use_home(env, fresh("home"));
    same(re::data_dir("app", program), program, "beside the program while that works");
    check(!re::dir_exists(user), "the user folder is not created without need");

    check(chmod(program.c_str(), 0555) == 0, "chmod");
    check(!re::dir_writable(program), "mode 0555 cannot be written");
    same(re::data_dir("app", program), user, "then the user folder");
    check(re::dir_exists(user), "which exists afterwards");
    chmod(program.c_str(), 0755);
#endif
}

RE_TEST(user_dir_missing_program_folder) {
    Environment env;
    const std::string user = use_home(env, fresh("home"));
    same(re::data_dir("app", join_path(user, "missing")), user, "no program folder: the user folder");
    check(re::dir_exists(user), "which is created");
}

RE_TEST(user_dir_file_to_read) {
    Environment env;
    const std::string program = fresh("program"), user = use_home(env, fresh("home"));
    const std::string beside = join_path(program, "game.ini"), mine = join_path(user, "game.ini");
    same(re::data_file("app", program, "game.ini"), beside, "no file yet: beside the program");
    check(re::write_file(beside, "1"), "write");
    same(re::data_file("app", program, "game.ini"), beside, "the file beside the program");
    check(re::write_file(mine, "2"), "write");
    same(re::data_file("app", program, "game.ini"), mine, "the file of the user folder wins");
    same(re::data_file("app", program, beside), beside, "a whole path stays as it is");
}
