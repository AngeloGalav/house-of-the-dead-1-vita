// The PS Vita's menus (docs/vita.md): the Remake style's pages (frontend_remake.cpp: the same widgets, keys and layers)
// drawn flat and larger, for a 5" screen and a pad, with the console's own buttons in the prompts: a dark column with
// the main menu's items beside the logo, settings pages over the whole screen, no torn paper. The entries that only mean
// something on a PC are left out (mainMenuItems, menu_pages.cpp menuVitaRows). HOTD_VITA_UI=1 shows them on a PC.
#include "game/frontend.h"

#include "game/lang.h"
#include "util/utf8.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace hotd::game {

namespace {
constexpr uint32_t kText = 0xD8D0C8, kLit = 0xFFF6EC, kOff = 0x6A625C, kRed = 0xB0140C, kDark = 0x0B0707;
constexpr float kItemH = 22.0f, kRowH = 19.0f;   // the main menu's and the settings' letters
}

bool Frontend::vitaUi()
{
#ifdef __vita__
    return true;
#else
    static const bool on = std::getenv("HOTD_VITA_UI") != nullptr;
    return on;
#endif
}

std::string Frontend::vitaWords(std::string s)
{
    static const struct { const char* from; const char* to; } k[] = {
        {" (Escape)", ""}, {" (click: ", " (Cross: "}, {": click to ", ": Cross to "}, {" (Enter plays the chosen row; Up / Down choose)", ""},
        {" (Enter; pad: A)", ""}, {": click, then press", ": Cross, then press"}, {" (Esc: cancel)", ""}, {"; Enter)", ")"},
        {"Esc / B", "Circle"}, {"Key: T, pad: Start", "START"}};
    for (const auto& r : k)
        for (size_t at; (at = s.find(r.from)) != std::string::npos;) s.replace(at, std::char_traits<char>::length(r.from), r.to);
    return s;
}

// after the SEGA logo, 3 s, any button skips it: the port's card (drawn once, then copied)
void Frontend::vitaCredits(std::vector<uint8_t>& canvas)
{
    if (creditsImg_.size() != canvas.size()) {
        creditsImg_.assign(canvas.size(), 0);
        for (size_t i = 3; i < creditsImg_.size(); i += 4) creditsImg_[i] = 255;
        if (sc_ > 1) {
            canvas_ = &creditsImg_, rOffX_ = rOffY_ = 0, rW_ = rpw(), rH_ = rph();
            const float cx = float(cw_) / 2;
            const RawText raw(this);
            struct L { const char* text; float y, h; bool link; };
            static const L k[] = {{"AI-assisted port by AngeloGalav", 86, 24, false}, {"github.com/AngeloGalav", 116, 21, true},
                                  {"Based on the work of:", 184, 24, false},
                                  {"Tawhid's The House of the Dead: ReWrithe", 238, 22, false},
                                  {"github.com/TawhidI-602/The-House-of-the-Dead-ReWrithe", 266, 21, true},
                                  {"Rinnegatamante's vitaGL", 324, 22, false}, {"github.com/Rinnegatamante/vitaGL", 352, 21, true}};
            for (const L& l : k) rText(l.text, cx, l.y, l.h, l.link ? 0xA09890 : 0xFFFFFF, 1, 0.0f, 0, 0);
        }
    }
    canvas = creditsImg_;
}

// the loading screen's still part (main.cpp draws the moving bar over it while a worker reads the files): what is being
// started, and the buttons of play. False: no picture (not the Remake style)
bool Frontend::vitaLoading(std::vector<uint8_t>& canvas, int& w, int& h, const std::string& name, const std::vector<std::string>& hints)
{
    if (sc_ <= 1) return false;
    w = rpw(), h = rph();
    canvas.assign(size_t(w) * size_t(h) * 4, 0);
    for (size_t i = 3; i < canvas.size(); i += 4) canvas[i] = 255;
    std::vector<uint8_t>* const was = canvas_;
    const int ox = rOffX_, oy = rOffY_, ow = rW_, oh = rH_;
    canvas_ = &canvas, rOffX_ = rOffY_ = 0, rW_ = w, rH_ = h;
    const float cx = float(cw_) / 2;
    rText(name, cx, 168, 34, kLit, 1, 0.0f, 0, 0);
    rText("Loading", cx, 262, 20, kText, 1, 0.0f, 0, 0);
    float y = 372;
    for (const std::string& s : hints) rText(s, cx, y, 17, 0xA09890, 1, 0.0f, 0, 0), y += 28;
    canvas_ = was, rOffX_ = ox, rOffY_ = oy, rW_ = ow, rH_ = oh;
    return true;
}

