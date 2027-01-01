// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Events, focus, keyboard and controller, long running actions. Drawing is box_draw.cpp.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "box_impl.h"
#include "re/launcher/command.h"
#include "re/launcher/standard.h"
#include "re/log.h"

namespace re::launcher::ui {
namespace {

constexpr double kNoteSeconds = 4;

bool starts_with(const std::string& s, const char* prefix) {
    return s.rfind(prefix, 0) == 0;
}

// "c:volume" or "c:jump#1": the control id and the key slot.
std::string control_of(const std::string& item, int* slot = nullptr) {
    const size_t colon = item.find(':');
    std::string id = colon == std::string::npos ? item : item.substr(colon + 1);
    const size_t hash = id.rfind('#');
    if (slot) *slot = 0;
    if (starts_with(item, "c:") && hash != std::string::npos) {
        if (slot) *slot = std::stoi(id.substr(hash + 1));
        id.erase(hash);
    }
    return id;
}

size_t before(const std::string& s, size_t at) {
    if (at == 0) return 0;
    do --at;
    while (at > 0 && (static_cast<uint8_t>(s[at]) & 0xC0) == 0x80);
    return at;
}

size_t after(const std::string& s, size_t at) {
    if (at >= s.size()) return s.size();
    next_utf8(s, &at);
    return at;
}

// The name as the control spells it, "" if the control does not take the key.
std::string allowed_key_name(const Control& c, const std::string& name) {
    if (c.key_names.empty()) return name;
    const auto found =
        std::find_if(c.key_names.begin(), c.key_names.end(), [&](const std::string& n) { return iequals(n, name); });
    return found == c.key_names.end() ? std::string() : *found;
}

int rank(const std::string& page) {
    const KnownPage* known = known_page(page);
    return known ? known->rank : 7;  // a page of the game's own: before the mods
}

void add_german(Texts& texts) {
    static const char* const kGerman[][2] = {
        {"Play", "Start"},
        {"Stop", "Halt"},
        {"Save", "Speichern"},
        {"Exit", "Beenden"},
        {"Close", "Schließen"},
        {"Back", "Zurück"},
        {"Browse", "Wählen"},
        {"Game", "Spiel"},
        {"Settings", "Einstellungen"},
        {"Picture", "Bild"},
        {"Sound", "Ton"},
        {"Controls", "Steuerung"},
        {"Online", "Online"},
        {"Mods", "Mods"},
        {"Workshop", "Werkstatt"},
        {"How it plays", "So spielt es sich"},
        {"All settings", "Alle Einstellungen"},
        {"Window, size, detail", "Fenster, Größe, Details"},
        {"Volumes", "Lautstärken"},
        {"Every key", "Alle Tasten"},
        {"Play with others", "Mit anderen spielen"},
        {"%1 switched on", "%1 eingeschaltet"},
        {"Testing and cheating", "Testen und Schummeln"},
        {"Tests, for one start", "Tests, für einen Start"},
        {"%1 found", "%1 gefunden"},
        {"The game is missing", "Das Spiel fehlt"},
        {"Not ready", "Noch nicht bereit"},
        {"Check this", "Bitte prüfen"},
        {"Done", "Fertig"},
        {"Problem", "Problem"},
        {"Saved.", "Gespeichert."},
        {"%1 starts now.", "%1 startet jetzt."},
        {"Search (Ctrl+F)", "Suchen (Strg+F)"},
        {"Nothing found.", "Nichts gefunden."},
        {"Press a key", "Taste drücken"},
        {"Press a bound key to remove it. Esc cancels.",
         "Belegte Taste erneut drücken, um sie zu lösen. Esc bricht ab."},
        {"none", "keine"},
        {"Empty", "Leer"},
        {"or type your own", "oder eigenen Wert tippen"},
        {"Defaults", "Vorgaben"},
        {"Install a mod (.zip)", "Mod installieren (.zip)"},
        {"Open the mods folder", "Mod-Ordner öffnen"},
        {"Refresh", "Neu einlesen"},
        {"Checking %1", "%1 wird geprüft"},
        {"Command line", "Befehlszeile"},
        {"This key cannot be used.", "Diese Taste geht nicht."},
        {"Type it like 1600 x 1000.", "So tippen: 1600 x 1000."},
        {"The game ended right after the start.", "Das Spiel hat sich gleich nach dem Start beendet."},
        {"The game ended right after the start. The log says why: %1",
         "Das Spiel hat sich gleich nach dem Start beendet. Der Grund steht im Protokoll: %1"},
        {"Open the log", "Protokoll öffnen"},
        {"Wait until this is done.", "Bitte warten, bis das fertig ist."},
        {"%1 is also used by %2.", "%1 ist auch bei %2 belegt."},
        {"Stopped.", "Angehalten."},
        {"%1 wins in %2 places", "%1 gewinnt an %2 Stellen"},
        {"%1 wins in one place", "%1 gewinnt an einer Stelle"},
        {"%1: %2 wins over %3", "%1: %2 gewinnt gegen %3"},
        {"... and %1 more", "... und %1 weitere"},
        {"No mod.ini in this folder", "Keine mod.ini in diesem Ordner"},
        {"move", "bewegen"},
        {"change", "ändern"},
        {"choose", "wählen"},
        {"back", "zurück"},
        {"close", "schließen"},
        {"page", "Seite"},
        {"play", "Start"},
        // the shared settings of re/launcher/standard.h
        {"Window mode", "Fenstermodus"},
        {"Window", "Fenster"},
        {"Borderless", "Randlos"},
        {"Full screen", "Vollbild"},
        {"Alt+Enter switches it in the game.", "Alt+Enter schaltet im Spiel um."},
        {"Window size", "Fenstergröße"},
        {"Automatic", "Automatisch"},
        {"Sharp pixels", "Scharfe Pixel"},
        {"Enlarges the picture only by whole numbers.", "Vergrößert das Bild nur um ganze Faktoren."},
        {"Borders", "Ränder"},
        {"Blurred", "Unscharf"},
        {"Black", "Schwarz"},
        {"What fills the screen beside the picture.", "Was den Bildschirm neben dem Bild füllt."},
        {"Renderer", "Renderer"},
        {"What draws the picture. Change it if the game stays black.",
         "Was das Bild zeichnet. Ändern, wenn das Spiel schwarz bleibt."},
        {"Software", "Software"},
        {"Vertical sync", "Vertikale Synchronisation"},
        {"Waits for the screen, so the picture does not tear.",
         "Wartet auf den Bildschirm, damit das Bild nicht zerreißt."},
        {"Volume", "Lautstärke"},
        {"Music", "Musik"},
        {"Effects", "Effekte"},
        {"Voices", "Stimmen"},
        {"Skip the intro", "Vorspann überspringen"},
        {"Cheats", "Cheats"},
        {"Adds a page with cheats to the menu in the game.", "Fügt dem Menü im Spiel eine Seite mit Cheats hinzu."},
        {"Menu key", "Menütaste"},
        {"Opens the menu in the game.", "Öffnet das Menü im Spiel."},
        {"Close the launcher when the game starts", "Launcher schließen, wenn das Spiel startet"},
    };
    for (const auto& pair : kGerman) texts.add("de", pair[0], pair[1]);
}

}  // namespace

std::vector<std::string> theme_problems(const Theme& t) {
    std::vector<std::string> out;
    const auto need = [&](const char* what, Color a, Color b, double at_least) {
        const double is = contrast(a, b);
        if (is >= at_least) return;
        char text[128];
        std::snprintf(text, sizeof(text), "%s: contrast %.2f, needs %.1f", what, is, at_least);
        out.push_back(text);
    };
    need("on_main on main", t.on_main, t.main, 4.5);
    need("light on dark (spine)", t.light, t.dark, 4.5);
    need("ink on light (strip)", kInk, t.light, 4.5);
    need("dark on hot (choice under the pointer)", t.dark, t.hot, 4.5);
    need("ink on hot (buttons beside the picture)", kInk, t.hot, 4.5);
    need("on_play on play", t.on_play, t.play, 3);
    const bool dark = contrast(t.table, kPaper) > contrast(t.table, kInk);
    need("focus ring on the table", dark ? t.hot : kBlue, t.table, 3);
    return out;
}

// ---- Impl ----

std::string BoxView::Impl::tr(const std::string& english, const std::vector<std::string>& parts) const {
    return launcher ? launcher->tr(english, parts) : fill(english, parts);
}

std::vector<PageRef> BoxView::Impl::pages() const {
    std::vector<PageRef> out;
    if (!launcher) return out;
    for (const Page& p : launcher->model.visible_pages()) {
        if (p.id.empty()) continue;
        PageRef ref{p.id, launcher->texts(p.title), std::string()};
        if (const KnownPage* k = known_page(p.id)) ref.title = tr(k->title), ref.line = tr(k->line);
        const auto line = theme.piece_lines.find(p.id);
        if (line != theme.piece_lines.end()) ref.line = launcher->texts(line->second);
        out.push_back(ref);
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const PageRef& a, const PageRef& b) { return rank(a.id) < rank(b.id); });
    return out;
}

