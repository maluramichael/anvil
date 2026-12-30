// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#pragma once
// Mod manifest mod.ini, the part every game reads the same way: description for the
// modloader list in the launcher and the entry point for Lua (script, api).
//
//   [mod]
//   name = Health bars
//   version = 1.0
//   author = Name
//   description = One sentence for the list in the launcher
//   min_engine = 0.15
//   script = main.lua
//   api = 1
//
// Keys are case-insensitive, section lines [..] and comments (; #) are
// skipped, the first hit of a key counts, surrounding quotation marks are removed, a
// UTF-8 BOM at the start is allowed. Unknown keys do no harm (a game may have its own).
#include <string>

namespace re {

struct ModManifest {
    std::string name, version, author, description, min_engine;
    std::string script;  // path of the Lua file in the mod folder, empty: the mod has no script
    std::string api;     // version of the Lua interface the mod was written for

    static ModManifest parse(const std::string& ini_text);
};

// Whether and how a mod may load its script.
enum class ScriptStatus {
    None,        // no script: pure data mod
    Ok,          // loads
    BadPath,     // script is not a path inside the mod folder (absolute, "..", drive, device name ...)
    ApiMissing,  // script without api
    ApiInvalid,  // api is not a version number made of digits and dots
    ApiTooNew,   // api is newer than that of the engine: cannot be loaded
};

// host_api: the version of the Lua interface of this engine. An older api loads (the interface only grows).
ScriptStatus script_status(const std::string& script, const std::string& api, const std::string& host_api);
// Short English text for launcher and log ("needs Lua API 2 (this is 1)"); empty for None and Ok.
std::string script_status_text(ScriptStatus status, const std::string& api, const std::string& host_api);

// Compares version numbers made of digits with dots ("1" < "1.1" < "2"; missing parts count as 0, it stops at the first
// non-digit other than '.'). < 0, 0, > 0 like strcmp.
int compare_versions(const std::string& a, const std::string& b);

// true for relative paths without "..", drive, ':', root, device names (con, nul, ...) and without a dot or
// space at the end of a part; '/' and '\\' separate. For file names that a mod specifies.
bool is_safe_relative_path(const std::string& path);

}  // namespace re
