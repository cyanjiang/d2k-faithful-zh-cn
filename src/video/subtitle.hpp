#pragma once
// Optional subtitles for VQA movies, timed off the same audio clock as the
// pictures. Entirely off unless a subtitle directory is configured; with no
// pack the movie renders byte-for-byte as before.
//
// Subtitle files are standard SRT (UTF-8), named after the VQA stem, e.g.
// i18n/zh-cn/subtitles/A_BR01_E.srt for MOVIES/A_BR01_E.VQA. Kept outside the
// game data so no checksummed original file is touched.

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include <SDL3/SDL.h>

#include "i18n/cjk_font.hpp"

namespace d2k::video {

// Directory searched for <VQA stem>.srt. Empty (the default) disables
// subtitles. Set from the active language pack at startup.
void set_subtitles_dir(const std::filesystem::path& dir);
const std::filesystem::path& subtitles_dir();

struct SubtitleCue {
    double start = 0;  // seconds
    double end = 0;
    std::string text;  // UTF-8
};

// A parsed SRT file. Empty when missing or unreadable.
class SubtitleTrack {
public:
    static SubtitleTrack load(const std::filesystem::path& file);
    bool empty() const { return cues_.empty(); }
    std::size_t size() const { return cues_.size(); }
    // Text of the cue active at `seconds`, or nullptr between cues.
    const std::string* text_at(double seconds) const;

private:
    std::vector<SubtitleCue> cues_;
};

// Draws subtitle text into the current render target, which the movie player
// sets to the 640x400 screen between begin_frame() and end_frame(). ASCII is
// drawn with SDL's debug font; non-ASCII uses the CKF bitmap glyphs.
class SubtitleRenderer {
public:
    SubtitleRenderer(SDL_Renderer* renderer, const i18n::CjkFont* cjk);
    ~SubtitleRenderer();

    SubtitleRenderer(const SubtitleRenderer&) = delete;
    SubtitleRenderer& operator=(const SubtitleRenderer&) = delete;

    // `text` is UTF-8; wraps to fit `max_width` in screen pixels and draws
    // bottom-centred on a screen_w x screen_h surface.
    void draw(const std::string& text, int screen_w, int screen_h, int max_width);

private:
    SDL_Texture* texture(uint32_t cp, const i18n::CjkGlyph* g);

    SDL_Renderer* renderer_;
    const i18n::CjkFont* cjk_;
    std::unordered_map<uint32_t, SDL_Texture*> cache_;
};

} // namespace d2k::video