const std::vector<Mod>& BoxView::Impl::mods() const {
    return busy() ? mods_snapshot : launcher->mods.list();
}

std::string BoxView::Impl::blocker() {
    if (busy()) return tr("Wait until this is done.");
    std::string blocked = launcher->play_problem();
    if (!blocked.empty()) return blocked;
    const std::vector<Problem> problems = launcher->problems(false);
    return problems.empty() ? std::string() : problems[0].text;
}

bool BoxView::Impl::dark_table() const {
    return contrast(theme.table, kPaper) > contrast(theme.table, kInk);
}

float BoxView::Impl::anim(const std::string& key, float target, float seconds) {
    const auto found = anims.find(key);
    if (found == anims.end() || !motion) {
        anims[key] = target;
        return target;
    }
    float& value = found->second;
    const float step = seconds > 0 ? float(frame_seconds) / seconds : 1;
    if (value < target)
        value = std::min(target, value + step);
    else if (value > target)
        value = std::max(target, value - step);
    if (value != target) animating = true;
    const float t = std::max(0.0f, std::min(1.0f, value));
    return 1 - (1 - t) * (1 - t);  // slowing down at the end
}

int BoxView::Impl::top_layer() const {
    return !dialogs.empty() ? 2 : !open.empty() ? 1 : 0;
}

