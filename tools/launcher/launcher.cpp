// d2k-settings.exe -- native Windows settings launcher for d2k-faithful-zh-cn.
//
// A plain Win32 dialog (no SDL, no command line). Double-click the exe, tick
// the checkboxes, move the sliders, press "启动游戏". It reads/writes the very
// same settings.ini the game uses, then launches d2k.exe from the same folder.
//
// settings.ini lives in SDL_GetPrefPath("d2k-faithful","d2k") == %APPDATA%\d2k-faithful\d2k\
// Build with MSVC: cl /nologo /std:c++17 /utf-8 /EHsc /DUNICODE /D_UNICODE launcher.cpp /link user32.lib gdi32.lib comctl32.lib shell32.lib shlwapi.lib /SUBSYSTEM:WINDOWS

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace fs = std::filesystem;

// ---------- settings.ini (same key=value format as platform/settings.cpp) ----------
struct Settings {
    std::string play_full_intro = "1", aspect = "crt", lang = "en";
    std::string game_speed = "75", scroll_speed = "20", music_volume = "100", sfx_volume = "100";
    std::string mouse_grab = "1", fullscreen = "0", display_width = "0", display_height = "0";
    std::string enhanced_movies = "0";
    // Preserve every other line verbatim (skirmish/network keys etc.).
    std::vector<std::pair<std::string, std::string>> extra;

    static std::string trim(const std::string& s) {
        auto a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return "";
        auto b = s.find_last_not_of(" \t\r\n");
        return s.substr(a, b - a + 1);
    }
    static Settings load(const fs::path& file) {
        Settings s;
        std::ifstream in(file);
        std::string line;
        bool have[12] = {};
        int idx[12];
        const char* keys[12] = {"play_full_intro","aspect","lang","game_speed","scroll_speed",
            "music_volume","sfx_volume","mouse_grab","fullscreen","display_width","display_height","enhanced_movies"};
        std::string* dst[12] = {&s.play_full_intro,&s.aspect,&s.lang,&s.game_speed,&s.scroll_speed,
            &s.music_volume,&s.sfx_volume,&s.mouse_grab,&s.fullscreen,&s.display_width,&s.display_height,&s.enhanced_movies};
        for (int i = 0; i < 12; ++i) idx[i] = -1;
        while (std::getline(in, line)) {
            auto eq = line.find('=');
            if (eq == std::string::npos) { if (!trim(line).empty()) s.extra.push_back({line, ""}); continue; }
            std::string k = trim(line.substr(0, eq)), v = line.substr(eq + 1);
            int hit = -1;
            for (int i = 0; i < 12; ++i) if (k == keys[i]) { hit = i; break; }
            if (hit >= 0) { *dst[hit] = v; have[hit] = true; }
            else s.extra.push_back({k, v});
        }
        (void)have; (void)idx;
        return s;
    }
    void save(const fs::path& file) const {
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        std::ofstream out(file, std::ios::trunc);
        out << "play_full_intro=" << play_full_intro << "\n";
        out << "aspect=" << aspect << "\n";
        out << "lang=" << lang << "\n";
        out << "game_speed=" << game_speed << "\n";
        out << "scroll_speed=" << scroll_speed << "\n";
        out << "music_volume=" << music_volume << "\n";
        out << "sfx_volume=" << sfx_volume << "\n";
        out << "mouse_grab=" << mouse_grab << "\n";
        out << "fullscreen=" << fullscreen << "\n";
        out << "display_width=" << display_width << "\n";
        out << "display_height=" << display_height << "\n";
        out << "enhanced_movies=" << enhanced_movies << "\n";
        for (auto& kv : extra) {
            if (kv.first.empty()) out << "\n";
            else out << kv.first << "=" << kv.second << "\n";
        }
    }
};

static fs::path pref_dir() {
    wchar_t buf[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf)))
        return fs::path(buf) / "d2k-faithful" / "d2k";
    return fs::path(".");
}
static fs::path settings_file() { return pref_dir() / "settings.ini"; }
static fs::path exe_dir() {
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    fs::path p(buf, buf + n);
    return p.parent_path();
}
static fs::path game_exe() {
    fs::path d = exe_dir();
    if (fs::exists(d / "d2k.exe")) return d / "d2k.exe";
    if (fs::exists(d / "bin" / "d2k.exe")) return d / "bin" / "d2k.exe";
    return {};
}

