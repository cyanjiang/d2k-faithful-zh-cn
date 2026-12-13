#include "video/subtitle.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <sstream>

#include "i18n/utf8.hpp"

namespace d2k::video {

namespace {

std::filesystem::path g_subtitles_dir;

// "00:00:01,740" or "00:00:01.740" -> seconds. Returns false on garbage.
bool parse_timestamp(const std::string& s, double& out) {
    if (s.size() < 12) return false;
    int h = 0, m = 0, ms = 0;
    auto two = [&](std::size_t i) {
        int v = 0;
        auto [p, ec] = std::from_chars(s.data() + i, s.data() + i + 2, v);
        return ec == std::errc{} && p == s.data() + i + 2 ? v : -1;
    };
    h = two(0); m = two(3);
    int sec = two(6);
    if (s[8] != ',' && s[8] != '.') return false;
    auto [p, ec] = std::from_chars(s.data() + 9, s.data() + 12, ms);
    if (h < 0 || m < 0 || sec < 0 || ec != std::errc{} || p != s.data() + 12) return false;
    out = h * 3600.0 + m * 60.0 + sec + ms / 1000.0;
    return true;
}

std::string trim(std::string s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

} // namespace

void set_subtitles_dir(const std::filesystem::path& dir) { g_subtitles_dir = dir; }
const std::filesystem::path& subtitles_dir() { return g_subtitles_dir; }

SubtitleTrack SubtitleTrack::load(const std::filesystem::path& file) {
    SubtitleTrack track;
    std::ifstream in(file, std::ios::binary);
    if (!in) return track;

    std::vector<std::string> lines;
    std::string raw;
    while (std::getline(in, raw)) {
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        lines.push_back(raw);
    }

    std::size_t i = 0;
    while (i < lines.size()) {
        // Skip index line and blanks.
        while (i < lines.size() && trim(lines[i]).empty()) ++i;
        if (i >= lines.size()) break;
        ++i; // numeric cue index (ignored)
        if (i >= lines.size()) break;

        const auto arrow = lines[i].find("-->");
        if (arrow == std::string::npos) { ++i; continue; }
        double start = 0, end = 0;
        const bool ok = parse_timestamp(trim(lines[i].substr(0, arrow)), start) &&
                        parse_timestamp(trim(lines[i].substr(arrow + 3)), end);
        ++i;
        if (!ok) continue;

        std::string text;
        while (i < lines.size() && !trim(lines[i]).empty()) {
            if (!text.empty()) text += '\n';
            text += lines[i];
            ++i;
        }
        if (!text.empty()) track.cues_.push_back({start, end, std::move(text)});
    }

    std::stable_sort(track.cues_.begin(), track.cues_.end(),
                     [](const SubtitleCue& a, const SubtitleCue& b) { return a.start < b.start; });
    return track;
}

const std::string* SubtitleTrack::text_at(double seconds) const {
    // Cues are time-sorted; a linear scan over a few dozen entries is fine.
    for (const auto& cue : cues_) {
        if (seconds >= cue.start && seconds < cue.end) return &cue.text;
        if (cue.start > seconds) break;
    }
    return nullptr;
}

SubtitleRenderer::SubtitleRenderer(SDL_Renderer* renderer, const i18n::CjkFont* cjk)
    : renderer_(renderer), cjk_(cjk) {}

SubtitleRenderer::~SubtitleRenderer() {
    for (auto& [cp, tex] : cache_) {
        if (tex) SDL_DestroyTexture(tex);
    }
}

SDL_Texture* SubtitleRenderer::texture(uint32_t cp, const i18n::CjkGlyph* g) {
    if (auto it = cache_.find(cp); it != cache_.end()) return it->second;
    if (!cjk_) { cache_[cp] = nullptr; return nullptr; }
    const int w = cjk_->cell_w(), h = cjk_->cell_h();
    SDL_Texture* tex = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_STATIC, w, h);
    if (!tex) { cache_[cp] = nullptr; return nullptr; }
    std::vector<uint32_t> px(size_t(w) * h);
    // White glyph, alpha from the CKF mask; a dark outline is added at draw
    // time by stamping the glyph four times in black one pixel off-centre.
    for (std::size_t i = 0; i < px.size(); ++i) {
        const uint8_t a = i < g->alpha.size() ? g->alpha[i] : 0;
        px[i] = (uint32_t(a) << 24) | 0x00ffffffu;
    }
    SDL_UpdateTexture(tex, nullptr, px.data(), w * 4);
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    cache_[cp] = tex;
    return tex;
}

void SubtitleRenderer::draw(const std::string& text, int screen_w, int screen_h, int max_width) {
    if (text.empty()) return;

    // Break the text into characters, then into visual lines that fit.
    struct Ch { uint32_t cp; const i18n::CjkGlyph* glyph; float w; };
    std::vector<std::vector<Ch>> lines;
    lines.emplace_back();
    float line_w = 0;
    std::size_t p = 0;
    while (p < text.size()) {
        if (text[p] == '\n') { lines.emplace_back(); line_w = 0; ++p; continue; }
        const auto d = i18n::utf8::decode(text, p);
        const i18n::CjkGlyph* g = (d.multibyte && cjk_) ? cjk_->find(d.cp) : nullptr;
        float w = 8.0f; // ASCII debug font
        if (g) w = float(g->advance ? g->advance : cjk_->cell_w());
        if (!lines.back().empty() && line_w + w > max_width) {
            lines.emplace_back();
            line_w = 0;
        }
        lines.back().push_back({d.cp, g, w});
        line_w += w;
    }

    const int cell_h = cjk_ ? cjk_->cell_h() : 16;
    const int line_h = std::max(18, cell_h + 4);
    const int pad_x = 10, pad_y = 6;
    const int total_h = int(lines.size()) * line_h + pad_y * 2;
    const int bottom = screen_h - 24;
    const int top = std::max(0, bottom - total_h);

    // Semi-transparent backing box, centred, spanning the widest line.
    float widest = 0;
    for (const auto& ln : lines) {
        float w = 0;
        for (const auto& ch : ln) w += ch.w;
        widest = std::max(widest, w);
    }
    const int box_w = int(widest) + pad_x * 2;
    const int box_x = std::max(0, (screen_w - box_w) / 2);

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 170);
    SDL_FRect box{float(box_x), float(top), float(box_w), float(total_h)};
    SDL_RenderFillRect(renderer_, &box);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);

    SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
    for (std::size_t row = 0; row < lines.size(); ++row) {
        float row_w = 0;
        for (const auto& ch : lines[row]) row_w += ch.w;
        float pen = float((screen_w - int(row_w)) / 2);
        const float y = float(top + pad_y + int(row) * line_h);

        std::string ascii_run;
        auto flush_ascii = [&] {
            if (ascii_run.empty()) return;
            SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
            SDL_RenderDebugText(renderer_, pen, y + 4, ascii_run.c_str());
            pen += float(ascii_run.size() * 8);
            ascii_run.clear();
        };

        for (const auto& ch : lines[row]) {
            if (ch.glyph) {
                flush_ascii();
                SDL_Texture* tex = texture(ch.cp, ch.glyph);
                if (tex) {
                    const SDL_FRect dst{pen, y, float(cjk_->cell_w()), float(cjk_->cell_h())};
                    SDL_RenderTexture(renderer_, tex, nullptr, &dst);
                }
                pen += ch.w;
            } else {
                const unsigned char c = ch.cp < 128 ? static_cast<unsigned char>(ch.cp) : '?';
                ascii_run.push_back(c >= 32 && c < 127 ? char(c) : '?');
            }
        }
        flush_ascii();
    }
}

} // namespace d2k::video