const Item* BoxView::Impl::item(const std::string& id) const {
    for (const Item& i : items)
        if (i.id == id) return &i;
    return nullptr;
}

void BoxView::Impl::say(const std::string& text, bool bad) {
    note = text;
    note_bad = bad;
    note_left = kNoteSeconds;
    dirty = true;
}

// Behind the ones that are already open.
void BoxView::Impl::add_dialog(Dialog dialog) {
    dialog.back = dialogs.empty() ? focus : dialogs.back().back;
    dialogs.push_back(std::move(dialog));
    focus = "dlg:0";
    open.clear();
    end_edit();
    dirty = true;
}

void BoxView::Impl::go(bool to_page, const std::string& page_id) {
    end_edit();
    open.clear();
    capture.clear();
    search.clear();
    page_view = to_page;
    if (!page_id.empty()) page = page_id;
    dirty = true;
}

void BoxView::Impl::leave_page() {
    const std::string from = page;
    go(false, "");
    focus = "page:" + from;
}

void BoxView::Impl::focus_first() {
    self.render();
    const std::string prefix = page_view ? "c:" : "page:";
    std::string first;
    for (const Item& i : items) {
        if (!i.focusable || i.layer != top_layer()) continue;
        if (first.empty()) first = i.id;
        if (starts_with(i.id, prefix.c_str()) || (page_view && i.scroll == 1 && i.id != "search") || top_layer() > 0) {
            first = i.id;
            break;
        }
    }
    focus = first;
    ensure_visible = dirty = true;
}

// The next item in a direction, judged by the boxes on the screen (the rule of the design page).
void BoxView::Impl::navigate(int dx, int dy) {
    self.render();
    const Item* from = item(focus);
    if (!from || from->layer != top_layer()) {
        focus_first();
        return;
    }
    const Rect c = from->box;
    const Item* best = nullptr;
    float best_score = 1e9f;
    for (const Item& e : items) {
        if (&e == from || !e.focusable || e.layer != top_layer()) continue;
        // Something of another list only if it is visible there.
        if (e.scroll != 0 && e.scroll != from->scroll &&
            (e.box.y > e.clip.bottom() - 6 || e.box.bottom() < e.clip.y + 6))
            continue;
        const Rect b = e.box;
        float score = 0;
        if (dy != 0) {
            const float way = float(dy) * (b.cy() - c.cy());
            if (way < 4 * scale) continue;
            const float off = std::max(0.0f, std::max(b.x - c.right(), c.x - b.right()));
            score = way + (off > 0 ? 200 * scale + off * 2.5f : 0) + std::fabs(b.cx() - c.cx()) * 0.05f;
        } else {
            const float way = float(dx) * (b.cx() - c.cx());
            if (way < 4 * scale) continue;
            const float off = std::max(0.0f, std::max(b.y - c.bottom(), c.y - b.bottom()));
            score = way + (off > 0 ? 400 * scale + off * 5 : 0) + std::fabs(b.cy() - c.cy()) * 0.5f;
        }
        if (score < best_score) best_score = score, best = &e;
    }
    if (best) {
        focus = best->id;
        ensure_visible = dirty = true;
    }
}

void BoxView::Impl::activate(const std::string& id) {
    const Item* i = item(id);
    if (!i) return;
    if (!i->enabled) {
        if (!i->why.empty()) say(i->why, true);
        return;
    }
    const std::function<void()> act = i->act;  // a copy: the action may render again
    if (act) act();
    dirty = true;
}

void BoxView::Impl::play() {
    const std::string why = blocker();
    if (!why.empty()) {
        say(why, true);
        return;
    }
    end_edit();
    if (launcher->play()) say(tr("%1 starts now.", {launcher->info.title}), false);
    dirty = true;
}

void BoxView::Impl::exit() {
    end_edit();
    if (busy()) {
        job->cancel = true;
        say(tr("Wait until this is done."), true);
        return;
    }
    if (launcher->may_close()) closing = true;
}

void BoxView::Impl::set_value(const std::string& control, const std::string& value) {
    if (busy()) {
        say(tr("Wait until this is done."), true);
        return;
    }
    const Control* c = launcher->model.find(control);
    if (!c || c->value == value) return;
    launcher->set(control, value);
    note.clear();
    dirty = true;
}

void BoxView::Impl::start_edit(const std::string& id) {
    if (edit == id) return;
    edit = id;
    caret = edited_text().size();
    dirty = true;
}

void BoxView::Impl::end_edit() {
    if (edit.empty()) return;
    edit.clear();
    dirty = true;
}

std::string BoxView::Impl::edited_text() const {
    if (edit == "search") return search;
    if (edit == "own") return own;
    return launcher->model.value(control_of(edit));
}

void BoxView::Impl::set_edited_text(const std::string& value) {
    if (edit == "search")
        search = value, scrolls[page] = 0;
    else if (edit == "own")
        own = value;
    else
        set_value(control_of(edit), value);
    dirty = true;
}

void BoxView::Impl::browse(const std::string& control) {
    const Control* c = launcher->model.find(control);
    if (!c) return;
    const std::string start = c->value.empty() ? launcher->dir() : c->value;
    const std::string chosen = self.pick(c->path_kind, launcher->texts(c->label), c->filter, start);
    if (!chosen.empty()) set_value(control, chosen);
}

