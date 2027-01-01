// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The design language of the launcher (title picture and spine): layout and every control with its states. All numbers
// are units of the design (pixels at 96 dpi), the canvas transform scales them. A render pass draws and collects the
// items that react.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

#include "box_impl.h"
#include "re/launcher/command.h"

namespace re::launcher::ui {
namespace {

constexpr float kPi = 3.14159265358979f;

TextStyle style(Face face, float size, float spacing = 0) {
    return {face, size, spacing};
}

float lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

Contour star(float cx, float cy, float diameter) {
    Contour c;
    for (int i = 0; i < 36; ++i) {
        const float a = float(i) * kPi / 18, r = diameter * (i % 2 ? 0.43f : 0.5f);
        c.push_back({cx + r * std::sin(a), cy - r * std::cos(a)});
    }
    return c;
}

std::string number_text(double v) {
    std::string s = std::to_string(std::round(v * 100) / 100);
    s.erase(s.find_last_not_of('0') + 1);
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

double number_value(const std::string& s, double fallback) {
    std::string t = s;
    std::replace(t.begin(), t.end(), ',', '.');
    char* end = nullptr;
    const double v = std::strtod(t.c_str(), &end);
    return end == t.c_str() ? fallback : v;
}

double snap(const Control& c, double v) {
    const double by = c.step > 0 ? c.step : 1;
    v = c.min + std::round((v - c.min) / by) * by;
    if (c.whole) v = std::round(v);
    return std::max(c.min, std::min(c.max, v));
}

std::string letters_and_digits(const std::string& s) {
    std::string out;
    for (const char ch : lower(s))
        if (std::isalnum(static_cast<unsigned char>(ch))) out += ch;
    return out;
}

// Version, author, folder, engine and script of a mod, as one line.
std::string mod_meta(const Mod& mod) {
    std::string meta = mod.info.version;
    const std::string lua = mod.info.api.empty() ? "Lua" : "Lua " + mod.info.api;
    // The folder only if it says more than the name does ("brighter-lamps" for "Brighter Lamps" does not).
    const bool folder_says_more = letters_and_digits(mod.folder) != letters_and_digits(mod.info.name);
    for (const std::string& more : {mod.info.author, folder_says_more ? mod.folder : std::string(),
                                    mod.info.min_engine.empty() ? std::string() : "engine " + mod.info.min_engine + "+",
                                    mod.info.script.empty() ? std::string() : lua})
        if (!more.empty()) meta += (meta.empty() ? "" : " - ") + more;
    return meta;
}

// The index of the choice that holds the value (the last one if several do), -1 if none does.
int chosen_index(const Control& control) {
    int at = -1;
    for (size_t n = 0; n < control.choices.size(); ++n)
        if (control.choices[n].value == control.value) at = int(n);
    return at;
}

// The caret position in value nearest to x, which counts from the start of the text.
size_t caret_at(Canvas& canvas, const std::string& value, float x, const TextStyle& face) {
    size_t best = 0;
    float distance = 1e9f;
    for (size_t at = 0;;) {
        const float d = std::fabs(x - canvas.text_width(value.substr(0, at), face));
        if (d < distance) distance = d, best = at;
        if (at >= value.size()) break;
        next_utf8(value, &at);
    }
    return best;
}

struct State {
    bool hover = false, focus = false, press = false;
};

struct Group {
    std::string name;
    std::vector<const Control*> rows;
};

// One render pass.
struct Pass {
    BoxView::Impl& m;
    Canvas& c;
    Launcher& l;
    const Theme& t;
    bool compact;
    int layer = 0, scroll = 0;

    Rect anchor{};  // the choice whose list is open
    // Where a message goes: a free part of the foot, or with its lower edge at notice_above.h.
    Rect notice_row{}, notice_above{};
    std::map<std::string, std::string> key_errors{};

    float body() const { return compact ? 13.5f : 15; }
    std::string label(const Control& control) const { return l.texts(control.label); }

    // ---- items ----
    Item& add(const std::string& id, const Rect& r, std::function<void()> act = {}) {
        Item i;
        i.id = id;
        i.box = c.device(r);
        i.clip = c.clip_bounds();
        i.layer = layer;
        i.scroll = scroll;
        i.act = std::move(act);
        m.items.push_back(std::move(i));
        return m.items.back();
    }

    State state(const std::string& id) const {
        State s;
        const bool live = layer == m.top_layer();
        s.hover = live && m.hover == id;
        s.press = s.hover && m.pressed == id;
        s.focus = live && m.keys_used && m.focus == id;
        return s;
    }

    void ring(const Rect& r, bool on_table = false) { c.frame(r.grown(5), 3, on_table ? m.table_focus() : kBlue); }

    void text(float x, float y, const std::string& s, const TextStyle& st, Color color) { c.text(x, y, s, st, color); }

    void centred(const Rect& r, const std::string& s, const TextStyle& st, Color color) {
        c.text(r.x + (r.w - c.text_width(s, st)) / 2, r.y + (r.h - Canvas::line_height(st)) / 2, s, st, color);
    }

    float paragraph(float x, float y, float w, const std::string& s, const TextStyle& st, Color color, bool paint,
                    float line = 0) {
        if (line <= 0) line = Canvas::line_height(st);
        const std::vector<std::string> lines = c.wrap(s, st, w);
        if (paint)
            for (size_t i = 0; i < lines.size(); ++i)
                c.text_at(x, y + line * float(i) + line * 0.5f + st.size * 0.35f, lines[i], st, color);
        return line * float(lines.size());
    }

    // ---- buttons ----
    float button_width(const std::string& s) { return c.text_width(s, style(Face::Bold, body())) + 32; }
    float button_height() const { return compact ? 30.0f : 33.0f; }

    // Ink with white text; on a dark table white with ink text.
    Item& button(const std::string& id, float x, float y, const std::string& s, bool enabled, bool on_table,
                 std::function<void()> act) {
        const Rect r{x, y, button_width(s), button_height()};
        const State st = state(id);
        const bool light = on_table && m.dark_table();
        Color back = light ? kPaper : kInk, front = light ? kInk : kPaper;
        float drop = 0;
        if (!enabled) {
            back = rgb(0xD3D3D6), front = rgb(0x55565C);
        } else if (st.press) {
            back = rgb(0x000000), front = kPaper, drop = 3;
        } else if (st.hover) {
            back = on_table ? t.hot : kRed, front = on_table ? t.dark : kPaper;
        }
        c.rect(r.moved(0, drop), back);
        centred(r.moved(0, drop), s, style(Face::Bold, body()), front);
        if (st.focus) ring(r, on_table);
        Item& i = add(id, r, std::move(act));
        i.enabled = enabled;
        return i;
    }

    void tick(const Rect& box, float grow, Color color) {
        const float x = box.x + 1, y = box.y - 9, s = 26;
        const float ox = x + s * 0.2f, oy = y + s * 0.8f;
        const auto at = [&](float px, float py) {
            return Point{ox + (x + s * px - ox) * grow, oy + (y + s * py - oy) * grow};
        };
        c.polygon({at(0, .52f), at(.16f, .44f), at(.34f, .68f), at(.86f, 0), at(1, .08f), at(.36f, 1)}, color);
    }

    void check_box(const Rect& r, bool on, const State& st, bool enabled, float grow) {
        Color fill = kPaper;
        if (enabled && st.press)
            fill = kInk;
        else if (enabled && st.hover)
            fill = t.hot;
        c.rect(r, fill);
        c.frame(r, 2.5f, enabled ? kInk : kOff);
        if (on && grow > 0) tick(r, grow, enabled ? kRed : kOff);
    }

    void disc(float cx, float cy, float fraction) {
        const float k = 58.0f / 64;
        c.fill(arc_contour(cx, cy, 30 * k, 14 * k, 0, 360), 0x22000000u);
        if (fraction > 0) c.fill(arc_contour(cx, cy, 30 * k, 14 * k, 0, 360 * std::min(1.0f, fraction)), t.main);
        c.fill(arc_contour(cx, cy, 6 * k, 4 * k, 0, 360), t.dark);
    }

    // ---- controls ----

    // A light grey field with a dotted line; typing edits the control, the search field or the own value of a list.
    void field(const std::string& id, const Rect& r, const std::string& value, const std::string& placeholder,
               bool enabled, bool error, bool right, bool keep_end, const std::string& why) {
        const State st = state(id);
        const bool editing = m.edit == id;
        const Color color = enabled ? kInk : kOff;
        if (enabled) c.rect(r, st.hover || st.press || editing ? mix(kPaper, t.hot, 0.45f) : 0x0A000000u);
        if (error)
            c.rect({r.x, r.bottom() - 3, r.w, 3}, kRed);
        else
            for (float x = r.x; x < r.right() - 0.5f; x += 5)
                c.rect({x, r.bottom() - 2.5f, std::min(2.5f, r.right() - x), 2.5f}, color);
        const TextStyle semi = style(Face::SemiBold, body());
        const float inner = r.w - 10, width = c.text_width(value, semi);
        float x = r.x + 5;
        c.save();
        c.clip(r);
        if (editing) {
            m.caret = std::min(m.caret, value.size());
            const float before = c.text_width(value.substr(0, m.caret), semi);
            if (right && width <= inner) x += inner - width;
            x -= std::max(0.0f, before - inner + 2);
            text(x, r.y + 2, value, semi, color);
            c.rect({x + before, r.y + 4, 2, r.h - 9}, kRed);
        } else if (value.empty()) {
            const TextStyle plain = style(Face::Regular, body());
            const std::string s = c.fit(placeholder, plain, inner);
            text(right ? r.right() - 5 - c.text_width(s, plain) : x, r.y + 2, s, plain, kOff);
        } else {
            const std::string s = c.fit(value, semi, inner, keep_end);
            if (right) x = r.right() - 5 - c.text_width(s, semi);
            text(x, r.y + 2, s, semi, color);
        }
        c.restore();
        if (st.focus) ring(r);
        const float origin = x;
        BoxView::Impl* im = &m;
        Item& i = add(id, r, [im, id, origin, semi] {
            im->start_edit(id);
            if (im->keys_used) return;  // the caret at the end
            im->caret = caret_at(im->canvas, im->edited_text(), im->mouse.x / im->scale - origin, semi);
        });
        i.enabled = enabled;
        i.why = why;
        i.typing = true;
    }

    void check(const Control& control, const std::string& id, const Rect& r, bool enabled, const std::string& why,
               float line) {
        const State st = state(id);
        const Rect box{r.x, r.y + 2, 22, 22};
        check_box(box, control.checked(), st, enabled, m.anim("tick:" + control.id, control.checked() ? 1.0f : 0.0f));
        paragraph(r.x + 33, r.y + (26 - line) / 2, r.w - 33, label(control), style(Face::Regular, body()),
                  enabled ? kInk : kOff, true, line);
        if (st.focus) ring(r);
        BoxView::Impl* im = &m;
        const std::string cid = control.id;
        Item& i = add(id, r, [im, cid] {
            const Control* now = im->launcher->model.find(cid);
            if (now) im->set_value(cid, now->checked() ? now->off : now->on);
        });
        i.adjust = [im, cid](int step) {
            const Control* now = im->launcher->model.find(cid);
            if (now) im->set_value(cid, step > 0 ? now->on : now->off);
        };
        i.enabled = enabled;
        i.why = why;
    }

    void choice(const Control& control, const std::string& id, const Rect& r, bool enabled, const std::string& why) {
        const State st = state(id);
        std::string shown = control.value;
        for (const Choice& o : control.choices)
            if (o.value == control.value) shown = l.texts(o.label);
        Color fill = 0, color = enabled ? kInk : kOff;
        if (enabled && (st.press || m.open == control.id))
            fill = kInk, color = kPaper;
        else if (enabled && st.hover)
            fill = t.hot, color = t.dark;
        if (fill) c.rect(r, fill);
        const TextStyle face = style(enabled ? Face::Bold : Face::SemiBold, body());
        shown = c.fit(shown, face, r.w - 35);
        text(r.right() - 28 - c.text_width(shown, face), r.y + 2, shown, face, color);
        c.polygon({{r.right() - 18, r.cy() - 3}, {r.right() - 7, r.cy() - 3}, {r.right() - 12.5f, r.cy() + 4}}, color);
        if (st.focus) ring(r);
        if (m.open == control.id) anchor = c.device(r);
        BoxView::Impl* im = &m;
        const std::string cid = control.id;
        Item& i = add(id, r, [im, cid] {
            im->end_edit();
            if (im->busy()) return im->say(im->tr("Wait until this is done."), true);
            im->open = cid;
            im->own.clear();
            im->scrolls[std::string()] = 0;
            const Control* now = im->launcher->model.find(cid);
            im->focus = "opt:" + std::to_string(std::max(0, now ? chosen_index(*now) : 0));
            im->ensure_visible = true;
        });
        i.adjust = [im, cid](int step) {
            const Control* now = im->launcher->model.find(cid);
            if (!now || now->choices.empty()) return;
            int at = std::max(0, chosen_index(*now));
            at = std::max(0, std::min(int(now->choices.size()) - 1, at + step));
            im->set_value(cid, now->choices[at].value);
        };
        i.enabled = enabled;
        i.why = why;
    }

    void slider(const Control& control, const std::string& id, const Rect& r, bool enabled, const std::string& why) {
        const State st = state(id);
        const Color color = enabled ? kInk : kOff;
        const TextStyle bold = style(Face::Bold, body());
        const float out = std::max(48.0f, c.text_width(number_text(control.max), bold) + 4);
        const Rect track{r.x, r.y, r.w - out - 10, r.h};
        c.rect({track.x, track.y + 14, track.w, 2.5f}, color);
        for (int i = 0; i <= 10; ++i)
            c.rect({track.x + (track.w - 2) * float(i) / 10, track.y + 14, 2, i % 5 ? 7.0f : 11.0f}, color);
        const double value = number_value(control.value, control.min);
        const float p = control.max > control.min
                            ? float(std::max(0.0, std::min(1.0, (value - control.min) / (control.max - control.min))))
                            : 0;
        const float kx = track.x + p * track.w;
        const float half = st.hover && enabled ? 10.5f : 7.5f, top = track.y + (st.press && enabled ? 5.0f : 1.0f);
        c.polygon({{kx - half, top}, {kx + half, top}, {kx + half, top + 14}, {kx, top + 24}, {kx - half, top + 14}},
                  !enabled   ? kOff
                  : st.press ? kInk
                             : kRed);
        const std::string shown = number_text(value);
        text(r.right() - c.text_width(shown, bold), r.y + 5, shown, bold, color);
        if (st.focus) ring(track);
        BoxView::Impl* im = &m;
        const std::string cid = control.id;
        const float left = c.device(track).x / m.scale, span = c.device(track).w / m.scale;
        Item& i = add(id, track);
        i.drag = [im, cid, left, span](Point at) {
            const Control* now = im->launcher->model.find(cid);
            if (!now || span <= 0) return;
            const double part = std::max(0.0f, std::min(1.0f, (at.x - left) / span));
            im->set_value(cid, number_text(snap(*now, now->min + part * (now->max - now->min))));
        };
        i.adjust = [im, cid](int step) {
            const Control* now = im->launcher->model.find(cid);
            if (!now) return;
            const double by = std::max(now->step > 0 ? now->step : 1.0, (now->max - now->min) / 20);
            im->set_value(cid, number_text(snap(*now, number_value(now->value, now->min) + step * by)));
        };
        i.enabled = enabled;
        i.why = why;
    }

    void keys(const Control& control, const std::string& id, const Rect& r, bool enabled, const std::string& why) {
        const std::vector<std::string> bound = key_list(control.value, control.separator);
        const size_t count = control.max_keys ? control.max_keys : std::max<size_t>(2, bound.size());
        float x = r.right();
        for (size_t n = count; n-- > 0;) {
            const std::string slot = id + "#" + std::to_string(n);
            const std::string* key = n < bound.size() ? &bound[n] : nullptr;
            if (key && enabled) {
                constexpr float width = 21;
                const Rect clear{x - width, r.y, width, 27};
                const std::string clear_id = "clear:" + slot;
                const State st = state(clear_id);
                c.round_rect(clear, 4, st.hover ? t.hot : rgb(0xE8E8EC));
                const Point center{clear.cx(), clear.cy()};
                c.line({center.x - 3, center.y - 3}, {center.x + 3, center.y + 3}, 1.8f, kInk);
                c.line({center.x - 3, center.y + 3}, {center.x + 3, center.y - 3}, 1.8f, kInk);
                BoxView::Impl* im = &m;
                add(clear_id, clear, [im, slot] { im->clear_key(slot); }).focusable = false;
                x -= width + 3;
            }
            x -= key_slot(slot, key, {x, r.y}, enabled, why);
            x -= 8;
        }
    }

    // One key cap that ends at corner (top right), bound is null for a free slot. Returns its width.
    float key_slot(const std::string& slot, const std::string* bound, Point corner, bool enabled,
                   const std::string& why) {
        const State st = state(slot);
        const bool capturing = m.capture == slot, empty = !bound && !capturing;
        const std::string s = capturing ? m.tr("Press a key") : empty ? m.tr("none") : *bound;
        const TextStyle face = style(empty ? Face::Regular : Face::Bold, body());
        const float w = std::max(48.0f, c.text_width(s, face) + 22);
        Rect cap{corner.x - w, corner.y, w, 27};
        Color fill = kPaper, color = enabled ? kInk : kOff;
        if (capturing)
            fill = kRed, color = kPaper;
        else if (enabled && st.hover)
            fill = t.hot, color = t.dark;
        float bottom = empty ? 2.0f : 5.0f;
        if (enabled && st.press && !empty) bottom = 2, cap = {cap.x, cap.y + 3, cap.w, cap.h - 3};
        const Color edge = capturing ? kRed : enabled ? kInk : kOff;
        c.round_rect(cap, 5, edge);
        c.round_rect({cap.x + 2, cap.y + 2, cap.w - 4, cap.h - 2 - bottom}, 3, fill);
        if (empty)  // a dashed frame: gaps cut into it
            for (float gx = cap.x + 9; gx < cap.right() - 8; gx += 10) {
                c.rect({gx, cap.y, 4, 2}, kPaper);
                c.rect({gx, cap.bottom() - 2, 4, 2}, kPaper);
            }
        centred({cap.x, cap.y, cap.w, cap.h - bottom + 2}, s, face, empty && !capturing ? rgb(0x5D5E65) : color);
        if (st.focus) ring(cap);
        BoxView::Impl* im = &m;
        Item& i = add(slot, cap, [im, slot] {
            if (im->busy()) return im->say(im->tr("Wait until this is done."), true);
            im->end_edit();
            im->capture = slot;
        });
        i.enabled = enabled;
        i.why = why;
        return w;
    }

    // ---- rows ----

    std::string error_of(const Control& control) const {
        if (control.id == "game_dir" && !l.folder_state().ok) return l.folder_state().text;
        const auto key = key_errors.find(control.id);
        const std::string problem = l.model.problem(control, [this](const std::string& s) { return l.texts(s); });
        return !problem.empty() ? problem : key != key_errors.end() ? key->second : std::string();
    }

    Painter painter() { return {c, t, compact}; }

    float control_height(const Control& control, float w, float line) {
        const auto custom = m.custom.find(control.id);
        if (custom != m.custom.end()) {
            Painter p = painter();
            return custom->second->height(p, w);
        }
        switch (control.kind) {
            case Kind::Check:
                return std::max(26.0f,
                                line * float(c.wrap(label(control), style(Face::Regular, body()), w - 33).size()));
            case Kind::Choice:
            case Kind::Text:
            case Kind::Number:
            case Kind::Path:
            case Kind::List:
                return 26;
            case Kind::Slider:
                return 30;
            case Kind::Keys:
                return 27;
            case Kind::Button:
                return m.job && m.job->control == control.id ? 58.0f : button_height();
            case Kind::Progress:
                return 58;
            case Kind::Message:
                return paragraph(0, 0, w, l.texts(control.value), style(Face::SemiBold, body()), kInk, false);
        }
        return 26;
    }

    void widget(const Control& control, const Rect& r, bool enabled, const std::string& why, bool error, float line) {
        const std::string id = "c:" + control.id;
        const auto custom = m.custom.find(control.id);
        if (custom != m.custom.end()) return own_control(control, custom->second, id, r, enabled, why);
        switch (control.kind) {
            case Kind::Check:
                check(control, id, r, enabled, why, line);
                break;
            case Kind::Choice:
                choice(control, id, r, enabled, why);
                break;
            case Kind::Slider:
                slider(control, id, r, enabled, why);
                break;
            case Kind::Text:
                field(id, r, control.value, m.tr("Empty"), enabled, error, false, false, why);
                break;
            case Kind::Number:
                number_field(control, id, r, enabled, error, why);
                break;
            case Kind::Path:
                path_field(control, id, r, enabled, error, why);
                break;
            case Kind::Keys:
                keys(control, id, r, enabled, why);
                break;
            case Kind::List:  // a plain list of choices, one of them selected
                choice(control, id, r, enabled, why);
                break;
            case Kind::Button:
                action_button(control, id, r, enabled, why);
                break;
            case Kind::Progress: {
                const float fraction = float(number_value(control.value, 0));
                disc(r.x + 29, r.y + 29, fraction);
                text(r.x + 74, r.y + 19, number_text(std::round(fraction * 100)) + " %", style(Face::SemiBold, body()),
                     kInk);
                break;
            }
            case Kind::Message:
                paragraph(r.x, r.y, r.w, l.texts(control.value), style(Face::SemiBold, body()), kInk, true);
                break;
        }
    }

    // A field for a number; the arrow keys step it within its range.
    void number_field(const Control& control, const std::string& id, const Rect& r, bool enabled, bool error,
                      const std::string& why) {
        field(id, r, control.value, m.tr("Empty"), enabled, error, true, false, why);
        BoxView::Impl* im = &m;
        const std::string cid = control.id;
        m.items.back().adjust = [im, cid](int step) {
            const Control* now = im->launcher->model.find(cid);
            if (!now) return;
            const double by = now->step > 0 ? now->step : 1;
            double v = number_value(now->value, now->min) + step * by;
            if (now->max > now->min) v = std::max(now->min, std::min(now->max, v));
            im->set_value(cid, number_text(v));
        };
    }

    void path_field(const Control& control, const std::string& id, const Rect& r, bool enabled, bool error,
                    const std::string& why) {
        const std::string browse = m.tr("Browse");
        const float bw = button_width(browse);
        field(id, {r.x, r.y, r.w - bw - 10, r.h}, control.value, m.tr("Empty"), enabled, error, false, true, why);
        BoxView::Impl* im = &m;
        const std::string cid = control.id;
        button("browse:" + cid, r.right() - bw, r.y - (button_height() - r.h) / 2, browse, enabled, false, [im, cid] {
            im->browse(cid);
        }).why = why;
    }

    // A button that starts a job; while the job runs it stops it and shows the progress beside it.
    void action_button(const Control& control, const std::string& id, const Rect& r, bool enabled,
                       const std::string& why) {
        const bool running = m.job && m.job->control == control.id;
        BoxView::Impl* im = &m;
        const std::string cid = control.id;
        const std::string s = running ? m.tr("Stop") : label(control);
        button(id, r.x, r.y + (r.h - button_height()) / 2, s, enabled, false, [im, cid] {
            im->press_button(cid);
        }).why = why;
        if (running) job_progress(r.x + button_width(s) + 16, r.y, r.right());
    }

    void own_control(const Control& control, const std::shared_ptr<CustomControl>& own, const std::string& id,
                     const Rect& r, bool enabled, const std::string& why) {
        const State st = state(id);
        Painter p = painter();
        own->draw(p, r, control, {st.hover, st.focus, st.press, !enabled});
        if (st.focus) ring(r);
        BoxView::Impl* im = &m;
        const std::string cid = control.id;
        const Rect area = r, device = c.device(r);
        const auto apply = [im, cid](const std::optional<std::string>& value) {
            if (value) im->set_value(cid, *value);
        };
        Item& i = add(id, r, [im, cid, own, area, device, apply] {
            const Control* now = im->launcher->model.find(cid);
            if (!now) return;
            if (im->keys_used) return apply(own->key(*now, Key::Enter));
            const Point at{area.x + im->mouse.x / im->scale - device.x / im->scale,
                           area.y + im->mouse.y / im->scale - device.y / im->scale};
            apply(own->click(*now, at, area));
        });
        i.adjust = [im, cid, own, apply](int step) {
            const Control* now = im->launcher->model.find(cid);
            if (now) apply(own->key(*now, step < 0 ? Key::Left : Key::Right));
        };
        i.enabled = enabled;
        i.why = why;
    }

    void job_progress(float x, float y, float right) {
        std::string s;
        float fraction = 0;
        {
            std::lock_guard<std::mutex> guard(m.job->lock);
            s = m.job->text;
            fraction = float(m.job->fraction);
        }
        disc(x + 29, y + 29, fraction);
        const std::string percent = number_text(std::round(fraction * 100)) + " %";
        const TextStyle semi = style(Face::SemiBold, body());
        s = s.empty() ? percent : s + ", " + percent;
        text(x + 74, y + 19, c.fit(s, semi, right - x - 74), semi, kInk);
    }

    // The control without a label beside it. A path takes the whole row: beside its label and the Browse button
    // next to nothing of it would be left.
    bool whole_row(const Control& control) const {
        return control.kind == Kind::Check || control.kind == Kind::Button || control.kind == Kind::Message ||
               control.kind == Kind::Progress || control.kind == Kind::Path || m.custom.count(control.id) > 0;
    }

    // An error below a row, on a red slip turned a little, as wide as its longest line.
    void error_note(const Rect& area, const std::string& note, const std::vector<std::string>& lines,
                    const TextStyle& face) {
        float widest = 0;
        for (const std::string& s : lines) widest = std::max(widest, c.text_width(s, face));
        const Rect back{area.x, area.y, widest + 18, area.h};
        c.save();
        c.transform(Matrix::around(back.cx(), back.cy(), Matrix::rotate(-0.6f)));
        c.rect(back, kRed);
        paragraph(back.x + 9, back.y + 3, area.w - 18, note, face, kPaper, true, 17);
        c.restore();
    }

    // A label, the control and the line below it. Returns the height; paint false only measures.
    float row(const Control& control, float x, float y, float w, bool paint) {
        const float pad = compact ? 4.0f : 6.0f, line = body() * 1.35f;
        const std::string why = l.model.disabled_reason(control);
        const bool enabled = why.empty() && !control.read_only && !m.busy_blocks(control.id);
        const std::string error = why.empty() ? error_of(control) : std::string();
        const bool full = whole_row(control);
        const float split = control.kind == Kind::Slider ? 0.7f / 2.2f : 1 / 2.15f;
        const float label_w = full ? w : (w - 12) * split, field_x = full ? x : x + label_w + 12,
                    field_w = full ? w : w - label_w - 12;

        float label_h = 0;
        const std::string name = label(control);
        const TextStyle plain = style(Face::Regular, body());
        const bool titled = !name.empty() && control.kind != Kind::Check && control.kind != Kind::Button;
        if (titled) label_h = paragraph(0, 0, label_w, name, plain, kInk, false, line);
        const float ch = control_height(control, field_w, line);
        const float above = full && titled ? label_h : 0;
        const float main_h = full ? above + ch : std::max(label_h, ch);
        if (paint) {
            const float top = y + pad;
            if (titled)
                paragraph(x, top + (full ? 0 : (main_h - label_h) / 2), label_w, name, plain, why.empty() ? kInk : kOff,
                          true, line);
            const Rect field_box{field_x, top + (full ? above : (main_h - ch) / 2), field_w, ch};
            widget(control, field_box, enabled, why, !error.empty(), line);
        }

        float height = pad + main_h;
        if (control.kind == Kind::Keys && m.capture.rfind("c:" + control.id + "#", 0) == 0) {
            const std::string hint = m.tr("Press a bound key to remove it. Esc cancels.");
            height += paragraph(x, y + height + 2, w, hint, style(Face::Regular, 13), kInk, paint, 17) + 2;
        }
        const std::string note = !why.empty() ? why : !error.empty() ? error : l.texts(control.help);
        if (!note.empty()) {
            const float indent = control.kind == Kind::Check ? 33.0f : 0;
            const bool bad = !error.empty();
            const TextStyle face = style(bad ? Face::Bold : Face::Regular, 13);
            const std::vector<std::string> lines = c.wrap(note, face, w - indent - (bad ? 18 : 0));
            const float note_h = 17 * float(lines.size()) + (bad ? 10 : 2);
            if (paint && bad) {
                error_note({x + indent, y + height + 4, w - indent, note_h - 4}, note, lines, face);
            } else if (paint) {
                paragraph(x + indent, y + height + 2, w - indent, note, face, kGrey, true, 17);
            }
            height += note_h;
        }
        height += pad + 1.5f;
        if (paint) c.rect({x, y + height - 1.5f, w, 1.5f}, 0x22000000u);
        return height;
    }

    float group_head(const std::string& name, float x, float y, float w, bool paint) {
        if (name.empty()) return 0;
        const TextStyle head = style(Face::Black, 18);
        if (paint) {
            text(x, y, c.fit(name, head, w), head, kInk);
            c.rect({x, y + 27, w, 4}, kInk);
        }
        return 34;
    }

    // ---- the box ----

    void play_star(float cx, float cy, float d, float text_size, float rim) {
        const bool enabled = m.blocker().empty();
        const State st = state("play");
        const float lift = m.anim("play", enabled && st.hover && !st.press ? 1.0f : 0.0f);
        const float scale = enabled && st.press ? 0.95f : 1 + 0.05f * lift;
        c.save();
        c.transform(Matrix::around(cx, cy, Matrix::scale(scale, scale) * Matrix::rotate(3 * lift)));
        if (st.focus)
            c.fill(star(cx, cy, (d + rim) * 1.07f), m.table_focus());
        else
            c.fill(star(cx, cy, d + rim), kPaper);
        c.fill(star(cx, cy, d), enabled ? t.play : rgb(0x8B8B8B));
        const TextStyle face = style(Face::Black, text_size, -0.03f);
        const std::string s = m.tr("Play");
        const float fit = std::min(1.0f, d * 0.72f / std::max(1.0f, c.text_width(s, face)));
        const TextStyle fitted = style(Face::Black, text_size * fit, -0.03f);
        c.transform(Matrix::around(cx, cy, Matrix::rotate(-9)));
        c.text_at(cx - c.text_width(s, fitted) / 2, cy + fitted.size * 0.35f, s, fitted,
                  enabled ? t.on_play : rgb(0x3A3A3A));
        c.restore();
        BoxView::Impl* im = &m;
        add("play", {cx - d / 2, cy - d / 2, d, d}, [im] { im->play(); });  // says why when it cannot
    }

    const Picture& title_picture() {
        if (m.picture_folder != l.folder()) {
            m.picture_folder = l.folder();
            m.picture = l.title_picture();
        }
        return m.picture.empty() ? t.title : m.picture;
    }

    // The title picture very small, so that drawn large it is soft: the ground of the spine.
    const Picture& soft_picture() {
        const Picture& from = title_picture();
        if (m.soft_of == from.argb.data() || from.empty()) return m.soft;
        m.soft_of = from.argb.data();
        constexpr int kWide = 12;
        const int tall = std::max(1, std::min(from.height, kWide * from.height / from.width));
        m.soft = {kWide, tall, std::vector<uint32_t>(static_cast<size_t>(kWide) * tall)};
        for (int y = 0; y < tall; ++y)
            for (int x = 0; x < kWide; ++x) {
                const int x0 = x * from.width / kWide, x1 = std::max(x0 + 1, (x + 1) * from.width / kWide);
                const int y0 = y * from.height / tall, y1 = std::max(y0 + 1, (y + 1) * from.height / tall);
                uint64_t sum[3] = {}, count = 0;
                for (int sy = y0; sy < y1; ++sy)
                    for (int sx = x0; sx < x1; ++sx, ++count)
                        for (int k = 0; k < 3; ++k)
                            sum[k] += from.argb[static_cast<size_t>(sy) * from.width + sx] >> (8 * k) & 255;
                uint32_t mean = 0xFF000000u;
                for (int k = 0; k < 3; ++k) mean |= static_cast<uint32_t>(sum[k] / count) << (8 * k);
                m.soft.argb[static_cast<size_t>(y) * kWide + x] = mean;
            }
        return m.soft;
    }

    void re_badge(const Rect& r, float size) {
        const TextStyle mark = style(Face::NarrowExtraBold, size);
        c.round_rect(r, 5, rgb(0xC41E24));
        centred(r.moved(0, -1), "re", mark, kPaper);
    }

    std::string game_name() const { return t.name.empty() ? l.info.title : t.name; }

    // The name of the game in type, as large as w allows.
    void set_name(float x, float y, float w, float size) {
        TextStyle face = style(Face::Black, size, -0.03f);
        face.size = std::min(face.size, face.size * w / std::max(1.0f, c.text_width(game_name(), face)));
        c.text(x + 3, y + 3, game_name(), face, t.dark);
        c.text(x, y, game_name(), face, t.hot);
    }

    // The main view: the title picture without a frame, from edge to edge of the window.
    void title_side(const Rect& r) {
        const Picture& title = title_picture();
        c.save();
        c.clip(r);
        if (title.empty())
            c.rect(r, t.main);
        else
            c.cover(title, r, t.title_focus_x, t.title_focus_y);
        const float lx = r.x + r.w * 0.04f, ly = r.y + r.h * 0.04f, lw = r.w * 0.92f;
        if (t.lettering.empty()) {
            set_name(lx, ly, lw, compact ? 52.0f : 88.0f);
        } else {
            // Wide lettering fills the width, a stacked one stops at a third of the height.
            const float ratio = float(t.lettering.height) / float(t.lettering.width);
            const float w = std::min(lw, r.h * 0.33f / ratio);
            c.image(t.lettering, {r.cx() - w / 2, ly, w, w * ratio});
        }
        // The lines of the foot stay readable on any picture.
        constexpr int kSteps = 12;
        const float shade = compact ? 48.0f : 90.0f;
        for (int i = 0; i < kSteps; ++i)
            c.rect({r.x, r.bottom() - shade * float(kSteps - i) / kSteps, r.w, shade / kSteps + 0.5f},
                   with_alpha(0, 150 * (i + 1) / kSteps));
        const Rect badge = compact ? Rect{r.x + 12, r.bottom() - 34, 28, 22} : Rect{r.x + 22, r.bottom() - 48, 36, 28};
        re_badge(badge, compact ? 14.0f : 19.0f);
        const TextStyle ver = style(Face::NarrowBold, compact ? 12.0f : 15.0f);
        const std::string version = t.version.empty() ? "Launcher " + l.info.version : t.version;
        text(badge.right() + 11, badge.cy() - Canvas::line_height(ver) / 2,
             c.fit(version, ver, r.w - badge.w - (compact ? 150.0f : 270.0f)), ver, kPaper);
        c.restore();
    }

    // The page view: the spine of the game's case. A click on it goes back.
    void spine(const Rect& r) {
        c.rect(r.moved(10, 14), 0x55000000u);
        c.rect(r, rgb(0x0C0D0F));
        const Rect paper{r.x + 5, r.y, r.w - 10, r.h};
        const Picture& ground = soft_picture();
        if (title_picture().empty())
            c.rect(paper, t.dark);
        else
            c.cover(ground, paper, t.title_focus_x, t.title_focus_y);
        const State st = state("spine");
        c.rect(paper, with_alpha(0, st.hover ? 70 : 110));

        // The name reads from the top down, in the part above the badge.
        const float foot = 56, long_side = r.h - foot - 28, across = paper.w - 8;
        c.save();
        c.clip(paper);
        c.transform(Matrix::translate(r.cx(), r.y + 28 + long_side / 2) * Matrix::rotate(90));
        const Picture& name = t.spine.empty() ? t.lettering : t.spine;
        if (!name.empty()) {
            const float k = std::min(across / float(name.height), long_side / float(name.width));
            const float w = float(name.width) * k, h = float(name.height) * k;
            c.image(name, {-w / 2, -h / 2, w, h});
        } else {
            TextStyle face = style(Face::NarrowExtraBold, 40, 0.01f);
            const float wide = c.text_width(game_name(), face);
            face.size = std::min(face.size, face.size * long_side / std::max(1.0f, wide));
            c.text_at(-c.text_width(game_name(), face) / 2, face.size * 0.35f, game_name(), face, kPaper);
        }
        c.restore();
        re_badge({r.cx() - 17, r.bottom() - 40, 34, 26}, 16);

        // The plastic: light along the left edge, dark where the front and the back fold away.
        c.rect({r.x + 1, r.y, 1.5f, r.h}, with_alpha(kPaper, 60));
        c.rect({r.right() - 2.5f, r.y, 1.5f, r.h}, with_alpha(kPaper, 30));
        c.rect({paper.x, r.y, 1.5f, r.h}, 0x88000000u);
        c.rect({paper.right() - 1.5f, r.y, 1.5f, r.h}, 0x88000000u);
        c.rect({r.x + r.w * 0.17f, r.y, r.w * 0.07f, r.h}, with_alpha(kPaper, 26));
        BoxView::Impl* im = &m;
        add("spine", r, [im] { im->leave_page(); }).focusable = false;
    }

    // Between the two: the picture slides together into the spine.
    void side(float open) {
        const float w = m.width * (compact ? 0.50f : 0.53f);
        const Rect full{0, 0, w, m.height}, shut{kSpineX, kSpineY, kSpineWidth, m.height - kSpineY * 2};
        if (open >= 1) {
            spine(shut);
        } else {
            title_side({lerp(full.x, shut.x, open), lerp(full.y, shut.y, open), lerp(full.w, shut.w, open),
                        lerp(full.h, shut.h, open)});
        }
    }

    // Play sits on the edge of the picture, in a page view on the corner of the sheet. Drawn after both.
    void play_on_top(float open) {
        if (compact) return play_star(m.width * 0.50f - 47, m.height - 79, 122, 33, 14);
        play_star(lerp(m.width * 0.53f - 78, m.width - 80, open), lerp(m.height - 150, m.height - 68, open),
                  lerp(210, 104, open), lerp(56, 28, open), lerp(22, 11, open));
    }

    // ---- main view ----

    // The printed object of a page, in a square of 64.
    void piece_art(const std::string& page, float x, float y, float size) {
        c.save();
        c.transform(Matrix::translate(x, y) * Matrix::scale(size / 64, size / 64));
        const auto r = [&](float rx, float ry, float w, float h, Color color) { c.rect({rx, ry, w, h}, color); };
        if (page == "picture") {
            r(3, 10, 58, 44, t.dark);
            r(8, 15, 48, 34, t.hot);
            c.polygon({{8, 49}, {26, 28}, {38, 40}, {46, 33}, {56, 44}, {56, 49}}, t.main);
        } else if (page == "sound") {
            c.circle(32, 32, 28, t.hot);
            c.fill(arc_contour(32, 32, 28, 0, 45, 90), kPaper);
            c.fill(arc_contour(32, 32, 28, 0, 225, 270), kPaper);
            c.circle(32, 32, 10, t.dark);
            c.circle(32, 32, 4, kPaper);
        } else if (page == "controls") {
            r(3, 12, 58, 40, t.main);
            r(26, 18, 12, 12, kPaper);
            for (float kx : {12.0f, 26.0f, 40.0f}) r(kx, 33, 12, 12, kPaper);
        } else if (page == "online") {
            c.round_rect({3, 12, 58, 40}, 4, t.hot);
            r(3, 20, 58, 8, t.dark);
            r(10, 36, 14, 10, kPaper);
        } else if (page == "mods") {
            c.polygon({{14, 4}, {60, 4}, {60, 46}, {54, 52}, {14, 52}}, t.dark);
            r(4, 12, 46, 50, t.main);
            r(13, 12, 24, 15, kPaper);
            r(29, 14, 5, 11, t.dark);
            r(10, 36, 34, 26, kPaper);
        } else if (page == "cheats" || page == "workshop") {
            const Contour slip{{10, 2},  {54, 2},  {54, 62}, {48, 57}, {42, 62},
                               {36, 57}, {30, 62}, {24, 57}, {18, 62}, {10, 57}};
            c.fill(slip, kPaper);
            for (size_t i = 0; i < slip.size(); ++i) c.line(slip[i], slip[(i + 1) % slip.size()], 2, t.dark);
            r(17, 12, 28, 3, t.dark);
            r(17, 21, 20, 3, t.dark);
            r(17, 30, 28, 3, t.dark);
        } else {  // the manual, also for pages of the game's own
            r(8, 4, 48, 56, t.main);
            r(8, 4, 7, 56, t.dark);
            r(22, 14, 26, 5, t.on_main);
            r(22, 24, 18, 3, t.on_main);
        }
        c.restore();
    }

    // The sizes all pieces of the main view share.
    struct PieceLayout {
        int columns;
        float gap, w, h;
        float px, gutter, art_w;
        TextStyle name, line;
        size_t line_rows;
    };

    PieceLayout piece_layout(const std::vector<PageRef>& pages, const Rect& area) {
        const bool few = pages.size() < 4;
        const int columns = compact || few ? 1 : 2;
        const float gap = compact ? 7.0f : 16.0f, w = (area.w - gap * float(columns - 1)) / float(columns);
        const float art = few ? (compact ? 44.0f : 72.0f) : (compact ? 26.0f : 54.0f);
        const float px = few ? (compact ? 14.0f : 22.0f) : (compact ? 10.0f : 14.0f);
        const float py = few ? (compact ? 12.0f : 20.0f) : (compact ? 5.0f : 13.0f);
        const TextStyle name =
            style(Face::NarrowExtraBold, few ? (compact ? 20.0f : 27.0f) : (compact ? 16.0f : 21.0f));
        const TextStyle line = style(Face::Regular, few ? (compact ? 12.0f : 16.0f) : (compact ? 12.0f : 13.5f));
        // A name is never cut off: the longest one decides how large the pictures are, all of them alike.
        float longest = 0;
        for (const PageRef& p : pages) longest = std::max(longest, c.text_width(p.title, name));
        const float gutter = few ? 22.0f : 14.0f;
        const float art_w = std::max(24.0f, std::min(art, w - px - gutter - 8 - longest));
        // The line below the name takes a second row where one is not enough.
        const float line_w = w - px - art_w - gutter - 6;
        size_t line_rows = 1;
        if (!compact)
            for (const PageRef& p : pages)
                line_rows = std::max(line_rows, std::min<size_t>(2, c.wrap(p.line, line, line_w).size()));
        const float text_h = name.size * 1.1f + line.size * 1.2f * float(line_rows);
        float h = py * 2 + std::max(art, text_h);
        if (!compact) h = std::max(h, 84.0f);
        // Many pages in a low window: the cards move closer.
        const int rows = (int(pages.size()) + columns - 1) / columns;
        if (rows > 0) h = std::max(art + 4, std::min(h, (area.h - gap * float(rows - 1)) / float(rows)));
        return {columns, gap, w, h, px, gutter, art_w, name, line, line_rows};
    }

    // The line below the name of a piece in at most `rows` rows; the last row says that there is more.
    std::vector<std::string> piece_line(const std::string& sub, const TextStyle& line, float w, size_t rows) {
        std::vector<std::string> out;
        if (!sub.empty()) out = c.wrap(sub, line, w);
        if (out.size() > rows) {
            for (size_t i = rows; i < out.size(); ++i) out[rows - 1] += " " + out[i];
            out.resize(rows);
        }
        return out;
    }

    void piece(const PageRef& p, const Rect& r, const PieceLayout& k) {
        const std::string id = "page:" + p.id;
        const State st = state(id);
        const float lift = m.anim(id, st.hover && !st.press ? 1.0f : 0.0f);
        const float shadow = compact ? 3.0f : 6.0f;
        c.save();
        if (st.press)
            c.rect(r.moved(shadow, shadow), 0x44000000u), c.transform(Matrix::translate(4, 4));
        else
            c.rect(r.moved(shadow, shadow), 0x44000000u),
                c.transform(Matrix::translate(-3 * lift, -5 * lift) *
                            Matrix::around(r.cx(), r.cy(), Matrix::rotate(-1.2f * lift)));
        c.rect(r, kPaper);
        const float a = std::min(k.art_w, k.h - 4);
        piece_art(p.id, r.x + k.px, r.cy() - a / 2, a);
        const float tx = r.x + k.px + a + k.gutter, tw = r.right() - tx - 6;
        const std::string sub =
            p.id == "mods" && !p.line.empty() ? m.tr("%1 switched on", {std::to_string(enabled_mods())}) : p.line;
        const std::vector<std::string> rows_of_sub = piece_line(sub, k.line, tw, k.line_rows);
        const TextStyle& name = k.name;
        const TextStyle& line = k.line;
        const float top = r.cy() - (name.size * 1.1f + line.size * 1.2f * float(rows_of_sub.size())) / 2;
        c.text_at(tx, top + name.size * 0.9f, c.fit(p.title, name, tw), name, kInk);
        for (size_t i = 0; i < rows_of_sub.size(); ++i)
            c.text_at(tx, top + name.size * 1.1f + line.size * (0.95f + 1.2f * float(i)),
                      c.fit(rows_of_sub[i], line, tw), line, kInk);
        c.restore();
        if (st.focus) c.frame(r.grown(8), 5, m.table_focus());
        BoxView::Impl* im = &m;
        const std::string page = p.id;
        add(id, r, [im, page] {
            im->go(true, page);
            if (im->keys_used) im->focus_first();
        });
    }

    void pieces(const std::vector<PageRef>& pages, const Rect& area) {
        const PieceLayout k = piece_layout(pages, area);
        for (size_t n = 0; n < pages.size(); ++n) {
            const size_t row = n / k.columns;
            piece(pages[n],
                  {area.x + float(n % k.columns) * (k.w + k.gap), area.y + float(row) * (k.h + k.gap), k.w, k.h}, k);
        }
    }

    int enabled_mods() const {
        int n = 0;
        if (l.model.find("mods"))
            for (const Mod& mod : m.mods()) n += mod.enabled && mod.problem.empty() && mod.exists;
        return n;
    }

    // Under the pieces: whether the game is there, why Play is off, the game folder and the frame's own controls.
    float receipt(const Rect& r, bool paint) {
        const float px = compact ? 12.0f : 18.0f, top = compact ? 8.0f : 14.0f, bottom = compact ? 10.0f : 18.0f;
        const std::string why = m.blocker();
        const float w = r.w - px * 2;
        float y = r.y + top;
        if (paint) {
            c.rect(r.moved(6, 6), 0x44000000u);
            c.rect(r, kPaper);
            if (!why.empty()) c.rect({r.x, r.y, 12, r.h}, kRed);
        }
        const TextStyle head = style(Face::Bold, compact ? 14.0f : 16.0f);
        if (paint) text(r.x + px, y, c.fit(receipt_title(why), head, w), head, kInk);
        y += Canvas::line_height(head) + (compact ? 4.0f : 8.0f);
        const float x = r.x + px;
        if (why.empty())
            y = folder_note({x, y}, w, paint);
        else
            y = reason_line(why, {x, y}, w, paint);
        const Control* folder = l.model.find("game_dir");
        if (folder && l.model.is_visible(*folder)) y = game_folder(*folder, {x, y}, w, paint);
        for (const Control& control : l.model.controls())
            if (control.page.empty() && control.id != "game_dir" && l.model.is_visible(control))
                y += row(control, x, y, w, paint);
        return y + bottom - r.y;
    }

    std::string receipt_title(const std::string& why) {
        if (!l.folder_state().ok) return m.tr("The game is missing");
        if (!why.empty()) return m.tr("Not ready");
        return m.tr("%1 found", {l.info.title});
    }

    // What the game says about its folder beyond "ready": the version found, or that it is an unknown one. Returns
    // the y below it.
    float folder_note(Point at, float w, bool paint) {
        float y = at.y;
        const FolderState& note = l.folder_state();
        const bool plain_ready = note.text == "Ready to play." || note.text == l.tr("Ready to play.");
        if (note.text.empty() || plain_ready) return y;
        const bool warns = note.severity == Severity::Warning;
        const TextStyle plain = style(Face::Regular, warns ? body() : 13);
        y += paragraph(at.x, y, w, note.text, plain, warns ? kInk : kGrey, paint) + (compact ? 4.0f : 8.0f);
        return y;
    }

    // Why Play is off; a click goes to the problem. Returns the y below it.
    float reason_line(const std::string& why, Point at, float w, bool paint) {
        float y = at.y;
        const TextStyle plain = style(Face::Regular, body());
        const float h = paragraph(at.x, y, w, why, plain, kInk, paint);
        if (paint) {
            const Rect area{at.x, y, w, h};
            if (state("reason").hover) c.rect({area.x, area.bottom() - 1.5f, area.w, 1.5f}, kRed);
            if (state("reason").focus) ring(area);
            BoxView::Impl* im = &m;
            add("reason", area, [im] { im->to_problem(); });
        }
        y += h + (compact ? 4.0f : 8.0f);
        return y;
    }

    // The game folder, and while it is wrong the hint where to find it. Returns the y below it.
    float game_folder(const Control& folder, Point at, float w, bool paint) {
        float y = at.y;
        if (paint) {
            const std::string reason = l.model.disabled_reason(folder);
            widget(folder, {at.x, y + (button_height() - 26) / 2, w, 26}, reason.empty(), reason, !l.folder_state().ok,
                   body() * 1.35f);
        }
        y += button_height();
        const std::string hint = !t.folder_hint.empty() ? l.texts(t.folder_hint) : l.texts(folder.help);
        if (!hint.empty() && !l.folder_state().ok) {
            const TextStyle small_text = style(Face::Regular, 13);
            y += paragraph(at.x, y, w, hint, small_text, kGrey, paint, 17);
        }
        return y;
    }

    float hint_key_width(const std::string& key, const TextStyle& bold) {
        return key[0] == '\x01' || key[0] == '\x02' ? 22.0f : c.text_width(key, bold);
    }

    // Keys or controller buttons and what they do, from x to the right (or ending at x). Hidden while the mouse is
    // used.
    float hints(const std::vector<std::pair<std::string, std::string>>& list, float x, float y, Color color,
                bool from_right, bool paint) {
        if (!m.keys_used) return 0;
        const TextStyle bold = style(Face::Black, 13), plain = style(Face::Regular, 13);
        float total = -18;
        for (const auto& h : list)
            total += hint_key_width(h.first, bold) + 6 + c.text_width(m.tr(h.second), plain) + 18;
        if (from_right) x -= total;
        if (!paint) return total;
        for (const auto& h : list) {
            const float cy = y + Canvas::line_height(plain) / 2;
            if (h.first[0] == '\x01') {  // up and down, drawn
                c.polygon({{x, cy + 1}, {x + 9, cy + 1}, {x + 4.5f, cy - 6}}, color);
                c.polygon({{x + 12, cy - 4}, {x + 21, cy - 4}, {x + 16.5f, cy + 3}}, color);
            } else if (h.first[0] == '\x02') {  // left and right
                c.polygon({{x + 8, cy - 5}, {x + 8, cy + 4}, {x + 1, cy - 0.5f}}, color);
                c.polygon({{x + 13, cy - 5}, {x + 13, cy + 4}, {x + 20, cy - 0.5f}}, color);
            } else {
                text(x, y, h.first, bold, color);
            }
            x += hint_key_width(h.first, bold) + 6;
            text(x, y, m.tr(h.second), plain, color);
            x += c.text_width(m.tr(h.second), plain) + 18;
        }
        return total;
    }

    std::string key_of(const std::string& what) const {
        const bool pad = m.pad_used;
        if (what == "move") return pad ? "D-pad" : "\x01";
        if (what == "change") return "\x02";
        if (what == "choose") return pad ? "A" : "Enter";
        if (what == "back" || what == "close") return pad ? "B" : "Esc";
        if (what == "page") return pad ? "LB RB" : "PgUp PgDn";
        return pad ? "Start" : "Ctrl+Enter";
    }

    std::vector<std::pair<std::string, std::string>> hint_list(std::initializer_list<const char*> what) const {
        std::vector<std::pair<std::string, std::string>> out;
        for (const char* w : what) out.emplace_back(key_of(w), w);
        return out;
    }

    void main_view(const Rect& area) {
        const std::vector<PageRef> pages = m.pages();
        const float exit_y = area.bottom() - button_height();
        const float gap = compact ? 10.0f : 22.0f;
        Rect slip{area.x, 0, area.w, 0};
        slip.h = receipt(slip, false);
        slip.y = exit_y - gap - slip.h;
        pieces(pages, {area.x, area.y, area.w, std::max(60.0f, slip.y - gap - area.y)});
        receipt(slip, true);
        BoxView::Impl* im = &m;
        const std::string save = m.tr("Save");
        button("save", area.x, exit_y, save, !m.busy(), true, [im] {
            im->end_edit();
            if (im->launcher->save()) im->say(im->tr("Saved."), false);
        });
        button("exit", area.x + button_width(save) + 12, exit_y, m.tr("Exit"), true, true, [im] { im->exit(); });
        const float left = area.x + button_width(save) + 12 + button_width(m.tr("Exit")) + 12;
        notice_row = {left, exit_y, area.right() - left, button_height()};
        notice_above = {area.x, 0, area.w, exit_y - 10};
        const auto list = hint_list({"move", "choose", "play"});
        const Color color = m.dark_table() ? t.light : t.dark;
        if (notice_text().empty() && hints(list, 0, 0, color, false, false) <= area.right() - left)
            hints(list, area.right(), exit_y + (button_height() - 17.5f) / 2, color, true, true);
    }

    // ---- page view ----

    void tabs(const std::vector<PageRef>& pages, const Rect& r) {
        const TextStyle face = style(Face::NarrowBold, compact ? 14.0f : 17.0f);
        const float gap = compact ? 3.0f : 5.0f, left = compact ? 8.0f : 20.0f;
        float pad = compact ? 9.0f : 17.0f, text_total = 0;
        for (const PageRef& p : pages) text_total += c.text_width(p.title, face);
        const float room = r.w - left - gap * float(pages.size());
        if (text_total + pad * 2 * float(pages.size()) > room)
            pad = std::max(3.0f, (room - text_total) / (2 * float(pages.size())));
        float x = r.x + left;
        for (const PageRef& p : pages) {
            const Rect tab{x, r.y, c.text_width(p.title, face) + pad * 2, r.h};
            x += tab.w + gap;
            const std::string id = "tab:" + p.id;
            const State st = state(id);
            const bool now = p.id == m.page && m.search.empty();
            const Color back = mix(t.table, kPaper, m.dark_table() ? 0.58f : 0.72f);
            c.rect(tab, now || st.hover ? kPaper : back);
            if (now) c.rect({tab.x, tab.y, tab.w, 6}, t.main);
            centred(tab.moved(0, st.press ? 3.0f : 0), p.title, face, kInk);
            if (st.focus) c.frame(tab, 4, kBlue);
            BoxView::Impl* im = &m;
            const std::string page = p.id;
            add(id, tab, [im, page] {
                const std::string focus = im->focus;
                im->go(true, page);
                im->focus = focus;
            });
        }
    }

    std::vector<Group> groups_of(const std::string& page) const {
        std::vector<Group> groups;
        for (const Control& control : l.model.controls()) {
            if (control.page != page || !l.model.is_visible(control)) continue;
            auto g = std::find_if(groups.begin(), groups.end(),
                                  [&](const Group& x) { return x.name == l.texts(control.group); });
            if (g == groups.end()) g = groups.insert(groups.end(), {l.texts(control.group), {}});
            g->rows.push_back(&control);
        }
        return groups;
    }

    std::vector<Group> found(const std::vector<PageRef>& pages) const {
        std::vector<Group> groups;
        const std::string needle = lower(m.search);
        for (const PageRef& p : pages) {
            Group g{p.title, {}};
            for (const Control& control : l.model.controls())
                if (control.page == p.id && l.model.is_visible(control) && control.id != "mods" &&
                    lower(label(control) + " " + l.texts(control.help)).find(needle) != std::string::npos)
                    g.rows.push_back(&control);
            if (!g.rows.empty()) groups.push_back(g);
        }
        return groups;
    }

    // Two columns, filled in order; a group of nine rows or more may break between them. Returns the height.
    float columns(const std::vector<Group>& groups, float x, float y, float w, int count) {
        struct Unit {
            const Group* group;
            size_t from, to;
            float height;
            bool head;
        };
        const float gap = compact ? 24.0f : 44.0f, cw = (w - gap * float(count - 1)) / float(count);
        std::vector<Unit> units;
        float total = 0;
        for (const Group& g : groups) {
            const bool breaks = g.rows.size() >= 9;
            Unit u{&g, 0, 0, group_head(g.name, 0, 0, cw, false), true};
            for (size_t i = 0; i < g.rows.size(); ++i) {
                u.height += row(*g.rows[i], 0, 0, cw, false);
                u.to = i + 1;
                if (breaks && i + 1 < g.rows.size()) {
                    units.push_back(u);
                    total += u.height;
                    u = {&g, i + 1, i + 1, 0, false};
                }
            }
            u.height += 26;
            units.push_back(u);
            total += u.height;
        }
        // The split that gives the lower of the two columns.
        size_t split = units.size();
        if (count == 2) {
            float left = 0, best = 1e9f;
            for (size_t i = 0; i <= units.size(); ++i) {
                const float tall = std::max(left, total - left);
                if (tall <= best) best = tall, split = i;  // a tie fills the left one
                if (i < units.size()) left += units[i].height;
            }
        }
        float cy = y, tallest = 0, cx = x;
        for (size_t n = 0; n < units.size(); ++n) {
            if (n == split) cy = y, cx = x + cw + gap;
            const Unit& u = units[n];
            float at = cy;
            if (u.head) at += group_head(u.group->name, cx, at, cw, true);
            for (size_t i = u.from; i < u.to; ++i) at += row(*u.group->rows[i], cx, at, cw, true);
            cy += u.height;
            tallest = std::max(tallest, cy - y);
        }
        return tallest;
    }

    // What the line under a mod says: its problem, its description, or which mod wins over it.
    std::string mod_line(const Mod& mod, const std::vector<ModConflict>& conflicts) {
        if (!mod.problem.empty() || !mod.exists) return l.texts(mod.problem);
        std::string line = mod.info.description;
        if (!mod.has_manifest) line = m.tr("No mod.ini in this folder");
        int lost = 0;
        std::string winner;
        for (const ModConflict& k : conflicts)
            if (k.loser == mod.info.name) ++lost, winner = k.winner;
        if (lost == 1) return m.tr("%1 wins in one place", {winner});
        if (lost) return m.tr("%1 wins in %2 places", {winner, std::to_string(lost)});
        return line;
    }

    // What every row of the mod list needs to know.
    struct ModRows {
        const std::vector<ModConflict>& conflicts;
        std::string why;  // why the list is off, "" if it is not
        bool enabled;
        int count;
    };

    void mod_row(const Mod& mod, int n, const Rect& whole, const ModRows& rows) {
        const float x = whole.x, at = whole.y, h = whole.h;
        const bool bad = !mod.problem.empty() || !mod.exists;
        const std::string line = mod_line(mod, rows.conflicts);
        const std::string id = "mod:" + std::to_string(n);
        if (m.drag_mod == n) c.rect(whole, t.hot);
        const Color number_back = mod.enabled ? t.main : rgb(0xCFCFD3),
                    number_front = mod.enabled ? t.on_main : rgb(0x44454B);
        const Rect disk{x + 4, at + 14, 34, 34};
        c.polygon({{disk.x, disk.y},
                   {disk.x + 28, disk.y},
                   {disk.right(), disk.y + 6},
                   {disk.right(), disk.bottom()},
                   {disk.x, disk.bottom()}},
                  number_back);
        centred(disk, std::to_string(n + 1), style(Face::Black, 15), number_front);

        const float bx = whole.right() - 4 - 34 * 2 - 6;
        const Rect toggle{x + 52, at + 4, bx - x - 60, h - 8};
        const State st = state(id);
        check_box({toggle.x, at + 20, 22, 22}, mod.enabled, st, rows.enabled, 1);
        const float tx = toggle.x + 33, tw = toggle.right() - tx;
        const TextStyle name = style(Face::NarrowExtraBold, 18), version = style(Face::Regular, 13);
        const std::string shown = c.fit(mod.info.name, name, tw - 50);
        text(tx, at + 9, shown, name, rows.enabled ? kInk : kOff);
        const float mx = tx + c.text_width(shown, name) + 8;
        text(mx, at + 11, c.fit(mod_meta(mod), version, tx + tw - mx), version, kGrey);
        const TextStyle detail = style(bad ? Face::Bold : Face::Regular, 14);
        text(tx, at + 33, c.fit(line, detail, tw), detail, bad ? kRed : kGrey);
        if (st.focus) ring(toggle);
        BoxView::Impl* im = &m;
        Item& i = add(id, toggle, [im, n] {
            if (im->busy()) return im->say(im->tr("Wait until this is done."), true);
            const std::vector<Mod>& now = im->launcher->mods.list();
            if (n < int(now.size())) im->launcher->mods.enable(size_t(n), !now[size_t(n)].enabled);
            im->selected_mod = n;
        });
        i.enabled = rows.enabled;
        i.why = rows.why;
        mod_handle(disk, n, rows.enabled);
        mod_arrows({bx, at}, n, rows.count, rows.enabled);
    }

    // The number of a mod is its handle: dragged over another row it moves the mod there.
    void mod_handle(const Rect& disk, int n, bool enabled) {
        BoxView::Impl* im = &m;
        Item& drag = add("grab:" + std::to_string(n), disk);
        drag.focusable = false;
        drag.enabled = enabled;
        drag.drag = [im, n](Point p) {
            if (im->busy()) return;
            if (im->drag_mod < 0) im->drag_mod = n;
            for (const Item& other : im->items) {
                if (other.id.rfind("mod:", 0) != 0) continue;
                const float top = other.box.y - 4 * im->scale, bottom = other.box.bottom() + 4 * im->scale;
                const float y = p.y * im->scale;
                const int target = std::atoi(other.id.c_str() + 4);
                if (y < top || y >= bottom || target == im->drag_mod) continue;
                im->launcher->mods.move(size_t(im->drag_mod), target - im->drag_mod);
                im->drag_mod = im->selected_mod = target;
                break;
            }
        };
    }

    // Up and down at the right end of a row, from its top left corner.
    void mod_arrows(Point corner, int n, int count, bool enabled) {
        BoxView::Impl* im = &m;
        for (int way : {-1, 1}) {
            const std::string move = (way < 0 ? "up:" : "down:") + std::to_string(n);
            const bool can = enabled && n + way >= 0 && n + way < count;
            const Rect r{corner.x + (way < 0 ? 0 : 40), corner.y + 15, 34, 32};
            const State s = state(move);
            if (can && s.press)
                c.rect(r, kInk);
            else if (can && s.hover)
                c.rect(r, t.hot);
            const Color color = !can ? rgb(0xB9B9BE) : s.press ? kPaper : kInk;
            c.frame(r, 2, color);
            const float cx = r.cx(), cy = r.cy();
            c.polygon({{cx - 6, cy + 4 * float(-way)}, {cx + 6, cy + 4 * float(-way)}, {cx, cy + 4 * float(way)}},
                      color);
            if (s.focus) ring(r);
            add(move, r, [im, n, way] {
                if (im->busy()) return;
                im->selected_mod = int(im->launcher->mods.move(size_t(n), way));
                im->focus = "mod:" + std::to_string(im->selected_mod);
                im->ensure_visible = true;
            }).enabled = can;
        }
    }

    // Which files the upper of two ticked mods takes from the lower one. Returns the y below it.
    float conflict_list(const std::vector<ModConflict>& conflicts, float x, float at, float w) {
        constexpr size_t kShownConflicts = 6;
        at += 6;
        for (size_t n = 0; n < conflicts.size() && n < kShownConflicts; ++n) {
            const ModConflict& k = conflicts[n];
            const std::string text =
                k.loser.empty() ? k.what : m.tr("%1: %2 wins over %3", {k.what, k.winner, k.loser});
            at += paragraph(x, at, w, text, style(Face::Regular, 13), kInk, true, 17);
        }
        if (conflicts.size() > kShownConflicts)
            at += paragraph(x, at, w, m.tr("... and %1 more", {std::to_string(conflicts.size() - kShownConflicts)}),
                            style(Face::Regular, 13), kGrey, true, 17);
        return at + 6;
    }

    // Install, or Stop and the progress while it runs; open the folder and refresh. Returns the height.
    float mod_buttons(float x, float at, float w, bool enabled) {
        BoxView::Impl* im = &m;
        const bool running = m.job && m.job->control == "install";
        const std::string install = running ? m.tr("Stop") : m.tr("Install a mod (.zip)");
        const float h = running ? 58.0f : button_height();
        button("install", x, at + (h - button_height()) / 2, install, enabled || running, false,
               [im] { im->install_mod(); });
        if (running) {
            job_progress(x + button_width(install) + 16, at, x + w);
            return h;
        }
        const std::string open = m.tr("Open the mods folder");
        const float open_x = x + button_width(install) + 12;
        button("modsdir", open_x, at, open, true, false, [im] {
            if (!im->launcher->background()) open_path(im->launcher->mods.dir());
        });
        button("modsrefresh", open_x + button_width(open) + 12, at, m.tr("Refresh"), !m.busy(), false,
               [im] { im->launcher->reload(); });
        return h;
    }

    float mod_list(const Control& control, float x, float y, float w) {
        const std::string why = l.model.disabled_reason(control);
        const bool enabled = why.empty() && !m.busy();
        const std::vector<Mod>& list = m.mods();
        const std::vector<ModConflict> conflicts = m.busy() ? std::vector<ModConflict>() : l.conflicts();
        float at = y + group_head(label(control), x, y, w, true);
        const ModRows rows{conflicts, why, enabled, int(list.size())};
        for (int n = 0; n < rows.count; ++n) {
            const float h = 62;
            mod_row(list[n], n, {x, at, w, h}, rows);
            at += h;
            c.rect({x, at - 1.5f, w, 1.5f}, 0x22000000u);
        }
        if (why.empty() && !conflicts.empty()) at = conflict_list(conflicts, x, at, w);
        const std::string note = !why.empty() ? why : l.texts(control.help);
        if (!note.empty()) at += paragraph(x, at, w, note, style(Face::Regular, 13), kGrey, true, 17);
        at += 12;
        const float h = mod_buttons(x, at, w, enabled);
        return at + h + 26 - y;
    }

    // Where a message goes on a page: between Back and Save, or above the foot and left of Play.
    void lay_out_foot(const Rect& sheet, float foot_h, float x, float w) {
        const float fy = sheet.bottom() - foot_h;
        const float left = x + button_width(m.tr("Back")) + 20;
        float right = compact ? x + w - button_width(m.tr("Play")) - 12 : std::min(x + w, m.width - kPlayRoom);
        right -= button_width(m.tr("Save")) + 20;
        notice_row = {left, fy + (foot_h - button_height()) / 2, right - left, button_height()};
        const float edge = compact ? sheet.right() - 6 : m.width - kPlayRoom;
        notice_above = {sheet.x + 6, 0, edge - sheet.x - 6, fy - 6};
    }

    // At the right edge of the sheet. The thumb is dragged; a press beside it takes it to the mouse.
    void scroll_bar(const Rect& view, float offset) {
        const float wide = compact ? 14.0f : 18.0f, max = m.scroll_max;
        const Rect track{view.right() - wide, view.y, wide, view.h};
        const float thumb = std::max(40.0f, view.h * view.h / (view.h + max)), way = view.h - thumb;
        const float top = view.y + way * std::min(1.0f, offset / max);
        const State st = state("scrollbar");
        const bool lit = st.hover || m.scroll_grab >= 0;
        const float w = lit ? 10.0f : 6.0f;
        if (lit) c.rect(track, 0x14000000u);
        c.rect({track.right() - 4 - w, top + 3, w, thumb - 6}, m.scroll_grab >= 0 ? kInk : lit ? kGrey : 0x77000000u);
        BoxView::Impl* im = &m;
        Item& i = add("scrollbar", track);
        i.focusable = false;
        i.drag = [im, view, top, thumb, way, max](Point p) {
            if (im->scroll_grab < 0) im->scroll_grab = p.y >= top && p.y < top + thumb ? p.y - top : thumb / 2;
            if (way <= 0) return;
            const float at = (p.y - im->scroll_grab - view.y) / way;
            im->scrolls[im->page] = std::max(0.0f, std::min(1.0f, at)) * max;
        };
    }

    // The open page, or the first one when it is gone.
    const PageRef* current_page(const std::vector<PageRef>& pages) {
        const PageRef* current = nullptr;
        for (const PageRef& p : pages)
            if (p.id == m.page) current = &p;
        if (!current && !pages.empty()) current = &pages.front(), m.page = current->id;
        return current;
    }

    // The title of the page and the search field. Returns the y below them.
    float page_head(const PageRef* current, float x, float y, float w) {
        const TextStyle head = style(Face::Black, compact ? 26.0f : 42.0f, -0.03f);
        const float search_w = compact ? 150.0f : 210.0f;
        if (current) c.text(x, y - head.size * 0.17f, c.fit(current->title, head, w - search_w - 12), head, kInk);
        field("search", {x + w - search_w, y + (head.size - 26) / 2, search_w, 26}, m.search, m.tr("Search (Ctrl+F)"),
              true, false, false, false, std::string());
        return y + (head.size + (compact ? 8.0f : 18.0f));
    }

    // What the search found, or the groups of the page. Returns the y below it.
    float page_content(const std::vector<PageRef>& pages, const PageRef* current, Point at, float w) {
        const float x = at.x;
        float y = at.y;
        if (!m.search.empty()) {
            const std::vector<Group> groups = found(pages);
            if (groups.empty())
                y += paragraph(x, y, w, m.tr("Nothing found."), style(Face::Regular, body()), kGrey, true);
            else
                y += columns(groups, x, y, w, w < 420 ? 1 : 2);
            return y;
        }
        if (!current) return y;
        const Control* mods = l.model.find("mods");
        const bool mod_page = mods && mods->kind == Kind::List && mods->page == current->id;
        std::vector<Group> groups = groups_of(current->id);
        if (mod_page) {
            for (Group& g : groups) g.rows.erase(std::remove(g.rows.begin(), g.rows.end(), mods), g.rows.end());
            groups.erase(std::remove_if(groups.begin(), groups.end(), [](const Group& g) { return g.rows.empty(); }),
                         groups.end());
            y += mod_list(*mods, x, y, w);
        }
        y += columns(groups, x, y, w, w < 420 || mod_page ? 1 : 2);
        if (current->id == "workshop") {
            y += group_head(m.tr("Command line"), x, y, w, true);
            y += paragraph(x, y, w, l.command_preview(), style(Face::SemiBold, 13), kInk, true, 17) + 20;
        }
        if (!mod_page) {
            BoxView::Impl* im = &m;
            const std::string page = current->id;
            button("defaults:" + page, x, y, m.tr("Defaults"), !m.busy(), false,
                   [im, page] { im->launcher->reset_defaults(page); });
            y += button_height();
        }
        return y;
    }

    // Back, Play in a small window, Save and the hints between them.
    void page_foot(const Rect& sheet, float foot_h, float x, float w) {
        const float fy = sheet.bottom() - foot_h;
        c.rect({sheet.x, fy, sheet.w, 1.5f}, 0x33000000u);
        const float by = fy + (foot_h - button_height()) / 2;
        BoxView::Impl* im = &m;
        const std::string shut = m.tr("Back"), save = m.tr("Save"), play = m.tr("Play");
        button("close", x, by, shut, true, false, [im] { im->leave_page(); });
        float right = x + w;
        if (compact) {
            const float pw = button_width(play);
            right -= pw;
            const bool enabled = m.blocker().empty();
            c.rect({right, by, pw, button_height()}, enabled ? t.play : rgb(0x8B8B8B));
            centred({right, by, pw, button_height()}, play, style(Face::Black, body()),
                    enabled ? t.on_play : rgb(0x3A3A3A));
            if (state("play").focus) ring({right, by, pw, button_height()});
            add("play", {right, by, pw, button_height()}, [im] { im->play(); });
            right -= 12;
        } else {
            right = std::min(right, m.width - kPlayRoom);  // the star lies on this corner
        }
        right -= button_width(save);
        button("save", right, by, save, !m.busy(), false, [im] {
            im->end_edit();
            if (im->launcher->save()) im->say(im->tr("Saved."), false);
        });
        const float room_left = x + button_width(shut) + 20, room = right - 20 - room_left;
        const auto list = hint_list({"change", "page", "back"});
        const float needed = hints(list, 0, 0, kInk, false, false);
        if (needed <= room && notice_text().empty())
            hints(list, room_left + (room - needed) / 2, fy + (foot_h - 17.5f) / 2, kInk, false, true);
    }

    void page_view(const Rect& leaf, const std::vector<PageRef>& pages) {
        const float tab_h = compact ? 28.0f : 38.0f;
        const Rect sheet{leaf.x, leaf.y + tab_h, leaf.w, leaf.h - tab_h};
        // The shadow without its part under the sheet: blending that in was half of a frame.
        c.rect({sheet.right() - 1, sheet.y + 14, 15, sheet.h}, 0x55000000u);
        c.rect({sheet.x + 14, sheet.bottom() - 1, sheet.w - 15, 15}, 0x55000000u);
        c.rect(sheet, kPaper);
        tabs(pages, {leaf.x, leaf.y, leaf.w, tab_h});
        const PageRef* current = current_page(pages);

        const float foot_h = compact ? 44.0f : 57.0f;
        const Rect view{sheet.x, sheet.y, sheet.w, sheet.h - foot_h};
        const float px = compact ? 16.0f : 30.0f, py = compact ? 12.0f : 22.0f;
        const float x = sheet.x + px, w = sheet.w - px * 2;
        lay_out_foot(sheet, foot_h, x, w);

        c.save();
        c.clip(view);
        scroll = 1;
        const float offset = m.scrolls[m.page];
        const float start = view.y + py - offset;
        const float below_head = page_head(current, x, start, w);
        const float y = page_content(pages, current, {x, below_head}, w);
        // The star of Play covers a corner of the sheet: the last row can be scrolled clear of it.
        m.scroll_max = std::max(0.0f, y + py + (compact ? 0.0f : 26.0f) + notice_cover() - start - view.h);
        if (offset > m.scroll_max) m.scrolls[m.page] = m.scroll_max, m.dirty = m.animating = true;
        c.restore();
        scroll = 0;
        if (m.scroll_max > 0) scroll_bar(view, offset);
        page_foot(sheet, foot_h, x, w);
    }

    // ---- on top ----

    // The message, or in a page view the reason why Play is off.
    std::string notice_text() {
        if (!m.note.empty()) return m.note;
        return m.page_view && !m.busy() ? m.blocker() : std::string();
    }

    struct NoticeLayout {
        Rect box;
        std::string title;
        std::vector<std::string> lines;
        float title_w = 0, px = 18, py = 0;
        bool in_row = false;
    };

    // In the foot between the buttons, where the hints are. A longer one stands above the foot: it never lies on a
    // button or on Play.
    NoticeLayout notice_layout(const std::string& now) {
        NoticeLayout n;
        n.title = m.note.empty()
                      ? (l.folder_state().ok && !l.problems(false).empty() ? m.tr("Check this") : m.tr("Not ready"))
                  : m.note_bad ? m.tr("Problem")
                               : m.tr("Done");
        const TextStyle bold = style(Face::Black, body()), plain = style(Face::Regular, body());
        const float line = Canvas::line_height(plain);
        n.title_w = c.text_width(n.title, bold) + 8;
        const float whole = c.text_width(now, plain) + n.title_w + n.px * 2 + 1;
        if (whole <= notice_row.w && now.find('\n') == std::string::npos) {
            n.in_row = true;
            n.lines = {now};
            n.py = (notice_row.h - line) / 2;
            n.box = {m.page_view ? notice_row.cx() - whole / 2 : notice_row.right() - whole, notice_row.y, whole,
                     notice_row.h};
            return n;
        }
        n.py = 8;
        const float widest = m.page_view && !compact ? std::min(560.0f, notice_above.w) : notice_above.w;
        n.lines = c.wrap(now, plain, widest - n.px * 2 - n.title_w);
        float text_w = 0;
        for (const std::string& s : n.lines) text_w = std::max(text_w, c.text_width(s, plain));
        const float w = std::min(widest, text_w + n.title_w + n.px * 2), h = line * float(n.lines.size()) + n.py * 2;
        n.box = {notice_above.right() - w, notice_above.h - h, w, h};
        return n;
    }

    // What a message above the foot hides of the page, so that the page can be scrolled clear of it.
    float notice_cover() {
        const std::string now = notice_text();
        if (now.empty() || notice_above.w <= 0) return 0;
        const NoticeLayout n = notice_layout(now);
        return n.in_row ? 0 : n.box.h + 6;
    }

    void notice() {
        const std::string now = notice_text();
        const float shown = m.anim("notice", now.empty() ? 0.0f : 1.0f, 0.16f);
        if (now.empty()) return;
        const NoticeLayout n = notice_layout(now);
        const bool bad = m.note.empty() || m.note_bad;
        const TextStyle bold = style(Face::Black, body()), plain = style(Face::Regular, body());
        const float line = Canvas::line_height(plain);
        const Rect r = n.box.moved(0, (1 - shown) * 12);
        m.notice_box = c.device(r);
        c.rect(r, bad ? kRed : kPaper);
        c.frame(r, 3, kInk);
        const Color color = bad ? kPaper : kInk;
        text(r.x + n.px, r.y + n.py, n.title, bold, color);
        for (size_t i = 0; i < n.lines.size(); ++i)
            text(r.x + n.px + n.title_w, r.y + n.py + line * float(i), n.lines[i], plain, color);
    }

    void list_popup() {
        const Control* control = m.open.empty() ? nullptr : l.model.find(m.open);
        if (!control) return;
        layer = 1;
        const float option = compact ? 27.0f : 30.0f;
        const TextStyle plain = style(Face::Regular, body()), bold = style(Face::Black, body());
        const Rect a{anchor.x / m.scale, anchor.y / m.scale, anchor.w / m.scale, anchor.h / m.scale};
        float w = a.w;
        for (const Choice& o : control->choices) w = std::max(w, c.text_width(l.texts(o.label), bold) + 46);
        if (control->editable) w = std::max(w, 200.0f);
        w = std::min(w, m.width - 8);
        const float total = option * float(control->choices.size()) + (control->editable ? 42.0f : 0) + 5;
        const float h = std::min(230.0f, total);
        float y = a.bottom();
        if (y + h > m.height - 4) y = std::max(4.0f, a.y - h);
        const Rect r{std::max(4.0f, a.right() - w), y, w, h};
        c.rect(r.moved(6, 6), 0x33000000u);
        c.rect(r, kPaper);
        m.list_scroll_max = std::max(0.0f, total - h);
        scroll = 2;
        c.save();
        c.clip(r.grown(-2.5f));
        float at = r.y + 2.5f - m.scrolls[std::string()];
        BoxView::Impl* im = &m;
        const std::string cid = control->id;
        for (size_t n = 0; n < control->choices.size(); ++n, at += option) {
            const std::string id = "opt:" + std::to_string(n), value = control->choices[n].value;
            const Rect o{r.x + 2.5f, at, r.w - 5, option};
            const State st = state(id);
            const bool now = value == control->value, lit = st.hover || st.focus;
            if (lit) c.rect(o, kInk);
            float tx = o.x + 12;
            if (now) c.circle(tx + 5, o.cy(), 5, kRed), tx += 18;
            const TextStyle& face = now ? bold : plain;
            text(tx, o.y + (option - Canvas::line_height(face)) / 2,
                 c.fit(l.texts(control->choices[n].label), face, o.right() - tx - 8), face, lit ? kPaper : kInk);
            add(id, o, [im, cid, value] {
                im->open.clear();
                im->end_edit();
                im->focus = "c:" + cid;
                im->set_value(cid, value);
            });
        }
        if (control->editable)
            field("own", {r.x + 10, at + 8, r.w - 20, 26}, m.own, m.tr("or type your own"), true, false, false, false,
                  std::string());
        c.restore();
        scroll = 0;
        c.frame(r, 2.5f, kInk);
        layer = 0;
    }

    void dialog() {
        if (m.dialogs.empty()) return;
        layer = 2;
        const Dialog& d = m.dialogs.front();
        c.rect({0, 0, m.width, m.height}, 0x99000000u);
        const float px = compact ? 20.0f : 34.0f, py = compact ? 18.0f : 30.0f;
        const float w = std::min(560.0f, m.width - 40), inner = w - px * 2;
        TextStyle head = style(Face::Black, compact ? 26.0f : 36.0f, -0.03f);
        const TextStyle plain = style(Face::Regular, compact ? 15.0f : 17.0f);
        if (c.text_width(d.title, head) > inner * 2) head = style(Face::Bold, compact ? 18.0f : 22.0f);  // a sentence
        const float head_h = paragraph(0, 0, inner, d.title, head, kInk, false, head.size * 1.05f);
        const float text_h = d.text.empty() ? 0 : paragraph(0, 0, inner, d.text, plain, kInk, false) + 12;
        std::vector<Point> at;
        float bx = 0, by = 0;
        for (const std::string& b : d.buttons) {
            const float bw = button_width(b);
            if (bx > 0 && bx + bw > inner) bx = 0, by += button_height() + 10;
            at.push_back({bx, by});
            bx += bw + 10;
        }
        const float h = 14 + py + head_h + text_h + 22 + by + button_height() + py;
        const Rect r{(m.width - w) / 2, std::max(8.0f, (m.height - h) / 2), w, h};
        c.save();
        c.transform(Matrix::around(r.cx(), r.cy(), Matrix::rotate(-0.7f)));
        c.rect(r.moved(14, 14), 0x66000000u);
        c.rect(r, kPaper);
        c.rect({r.x, r.y, r.w, 14}, d.error ? kRed : t.main);
        float y = r.y + 14 + py;
        y += paragraph(r.x + px, y, inner, d.title, head, kInk, true, head.size * 1.05f);
        if (!d.text.empty()) y += paragraph(r.x + px, y + 12, inner, d.text, plain, kInk, true) + 12;
        y += 22;
        for (size_t n = 0; n < d.buttons.size(); ++n)
            dialog_button(int(n), {r.x + px + at[n].x, y + at[n].y, button_width(d.buttons[n]), button_height()},
                          d.buttons[n], d.question);
        c.restore();
        layer = 0;
    }

    // The first button is filled, the others are framed. A click closes the dialog, the second one acts.
    void dialog_button(int answer, const Rect& b, const std::string& caption, bool question) {
        const std::string id = "dlg:" + std::to_string(answer);
        const State st = state(id);
        if (answer == 0) {
            c.rect(b, st.press ? rgb(0x000000) : st.hover ? kRed : kInk);
            centred(b, caption, style(Face::Bold, body()), kPaper);
        } else {
            c.rect(b, st.press ? kInk : st.hover ? t.hot : kPaper);
            c.frame(b, 2.5f, kInk);
            centred(b, caption, style(Face::Bold, body()), st.press ? kPaper : kInk);
        }
        if (st.focus) c.frame(b.grown(7), 4, kBlue);
        BoxView::Impl* im = &m;
        add(id, b, [im, answer, question] {
            if (question) im->answer = answer;
            if (im->dialogs.empty()) return;
            const Dialog closed = im->dialogs.front();
            im->dialogs.pop_front();
            im->focus = im->dialogs.empty() ? closed.back : "dlg:0";
            if (answer == 1 && closed.act) closed.act();
        });
    }
};

}  // namespace

void BoxView::Impl::draw() {
    animating = false;
    items.clear();
    notice_box = {};
    canvas.resize(canvas.width(), canvas.height());
    canvas.transform(Matrix::scale(scale, scale));
    const bool compact = width <= kSmallUpTo;
    Pass p{*this, canvas, *launcher, theme, compact};
    for (const KeyConflict& k : launcher->model.key_conflicts()) {
        const Control* a = launcher->model.find(k.first);
        const Control* b = launcher->model.find(k.second);
        if (!a || !b) continue;
        p.key_errors[a->id] = tr("%1 is also used by %2.", {k.key, launcher->name_beside(*b, *a)});
        p.key_errors[b->id] = tr("%1 is also used by %2.", {k.key, launcher->name_beside(*a, *b)});
    }

    laid_out = scrolled();
    canvas.clear(theme.table);
    const float right = compact ? 16.0f : 46.0f, top = compact ? 14.0f : 38.0f;
    const float opened = anim("side", page_view ? 1.0f : 0.0f, 0.22f);
    // A small window has no room for the spine.
    const bool alone = compact && page_view;
    if (!alone) p.side(compact ? 0.0f : opened);
    const float gap = compact ? 22.0f : 44.0f;
    const float main_x = width * (compact ? 0.50f : 0.53f) + gap;
    const float page_x = compact ? 12.0f : kSpineX + kSpineWidth + 24;
    const float x = alone ? page_x : compact ? main_x : lerp(main_x, page_x, opened);
    const Rect rest{x, top, width - right - x, height - top * 2};
    if (page_view)
        p.page_view(rest, pages());
    else
        p.main_view(rest);
    if (!alone) p.play_on_top(compact ? 0.0f : opened);
    p.list_popup();
    p.notice();
    p.dialog();
}

}  // namespace re::launcher::ui