// ---------- UTF-8 helpers (settings values are plain ASCII) ----------
static std::wstring to_w(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}
static std::string narrow_i(int v) { return std::to_string(v); }
static int atoi_def(const std::string& s, int d) { try { return std::stoi(s); } catch (...) { return d; } }

// ---------- controls ----------
enum {
    ID_FULLSCREEN = 100, ID_SQUARE, ID_MOUSE, ID_ENHANCED, ID_INTRO,
    ID_RES, ID_LANG, ID_SPEED, ID_SCROLL, ID_MUSIC, ID_SFX,
    ID_SPEEDV, ID_SCROLLV, ID_MUSICV, ID_SFXV,
    ID_LAUNCH, ID_SAVE, ID_QUIT
};
static HWND g[24];
static HFONT g_font = nullptr;
static Settings g_s;
static std::vector<std::pair<int, int>> g_modes; // width,height

static HWND add(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style,
                int x, int y, int w, int h, int id) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                             x, y, w, h, parent, (HMENU)(INT_PTR)id, nullptr, nullptr);
    if (g_font) SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    return c;
}
static void label(HWND p, const wchar_t* t, int x, int y, int w, int h = 20) {
    add(p, L"Static", t, 0, x, y, w, h, 0);
}
static HWND checkbox(HWND p, const wchar_t* t, int id, int x, int y, int w) {
    return add(p, L"Button", t, BS_AUTOCHECKBOX | WS_TABSTOP, x, y, w, 24, id);
}
static HWND combo(HWND p, int id, int x, int y, int w) {
    return add(p, L"ComboBox", L"", CBS_DROPDOWNLIST | CBS_HASSTRINGS | WS_TABSTOP | WS_VSCROLL,
               x, y, w, 240, id);
}
static HWND slider(HWND p, int id, int x, int y, int w, int lo, int hi, int pos) {
    HWND t = add(p, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP, x, y, w, 30, id);
    SendMessageW(t, TBM_SETRANGE, TRUE, MAKELONG(lo, hi));
    SendMessageW(t, TBM_SETPAGESIZE, 0, 10);
    SendMessageW(t, TBM_SETPOS, TRUE, pos);
    return t;
}
static void setcheck(HWND h, bool on) { SendMessageW(h, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }
static bool getcheck(HWND h) { return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }
static int  getslider(HWND h) { return (int)SendMessageW(h, TBM_GETPOS, 0, 0); }

static void refresh_slider_labels() {
    wchar_t b[16];
    struct { HWND t, v; } rows[4] = {
        {g[ID_SPEED], g[ID_SPEEDV]}, {g[ID_SCROLL], g[ID_SCROLLV]},
        {g[ID_MUSIC], g[ID_MUSICV]}, {g[ID_SFX], g[ID_SFXV]}
    };
    for (auto& r : rows) {
        swprintf(b, 16, L"%d", getslider(r.t));
        SetWindowTextW(r.v, b);
    }
}

static void build_modes() {
    g_modes.push_back({0, 0}); // desktop default
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    for (int i = 0; EnumDisplaySettingsW(nullptr, i, &dm); ++i) {
        int w = dm.dmPelsWidth, h = dm.dmPelsHeight;
        if (w < 640 || h < 400 || dm.dmBitsPerPel < 16) continue;
        // Keep common display aspect ratios, drop exotic ones.
        double r = (double)w / h;
        bool ok = false;
        for (double k : {4.0/3, 16.0/9, 16.0/10, 5.0/4, 3.0/2})
            if (abs(r - k) < 0.02) { ok = true; break; }
        if (!ok) continue;
        g_modes.push_back({w, h});
    }
    std::sort(g_modes.begin(), g_modes.end());
    g_modes.erase(std::unique(g_modes.begin(), g_modes.end()), g_modes.end());
}

static void load_into_ui(HWND dlg) {
    g_s = Settings::load(settings_file());
    setcheck(g[ID_FULLSCREEN], g_s.fullscreen == "1");
    setcheck(g[ID_SQUARE], g_s.aspect == "square");
    setcheck(g[ID_MOUSE], g_s.mouse_grab != "0");
    setcheck(g[ID_ENHANCED], g_s.enhanced_movies == "1");
    setcheck(g[ID_INTRO], g_s.play_full_intro != "0");
    // language
    SendMessageW(g[ID_LANG], CB_SETCURSEL, g_s.lang == "zh-cn" ? 0 : 1, 0);
    // resolution: match saved w/h, else desktop default
    int cw = atoi_def(g_s.display_width, 0), ch = atoi_def(g_s.display_height, 0);
    int sel = 0;
    for (size_t i = 0; i < g_modes.size(); ++i)
        if (g_modes[i].first == cw && g_modes[i].second == ch) { sel = (int)i; break; }
    SendMessageW(g[ID_RES], CB_SETCURSEL, sel, 0);
    // sliders
    SendMessageW(g[ID_SPEED],  TBM_SETPOS, TRUE, std::clamp(atoi_def(g_s.game_speed, 75), 0, 100));
    SendMessageW(g[ID_SCROLL], TBM_SETPOS, TRUE, std::clamp(atoi_def(g_s.scroll_speed, 20), 4, 40));
    SendMessageW(g[ID_MUSIC],  TBM_SETPOS, TRUE, std::clamp(atoi_def(g_s.music_volume, 100), 0, 100));
    SendMessageW(g[ID_SFX],    TBM_SETPOS, TRUE, std::clamp(atoi_def(g_s.sfx_volume, 100), 0, 100));
    refresh_slider_labels();

    wchar_t path[MAX_PATH * 2];
    swprintf(path, MAX_PATH * 2, L"配置文件：%s", settings_file().wstring().c_str());
    label(dlg, path, 24, 516, 560, 18);
}

static bool save_from_ui(HWND dlg) {
    g_s.fullscreen      = getcheck(g[ID_FULLSCREEN]) ? "1" : "0";
    g_s.aspect          = getcheck(g[ID_SQUARE]) ? "square" : "crt";
    g_s.mouse_grab      = getcheck(g[ID_MOUSE]) ? "1" : "0";
    g_s.enhanced_movies = getcheck(g[ID_ENHANCED]) ? "1" : "0";
    g_s.play_full_intro = getcheck(g[ID_INTRO]) ? "1" : "0";
    g_s.lang = SendMessageW(g[ID_LANG], CB_GETCURSEL, 0, 0) == 0 ? "zh-cn" : "en";
    int r = (int)SendMessageW(g[ID_RES], CB_GETCURSEL, 0, 0);
    if (r >= 0 && r < (int)g_modes.size()) {
        g_s.display_width = narrow_i(g_modes[r].first);
        g_s.display_height = narrow_i(g_modes[r].second);
    }
    g_s.game_speed   = narrow_i(getslider(g[ID_SPEED]));
    g_s.scroll_speed = narrow_i(getslider(g[ID_SCROLL]));
    g_s.music_volume = narrow_i(getslider(g[ID_MUSIC]));
    g_s.sfx_volume   = narrow_i(getslider(g[ID_SFX]));
    std::error_code ec;
    g_s.save(settings_file());
    return !ec;
}

static void launch_game() {
    fs::path exe = game_exe();
    if (exe.empty()) {
        MessageBoxW(nullptr, L"未找到 d2k.exe。\n请把本启动器与 d2k.exe 放在同一目录。",
                    L"沙丘 2000 设置", MB_ICONWARNING);
        return;
    }
    ShellExecuteW(nullptr, L"open", exe.wstring().c_str(), nullptr,
                  exe.parent_path().wstring().c_str(), SW_SHOWNORMAL);
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                             OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
        if (!g_font) g_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

        label(h, L"沙丘 2000  ·  游戏设置", 24, 18, 560, 30);
        label(h, L"勾选开关、拖动滑块即可配置，无需命令行。", 24, 50, 560, 20);

        // group: switches
        add(h, L"Button", L"显示与开关", BS_GROUPBOX, 20, 80, 568, 152, 0);
        g[ID_FULLSCREEN] = checkbox(h, L"全屏运行", ID_FULLSCREEN, 40, 108, 250);
        g[ID_SQUARE]     = checkbox(h, L"方形像素画面（16:10）", ID_SQUARE, 300, 108, 270);
        g[ID_MOUSE]      = checkbox(h, L"鼠标锁定在窗口内", ID_MOUSE, 40, 140, 250);
        g[ID_ENHANCED]   = checkbox(h, L"增强版过场动画", ID_ENHANCED, 300, 140, 270);
        g[ID_INTRO]      = checkbox(h, L"播放完整开场动画", ID_INTRO, 40, 172, 250);

        // group: display + language
        add(h, L"Button", L"显示与语言", BS_GROUPBOX, 20, 240, 568, 92, 0);
        label(h, L"分辨率", 40, 268, 70);
        g[ID_RES] = combo(h, ID_RES, 110, 264, 220);
        label(h, L"语言", 350, 268, 50);
        g[ID_LANG] = combo(h, ID_LANG, 400, 264, 170);

        // group: sliders
        add(h, L"Button", L"速度", BS_GROUPBOX, 20, 340, 568, 162, 0);
        label(h, L"游戏速度", 40, 362, 76);
        g[ID_SPEED]  = slider(h, ID_SPEED, 120, 358, 380, 0, 100, 75);
        g[ID_SPEEDV] = add(h, L"Static", L"75", WS_BORDER | SS_CENTER, 508, 360, 56, 22, ID_SPEEDV);
        label(h, L"滚动速度", 40, 398, 76);
        g[ID_SCROLL]  = slider(h, ID_SCROLL, 120, 394, 380, 4, 40, 20);
        g[ID_SCROLLV] = add(h, L"Static", L"20", WS_BORDER | SS_CENTER, 508, 396, 56, 22, ID_SCROLLV);
        label(h, L"音乐音量", 40, 434, 76);
        g[ID_MUSIC]  = slider(h, ID_MUSIC, 120, 430, 380, 0, 100, 100);
        g[ID_MUSICV] = add(h, L"Static", L"100", WS_BORDER | SS_CENTER, 508, 432, 56, 22, ID_MUSICV);
        label(h, L"音效音量", 40, 470, 76);
        g[ID_SFX]  = slider(h, ID_SFX, 120, 466, 380, 0, 100, 100);
        g[ID_SFXV] = add(h, L"Static", L"100", WS_BORDER | SS_CENTER, 508, 468, 56, 22, ID_SFXV);

        // resolution modes + language items
        build_modes();
        for (auto& m : g_modes) {
            wchar_t s[64];
            if (m.first == 0) swprintf(s, 64, L"桌面默认");
            else swprintf(s, 64, L"%d x %d", m.first, m.second);
            SendMessageW(g[ID_RES], CB_ADDSTRING, 0, (LPARAM)s);
        }
        SendMessageW(g[ID_LANG], CB_ADDSTRING, 0, (LPARAM)L"简体中文");
        SendMessageW(g[ID_LANG], CB_ADDSTRING, 0, (LPARAM)L"English");

        // buttons
        add(h, L"Button", L"启动游戏", BS_DEFPUSHBUTTON | WS_TABSTOP, 20, 542, 180, 40, ID_LAUNCH);
        add(h, L"Button", L"保存设置", WS_TABSTOP, 214, 542, 160, 40, ID_SAVE);
        add(h, L"Button", L"退出", WS_TABSTOP, 388, 542, 200, 40, ID_QUIT);

        load_into_ui(h);
        return 0;
    }
    case WM_HSCROLL: {
        HWND t = (HWND)lp;
        if (t == g[ID_SPEED] || t == g[ID_SCROLL] || t == g[ID_MUSIC] || t == g[ID_SFX])
            refresh_slider_labels();
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_SAVE:
            save_from_ui(h);
            MessageBoxW(h, L"设置已保存。\n也可以直接双击 d2k.exe 启动游戏。", L"沙丘 2000 设置", MB_ICONINFORMATION);
            break;
        case ID_LAUNCH:
            save_from_ui(h);
            launch_game();
            break;
        case ID_QUIT:
            DestroyWindow(h);
            break;
        }
        return 0;
    case WM_DESTROY:
        if (g_font) DeleteObject(g_font);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSW wc{};
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.lpszClassName = L"D2KSettings";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassW(&wc);

    int cw = 608, ch = 618;
    RECT r{ 0, 0, cw, ch };
    AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX, FALSE, 0);
    int w = r.right - r.left, hgt = r.bottom - r.top;
    int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
    int y = (GetSystemMetrics(SM_CYSCREEN) - hgt) / 2;

    HWND win = CreateWindowExW(0, L"D2KSettings", L"沙丘 2000 设置",
        WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX,
        x, y, w, hgt, nullptr, nullptr, inst, nullptr);
    ShowWindow(win, SW_SHOW);
    UpdateWindow(win);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
