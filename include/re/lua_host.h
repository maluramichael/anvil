// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#pragma once
// Lua host for mods: one embedded Lua 5.4 machine per mod, sealed off,
// limited and deterministic. Independent of the game: what a game offers comes in through add_function and the
// events (emit), nothing of it is in here.
//
// Sandbox: only base (without dofile, loadfile, warn), coroutine, table, string (without dump), math (without
// random, randomseed) and utf8 are loaded. There is no io, os, debug, package and no require. load takes only text
// (mode "t"), never bytecode. print and engine.log go to LuaHostOptions::log. There is no clock and no date.
//
// Limits per call (load_script, emit): instructions of the Lua machine (lua_sethook with a counter, default 2 million)
// and memory of the whole machine (own allocator, default 48 MB). If a mod exceeds a limit or raises an error, the host
// reports that exactly once (LuaHostOptions::report) and stops this mod (faulted); other mods and the game keep
// running. A mod that catches the error with pcall is still stopped if it has broken a limit.
//
// Deterministic: randomness comes from the game (engine.random), the seed of the string hashes and the pivot of
// table.sort are fixed (third_party/lua/re_lua_user.h). Open: pairs() over keys that are tables or functions
// follows addresses and can differ from run to run; tostring(table) and string.format("%p") show
// addresses. Mods must not make their behaviour depend on them.
//
// Lua API for mods (table engine):
//   engine.register_handler(name, fn)   fn is called with the arguments on emit(name, ...)
//   engine.random([m [, n]])            like math.random, but from the randomness of the game
//   engine.log(...)                     like print
//   engine.api                          version of the interface (LuaHostOptions::api_version)
//   plus everything that add_function creates
//
// Notes: pattern search (string.find and relatives) and table.sort run in C without an instruction counter; a malicious
// mod can therefore compute for longer than the instruction limit allows. The memory limit protects against memory use.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace re {

// A value across the boundary between C++ and Lua: nil, boolean, integer, floating point number, string.
struct LuaValue {
    enum class Type { Nil, Boolean, Integer, Number, String };
    Type type = Type::Nil;
    bool boolean = false;
    int64_t integer = 0;
    double number = 0;
    std::string text;

    static LuaValue make_bool(bool v);
    static LuaValue make_int(int64_t v);
    static LuaValue make_number(double v);
    static LuaValue make_text(std::string v);
};

enum class LuaFault { None, Error, InstructionLimit, MemoryLimit };

// An error of a mod. where: "load" or "emit <event>". message: text from Lua including the traceback.
struct LuaReport {
    LuaFault kind = LuaFault::None;
    std::string where;
    std::string message;
};

// A function provided by the game for mods: gets the arguments (simple values only), returns a value.
// If it throws an exception, it becomes a Lua error. It must not call back into the host (emit, load_script).
using LuaNative = std::function<LuaValue(const std::vector<LuaValue>&)>;

struct LuaHostOptions {
    std::string name;                     // name of the mod, for messages
    std::string api_version = "1";        // engine.api
    uint64_t max_instructions = 2000000;  // instructions per call, 0 = unlimited
    size_t max_memory = 48u << 20;        // bytes of the whole machine, 0 = unlimited
    size_t max_script_bytes = 1u << 20;   // largest source text for load_script
    size_t max_handlers_per_event = 64;
    // Allowed event names for register_handler; empty: any name (typos then go unnoticed).
    std::vector<std::string> known_events;
    // Randomness of the game, uniform over 32 bits. Empty: own sequence from random_seed (for tests and tools only).
    std::function<uint32_t()> random;
    uint32_t random_seed = 1;
    std::function<void(const std::string&)> log;   // print and engine.log, at most 100 lines per call
    std::function<void(const LuaReport&)> report;  // exactly once per stopped mod
};

struct LuaEmitResult {
    bool ok = false;       // false: mod stopped or already stopped before
    size_t called = 0;     // handlers called
    LuaValue last_result;  // first return value of the last handler (nil if none ran)
};

class LuaHost {
public:
    explicit LuaHost(LuaHostOptions options = {});
    ~LuaHost();
    LuaHost(const LuaHost&) = delete;
    LuaHost& operator=(const LuaHost&) = delete;

    // Creates table.name (table empty: global function; the table is created if needed). Before load_script.
    // table and name consist of letters, digits and '_'.
    bool add_function(const std::string& table, const std::string& name, LuaNative fn);

    // Runs the text as the main chunk of the mod (chunk name chunk_name, text only). false on an error or a limit.
    bool load_script(const std::string& chunk_name, const std::string& source);

    // Calls all handlers of event in the order of registration. Without handlers: ok, called 0.
    LuaEmitResult emit(const std::string& event, const std::vector<LuaValue>& args = {});

    size_t handler_count(const std::string& event) const;

    bool usable() const;  // machine is there and not stopped
    bool faulted() const;
    const LuaReport& fault() const;  // the reason, as long as faulted()

    // Bytes of all Lua machines of this process together, for tests: 0 after all hosts are destroyed (the
    // leak check of tools/check.ps1 otherwise sees the allocator of Lua only as a whole).
    static size_t total_memory_in_use();
    size_t memory_used() const;  // bytes of the machine now
    size_t memory_peak() const;
    // Exceptions thrown by callbacks of the game (log, report, random) that the host caught.
    unsigned callback_errors() const;
    uint64_t last_instructions() const;  // instructions of the last call (rounded to the counting step)

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace re
