// Lua-Host für Mods (common/, HANDBUCH.md Abschnitt 36): Sandbox, Grenzen, Determinismus, Manifest, Fehler.
// Nur der gemeinsame Testrahmen (re/test.h), keine Spiel-Header: die Datei zieht mit dem Baustein nach common/tests.
#include <algorithm>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "re/lua_host.h"
#include "re/mod_manifest.h"
#include "re/test.h"

namespace {

using re::LuaFault;
using re::LuaHost;
using re::LuaValue;
using re::test::check;

// Sammelt, was ein Mod ausgibt und was der Host meldet.
struct Probe {
    std::vector<std::string> lines;
    std::vector<re::LuaReport> reports;

    re::LuaHostOptions options() {
        re::LuaHostOptions o;
        o.name = "probe";
        o.log = [this](const std::string& s) { lines.push_back(s); };
        o.report = [this](const re::LuaReport& r) { reports.push_back(r); };
        return o;
    }
    bool has(const std::string& line) const { return std::find(lines.begin(), lines.end(), line) != lines.end(); }
    bool starts(const std::string& prefix) const {
        for (const std::string& l : lines)
            if (l.compare(0, prefix.size(), prefix) == 0) return true;
        return false;
    }
    std::string all() const {
        std::string s;
        for (const std::string& l : lines) s += l + "\n";
        return s;
    }
};

// Wie check, die Einzelheiten stehen nur im Fehlerfall im Text.
void checkd(bool ok, const std::string& what, const std::string& detail) {
    check(ok, ok ? what : what + ": " + detail);
}

// Als erste Variable eines Falls: wird nach allen Hosts des Falls zerstört und prüft, dass keine Lua-Maschine Speicher
// behalten hat (die Leckprüfung der CRT sieht den Allokator von Lua nicht einzeln).
struct Released {
    Released() { check(LuaHost::total_memory_in_use() == 0, "vor dem Fall ist kein Lua-Speicher belegt"); }
    ~Released() { check(LuaHost::total_memory_in_use() == 0, "alle Lua-Maschinen des Falls sind freigegeben"); }
    Released(const Released&) = delete;
    Released& operator=(const Released&) = delete;
};

bool contains(const std::string& s, const char* part) {
    return s.find(part) != std::string::npos;
}

}  // namespace

RE_TEST(lua_sandbox) {
    Released released;
    Probe p;
    LuaHost host(p.options());
    check(host.usable(), "Host startet");
    const bool ok = host.load_script("sandbox.lua", R"(
local function absent(name, v) if v ~= nil then engine.log("PRESENT " .. name) end end
absent("io", io) absent("os", os) absent("debug", debug) absent("package", package) absent("require", require)
absent("dofile", dofile) absent("loadfile", loadfile) absent("loadstring", loadstring) absent("warn", warn)
absent("string.dump", string.dump) absent("math.random", math.random) absent("math.randomseed", math.randomseed)
absent("os.clock", os and os.clock) absent("_G.io", _G.io) absent("_ENV.os", _ENV.os)
absent("string.__index.dump", getmetatable("").__index.dump) absent("package.loadlib", package and package.loadlib)
local function present(name, v) if v == nil then engine.log("MISSING " .. name) end end
present("string.format", string.format) present("string.rep", string.rep) present("table.sort", table.sort)
present("utf8.char", utf8.char) present("math.floor", math.floor) present("coroutine.wrap", coroutine.wrap)
present("pcall", pcall) present("select", select) present("load", load) present("print", print)
present("setmetatable", setmetatable) present("collectgarbage", collectgarbage) present("engine.random", engine.random)
local f, err = load("\27Lua")
engine.log("binary", f == nil, err ~= nil and err:find("binary") ~= nil)
local g = load("return 1 + 1", "=x", "b")
engine.log("textmode", g and g())
local env = {}
local h = load("x = 5", "=y", "t", env)
h()
engine.log("env", env.x, x)
-- Finalizer laufen ohne Befehlszähler: __gc ist gesperrt (kein Aufruf hier darf hängen).
local ok1, err1 = pcall(setmetatable, {}, {__gc = function() while true do end end})
local ok2 = pcall(setmetatable, {}, {__gc = true})
local flag
local mt = {}
setmetatable({}, mt)
mt.__gc = function() flag = true end
collectgarbage() collectgarbage()
local t = setmetatable({}, {__index = function() return 5 end})
engine.log("gc", ok1, ok2, err1 ~= nil and err1:find("__gc") ~= nil, flag, t.x)
engine.log("done")
)");
    check(ok, "Skript der Sandbox läuft");
    checkd(!p.starts("PRESENT") && !p.starts("MISSING"), "gesperrte Funktionen fehlen, erlaubte sind da", p.all());
    checkd(p.has("binary\ttrue\ttrue"), "load lehnt Bytecode ab", p.all());
    checkd(p.has("textmode\t2"), "load mit Modus b lädt trotzdem nur Text", p.all());
    checkd(p.has("env\t5\tnil"), "load mit eigener Umgebung geht weiter", p.all());
    checkd(p.has("gc\tfalse\tfalse\ttrue\tnil\t5"),
           "__gc ist gesperrt (nachträglich ergänzt bleibt es ohne Wirkung), setmetatable sonst wie gewohnt", p.all());
    check(p.has("done"), "Skript lief bis zum Ende");
    check(host.usable() && p.reports.empty(), "keine Meldung");
}