// a filled rectangle, its opacity from a0 at the left to a1 at the right
void Frontend::vFill(float x, float y, float w, float h, uint32_t rgb, float a0, float a1)
{
    const int x0 = int(x * ps_ + 0.5f), y0 = int(y * ps_ + 0.5f), x1 = int((x + w) * ps_ + 0.5f), y1 = int((y + h) * ps_ + 0.5f);
    for (int py = std::max(y0, rOffY_); py < std::min(y1, rOffY_ + rH_); ++py)
        for (int px = std::max(x0, rOffX_); px < std::min(x1, rOffX_ + rW_); ++px)
            rBlend(px, py, rgb, a0 + (a1 - a0) * float(px - x0) / float(std::max(1, x1 - x0)));
}

void Frontend::vitaMainMenu()
{
    const int grp = mainGroup_;
    remakeBegin(1, "main" + std::to_string(grp) + (debugItems_ && grp == 0 ? "d" : ""));
    idleReset_ = true;
    rebuild_ = [this]() { remakeMainMenu(); };
    root_->user = 0;
    const std::vector<MainItem> items = mainMenuItems();
    const int n = int(items.size());
    // the column at the right, its items spread down it, the prompts and the help line under them
    const int pw = 348, px = cw_ - pw - 36, top = 40, bottom = 402;
    rPanel_[0] = px, rPanel_[1] = 0, rPanel_[2] = pw, rPanel_[3] = kHeight;
    const int step = std::min(48, (bottom - top) / std::max(1, n)), sh = std::min(42, step - 4);
    int y = top + (bottom - top - n * step) / 2;
    for (int k = 0; k < n; ++k, y += step) {
        const MainItem& it = items[size_t(k)];
        Widget* w = widgetNew();
        addChild(root_, w);
        setRect(w, px + 16, y, pw - 32, sh);
        w->text = it.name();
        w->help = it.help;
        w->seed = 101 + k * 7 + grp * 53;
        w->draw = &Frontend::drawRStrip;
        w->flags |= 0x100;
        w->user = it.heading ? 2 : it.act ? 0 : 1;
        w->id = 1;   // (vStrip: a menu item, from the left)
        if (it.act) {
            setHandlers(w, [this, act = it.act, k, grp](Widget&) {
                walking_ = false;
                if (grp == 0) vMainAt_[1] = vMainAt_[2] = 0;   // (a group entered: its first item)
                vMainAt_[std::clamp(grp, 0, 2)] = k;
                act();
            }, &Frontend::hitRect);
            w->nav = true;
        }
    }
    rHelp_[0] = px + pw / 2, rHelp_[1] = 418, rHelp_[2] = pw - 20;
    remakePrompts(root_, false, grp ? std::function<void()>([this]() {
        mainGroup_ = 0;
        screenMainMenu();
    }) : nullptr);
    addVersionTag();
    if (remakeFirstFocus_) {   // the item used last (coming back from its page), else the first
        Widget* first = nullptr;
        Widget* at = nullptr;
        for (Widget* w = root_->child; w; w = w->next)
            if (w->nav && w->activate) {
                if (!first || w->y < first->y) first = w;
                if (w->seed == 101 + vMainAt_[std::clamp(grp, 0, 2)] * 7 + grp * 53) at = w;
            }
        if (Widget* w = at ? at : first) px_ = w->x + w->w / 2, py_ = w->y + w->h / 2;
    }
}