void BoxView::Impl::press_button(const std::string& control) {
    const Control* c = launcher->model.find(control);
    if (!c) return;
    if (busy()) {
        if (job->control == control)
            job->cancel = true;
        else
            say(tr("Wait until this is done."), true);
        return;
    }
    if (c->long_running) {
        Launcher* l = launcher;
        start_job(control, [l, control](Job& j) { l->press(control, j); });
    } else {
        Progress quiet;
        launcher->press(control, quiet);
    }
    dirty = true;
}

void BoxView::Impl::install_mod() {
    if (busy()) {
        if (job->control == "install")
            job->cancel = true;
        else
            say(tr("Wait until this is done."), true);
        return;
    }
    const std::string zip = self.pick(PathKind::OpenFile, tr("Install a mod (.zip)"), "ZIP|*.zip", launcher->dir());
    if (zip.empty()) return;
    Launcher* l = launcher;
    start_job("install", [l, zip](Job& j) {
        j.report(0, l->tr("Checking %1", {file_name(zip)}));
        l->install_mod(zip, &j);
    });
}

void BoxView::Impl::start_job(const std::string& control, const std::function<void(Job&)>& work) {
    mods_snapshot = launcher->mods.list();
    note.clear();
    job = std::make_unique<Job>();
    job->control = control;
    Job* j = job.get();
    job->thread = std::thread([j, work] {
        work(*j);
        j->done = true;
    });
    dirty = true;
}

void BoxView::Impl::finish_job() {
    job->thread.join();
    const std::string control = job->control, text = job->text;
    const bool cancelled = job->cancel;
    job.reset();
    mods_snapshot.clear();
    if (control != "install") {
        launcher->finished(control);
        if (cancelled)
            say(tr("Stopped."), false);
        else if (!text.empty())
            say(text, false);
    }
    dirty = true;
}

void BoxView::Impl::to_problem() {
    const std::vector<Problem> problems = launcher->problems(false);
    if (launcher->play_problem().empty() && !problems.empty())
        self.show(problems[0].page, problems[0].control);
    else if (launcher->model.find("game_dir"))
        self.show("", "game_dir");
}

void BoxView::Impl::drain_inbox() {
    std::vector<std::function<void()>> work;
    {
        std::lock_guard<std::mutex> guard(inbox_lock);
        work.swap(inbox);
    }
    for (const auto& w : work) w();
}

std::string BoxView::Impl::under(float x, float y) const {
    for (auto i = items.rbegin(); i != items.rend(); ++i)
        if (i->layer == top_layer() && i->box.contains(x, y) && i->clip.contains(x, y)) return i->id;
    return std::string();
}

void BoxView::Impl::drag_pressed(Point logical) {
    const Item* held = item(pressed);
    if (!held || !held->drag) return;
    const auto drag = held->drag;
    drag(logical);
    dirty = true;
}

void BoxView::Impl::press(const std::string& id, const Item* hit, Point logical) {
    // A click on the waiting key cap binds the left button.
    if (!capture.empty() && capture == id) {
        const Control* c = launcher->model.find(control_of(id));
        if (c && c->mouse) {
            KeyInput button;
            button.name = "MouseLeft";
            button.mouse = true;
            pressed.clear();  // the release must not start the capture again
            self.key(button);
            return;
        }
    }
    if (top_layer() == 1 && !hit) {  // a click beside the open list closes it
        open.clear();
        end_edit();
        dirty = true;
        return;
    }
    if (edit != id) end_edit();
    if (!capture.empty() && capture != id && !starts_with(id, "clear:")) capture.clear();
    pressed = id;
    dirty = true;
    if (!hit) return;
    if (hit->focusable) focus = id;
    if (hit->drag && hit->enabled) {
        const auto drag = hit->drag;
        drag(logical);
    }
}

void BoxView::Impl::release(const std::string& id) {
    const std::string down = pressed;
    pressed.clear();
    drag_mod = -1;
    scroll_grab = -1;
    dirty = true;
    if (!down.empty() && down == id) activate(id);
}

// As in the in-game controls, pressing a key already on this action removes it.
void BoxView::Impl::bind_key(const KeyInput& k) {
    int slot = 0;
    const std::string id = control_of(capture, &slot);
    const Control* c = launcher->model.find(id);
    if (c && c->chords && !k.pad && (k.name == "Shift" || k.name == "Ctrl")) return;  // the key follows
    capture.clear();
    dirty = true;
    if (!c || k.key == Key::Escape || k.pad) return;
    std::vector<std::string> keys = key_list(c->value, c->separator);
    const std::string name = allowed_key_name(*c, self.key_name(k));
    if (name.empty()) {
        say(tr("This key cannot be used."), true);
        return;
    }
    const auto same_key = [&](const std::string& bound) { return iequals(bound, name); };
    const auto selected = slot < int(keys.size()) ? keys.begin() + slot : keys.end();
    const auto bound = selected != keys.end() && same_key(*selected)
                           ? selected
                           : std::find_if(keys.begin(), keys.end(), same_key);
    if (bound != keys.end())
        keys.erase(bound);
    else if (selected != keys.end())
        *selected = name;
    else
        keys.push_back(name);
    set_keys(*c, keys);
}

