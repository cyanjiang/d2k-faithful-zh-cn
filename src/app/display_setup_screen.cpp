#include "app/display_setup_screen.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "app/display_mode.hpp"
#include "i18n/cjk_font.hpp"
#include "i18n/i18n.hpp"
#include "i18n/utf8.hpp"
#include "video/subtitle.hpp"

namespace d2k::app {

namespace {

constexpr int kW = render::Display::kWidth;

struct Rgb {
    uint8_t r, g, b;
};
constexpr Rgb kBack{18, 14, 10}, kPanel{44, 34, 24}, kText{230, 214, 180}, kDim{140, 124, 100};
constexpr Rgb kAccent{226, 160, 60}, kGood{140, 200, 110}, kButton{78, 58, 36},
    kButtonHot{120, 88, 50}, kSelected{90, 130, 70}, kCheckOff{60, 46, 32};

struct Button {
    SDL_FRect r;
    std::string label;
    bool selected = false;
    bool enabled = true;
};

struct Checkbox {
    SDL_FRect r;   // the whole clickable row
    std::string label;
    bool* value = nullptr;
};

struct Slider {
    SDL_FRect track;
    std::string label;
    int min = 0, max = 100;
    int* value = nullptr;
};

// Same CJK-aware painter as the first-run setup screen: ASCII via SDL's debug
// font, Unicode codepoints from the CKF sidecar. No pack loaded => pure ASCII.
class LocalisedText {
public:
    explicit LocalisedText(SDL_Renderer* ren) : ren_(ren), cjk_(i18n::cjk_font()) {}
    ~LocalisedText() { clear(); }

    // Language can be switched live in the settings screen: drop the cached
    // glyph textures (they belong to the old font) and re-read the pointer.
    void reset() {
        clear();
        cjk_ = i18n::cjk_font();
    }

    float width(const std::string& s) const {
        const std::string t = i18n::localize(s);
        float w = 0;
        std::size_t p = 0;
        while (p < t.size()) {
            const auto d = i18n::utf8::decode(t, p);
            if (d.multibyte && cjk_) {
                if (const auto* g = cjk_->find(d.cp)) {
                    w += g->advance ? float(g->advance) : float(cjk_->cell_w());
                    continue;
                }
            }
            w += 8;
        }
        return w;
    }

    void draw(float x, float y, const std::string& s, Rgb c) {
        const std::string t = i18n::localize(s);
        float pen = x;
        std::string run;
        auto flush = [&] {
            if (run.empty()) return;
            SDL_SetRenderDrawColor(ren_, c.r, c.g, c.b, 255);
            SDL_RenderDebugText(ren_, pen, y, run.c_str());
            pen += float(run.size() * 8);
            run.clear();
        };
        std::size_t p = 0;
        while (p < t.size()) {
            const auto d = i18n::utf8::decode(t, p);
            if (d.multibyte && cjk_) {
                if (const auto* g = cjk_->find(d.cp)) {
                    flush();
                    if (SDL_Texture* tex = texture(d.cp, g)) {
                        SDL_SetTextureColorMod(tex, c.r, c.g, c.b);
                        const SDL_FRect dst{pen, y - 4, float(cjk_->cell_w()), float(cjk_->cell_h())};
                        SDL_RenderTexture(ren_, tex, nullptr, &dst);
                    }
                    pen += g->advance ? float(g->advance) : float(cjk_->cell_w());
                    continue;
                }
            }
            const unsigned char ch = static_cast<unsigned char>(d.cp & 0xff);
            run.push_back((ch >= 32 && ch < 127) ? char(ch) : '?');
        }
        flush();
    }

private:
    void clear() {
        for (auto& [cp, tex] : cache_)
            if (tex) SDL_DestroyTexture(tex);
        cache_.clear();
    }