// the buttons in a row along the bottom right: each its picture, then what it does; they can be touched too. back null:
// nothing to go back to (the main menu)
void Frontend::vitaPrompts(Widget* root, bool tabsKeys, std::function<void()> back)
{
    struct P { const char* label; const char* pad; std::function<void()> act; int tag; };
    std::vector<P> ps;
    ps.push_back({"Select", "A", nullptr, 0});
    if (back) ps.push_back({"Back", "B", back, 1});   // (tag 1: Escape's widget, a pad's Circle)
    if (tabsKeys) ps.push_back({"Page", "LB/RB", [this]() {
                                    if (remakeTabs_ > 0) remakeTab((rTabCur_ + 1) % remakeTabs_);
                                }, 0});
    int x = cw_ - 36;
    for (const P& p : ps) {
        const int caps = std::string(p.pad) == "LB/RB" ? 58 : 24;
        const int w = caps + 8 + int(std::ceil(rTextWidth(p.label, 15.0f))) + 2;
        Widget* b = widgetNew();
        addChild(root, b);
        x -= w;
        setRect(b, x, kHeight - 34, w, 26);
        x -= 22;
        b->text = p.label;
        b->value = std::string("|") + p.pad;
        b->fitW = caps;
        b->seed = 900;
        b->draw = &Frontend::drawRPrompt;
        b->flags |= 0x100;
        b->tag = p.tag;
        if (p.act)
            setHandlers(b, [this, a = p.act](Widget&) {
                walking_ = false;
                a();
            }, &Frontend::hitRect);
    }
}

void Frontend::vPanel(Widget& w)
{
    const int* p = rPanel_;
    const float x = float(p[0]), y = float(p[1]), pw = float(p[2]), ph = float(p[3]);
    if (w.user != 0) {
        vFill(x, y, pw, ph, kDark, 0.8f, 0.8f);
        vFill(x, y, pw, 2.0f, tint(kRed), 0.95f, 0.95f);
        return;
    }
    vFill(x, y, pw, ph, kDark, 0.78f, 0.78f);
    vFill(x - 3.0f, y, 3.0f, ph, tint(kRed), 0.95f, 0.95f);
    if (logoW_ <= 0)
        return;
    const float lw = std::min(400.0f, x - 40.0f), lh = lw * float(logoH_) / float(logoW_), lx = (x - lw) / 2, ly = (float(kHeight) - lh) / 2 - 10.0f;
    rImage(logo_, logoW_, logoH_, lx, ly, lw, lh, 1.0f);
    if (wordW_ > 0) {   // (the wordmark's place on the logo: drawRPanel)
        const float k = lw / float(logoW_), ww = float(wordW_) / 3 * k, wh = float(wordH_) / 3 * k;
        rImageSoft(word_, wordW_, wordH_, lx + 286.0f * k - ww / 2, ly + 282.0f * k - wh / 2, ww, wh);
    }
}

// a button: a menu item (id 1: its name from the left), else a box with its name in the middle (user 3 / 4: a big one,
// 4 the chosen one); 1 not available, 2 a heading
void Frontend::vStrip(Widget& w)
{
    int x, y, ww, hh;
    absRect(w, x, y, ww, hh);
    const float fx = float(x), fy = float(y), fw = float(ww), fh = float(hh);
    const bool lit = (w.flags & 0x40000) != 0, item = w.id == 1;
    if (w.user == 2) {
        rText(w.text, item ? fx + 14.0f : fx + fw / 2, fy + (fh - 20.0f) / 2, 20.0f, tint(0xE0261C), item ? 0 : 1, 0.0f, 0, kTxOutline | kTxShadow);
        return;
    }
    if (lit) {
        vFill(fx, fy, fw, fh, tint(kRed), 0.95f, item ? 0.35f : 0.95f);
        if (item) vFill(fx, fy, 4.0f, fh, kLit, 0.95f, 0.95f);
    } else if (!item)
        vFill(fx, fy, fw, fh, w.user == 4 ? tint(0x7A0A08) : 0x2A2020, 0.85f, 0.85f);
    float th = item ? std::min(kItemH, fh * 0.6f) : std::min(w.user >= 3 ? 26.0f : 17.0f, fh * 0.62f);
    const float room = fw - (item ? 26.0f : 16.0f);
    if (const float tw = rTextWidth(w.text, th); tw > room) th = std::max(8.0f, th * room / tw);
    rText(w.text, item ? fx + 14.0f : fx + fw / 2, fy + (fh - th) / 2, th, w.user == 1 ? kOff : lit ? kLit : kText, item ? 0 : 1, 0.0f, 0, kTxShadow);
}