void BoxView::Impl::clear_key(const std::string& cap) {
    capture.clear();
    int slot = 0;
    const Control* c = launcher->model.find(control_of(cap, &slot));
    if (!c) return;
    std::vector<std::string> keys = key_list(c->value, c->separator);
    if (slot >= int(keys.size())) return;
    keys.erase(keys.begin() + slot);
    set_keys(*c, keys);
}

void BoxView::Impl::set_keys(const Control& control, const std::vector<std::string>& keys) {
    std::string value;
    for (const std::string& key : keys) value += (value.empty() ? "" : control.separator) + key;
    set_value(control.id, value);
}

bool BoxView::Impl::edit_key(const KeyInput& k) {
    std::string value = edited_text();
    caret = std::min(caret, value.size());
    dirty = true;
    switch (k.key) {
        case Key::Left:
            caret = before(value, caret);
            return false;
        case Key::Right:
            caret = after(value, caret);
            return false;
        case Key::Home:
            caret = 0;
            return false;
        case Key::End:
            caret = value.size();
            return false;
        case Key::Back: {
            const size_t from = before(value, caret);
            value.erase(from, caret - from);
            caret = from;
            set_edited_text(value);
            return false;
        }
        case Key::Delete:
            value.erase(caret, after(value, caret) - caret);
            set_edited_text(value);
            return false;
        case Key::Paste:
            if (host.clipboard) self.text(host.clipboard());
            return false;
        case Key::Space:  // arrives as text
            return false;
        case Key::Enter:
            if (edit == "own")
                take_own_value();
            else
                end_edit();
            return false;
        case Key::Escape:
            if (edit == "search") search.clear();
            end_edit();
            return !open.empty();  // and close the list
        case Key::Up:
        case Key::Down:
        case Key::Tab:
        case Key::PageUp:
        case Key::PageDown:
        case Key::Play:
            end_edit();
            return true;
        default:
            return false;
    }
}

void BoxView::Impl::take_own_value() {
    const Control* c = launcher->model.find(open);
    std::string typed = trim(own);
    int w = 0, h = 0;
    if (c && c->size_pair && !parse_size(typed, &w, &h)) {
        say(tr("Type it like 1600 x 1000."), true);
        return;
    }
    if (c && c->size_pair) typed = std::to_string(w) + "x" + std::to_string(h);
    end_edit();
    const std::string control = open;
    open.clear();
    focus = "c:" + control;
    if (!typed.empty()) set_value(control, typed);
}

void BoxView::Impl::command_key(const KeyInput& k) {
    const Item* current = item(focus);
    switch (k.key) {
        case Key::Up:
            if (!move_mod(current, k, "up:")) navigate(0, -1);
            return;
        case Key::Down:
            if (!move_mod(current, k, "down:") && !enter_results(current)) navigate(0, 1);
            return;
        case Key::Left:
        case Key::Right:
            adjust_or_navigate(current, k.key == Key::Left ? -1 : 1);
            return;
        case Key::Tab:
            tab(k.shift ? -1 : 1);
            return;
        case Key::Enter:
        case Key::Space:
            if (k.key == Key::Space && current && current->typing) return;  // the character would follow
            if (!current || current->layer != top_layer())
                focus_first();
            else
                activate(focus);
            return;
        case Key::Escape:
            back_out();
            return;
        case Key::PageUp:
        case Key::PageDown:
            turn_page(k.key == Key::PageDown ? 1 : -1);
            return;
        case Key::Play:
            if (dialogs.empty()) play();
            return;
        case Key::Search:
            open_search();
            return;
        case Key::Paste:
        default:
            return;
    }
}

// Shift and up or down moves a mod in the load order.
bool BoxView::Impl::move_mod(const Item* current, const KeyInput& k, const char* way) {
    if (!current || !starts_with(current->id, "mod:") || !k.shift) return false;
    const int n = std::stoi(current->id.substr(4));
    activate(way + std::to_string(n));
    return true;
}

// From the search field into what it found, not to the foot below it.
bool BoxView::Impl::enter_results(const Item* current) {
    if (!current || current->id != "search") return false;
    for (const Item& i : items)
        if (i.scroll == 1 && i.focusable && i.id != "search") {
            focus = i.id;
            ensure_visible = dirty = true;
            return true;
        }
    return false;
}

void BoxView::Impl::adjust_or_navigate(const Item* current, int step) {
    if (!current || !current->adjust || current->layer != top_layer()) {
        navigate(step, 0);
        return;
    }
    if (!current->enabled) {
        if (!current->why.empty()) say(current->why, true);
        return;
    }
    const auto adjust = current->adjust;
    adjust(step);
    dirty = true;
}

void BoxView::Impl::tab(int step) {
    std::vector<std::string> ids = self.items();
    if (ids.empty()) return;
    const auto at = std::find(ids.begin(), ids.end(), focus);
    const int n = int(ids.size());
    const int i = at == ids.end() ? 0 : int(at - ids.begin()) + step;
    focus = ids[(i + n) % n];
    ensure_visible = dirty = true;
}