    SDL_Texture* texture(uint32_t cp, const i18n::CjkGlyph* g) {
        if (auto it = cache_.find(cp); it != cache_.end()) return it->second;
        const int w = cjk_->cell_w(), h = cjk_->cell_h();
        SDL_Texture* tex = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
        if (!tex) {
            cache_[cp] = nullptr;
            return nullptr;
        }
        std::vector<uint32_t> px(size_t(w) * h);
        for (std::size_t i = 0; i < px.size(); ++i) {
            const uint32_t a = i < g->alpha.size() ? g->alpha[i] : 0;
            px[i] = (a << 24) | 0x00ffffffu;
        }
        SDL_UpdateTexture(tex, nullptr, px.data(), w * 4);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        cache_[cp] = tex;
        return tex;
    }

    SDL_Renderer* ren_;
    const i18n::CjkFont* cjk_;
    std::unordered_map<uint32_t, SDL_Texture*> cache_;
};

struct Res {
    int w = 0, h = 0; // 0x0 = the desktop's own mode
    std::string label() const {
        return w ? std::to_string(w) + "x" + std::to_string(h) : i18n::localize("Desktop default");
    }
};

// The fullscreen modes the monitor actually supports, de-duplicated by size
// and sorted small -> large, plus a "Desktop default" entry (0x0).
std::vector<Res> resolutions(SDL_Window* window) {
    std::vector<Res> out{{0, 0}};
    const SDL_DisplayID id = SDL_GetDisplayForWindow(window);
    int count = 0;
    SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(id, &count);
    if (modes) {
        std::vector<std::pair<int, int>> sizes;
        for (int i = 0; i < count; ++i) {
            const SDL_DisplayMode* m = modes[i];
            if (m->w >= 640 && m->h >= 400) sizes.emplace_back(m->w, m->h);
        }
        SDL_free(modes);
        std::sort(sizes.begin(), sizes.end());
        sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
        for (const auto& [w, h] : sizes) out.push_back({w, h});
    }
    if (out.size() == 1) {
        out.push_back({1280, 720});
        out.push_back({1024, 768});
    }
    return out;
}

} // namespace

DisplaySetupScreen::DisplaySetupScreen(render::Display& display, SDL_Window* window,
                                       platform::Settings& settings, std::filesystem::path settings_file)
    : display_(display), window_(window), settings_(settings), settings_file_(std::move(settings_file)) {}

DisplaySetupScreen::Result DisplaySetupScreen::run() {
    SDL_Renderer* ren = display_.renderer();
    const platform::Settings original = settings_; // restore on Cancel
    const auto list = resolutions(window_);

    bool square = settings_.aspect == "square";
    int selected = 0;
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].w == settings_.display_width && list[i].h == settings_.display_height) {
            selected = int(i);
            break;
        }
    }
    int page = 0;
    const int kCols = 4, kRows = 3, kPerPage = kCols * kRows;
    const int pages = std::max(1, (int(list.size()) + kPerPage - 1) / kPerPage);

    // Apply the display choices to the live window and letterbox aspect.
    auto preview = [&] {
        settings_.aspect = square ? "square" : "crt";
        settings_.display_width = list[size_t(selected)].w;
        settings_.display_height = list[size_t(selected)].h;
        display_.set_aspect(square ? render::Aspect::Square : render::Aspect::Crt);
        display_mode::apply();
    };

    // Checkboxes - every on/off switch that used to be a command-line flag.
    const std::vector<Checkbox> checks = {
        {{20, 66, 280, 20}, "Fullscreen", &settings_.fullscreen},
        {{20, 88, 280, 20}, "Square pixels (16:10)", &square},
        {{330, 66, 280, 20}, "Mouse grab", &settings_.mouse_grab},
        {{330, 88, 280, 20}, "Enhanced movies", &settings_.enhanced_movies},
        {{330, 110, 280, 20}, "Play full intro", &settings_.play_full_intro},
    };

    // Sliders - the numeric options (the original OPTIONS sliders + ours).
    const std::vector<Slider> sliders = {
        {{420, 153, 140, 12}, "Game speed", 0, 100, &settings_.game_speed},
        {{420, 181, 140, 12}, "Scroll speed", 4, 40, &settings_.scroll_speed},
        {{420, 209, 140, 12}, "Music volume", 0, 100, &settings_.music_volume},
        {{420, 237, 140, 12}, "SFX volume", 0, 100, &settings_.sfx_volume},
    };

    Button lang_zh{{20, 218, 132, 24}, "Chinese"};
    Button lang_en{{160, 218, 132, 24}, "English"};
    Button save{{20, 340, 170, 28}, "Save & Start"};
    Button save_quit{{200, 340, 160, 28}, "Save & Quit"};
    Button cancel{{kW - 20 - 130, 340, 130, 28}, "Cancel"};
    Button prev{{250, 104, 26, 20}, "<"};
    Button next{{282, 104, 26, 20}, ">"};

    float mx = -1, my = -1;
    int dragging = -1;
    bool quitting = false;
    Result result = Result::Cancel;
    LocalisedText painter(ren);

    auto fill = [&](SDL_FRect r, Rgb c) {
        SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, 255);
        SDL_RenderFillRect(ren, &r);
    };
    auto inside = [&](const SDL_FRect& r) {
        return mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
    };
    auto hit = [&](const Button& b) { return b.enabled && inside(b.r); };
    auto hit_check = [&](const Checkbox& c) { return inside(c.r); };
    auto text = [&](float x, float y, const std::string& s, Rgb c) { painter.draw(x, y, s, c); };
    auto draw_button = [&](const Button& b) {
        fill(b.r, !b.enabled ? kPanel : b.selected ? kSelected : hit(b) ? kButtonHot : kButton);
        SDL_SetRenderDrawColor(ren, kAccent.r, kAccent.g, kAccent.b, 255);
        SDL_RenderRect(ren, &b.r);
        const float tw = painter.width(i18n::localize(b.label));
        text(b.r.x + (b.r.w - tw) / 2, b.r.y + (b.r.h - 8) / 2, b.label, b.enabled ? kText : kDim);
    };
    auto draw_check = [&](const Checkbox& c) {
        const SDL_FRect box{c.r.x, c.r.y + 2, 16, 16};
        const bool on = c.value && *c.value;
        fill(box, on ? kSelected : hit_check(c) ? kButtonHot : kCheckOff);
        SDL_SetRenderDrawColor(ren, (on ? kGood : kAccent).r, (on ? kGood : kAccent).g,
                               (on ? kGood : kAccent).b, 255);
        SDL_RenderRect(ren, &box);
        if (on) { // tick mark
            SDL_SetRenderDrawColor(ren, kText.r, kText.g, kText.b, 255);
            const SDL_FRect a{c.r.x + 4, c.r.y + 10, 3, 2};
            const SDL_FRect b{c.r.x + 7, c.r.y + 12, 3, 2};
            const SDL_FRect d{c.r.x + 10, c.r.y + 6, 3, 2};
            SDL_RenderFillRect(ren, &a);
            SDL_RenderFillRect(ren, &b);
            SDL_RenderFillRect(ren, &d);
        }
        text(c.r.x + 22, c.r.y + 2, c.label, on ? kText : kDim);
    };
    auto set_slider = [&](int i, float px) {
        const Slider& s = sliders[size_t(i)];
        const double frac = std::clamp((double(px) - s.track.x) / s.track.w, 0.0, 1.0);
        *s.value = s.min + int(std::lround(frac * double(s.max - s.min)));
    };
    auto draw_slider = [&](const Slider& s) {
        text(s.track.x - 90, s.track.y - 1, s.label, kText);
        fill(s.track, kCheckOff);
        SDL_SetRenderDrawColor(ren, kAccent.r, kAccent.g, kAccent.b, 255);
        SDL_RenderRect(ren, &s.track);
        const double frac = double(*s.value - s.min) / double(s.max - s.min);
        const float knob = float(s.track.x + frac * s.track.w);
        const SDL_FRect handle{knob - 4, s.track.y - 3, 8, 18};
        fill(handle, inside(s.track) || inside(handle) ? kButtonHot : kSelected);
        const std::string val = std::to_string(*s.value);
        text(s.track.x + s.track.w + 8, s.track.y - 1, val, kGood);
    };

    // Resolution buttons are rebuilt per page; kept as plain rects.
    auto res_rect = [&](int i) -> SDL_FRect {
        const int col = i % kCols, row = i / kCols;
        return {float(20 + col * 70), float(130 + row * 22), 68.0f, 20.0f};
    };
    auto hit_res = [&](int i) { return inside(res_rect(i)); };

    // Language switch: reload the pack live so the UI changes at once, and
    // point the movie-subtitle loader at the new pack (or disable it).
    auto set_language = [&](const std::string& lang) {
        if (settings_.lang == lang) return;
        settings_.lang = lang;
        i18n::I18n::instance().set_language(lang);
        if (i18n::I18n::instance().enabled())
            video::set_subtitles_dir(i18n::I18n::instance().pack_dir() / "subtitles");
        else
            video::set_subtitles_dir({});
        painter.reset();
    };

    lang_zh.selected = settings_.lang == "zh-cn";
    lang_en.selected = !lang_zh.selected;
    preview();
    SDL_SetWindowMouseGrab(window_, settings_.mouse_grab);

    while (!quitting) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) quitting = true;
            if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.key == SDLK_ESCAPE && !ev.key.repeat) quitting = true;
            if (ev.type == SDL_EVENT_MOUSE_MOTION || ev.type == SDL_EVENT_MOUSE_BUTTON_UP ||
                ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                const float ex = ev.type == SDL_EVENT_MOUSE_MOTION ? ev.motion.x : ev.button.x;
                const float ey = ev.type == SDL_EVENT_MOUSE_MOTION ? ev.motion.y : ev.button.y;
                const SDL_FPoint p = display_.window_to_screen(ex, ey);
                mx = p.x;
                my = p.y;
            }
            if (ev.type == SDL_EVENT_MOUSE_WHEEL && my >= 120 && my < 200) {
                page = (page + (ev.wheel.y > 0 ? -1 : 1) + pages) % pages;
            }
            if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
                for (int i = 0; i < int(sliders.size()); ++i) {
                    const SDL_FRect t = sliders[size_t(i)].track;
                    if (inside(t) || (mx >= t.x - 6 && mx < t.x + t.w + 6 && my >= t.y - 4 && my < t.y + 16)) {
                        dragging = i;
                        set_slider(i, mx);
                        break;
                    }
                }
            }
            if (ev.type == SDL_EVENT_MOUSE_MOTION && dragging >= 0) set_slider(dragging, mx);
            if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) {
                dragging = -1;
                bool handled = false;
                for (const auto& c : checks) {
                    if (hit_check(c)) {
                        *c.value = !*c.value;
                        handled = true;
                        break;
                    }
                }
                if (!handled) {
                    if (hit(lang_zh)) {
                        set_language("zh-cn");
                        lang_zh.selected = settings_.lang == "zh-cn";
                        lang_en.selected = !lang_zh.selected;
                    } else if (hit(lang_en)) {
                        set_language("en");
                        lang_zh.selected = settings_.lang == "zh-cn";
                        lang_en.selected = !lang_zh.selected;
                    } else if (hit(prev)) page = (page - 1 + pages) % pages;
                    else if (hit(next)) page = (page + 1) % pages;
                    else if (hit(save)) { result = Result::Start; quitting = true; }
                    else if (hit(save_quit)) { result = Result::Quit; quitting = true; }
                    else if (hit(cancel)) { result = Result::Cancel; quitting = true; }
                    else {
                        for (int i = 0; i < kPerPage; ++i) {
                            const int idx = page * kPerPage + i;
                            if (idx < int(list.size()) && hit_res(i)) { selected = idx; preview(); break; }
                        }
                    }
                }
                SDL_SetWindowMouseGrab(window_, settings_.mouse_grab);
            }
        }

        display_.begin_frame();
        fill({0, 0, float(kW), 400}, kBack);
        fill({0, 0, float(kW), 28}, kPanel);
        text(20, 9, "DUNE 2000  -  SETTINGS", kAccent);
        text(20, 34, "All options in one place. No command line needed.", kText);

        text(20, 52, "Display", kAccent);
        draw_check(checks[0]); // Fullscreen
        draw_check(checks[1]); // Square pixels

        text(20, 112, "Resolution", kAccent);
        prev.enabled = next.enabled = pages > 1;
        draw_button(prev);
        draw_button(next);
        const std::string page_label = std::to_string(page + 1) + "/" + std::to_string(pages);
        text(250 - painter.width(i18n::localize(page_label)) - 6, 108, page_label, kDim);
        for (int i = 0; i < kPerPage; ++i) {
            const int idx = page * kPerPage + i;
            if (idx >= int(list.size())) break;
            const SDL_FRect r = res_rect(i);
            const bool on = idx == selected;
            fill(r, on ? kSelected : hit_res(i) ? kButtonHot : kButton);
            SDL_SetRenderDrawColor(ren, (on ? kGood : kAccent).r, (on ? kGood : kAccent).g,
                                   (on ? kGood : kAccent).b, 255);
            SDL_RenderRect(ren, &r);
            const std::string label = list[size_t(idx)].label();
            const float tw = painter.width(i18n::localize(label));
            text(r.x + (r.w - tw) / 2, r.y + (r.h - 8) / 2, label, on ? kText : kDim);
        }

        text(20, 202, "Language", kAccent);
        lang_zh.selected = settings_.lang == "zh-cn";
        lang_en.selected = !lang_zh.selected;
        draw_button(lang_zh);
        draw_button(lang_en);

        text(330, 52, "Switches", kAccent);
        draw_check(checks[2]); // Mouse grab
        draw_check(checks[3]); // Enhanced movies
        draw_check(checks[4]); // Play full intro

        text(330, 138, "Numbers", kAccent);
        for (const auto& s : sliders) draw_slider(s);

        const std::string cur = i18n::localize("Current: ") +
            (settings_.fullscreen ? i18n::localize("Fullscreen") : i18n::localize("Windowed")) + "  " +
            list[size_t(selected)].label() + "  " + (square ? "16:10" : "4:3") + "  " +
            (settings_.lang == "zh-cn" ? i18n::localize("Chinese") : "English");
        text(20, 290, cur, kGood);
        text(20, 308, i18n::localize("Press F11 in game to toggle fullscreen at any time."), kDim);
        text(20, 322, i18n::localize("Settings are saved to settings.ini; no command line needed."), kDim);

        draw_button(save);
        draw_button(save_quit);
        draw_button(cancel);
        display_.end_frame();
        SDL_Delay(16);
    }

    if (result == Result::Cancel) {
        settings_ = original; // discard the live preview
        i18n::I18n::instance().set_language(original.lang);
        if (i18n::I18n::instance().enabled())
            video::set_subtitles_dir(i18n::I18n::instance().pack_dir() / "subtitles");
        else
            video::set_subtitles_dir({});
        SDL_SetWindowMouseGrab(window_, original.mouse_grab);
        display_.set_aspect(original.aspect == "square" ? render::Aspect::Square : render::Aspect::Crt);
        display_mode::apply();
        return result;
    }
    settings_.save(settings_file_);
    return result;
}

} // namespace d2k::app