RE_TEST(lua_events) {
    Released released;
    Probe p;
    LuaHost host(p.options());
    check(host.load_script("events.lua", R"(
local order = {}
engine.register_handler("on_a", function(a, b, c, d, e)
  order[#order + 1] = "1"
  engine.log("a", a, b, c, d, e, math.type(a))
  return a
end)
engine.register_handler("on_a", function() order[#order + 1] = "2"; engine.log(table.concat(order, ",")); return "second" end)
engine.register_handler("on_b", function(...) return select("#", ...) end)
engine.register_handler("on_c", function() return 2.5 end)
engine.register_handler("on_d", function() return {} end)
)"),
          "Handler melden sich an");
    check(host.handler_count("on_a") == 2 && host.handler_count("on_b") == 1 && host.handler_count("on_x") == 0,
          "Zahl der Handler");

    LuaValue none;
    const re::LuaEmitResult r =
        host.emit("on_a", {LuaValue::make_int(7), LuaValue::make_number(2.5),
                           LuaValue::make_text(std::string("h\0i", 3)), LuaValue::make_bool(true), none});
    check(r.ok && r.called == 2, "on_a ruft beide Handler");
    check(r.last_result.type == LuaValue::Type::String && r.last_result.text == "second",
          "Ergebnis des letzten Handlers");
    checkd(p.has(std::string("a\t7\t2.5\th\0i\ttrue\tnil\tinteger", 28)), "Argumente kommen mit ihrer Art an", p.all());
    check(p.has("1,2"), "Reihenfolge der Anmeldung");

    const re::LuaEmitResult b = host.emit("on_b", {none, none, none});
    check(b.ok && b.called == 1 && b.last_result.type == LuaValue::Type::Integer && b.last_result.integer == 3,
          "select('#') zählt auch nil-Argumente");
    check(host.emit("on_c").last_result.type == LuaValue::Type::Number && host.emit("on_c").last_result.number == 2.5,
          "Zahl als Ergebnis");
    const re::LuaEmitResult d = host.emit("on_d");
    check(d.ok && d.called == 1 && d.last_result.type == LuaValue::Type::Nil, "Tabelle als Ergebnis wird nil");
    const re::LuaEmitResult x = host.emit("on_nothing");
    check(x.ok && x.called == 0, "Ereignis ohne Handler ist kein Fehler");
    check(host.usable(), "Host bleibt brauchbar");

    // Bekannte Ereignisse, Grenzen der Anmeldung.
    Probe q;
    re::LuaHostOptions o = q.options();
    o.known_events = {"on_a"};
    LuaHost strict(o);
    check(!strict.load_script("t.lua", "engine.register_handler('on_typo', function() end)"), "unbekanntes Ereignis");
    check(
        strict.faulted() && strict.fault().kind == LuaFault::Error && contains(strict.fault().message, "unknown event"),
        "Fehlertext nennt das unbekannte Ereignis");

    Probe q2;
    re::LuaHostOptions o2 = q2.options();
    o2.max_handlers_per_event = 2;
    LuaHost few(o2);
    check(!few.load_script("t.lua", "for i = 1, 3 do engine.register_handler('e', function() end) end"),
          "höchstens max_handlers_per_event Handler je Ereignis");
    check(few.handler_count("e") == 2 && contains(few.fault().message, "too many"),
          "zwei angemeldet, dritter abgelehnt");

    Probe q3;
    LuaHost bad(q3.options());
    check(!bad.load_script("t.lua", "engine.register_handler('e', 5)"), "Handler muss eine Funktion sein");
    Probe q4;
    LuaHost bad2(q4.options());
    check(!bad2.load_script("t.lua", "engine.register_handler('', function() end)"), "leerer Ereignisname");
}

RE_TEST(lua_instruction_limit) {
    Released released;
    const re::LuaHostOptions defaults;
    check(defaults.max_instructions == 2000000 && defaults.max_memory == 48u << 20,
          "Vorgaben 2 Mio. Befehle und 48 MB");

    const std::string nested = std::string("local c = coroutine.wrap(function() ") +
                               "while true do pcall(function() while true do end end) end end) " +
                               "while true do pcall(c) end";
    const std::vector<std::string> hostile = {
        "while true do end",
        "while true do pcall(function() while true do end end) end",
        "local co = coroutine.wrap(function() while true do end end) co()",
        nested,
        "repeat until false",
        "local function f() return f() end f()",
        "local function f(n) return 1 + f(n + 1) end pcall(f, 1) while true do end",
    };
    for (const std::string& src : hostile) {
        Probe p;
        re::LuaHostOptions o = p.options();
        o.max_instructions = 100000;
        LuaHost host(o);
        check(!host.load_script("loop.lua", src), std::string("Grenze greift: ") + src);
        check(host.faulted() && host.fault().kind == LuaFault::InstructionLimit,
              std::string("als Befehlsgrenze gemeldet: ") + src);
        check(p.reports.size() == 1 && p.reports[0].where == "load", "genau eine Meldung");
        check(host.last_instructions() >= 100000 && host.last_instructions() < 100000 + 100000,
              "Zähler ungefähr an der Grenze");
        const re::LuaEmitResult r = host.emit("on_frame");
        check(!r.ok && r.called == 0 && p.reports.size() == 1,
              "gestoppter Mod nimmt keine Ereignisse mehr, keine zweite Meldung");
        check(!host.load_script("again.lua", "x = 1"), "und lädt nichts mehr");
    }

    // Die Grenze gilt je Aufruf: viele Aufrufe unter der Grenze laufen.
    Probe p;
    re::LuaHostOptions o = p.options();
    o.max_instructions = 50000;
    LuaHost host(o);
    check(host.load_script("t.lua", R"(
local x = 0
engine.register_handler("on_frame", function() for i = 1, 5000 do x = x + i end return x end)
engine.register_handler("on_heavy", function() while true do end end)
)"),
          "Handler angemeldet");
    bool all = true;
    for (int i = 0; i < 100; ++i) all = host.emit("on_frame").ok && all;
    check(all, "100 Aufrufe unter der Grenze laufen alle");
    check(host.last_instructions() > 5000 && host.last_instructions() < 50000, "Zähler eines Aufrufs plausibel");
    check(!host.emit("on_heavy").ok && host.fault().kind == LuaFault::InstructionLimit &&
              host.fault().where == "emit on_heavy",
          "ein Handler über der Grenze stoppt den Mod und nennt das Ereignis");

    // Ohne Grenze (0) rechnet eine lange Schleife zu Ende.
    Probe u;
    re::LuaHostOptions ou = u.options();
    ou.max_instructions = 0;
    LuaHost free_host(ou);
    check(free_host.load_script("t.lua", "local x = 0 for i = 1, 3000000 do x = x + 1 end engine.log(x)") &&
              u.has("3000000"),
          "ohne Grenze (0) läuft die Schleife durch");
}

RE_TEST(lua_memory_limit) {
    Released released;
    const char* hostile[] = {
        "local s = string.rep('x', 100000000)",
        "local t = {} for i = 1, 100000000 do t[i] = i end",
        "local s = 'x' while true do s = s .. s end",
        "local t = {} while true do t[#t + 1] = {} end",
        "pcall(function() local t = {} for i = 1, 100000000 do t[i] = i end end) engine.log('weiter')",
        "for i = 1, 100 do pcall(string.rep, 'x', 100000000) end engine.log('weiter')",
    };
    for (const char* src : hostile) {
        Probe p;
        re::LuaHostOptions o = p.options();
        o.max_memory = 2u << 20;
        o.max_instructions = 0;  // nur der Speicher soll greifen
        LuaHost host(o);
        check(host.usable(), "Host mit 2 MB startet");
        check(!host.load_script("mem.lua", src), std::string("Grenze greift: ") + src);
        check(host.faulted() && host.fault().kind == LuaFault::MemoryLimit,
              std::string("als Speichergrenze gemeldet: ") + src);
        check(host.memory_peak() <= (2u << 20), "Spitze bleibt unter der Grenze");
        check(p.reports.size() == 1, "genau eine Meldung");
        check(!host.emit("x").ok, "gestoppt");
    }

    // Winziger Speicher: der Host kommt gar nicht erst hoch, ohne den Prozess zu beenden.
    Probe p;
    re::LuaHostOptions o = p.options();
    o.max_memory = 1024;
    LuaHost tiny(o);
    check(!tiny.usable() && tiny.faulted() && p.reports.size() == 1 && p.reports[0].kind == LuaFault::MemoryLimit,
          "1 KB reicht nicht für Lua: gemeldet, nicht abgestürzt");
    check(!tiny.load_script("t.lua", "x = 1") && !tiny.emit("e").ok, "und tut nichts");

    // Normale Mods bleiben weit darunter.
    Probe q;
    LuaHost host(q.options());
    check(host.load_script("t.lua", "local t = {} for i = 1, 1000 do t[i] = tostring(i) end engine.log(#t)") &&
              q.has("1000"),
          "kleiner Mod läuft");
    check(host.memory_used() > 0 && host.memory_used() < (2u << 20), "Speicherverbrauch eines kleinen Mods");
}

RE_TEST(lua_deterministic) {
    Released released;
    const char* script = R"(
local t = {}
for i = 1, 40 do t["key" .. i * 7919 % 101] = i end
local keys = {}
for k in pairs(t) do keys[#keys + 1] = k end
engine.log("pairs", table.concat(keys, ","))
local items = {}
for i = 1, 400 do items[i] = {k = (i * 37) % 11, id = i} end
table.sort(items, function(a, b) return a.k < b.k end)
local ids = {}
for i = 1, 400 do ids[i] = items[i].id end
engine.log("sort", table.concat(ids, ","))
local r = {}
for i = 1, 12 do r[#r + 1] = engine.random(1, 1000) end
engine.log("random", table.concat(r, ","), engine.random(), engine.random(6), engine.random(0))
engine.log("count", collectgarbage("count"))
)";
    auto run = [&](uint32_t seed, std::vector<std::string>* lines, bool own_random) {
        Probe p;
        re::LuaHostOptions o = p.options();
        o.random_seed = seed;
        uint32_t state = seed;
        if (own_random) o.random = [&state]() { return state = state * 1664525u + 1013904223u; };
        LuaHost host(o);
        const bool ok = host.load_script("det.lua", script);
        *lines = p.lines;
        return ok;
    };
    std::vector<std::string> a, b, c, d;
    check(run(1, &a, false) && run(1, &b, false), "Skript läuft");
    check(a.size() == 4 && a == b,
          "zwei Maschinen mit gleicher Saat tun genau dasselbe (pairs, sort, random, Speicher)");
    check(run(99, &c, false), "andere Saat läuft");
    check(c.size() == 4 && c[0] == a[0] && c[1] == a[1] && c[2] != a[2],
          "andere Saat ändert nur den Zufall, nicht die Reihenfolge von pairs und sort");
    check(run(5, &c, true) && run(5, &d, true) && c == d && c[2] != a[2],
          "Zufall der Engine als Funktion, wiederholbar");

    // Die Zufallsfunktion des Spiels bestimmt die Werte.
    Probe p;
    re::LuaHostOptions o = p.options();
    o.random = []() { return 0xFFFFFFFFu; };
    LuaHost host(o);
    check(host.load_script("r.lua", R"(
local f = engine.random()
engine.log(f < 1, f > 0.999, engine.random(10), engine.random(5, 6), engine.random(-3, -3), engine.random(0))
check = pcall(engine.random, 5, 1)
engine.log(check, pcall(engine.random, 1, 2, 3), pcall(engine.random, "x"))
)"),
          "Zufallsfunktion des Spiels");
    checkd(p.has("true\ttrue\t6\t6\t-3\t4294967295"), "Werte aus der Zufallsfunktion", p.all());
    checkd(p.starts("false\tfalse"), "leeres Intervall und falsche Argumente sind Fehler", p.all());
    uint32_t calls = 0;
    re::LuaHostOptions o2;
    o2.random = [&calls]() { return ++calls; };
    LuaHost counted(o2);
    check(counted.load_script("r.lua", "engine.random() engine.random(5) engine.random(1, 6)") && calls == 3,
          "jeder Aufruf holt genau eine Zahl vom Spiel");
}

RE_TEST(lua_errors_do_not_kill_the_host) {
    Released released;
    // Zwei Mods nebeneinander: der eine scheitert auf jede Art, der andere läuft weiter.
    Probe good;
    LuaHost fine(good.options());
    check(fine.load_script("fine.lua", "engine.register_handler('on_frame', function() return 1 end)"), "gesunder Mod");

    struct Case {
        const char* script;
        const char* handler;  // Handler, der den Fehler auslöst (leer: der Fehler steckt im Hauptteil)
        const char* expect;
    };
    const Case cases[] = {
        {"x = = 1", "", "main.lua"},
        {"error('boom')", "", "boom"},
        {"error({code = 1})", "", "error object is a table"},
        {"local x = nil; x.y = 1", "", "attempt to index"},
        {"engine.register_handler('on_frame', function() error('handler boom') end)", "on_frame", "handler boom"},
        {"engine.register_handler('on_frame', function() return nil + 1 end)", "on_frame", "arithmetic"},
        {"error(setmetatable({}, {__tostring = function() return 'custom' end}))", "", "custom"},
        {"return load", "", ""},
    };
    for (const Case& c : cases) {
        Probe p;
        LuaHost host(p.options());
        bool ok = host.load_script("main.lua", c.script);
        if (ok && *c.handler) ok = host.emit(c.handler).ok;
        if (!*c.expect) {
            check(ok && !host.faulted(), std::string("kein Fehler: ") + c.script);
            continue;
        }
        check(!ok && host.faulted() && host.fault().kind == LuaFault::Error,
              std::string("Fehler gemeldet: ") + c.script);
        check(contains(host.fault().message, c.expect), std::string("Text enthält: ") + c.expect);
        check(p.reports.size() == 1 && p.reports[0].message == host.fault().message, "genau eine Meldung");
        check(!host.emit("on_frame").ok && p.reports.size() == 1, "danach still, keine zweite Meldung");
        check(fine.emit("on_frame").ok && fine.emit("on_frame").last_result.integer == 1 && !fine.faulted(),
              "der andere Mod läuft weiter");
    }

    // Ein Fehler, den der Mod selbst fängt, ist kein Fehler.
    Probe p;
    LuaHost host(p.options());
    check(host.load_script("t.lua", R"(
local ok, err = pcall(function() error("inner") end)
engine.log(ok, err)
local ok2 = xpcall(function() error("x") end, function(m) return m end)
engine.log(ok2)
engine.register_handler("e", function() local ok3 = pcall(error, "q") return ok3 end)
)") && host.emit("e").ok &&
              !host.faulted(),
          "pcall im Mod fängt gewöhnliche Fehler");
    check(p.lines.size() == 2 && contains(p.lines[0], "inner"), "Fehlertext erreicht den Mod");

    // Zu großes Skript.
    Probe big;
    re::LuaHostOptions ob = big.options();
    ob.max_script_bytes = 100;
    LuaHost small(ob);
    check(!small.load_script("big.lua", std::string(200, ' ')) && contains(small.fault().message, "too large"),
          "Skript zu groß");

    // Meldung, die selbst wirft, bringt den Host nicht zu Fall.
    re::LuaHostOptions oo;
    oo.report = [](const re::LuaReport&) { throw std::runtime_error("kaputter Empfänger"); };
    oo.log = [](const std::string&) { throw std::runtime_error("kaputtes Log"); };
    LuaHost thrower(oo);
    check(!thrower.load_script("t.lua", "print('x') error('y')") && thrower.faulted(),
          "werfende Rückrufe stören nicht");
    check(thrower.callback_errors() == 2, "die abgefangenen Ausnahmen werden gezählt");
}

RE_TEST(lua_natives) {
    Released released;
    Probe p;
    LuaHost host(p.options());
    int64_t sum = 0;
    check(host.add_function("game", "add",
                            [&sum](const std::vector<LuaValue>& a) {
                                for (const LuaValue& v : a) sum += v.integer;
                                return LuaValue::make_int(sum);
                            }),
          "Funktion in Tabelle angelegt");
    check(host.add_function("", "answer", [](const std::vector<LuaValue>&) { return LuaValue::make_text("42"); }),
          "globale Funktion");
    check(host.add_function("game", "fail",
                            [](const std::vector<LuaValue>&) -> LuaValue { throw std::runtime_error("nein"); }),
          "Funktion, die wirft");
    check(
        host.add_function("game", "echo", [](const std::vector<LuaValue>& a) { return a.empty() ? LuaValue() : a[0]; }),
        "Funktion mit Rückgabe des ersten Arguments");
    check(!host.add_function("bad name", "x", [](const std::vector<LuaValue>&) { return LuaValue(); }),
          "Name mit Leerzeichen");
    check(!host.add_function("", "", [](const std::vector<LuaValue>&) { return LuaValue(); }), "leerer Name");
    check(host.load_script("n.lua", R"(
engine.log(game.add(2, 3), game.add(10), answer(), game.echo("a\0b") == "a\0b", game.echo(1.5), game.echo(nil), game.echo(true))
local ok, err = pcall(game.fail)
engine.log(ok, err)
local ok2, err2 = pcall(game.echo, {})
engine.log(ok2, err2)
local ok3 = pcall(game.echo, print)
engine.log(ok3)
)"),
          "Skript ruft Funktionen des Spiels");
    checkd(p.has("5\t15\t42\ttrue\t1.5\tnil\ttrue"), "Rückgaben", p.all());
    checkd(p.starts("false\t") && contains(p.all(), "nein") && contains(p.all(), "unsupported type"),
           "Ausnahme und nicht unterstützte Art werden zu Lua-Fehlern", p.all());
    check(!host.faulted(), "vom Mod gefangene Fehler stoppen ihn nicht");
}

RE_TEST(lua_log_is_limited) {
    Released released;
    Probe p;
    LuaHost host(p.options());
    check(host.load_script("t.lua", "for i = 1, 5000 do print('zeile', i) end engine.log(string.rep('x', 5000))"),
          "Skript mit vielen Ausgaben");
    check(p.lines.size() == 100, "höchstens 100 Zeilen je Aufruf");
    check(host.load_script("t2.lua", "engine.log(string.rep('x', 5000))") && p.lines.back().size() == 1024,
          "Zeilen bis 1024 Byte, Zähler je Aufruf neu");
}

RE_TEST(lua_manifest) {
    Released released;
    const re::ModManifest m = re::ModManifest::parse(
        "\xEF\xBB\xBF; Kommentar\n[mod]\nName = \"Lebensbalken\"\r\nversion=1.0\nAuthor = Anna\ndescription = Zeigt "
        "Balken\n"
        "min_engine = 0.15\nscript = main.lua\nAPI = 1\nname = zweiter\n# nichts\nunbekannt = egal\n");
    check(m.name == "Lebensbalken" && m.version == "1.0" && m.author == "Anna" && m.description == "Zeigt Balken" &&
              m.min_engine == "0.15" && m.script == "main.lua" && m.api == "1",
          "Felder, Schlüssel ohne Groß/klein, erster Treffer, Anführungszeichen, BOM");
    const re::ModManifest e = re::ModManifest::parse("");
    check(e.name.empty() && e.script.empty() && e.api.empty(), "leere Datei");
    check(re::ModManifest::parse("script").script.empty() && re::ModManifest::parse("=x").script.empty(),
          "Müll ohne Wert");

    using S = re::ScriptStatus;
    check(re::script_status("", "", "1") == S::None && re::script_status("", "9", "1") == S::None,
          "ohne script: Datenmod");
    check(re::script_status("main.lua", "1", "1") == S::Ok, "api gleich");
    check(re::script_status("main.lua", "1", "2") == S::Ok && re::script_status("main.lua", "1.0", "1.2") == S::Ok,
          "ältere api lädt");
    check(re::script_status("main.lua", "2", "1") == S::ApiTooNew &&
              re::script_status("main.lua", "1.1", "1") == S::ApiTooNew &&
              re::script_status("main.lua", "10", "9") == S::ApiTooNew,
          "neuere api lädt nicht (auch 10 > 9, 1.1 > 1)");
    check(re::script_status("main.lua", "", "1") == S::ApiMissing, "script ohne api");
    check(re::script_status("main.lua", "eins", "1") == S::ApiInvalid &&
              re::script_status("main.lua", "1..2", "1") == S::ApiInvalid &&
              re::script_status("main.lua", "1.", "1") == S::ApiInvalid &&
              re::script_status("main.lua", "-1", "1") == S::ApiInvalid,
          "api keine Versionsnummer");
    for (const char* bad :
         {"../x.lua", "..\\x.lua", "a/../x.lua", "/x.lua", "\\x.lua", "C:/x.lua", "C:x.lua", "nul", "NUL.lua",
          "lua/con.txt", "com1.lua", "lpt9", "a/b.", "a /b.lua", "a//b.lua", "./x.lua", "x?.lua", "x\"y.lua"})
        check(re::script_status(bad, "1", "1") == S::BadPath, std::string("Pfad abgelehnt: ") + bad);
    for (const char* good : {"main.lua", "lua/main.lua", "scripts\\hud\\bars.lua", "com.lua", "console.lua", "a.b.lua"})
        check(re::script_status(good, "1", "1") == S::Ok, std::string("Pfad erlaubt: ") + good);

    check(re::script_status_text(S::ApiTooNew, "2", "1") == "needs Lua API 2 (this is 1)", "Text für zu neue api");
    check(re::script_status_text(S::Ok, "1", "1").empty() && re::script_status_text(S::None, "", "1").empty(),
          "kein Text, wenn alles stimmt");
    check(!re::script_status_text(S::ApiMissing, "", "1").empty() &&
              !re::script_status_text(S::BadPath, "", "1").empty() &&
              !re::script_status_text(S::ApiInvalid, "x", "1").empty(),
          "Text für die übrigen Fälle");
    check(re::compare_versions("1", "1.0") == 0 && re::compare_versions("1.2", "1.10") < 0 &&
              re::compare_versions("2", "1.9.9") > 0 && re::compare_versions("1.2-beta", "1.2") == 0,
          "Versionsvergleich");
}