// Closes the dialog, the open list or the page, in this order; on the main view it ends the launcher.
void BoxView::Impl::back_out() {
    if (!dialogs.empty()) {
        const Dialog d = dialogs.front();
        if (d.question) answer = d.fallback;
        dialogs.pop_front();
        focus = dialogs.empty() ? d.back : "dlg:0";
        dirty = true;
    } else if (!open.empty()) {
        focus = "c:" + open;
        open.clear();
        dirty = true;
    } else if (page_view) {
        leave_page();
    } else {
        exit();
    }
}

void BoxView::Impl::turn_page(int step) {
    if (!dialogs.empty()) return;
    const std::vector<PageRef> all = pages();
    if (all.empty()) return;
    const int n = int(all.size());
    int i = step > 0 ? 0 : n - 1;
    if (page_view)
        for (int p = 0; p < n; ++p)
            if (all[p].id == page) i = (p + step + n) % n;
    go(true, all[i].id);
    focus_first();
}

void BoxView::Impl::open_search() {
    if (!dialogs.empty()) return;
    if (!page_view) {
        const std::vector<PageRef> all = pages();
        if (all.empty()) return;
        go(true, all[0].id);
    }
    focus = "search";
    self.render();
    start_edit("search");
}

// ---- BoxView ----

BoxView::BoxView(Theme theme) : impl_(std::make_unique<Impl>(*this, std::move(theme))) {
    resize(1180, 740, 1);
}

BoxView::~BoxView() {
    if (impl_->job && impl_->job->thread.joinable()) {
        impl_->job->cancel = true;
        {
            std::lock_guard<std::mutex> guard(impl_->inbox_lock);
            impl_->worker_answer = 1 << 20;  // nobody answers any more
        }
        impl_->answered.notify_all();
        impl_->job->thread.join();
    }
}

void BoxView::attach(Launcher& launcher) {
    impl_->launcher = &launcher;
    add_german(launcher.texts);
    launcher.start_watch_ms = kStartWatchMs;
    impl_->dirty = true;
}

Theme& BoxView::theme() {
    impl_->dirty = true;
    return impl_->theme;
}

void BoxView::add_custom(const std::string& id, std::shared_ptr<CustomControl> control) {
    impl_->custom[id] = std::move(control);
    impl_->dirty = true;
}

void BoxView::set_host(Host host) {
    impl_->host = std::move(host);
}

void BoxView::resize(int width, int height, float scale) {
    Impl& m = *impl_;
    m.scale = std::max(0.5f, scale);
    m.canvas.resize(width, height);
    m.width = float(width) / m.scale;
    m.height = float(height) / m.scale;
    m.dirty = true;
}

const Canvas& BoxView::render() {
    Impl& m = *impl_;
    if (!m.dirty || !m.launcher) return m.canvas;
    m.draw();
    if (m.ensure_visible) {  // scroll the focused row into view, then draw once more
        m.ensure_visible = false;
        const Item* i = m.item(m.focus);
        if (i && i->scroll != 0) {
            const std::string key = i->scroll == 2 ? std::string() : m.page;
            const float top = i->clip.y + 30 * m.scale, bottom = i->clip.bottom() - 30 * m.scale;
            float delta = 0;
            if (i->box.y < top) delta = i->box.y - top - 10 * m.scale;
            if (i->box.bottom() > bottom) delta = i->box.bottom() - bottom + 10 * m.scale;
            const float max = i->scroll == 2 ? m.list_scroll_max : m.scroll_max;
            const float next = std::max(0.0f, std::min(max, m.scrolls[key] + delta / m.scale));
            if (next != m.scrolls[key]) {
                m.scrolls[key] = next;
                m.draw();
            }
        }
    }
    if (m.hover_again) {
        m.hover_again = false;
        const std::string id = m.under(m.mouse.x, m.mouse.y);
        if (id != m.hover) m.hover = id, m.draw();
    }
    m.dirty = m.animating;
    return m.canvas;
}

bool BoxView::dirty() const {
    return impl_->dirty;
}

void BoxView::tick(double seconds) {
    Impl& m = *impl_;
    m.frame_seconds = std::min(0.1, seconds);
    m.drain_inbox();
    if (m.animating) m.dirty = true;
    if (m.note_left > 0) {
        m.note_left -= seconds;
        if (m.note_left <= 0) {
            m.note.clear();
            m.dirty = true;
        }
    }
    if (m.job) {
        m.dirty = true;  // the disc and its text
        if (m.job->done) m.finish_job();
    }
    if (m.launcher) m.launcher->tick(m.busy());
}

void BoxView::set_motion(bool on) {
    impl_->motion = on;
}

void BoxView::pointer(Pointer type, float x, float y) {
    Impl& m = *impl_;
    if (!m.launcher) return;
    // A move goes by what was drawn last: it comes up to a thousand times a second and must not draw each time.
    if (type != Pointer::Move && type != Pointer::Leave) render();
    m.mouse = {x, y};
    const std::string id = type == Pointer::Leave ? std::string() : m.under(x, y);
    const Item* hit = id.empty() ? nullptr : m.item(id);
    const Point logical{x / m.scale, y / m.scale};
    if (type != Pointer::Leave && m.keys_used) m.keys_used = false, m.dirty = true;
    if (id != m.hover) m.hover = id, m.dirty = true;

    if (type == Pointer::Move && !m.pressed.empty())
        m.drag_pressed(logical);
    else if (type == Pointer::Down)
        m.press(id, hit, logical);
    else if (type == Pointer::Up)
        m.release(id);
}