void Frontend::vTab(Widget& w)
{
    int x, y, ww, hh;
    absRect(w, x, y, ww, hh);
    const bool cur = w.user == 1, lit = (w.flags & 0x40000) != 0;
    float th = 18.0f;
    if (const float tw = rTextWidth(w.text, th); tw > float(ww - 16)) th *= float(ww - 16) / tw;
    const float fy = float(cur ? y + 6 : y), fh = float(cur ? hh - 6 : hh);   // (the current one's rectangle starts 6 higher)
    if (cur) vFill(float(x), fy, float(ww), fh, tint(kRed), 0.9f, 0.9f);
    else vFill(float(x + 1), fy, float(ww - 2), fh, kDark, lit ? 0.9f : 0.7f, lit ? 0.9f : 0.7f);
    rText(w.text, float(x) + float(ww) / 2, fy + (fh - th) / 2, th, cur || lit ? kLit : kText, 1, 0.0f, 0, kTxShadow);
}

void Frontend::vRow(Widget& w)
{
    int x, y, ww, hh;
    absRect(w, x, y, ww, hh);
    const bool lit = (w.flags & 0x40000) != 0, grey = w.user == 1, rtl = lang::rtl();
    const float fx = float(x), fy = float(y), fw = float(ww), fh = float(hh), th = kRowH, ty = fy + (fh - th) / 2;
    auto mx = [&](float a) { return rtl ? 2 * fx + fw - a : a; };   // (a right-to-left language: mirrored)
    auto al = [&](int a) { return rtl && a != 1 ? 2 - a : a; };
    if (lit) {
        vFill(fx, fy, fw, fh, tint(kRed), rtl ? 0.35f : 0.9f, rtl ? 0.9f : 0.35f);
        vFill(rtl ? fx + fw - 4.0f : fx, fy, 4.0f, fh, kLit, 0.95f, 0.95f);
    }
    const uint32_t col = grey ? kOff : lit ? kLit : kText;
    rText(w.text, mx(fx + 14), ty, th, col, al(0), 0.0f, 0, kTxShadow);
    std::string v = w.value;
    if (v.empty())
        return;
    float right = fx + fw - 12;
    if (v.back() == '>') {   // (a page of its own: an arrow, no word)
        rText(rtl ? "<" : ">", mx(right - 6), ty, th, col, 1, 0.0f, 0, kTxShadow);
        v.pop_back();
        while (!v.empty() && v.back() == ' ') v.pop_back();
        if (v == "Open" || v == "Settings" || v == "Rebind")
            return;
        right -= 22;
    }
    const float avail = right - (fx + 14 + rTextWidth(w.text, th) + 24);
    if (langOn()) v = lang::tr(v);
    if (v.size() > 1) v = util::utf8Fit(v, "...", [&](const std::string& t) { return rTextWidthRaw(t, th) <= avail; });
    const RawText raw(this);
    rText(v, mx(right), ty, th, v == "Off" && !lit ? 0x938A83 : col, al(2), 0.0f, 0, kTxShadow);
}

void Frontend::vPrompt(Widget& w)
{
    int x, y, ww, hh;
    absRect(w, x, y, ww, hh);
    const bool lit = (w.flags & 0x40000) != 0;
    const std::string key = padKey(w.value.substr(w.value.find('|') + 1));
    const float cy = float(y) + float(hh) / 2;
    float cx = float(x);
    for (size_t at = 0; at <= key.size();) {
        const size_t slash = std::min(key.find('/', at), key.size());
        const std::string k = key.substr(at, slash - at);
        at = slash + 1;
        if (k.size() == 1) {   // L / R: the shoulder's flat cap
            rKeyCap(cx, cy - 9.0f, 26.0f, 18.0f, false);
            rText(k, cx + 13.0f, cy - 6.0f, 12.0f, 0xF4ECE4, 1, 0.0f, 0);
            cx += 32.0f;
        } else if (w.fitW > 40 && key.size() > 3 && key.find('/') == std::string::npos) {   // START: a wide cap
            rKeyCap(cx, cy - 9.0f, float(w.fitW), 18.0f, false);
            rText(k, cx + float(w.fitW) / 2, cy - 5.5f, 11.0f, 0xF4ECE4, 1, 0.0f, 0);
            cx += float(w.fitW);
        } else {
            rKeyCap(cx, cy - 12.0f, 24.0f, 24.0f, true);
            if (!rPadSymbol(k, cx + 12.0f, cy, 13.0f))
                rText(k, cx + 12.0f, cy - 4.0f, 8.0f, 0xF4ECE4, 1, 0.0f, 0);
            cx += 24.0f;
        }
    }
    rText(w.text, float(x + ww), cy - 7.5f, 15.0f, lit && w.activate ? kLit : kText, 2, 0.0f, 0, kTxShadow | kTxOutline);
}

} // namespace hotd::game