void BoxView::wheel(float x, float y, float notches) {
    Impl& m = *impl_;
    if (!m.launcher) return;
    // One turn sends many events, a touchpad a flood of them. Drawing for each kept the window from ever showing one:
    // the next frame shows them all at once.
    if (m.laid_out != m.scrolled()) render();
    const bool list = !m.open.empty();
    if (!m.dialogs.empty() || (!list && !m.page_view)) return;
    constexpr float kNotch = 90;  // about three rows
    const std::string key = list ? std::string() : m.page;
    const float max = list ? m.list_scroll_max : m.scroll_max;
    m.scrolls[key] = std::max(0.0f, std::min(max, m.scrolls[key] - notches * kNotch));
    m.mouse = {x, y};
    m.keys_used = false;
    m.hover_again = true;
    m.dirty = true;
}

void BoxView::text(const std::string& utf8) {
    Impl& m = *impl_;
    if (m.edit.empty() || !m.dialogs.empty()) return;
    std::string clean;
    for (const char c : utf8)
        if (static_cast<uint8_t>(c) >= 0x20 && c != 0x7F) clean += c;
    if (clean.empty()) return;
    std::string value = m.edited_text();
    m.caret = std::min(m.caret, value.size());
    value.insert(m.caret, clean);
    m.caret += clean.size();
    m.set_edited_text(value);
}

void BoxView::key(const KeyInput& k) {
    Impl& m = *impl_;
    if (!m.launcher) return;
    render();
    if (k.mouse) {
        const Control* c = m.capture.empty() ? nullptr : m.launcher->model.find(control_of(m.capture));
        if (!c || !c->mouse) return;  // the binding keeps waiting for a key
    } else {
        if (!m.keys_used || m.pad_used != k.pad) m.dirty = true;
        m.keys_used = true;
        m.pad_used = k.pad;
    }

    if (!m.capture.empty()) {
        m.bind_key(k);
        return;
    }
    if (!m.edit.empty() && m.dialogs.empty() && !m.edit_key(k)) return;
    m.command_key(k);
}

void BoxView::request_close() {
    Impl& m = *impl_;
    if (!m.launcher) {
        m.closing = true;
        return;
    }
    if (m.busy()) {
        m.job->cancel = true;
        m.say(m.tr("Wait until this is done."), true);
        return;
    }
    if (!m.dialogs.empty()) return;  // answer first
    m.exit();
}

bool BoxView::closing() const {
    return impl_->closing;
}

std::string BoxView::focused() const {
    return impl_->focus;
}

bool BoxView::focus(const std::string& id) {
    render();
    if (!impl_->item(id)) return false;
    impl_->focus = id;
    impl_->keys_used = impl_->ensure_visible = impl_->dirty = true;
    render();
    return true;
}

std::vector<std::string> BoxView::items() const {
    std::vector<std::string> out;
    for (const Item& i : impl_->items)
        if (i.focusable && i.layer == impl_->top_layer()) out.push_back(i.id);
    return out;
}

std::optional<Rect> BoxView::item_box(const std::string& id) const {
    const Item* i = impl_->item(id);
    if (!i) return std::nullopt;
    return i->box;
}

std::optional<Rect> BoxView::notice_box() const {
    if (impl_->notice_box.w <= 0) return std::nullopt;
    return impl_->notice_box;
}

// ---- View ----
// A job calls message, ask, show and refresh from its thread: those wait for the next tick of the window.

void BoxView::refresh() {
    Impl& m = *impl_;
    if (std::this_thread::get_id() != m.ui_thread) return;  // the job redraws every tick anyway
    m.dirty = true;
}

void BoxView::show(const std::string& page, const std::string& control) {
    Impl& m = *impl_;
    if (std::this_thread::get_id() != m.ui_thread) {
        std::lock_guard<std::mutex> guard(m.inbox_lock);
        m.inbox.push_back([this, page, control] { show(page, control); });
        return;
    }
    if (!m.launcher) return;
    m.go(!page.empty(), page);
    if (!control.empty()) {
        m.focus = "c:" + control;
        const Control* c = m.launcher->model.find(control);
        if (c && c->kind == Kind::Keys) m.focus += "#0";
        if (control == "mods") m.focus = "mod:" + std::to_string(m.selected_mod);
    } else if (!page.empty()) {
        render();
        m.focus_first();
    }
    const std::string& select = m.launcher->switches().select;
    if (!select.empty() && select.find_first_not_of("0123456789") == std::string::npos && select.size() < 6) {
        m.selected_mod = std::stoi(select);
        if (page == "mods") m.focus = "mod:" + select;
    }
    m.ensure_visible = m.dirty = true;
}

void BoxView::message(Severity severity, const std::string& text) {
    Impl& m = *impl_;
    if (std::this_thread::get_id() != m.ui_thread) {
        std::lock_guard<std::mutex> guard(m.inbox_lock);
        m.inbox.push_back([this, severity, text] { message(severity, text); });
        return;
    }
    if (severity == Severity::Error)
        m.add_dialog({m.tr("Problem"), text, {m.tr("Close")}, true, false, 0, ""});
    else
        m.say(text, severity == Severity::Warning);
}

void BoxView::offer(Severity severity, const std::string& text, const std::string& action,
                    const std::function<void()>& act) {
    Impl& m = *impl_;
    if (std::this_thread::get_id() != m.ui_thread) {
        std::lock_guard<std::mutex> guard(m.inbox_lock);
        m.inbox.push_back([this, severity, text, action, act] { offer(severity, text, action, act); });
        return;
    }
    const bool error = severity == Severity::Error;
    m.add_dialog({m.tr(error ? "Problem" : "Done"), text, {m.tr("Close"), action}, error, false, 0, "", act});
}

int BoxView::ask(const std::string& question, const std::vector<std::string>& answers, int fallback) {
    Impl& m = *impl_;
    if (std::this_thread::get_id() != m.ui_thread) {
        std::unique_lock<std::mutex> guard(m.inbox_lock);
        m.worker_answer = -1;
        m.inbox.push_back([this, question, answers, fallback] {
            const int a = ask(question, answers, fallback);
            {
                std::lock_guard<std::mutex> answer_guard(impl_->inbox_lock);
                impl_->worker_answer = a;
            }
            impl_->answered.notify_all();
        });
        m.answered.wait(guard, [&m] { return m.worker_answer >= 0; });
        return m.worker_answer > int(answers.size()) ? fallback : m.worker_answer;
    }
    if (!m.host.pump) return fallback;
    m.open.clear();
    m.end_edit();
    m.capture.clear();
    const std::string from = m.focus;
    m.dialogs.push_front({question, "", answers, false, true, fallback, from});
    m.focus = "dlg:0";
    m.answer = -1;
    m.dirty = true;
    while (m.answer < 0 && m.host.pump()) {
    }
    const int result = m.answer < 0 ? fallback : m.answer;
    if (m.answer < 0) m.dialogs.pop_front();
    m.answer = -1;
    m.focus = from;
    m.dirty = true;
    return result;
}

std::string BoxView::pick(PathKind kind, const std::string& title, const std::string& filter,
                          const std::string& start) {
    return impl_->host.pick ? impl_->host.pick(kind, title, filter, start) : std::string();
}

bool BoxView::screenshot(const std::string& file) {
    Impl& m = *impl_;
    if (!m.launcher) return false;
    const bool motion = m.motion;
    m.motion = false;
    m.dirty = true;
    const Canvas& c = render();
    m.motion = motion;
    if (write_file(file, encode_png(c.picture()))) return true;
    re::log_line("%s: could not write %s", m.launcher->info.id.c_str(), file.c_str());
    return false;
}

void BoxView::close() {
    impl_->closing = true;
}

// ---- run ----

WindowSize load_window_size(const std::string& file) {
    IniFile ini;
    WindowSize size;
    if (!ini.load(file)) return size;
    parse_size(ini.get("window", "size").value_or(""), &size.width, &size.height);
    size.maximized = ini.get("window", "maximized").value_or("") == "1";
    return size;
}

bool save_window_size(const std::string& file, const WindowSize& size) {
    IniFile ini;
    ini.load(file);
    ini.set("window", "size", std::to_string(size.width) + "x" + std::to_string(size.height));
    ini.set("window", "maximized", size.maximized ? "1" : "0");
    return ini.save(file);
}

int run(Launcher& launcher, BoxView& view, std::vector<std::string> args) {
    WindowSize size;
    float scale = 0;
    for (size_t i = 0; i + 1 < args.size();) {
        if (args[i] == "-size" && parse_size(args[i + 1], &size.width, &size.height)) {
            args.erase(args.begin() + i, args.begin() + i + 2);
        } else if (args[i] == "-scale") {
            scale = std::strtof(args[i + 1].c_str(), nullptr);
            args.erase(args.begin() + i, args.begin() + i + 2);
        } else {
            ++i;
        }
    }
    view.attach(launcher);
    launcher.start(executable_dir(), args);
    if (scale <= 0) scale = 1;
    const bool remember = !launcher.background() && size.width == 0;
    const std::string file = join_path(user_dir(launcher.info.id), "launcher-window.ini");
    if (remember) size = load_window_size(file);
    const int w = size.width > 0 ? std::max(int(kMinWidth), size.width) : 1180;
    const int h = size.height > 0 ? std::max(int(kMinHeight), size.height) : 740;
    view.resize(int(w * scale + 0.5f), int(h * scale + 0.5f), scale);
    if (launcher.background()) view.set_motion(false);
    if (const std::optional<int> code = launcher.run_switches()) return *code;
    const WindowSize before = size;
    const int code = run_window(launcher, view, size);
    const bool resized =
        size.width != before.width || size.height != before.height || size.maximized != before.maximized;
    if (remember && resized && !save_window_size(file, size))
        re::log_line("%s: could not write %s", launcher.info.id.c_str(), file.c_str());
    return code;
}

int run(Launcher& launcher, BoxView& view, int argc, char** argv) {
    return run(launcher, view, process_arguments(argc, argv));
}

}  // namespace re::launcher::ui
