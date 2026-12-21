#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <uxtheme.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../core/Orchestrator.hpp"
#include "../core/Updater.hpp"
#include "../net/ExtensionBridge.hpp"
#include <curl/curl.h>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "ole32.lib")

namespace {

constexpr int IDI_APP_ICON = 101;
constexpr int TOOLBAR_H = 74;
constexpr int SIDEBAR_W = 220;
constexpr int SIDEBAR_HDR_H = 26;
constexpr int STATUSBAR_H = 26;

constexpr UINT WM_TRAYICON = WM_USER + 1;
constexpr UINT WM_NEW_DL_REQUEST = WM_USER + 2;
constexpr UINT_PTR TIMER_REFRESH_ID = 1;
constexpr UINT_PTR TIMER_POPOUT_ID = 2;

constexpr int IDC_LISTVIEW = 101;
constexpr int IDC_SIDEBAR = 102;
constexpr int IDC_SEARCH = 103;
constexpr int IDC_STATUSBAR = 104;
constexpr int IDC_SIDEBAR_HDR = 105;

// Toolbar button IDs
constexpr int IDC_BTN_ADD_URL = 110;
constexpr int IDC_BTN_TORRENT = 111;
constexpr int IDC_BTN_RESUME = 112;
constexpr int IDC_BTN_STOP = 113;
constexpr int IDC_BTN_STOP_ALL = 114;
constexpr int IDC_BTN_DELETE = 115;
constexpr int IDC_BTN_DELETE_COMP = 116;
constexpr int IDC_BTN_OPEN_FOLDER = 117;
constexpr int IDC_BTN_OPTIONS = 118;
constexpr int IDC_BTN_EXTENSION = 119;
constexpr int IDC_BTN_AUTOSTART = 120;
constexpr int IDC_BTN_UPDATE = 121;

// Tray & Context Menu IDs
constexpr int IDM_TRAY_SHOW = 201;
constexpr int IDM_TRAY_EXIT = 202;
constexpr int IDM_CTX_OPEN_FILE = 210;
constexpr int IDM_CTX_OPEN_FOLDER = 211;
constexpr int IDM_CTX_RESUME = 212;
constexpr int IDM_CTX_PAUSE = 213;
constexpr int IDM_CTX_RESTART = 214;
constexpr int IDM_CTX_COPY_URL = 215;
constexpr int IDM_CTX_DELETE = 216;
constexpr int IDM_CTX_DELETE_FILE = 217;

// Add URL dialog controls
constexpr int IDC_DLG_EDIT_URL = 301;
constexpr int IDC_DLG_OK = 302;
constexpr int IDC_DLG_CANCEL = 303;

// Popout window controls
constexpr int IDC_POP_PAUSE = 401;
constexpr int IDC_POP_CANCEL = 402;
constexpr int IDC_POP_OPEN_FOLDER = 403;

// Options dialog controls
constexpr int IDC_OPT_TAB = 500;
constexpr int IDC_OPT_DIR = 501;
constexpr int IDC_OPT_BROWSE = 502;
constexpr int IDC_OPT_MAXCONN = 503;
constexpr int IDC_OPT_AUTOSTART = 504;
constexpr int IDC_OPT_AUTOSUGGEST = 505;
constexpr int IDC_OPT_AUTORETRY = 506;
constexpr int IDC_OPT_AUTOREMOVE = 507;
constexpr int IDC_OPT_METHOD = 508;
constexpr int IDC_OPT_QUALITY = 509;
constexpr int IDC_OPT_CHECKUPD = 510;
constexpr int IDC_OPT_SAVE = 511;
constexpr int IDC_OPT_CANCEL = 512;
constexpr int IDC_OPT_GETEXT = 513;
constexpr int IDC_OPT_FILETYPES = 514;
constexpr int IDC_OPT_RESETTYPES = 515;
constexpr int IDC_OPT_COOKIES = 516;
constexpr int IDC_OPT_DOMAINS = 517;
constexpr int IDC_OPT_RESETSITES = 518;
constexpr int IDC_OPT_YTDLP = 519;
constexpr int IDC_OPT_FFMPEG = 520;

// Confirmation dialog controls
constexpr int IDC_CONF_FN = 601;
constexpr int IDC_CONF_DIR = 602;
constexpr int IDC_CONF_BROWSE = 603;
constexpr int IDC_CONF_START = 604;
constexpr int IDC_CONF_LATER = 605;
constexpr int IDC_CONF_CANCEL = 606;

enum class FilterMode {
    All = 0,
    Compressed = 1,
    Documents = 2,
    Audio = 3,
    Programs = 4,
    Video = 5,
    Torrents = 6,
    Unfinished = 100,
    Finished = 101
};

struct SidebarRow {
    FilterMode filter;
    const wchar_t* label;
    COLORREF iconColor;
    bool indented;
    int count;
};

struct ToolbarBtnSpec {
    int id;
    const wchar_t* label;
    COLORREF accentColor;
};

struct PendingConfirmData {
    std::string id;
    std::string url;
    std::string filename;
    std::string destDir;
};

HWND g_hwnd = nullptr;
HWND g_listView = nullptr;
HWND g_sidebar = nullptr;
HWND g_sidebarHdr = nullptr;
HWND g_searchBox = nullptr;
HWND g_statusBar = nullptr;
std::vector<HWND> g_toolbarBtns;
HFONT g_fontRegular = nullptr;
HFONT g_fontSemibold = nullptr;
HFONT g_fontSmall = nullptr;
HFONT g_fontBold = nullptr;
HBRUSH g_sidebarBrush = nullptr;
HBRUSH g_toolbarBrush = nullptr;
HICON g_appIconBig = nullptr;
HICON g_appIconSmall = nullptr;
NOTIFYICONDATAW g_nid{};
ULONG_PTR g_gdiplusToken = 0;

std::shared_ptr<turbobond::Orchestrator> g_orchestrator;
std::unique_ptr<turbobond::ExtensionBridge> g_bridge;
std::vector<turbobond::DownloadRecord> g_allDownloads;
std::vector<turbobond::DownloadRecord> g_displayed;
std::vector<turbobond::DownloadRecord> g_lastRendered;
FilterMode g_activeFilter = FilterMode::All;
std::wstring g_searchQuery;
std::unordered_set<std::string> g_seenIds;
bool g_firstLoad = true;
std::string g_pane1 = "Total: 0 files";
std::string g_pane2 = "Active: 0 downloading";
std::string g_pane3 = "Speed: 0.00 MB/s";
std::string g_pane4 = "Bonded: Auto";

SidebarRow g_sidebarRows[] = {
    { FilterMode::All,        L"All Downloads", RGB(0, 112, 245),  false, 0 },
    { FilterMode::Compressed, L"Compressed",    RGB(245, 145, 25), true,  0 },
    { FilterMode::Documents,  L"Documents",     RGB(35, 130, 245), true,  0 },
    { FilterMode::Audio,      L"Audio",         RGB(175, 82, 222), true,  0 },
    { FilterMode::Programs,   L"Programs",      RGB(45, 175, 210), true,  0 },
    { FilterMode::Video,      L"Video",         RGB(235, 70, 80),  true,  0 },
    { FilterMode::Torrents,   L"Torrents",      RGB(40, 185, 85),  true,  0 },
    { FilterMode::Unfinished, L"Unfinished",    RGB(245, 145, 25), false, 0 },
    { FilterMode::Finished,   L"Finished",      RGB(40, 185, 85),  false, 0 }
};

ToolbarBtnSpec g_toolbarSpecs[] = {
    { IDC_BTN_ADD_URL,     L"Add URL",      RGB(40, 185, 85) },
    { IDC_BTN_TORRENT,     L"Torrent",      RGB(145, 85, 225) },
    { IDC_BTN_RESUME,      L"Resume",       RGB(40, 185, 85) },
    { IDC_BTN_STOP,        L"Stop",         RGB(245, 120, 30) },
    { IDC_BTN_STOP_ALL,    L"Stop All",     RGB(225, 55, 65) },
    { IDC_BTN_DELETE,      L"Delete",       RGB(115, 125, 140) },
    { IDC_BTN_DELETE_COMP, L"Delete Comp.", RGB(225, 55, 65) },
    { IDC_BTN_OPEN_FOLDER, L"Open Folder",  RGB(40, 130, 240) },
    { IDC_BTN_OPTIONS,     L"Options",      RGB(125, 95, 225) },
    { IDC_BTN_EXTENSION,   L"Extension",    RGB(38, 140, 242) },
    { IDC_BTN_AUTOSTART,   L"Auto: ON",     RGB(40, 185, 85) },
    { IDC_BTN_UPDATE,      L"Updates",      RGB(40, 130, 240) }
};

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (len <= 0) return L"";
    std::wstring w(static_cast<size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), len);
    return w;
}

std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";
    std::string s(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), len, nullptr, nullptr);
    return s;
}

std::wstring browse_for_folder(HWND owner, const wchar_t* title) {
    BROWSEINFOW bi{};
    bi.hwndOwner = owner;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_USENEWUI;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return L"";
    wchar_t path[MAX_PATH] = {0};
    std::wstring result;
    if (SHGetPathFromIDListW(pidl, path)) {
        result = path;
    }
    CoTaskMemFree(pidl);
    return result;
}

std::wstring format_size(int64_t bytes) {
    if (bytes <= 0) return L"--";
    wchar_t buf[64];
    double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    swprintf(buf, 64, L"%.2f MB", mb);
    return buf;
}

std::wstring format_speed(int64_t bps, const std::string& status) {
    if (status == "completed" || status == "paused" || status == "error") return L"--";
    wchar_t buf[64];
    double kbps = static_cast<double>(bps) / 1024.0;
    if (kbps >= 1024.0) {
        swprintf(buf, 64, L"%.2f MB/sec", kbps / 1024.0);
    } else {
        swprintf(buf, 64, L"%.1f KB/sec", kbps);
    }
    return buf;
}

void register_native_messaging_hosts() {
    wchar_t self_path[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, self_path, MAX_PATH);
    std::filesystem::path exe_dir = std::filesystem::path(self_path).parent_path();
    std::filesystem::path host_exe = exe_dir / L"udm_native_host.exe";
    if (!std::filesystem::exists(host_exe)) return;

    const char* local_app = std::getenv("LOCALAPPDATA");
    std::filesystem::path data_dir = local_app
        ? (std::filesystem::path(local_app) / "Universal Download Manager")
        : exe_dir;
    std::error_code ec;
    std::filesystem::create_directories(data_dir, ec);

    std::string host_path_json;
    for (char c : host_exe.string()) {
        if (c == '\\') host_path_json += "\\\\";
        else host_path_json += c;
    }

    std::filesystem::path chromium_manifest = data_dir / "com.sirradudes.udm.host.json";
    {
        std::ofstream ofs(chromium_manifest, std::ios::trunc);
        ofs << "{\n"
            << "  \"name\": \"com.sirradudes.udm.host\",\n"
            << "  \"description\": \"Universal Download Manager Native Host\",\n"
            << "  \"path\": \"" << host_path_json << "\",\n"
            << "  \"type\": \"stdio\",\n"
            << "  \"allowed_origins\": [\n"
            << "    \"chrome-extension://pinlfkajilcmflfpjjbbgbhfgdblomge/\"\n"
            << "  ]\n"
            << "}\n";
    }

    const wchar_t* reg_paths[] = {
        L"Software\\Google\\Chrome\\NativeMessagingHosts\\com.sirradudes.udm.host",
        L"Software\\Microsoft\\Edge\\NativeMessagingHosts\\com.sirradudes.udm.host",
        L"Software\\BraveSoftware\\Brave-Browser\\NativeMessagingHosts\\com.sirradudes.udm.host"
    };
    std::wstring manifest_w = chromium_manifest.wstring();
    for (const wchar_t* subkey : reg_paths) {
        HKEY hKey = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
            RegSetValueExW(hKey, nullptr, 0, REG_SZ,
                           reinterpret_cast<const BYTE*>(manifest_w.c_str()),
                           static_cast<DWORD>((manifest_w.size() + 1) * sizeof(wchar_t)));
            RegCloseKey(hKey);
        }
    }
}

void draw_round_rect(Gdiplus::Graphics& g, Gdiplus::RectF rect, float radius, const Gdiplus::Brush* fill, const Gdiplus::Pen* stroke = nullptr) {
    Gdiplus::GraphicsPath path;
    float d = radius * 2.0f;
    path.AddArc(rect.X, rect.Y, d, d, 180, 90);
    path.AddArc(rect.X + rect.Width - d, rect.Y, d, d, 270, 90);
    path.AddArc(rect.X + rect.Width - d, rect.Y + rect.Height - d, d, d, 0, 90);
    path.AddArc(rect.X, rect.Y + rect.Height - d, d, d, 90, 90);
    path.CloseFigure();
    if (fill) g.FillPath(fill, &path);
    if (stroke) g.DrawPath(stroke, &path);
}

// Crisp GDI+ Vector Icons for Toolbar
void draw_toolbar_vector_icon(Gdiplus::Graphics& g, int id, float cx, float cy, Gdiplus::Color col) {
    Gdiplus::Pen pen(col, 2.2f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::SolidBrush br(col);

    switch (id) {
        case IDC_BTN_ADD_URL: {
            g.DrawLine(&pen, cx - 7.0f, cy, cx + 7.0f, cy);
            g.DrawLine(&pen, cx, cy - 7.0f, cx, cy + 7.0f);
            break;
        }
        case IDC_BTN_TORRENT: {
            // Downward arrow into tray
            g.DrawLine(&pen, cx, cy - 7.0f, cx, cy + 3.0f);
            g.DrawLine(&pen, cx - 4.5f, cy - 1.5f, cx, cy + 3.0f);
            g.DrawLine(&pen, cx + 4.5f, cy - 1.5f, cx, cy + 3.0f);
            g.DrawLine(&pen, cx - 6.5f, cy + 6.5f, cx + 6.5f, cy + 6.5f);
            break;
        }
        case IDC_BTN_RESUME: {
            Gdiplus::PointF pts[3] = {
                { cx - 4.5f, cy - 6.5f },
                { cx + 7.0f, cy },
                { cx - 4.5f, cy + 6.5f }
            };
            g.FillPolygon(&br, pts, 3);
            break;
        }
        case IDC_BTN_STOP: {
            Gdiplus::RectF r(cx - 5.5f, cy - 5.5f, 11.0f, 11.0f);
            draw_round_rect(g, r, 2.0f, &br);
            break;
        }
        case IDC_BTN_STOP_ALL: {
            // Octagon / double pause bars
            Gdiplus::RectF r1(cx - 5.5f, cy - 6.0f, 4.0f, 12.0f);
            Gdiplus::RectF r2(cx + 1.5f, cy - 6.0f, 4.0f, 12.0f);
            draw_round_rect(g, r1, 1.5f, &br);
            draw_round_rect(g, r2, 1.5f, &br);
            break;
        }
        case IDC_BTN_DELETE:
        case IDC_BTN_DELETE_COMP: {
            // Trash can
            g.DrawLine(&pen, cx - 6.5f, cy - 4.5f, cx + 6.5f, cy - 4.5f);
            g.DrawLine(&pen, cx - 2.5f, cy - 7.0f, cx + 2.5f, cy - 7.0f);
            Gdiplus::PointF body[4] = {
                { cx - 5.0f, cy - 4.5f }, { cx + 5.0f, cy - 4.5f },
                { cx + 4.0f, cy + 7.0f }, { cx - 4.0f, cy + 7.0f }
            };
            g.DrawPolygon(&pen, body, 4);
            g.DrawLine(&pen, cx - 1.5f, cy - 1.5f, cx - 1.5f, cy + 4.0f);
            g.DrawLine(&pen, cx + 1.5f, cy - 1.5f, cx + 1.5f, cy + 4.0f);
            break;
        }
        case IDC_BTN_OPEN_FOLDER: {
            // Folder outline
            Gdiplus::PointF pts[6] = {
                { cx - 7.5f, cy - 5.5f }, { cx - 2.0f, cy - 5.5f },
                { cx, cy - 3.0f }, { cx + 7.5f, cy - 3.0f },
                { cx + 7.5f, cy + 6.0f }, { cx - 7.5f, cy + 6.0f }
            };
            g.FillPolygon(&br, pts, 6);
            break;
        }
        case IDC_BTN_OPTIONS: {
            // Gear cog
            Gdiplus::Pen gpen(col, 2.4f);
            g.DrawEllipse(&gpen, cx - 4.5f, cy - 4.5f, 9.0f, 9.0f);
            for (int a = 0; a < 8; ++a) {
                float rad = a * 3.14159f / 4.0f;
                g.DrawLine(&pen, cx + cosf(rad) * 5.2f, cy + sinf(rad) * 5.2f,
                           cx + cosf(rad) * 7.8f, cy + sinf(rad) * 7.8f);
            }
            break;
        }
        case IDC_BTN_EXTENSION: {
            // Puzzle piece / browser extension icon
            Gdiplus::RectF r(cx - 6.0f, cy - 5.0f, 11.0f, 11.0f);
            draw_round_rect(g, r, 2.0f, nullptr, &pen);
            g.FillEllipse(&br, cx - 2.2f, cy - 8.2f, 4.4f, 4.4f);
            g.FillEllipse(&br, cx + 3.2f, cy - 1.7f, 4.4f, 4.4f);
            break;
        }
        case IDC_BTN_AUTOSTART: {
            // Lightning bolt
            Gdiplus::PointF pts[6] = {
                { cx + 1.5f, cy - 8.0f }, { cx - 5.5f, cy + 0.5f },
                { cx - 0.5f, cy + 0.5f }, { cx - 2.5f, cy + 8.0f },
                { cx + 5.5f, cy - 0.5f }, { cx + 0.5f, cy - 0.5f }
            };
            g.FillPolygon(&br, pts, 6);
            break;
        }
        case IDC_BTN_UPDATE: {
            // Circular refresh arrow
            g.DrawArc(&pen, cx - 6.0f, cy - 6.0f, 12.0f, 12.0f, 30.0f, 290.0f);
            g.DrawLine(&pen, cx + 5.0f, cy - 5.5f, cx + 5.5f, cy - 1.0f);
            g.DrawLine(&pen, cx + 5.0f, cy - 5.5f, cx + 1.0f, cy - 4.5f);
            break;
        }
    }
}

// Crisp GDI+ Vector Icons for Sidebar Categories
void draw_sidebar_vector_icon(Gdiplus::Graphics& g, FilterMode f, float cx, float cy, Gdiplus::Color col) {
    Gdiplus::Pen pen(col, 1.6f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    Gdiplus::SolidBrush br(col);

    switch (f) {
        case FilterMode::All: {
            Gdiplus::RectF r(cx - 4.5f, cy - 3.5f, 9.0f, 7.0f);
            draw_round_rect(g, r, 1.5f, &br);
            break;
        }
        case FilterMode::Compressed: {
            Gdiplus::RectF r(cx - 4.0f, cy - 4.5f, 8.0f, 9.0f);
            draw_round_rect(g, r, 1.2f, nullptr, &pen);
            g.DrawLine(&pen, cx, cy - 4.5f, cx, cy + 4.5f);
            break;
        }
        case FilterMode::Documents: {
            Gdiplus::RectF r(cx - 3.8f, cy - 4.5f, 7.6f, 9.0f);
            draw_round_rect(g, r, 1.0f, nullptr, &pen);
            g.DrawLine(&pen, cx - 1.8f, cy - 1.5f, cx + 1.8f, cy - 1.5f);
            g.DrawLine(&pen, cx - 1.8f, cy + 1.5f, cx + 1.8f, cy + 1.5f);
            break;
        }
        case FilterMode::Audio: {
            g.FillEllipse(&br, cx - 3.5f, cy + 1.0f, 3.5f, 3.5f);
            g.DrawLine(&pen, cx - 0.5f, cy + 2.5f, cx - 0.5f, cy - 4.0f);
            g.DrawLine(&pen, cx - 0.5f, cy - 4.0f, cx + 3.5f, cy - 2.5f);
            break;
        }
        case FilterMode::Programs: {
            Gdiplus::RectF r(cx - 4.0f, cy - 4.0f, 8.0f, 8.0f);
            draw_round_rect(g, r, 1.5f, nullptr, &pen);
            g.DrawLine(&pen, cx - 4.0f, cy - 1.0f, cx + 4.0f, cy - 1.0f);
            break;
        }
        case FilterMode::Video: {
            Gdiplus::PointF pts[3] = {
                { cx - 2.5f, cy - 3.8f },
                { cx + 4.2f, cy },
                { cx - 2.5f, cy + 3.8f }
            };
            g.FillPolygon(&br, pts, 3);
            break;
        }
        case FilterMode::Torrents: {
            g.DrawLine(&pen, cx, cy - 4.0f, cx, cy + 3.5f);
            g.DrawLine(&pen, cx - 3.0f, cy + 0.5f, cx, cy + 3.5f);
            g.DrawLine(&pen, cx + 3.0f, cy + 0.5f, cx, cy + 3.5f);
            break;
        }
        case FilterMode::Unfinished: {
            g.DrawLine(&pen, cx, cy - 4.0f, cx, cy + 3.0f);
            g.DrawLine(&pen, cx - 2.8f, cy + 0.5f, cx, cy + 3.0f);
            g.DrawLine(&pen, cx + 2.8f, cy + 0.5f, cx, cy + 3.0f);
            break;
        }
        case FilterMode::Finished: {
            g.DrawLine(&pen, cx - 3.5f, cy, cx - 0.8f, cy + 3.0f);
            g.DrawLine(&pen, cx - 0.8f, cy + 3.0f, cx + 4.0f, cy - 3.0f);
            break;
        }
    }
}

// IDM-style Popout Progress Window
struct PopoutState {
    HWND hwnd{nullptr};
    std::string downloadId;
    HWND pauseBtn{nullptr};
    HWND cancelBtn{nullptr};
    HWND openFolderBtn{nullptr};
};
std::unordered_map<std::string, PopoutState> g_popouts;

void open_popout_window(const std::string& dlId);
void refresh_downloads_ui(bool forceReload);
void update_autostart_button_label();

void update_popout_window(PopoutState& st) {
    if (!st.hwnd || !IsWindow(st.hwnd) || !g_orchestrator) return;
    InvalidateRect(st.hwnd, nullptr, FALSE);
    auto dls = g_orchestrator->get_all_downloads();
    for (const auto& dl : dls) {
        if (dl.id == st.downloadId) {
            wchar_t title[256];
            swprintf(title, 256, L"%.0f%% %s", dl.progress, utf8_to_wide(dl.filename).c_str());
            SetWindowTextW(st.hwnd, title);
            if (dl.status == "completed") {
                EnableWindow(st.pauseBtn, FALSE);
                SetWindowTextW(st.cancelBtn, L"Close");
                ShowWindow(st.openFolderBtn, SW_SHOW);
            } else if (dl.status == "paused") {
                EnableWindow(st.pauseBtn, TRUE);
                SetWindowTextW(st.pauseBtn, L"Resume");
                SetWindowTextW(st.cancelBtn, L"Close");
                ShowWindow(st.openFolderBtn, SW_HIDE);
            } else {
                EnableWindow(st.pauseBtn, TRUE);
                SetWindowTextW(st.pauseBtn, L"Pause");
                SetWindowTextW(st.cancelBtn, L"Cancel");
                ShowWindow(st.openFolderBtn, SW_HIDE);
            }
            break;
        }
    }
}

LRESULT CALLBACK PopoutWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    std::string* idPtr = reinterpret_cast<std::string*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            idPtr = reinterpret_cast<std::string*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(idPtr));

            HWND openBtn = CreateWindowW(L"BUTTON", L"Open Folder", WS_CHILD | BS_PUSHBUTTON,
                                         20, 198, 105, 28, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_POP_OPEN_FOLDER)), nullptr, nullptr);
            HWND pauseBtn = CreateWindowW(L"BUTTON", L"Pause", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                          335, 198, 82, 28, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_POP_PAUSE)), nullptr, nullptr);
            HWND cancelBtn = CreateWindowW(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                           425, 198, 82, 28, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_POP_CANCEL)), nullptr, nullptr);
            if (g_fontRegular) {
                SendMessageW(openBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
                SendMessageW(pauseBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
                SendMessageW(cancelBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
            }
            if (idPtr) {
                g_popouts[*idPtr].pauseBtn = pauseBtn;
                g_popouts[*idPtr].cancelBtn = cancelBtn;
                g_popouts[*idPtr].openFolderBtn = openBtn;
            }
            SetTimer(hwnd, TIMER_POPOUT_ID, 250, nullptr);
            return 0;
        }
        case WM_TIMER:
            if (wp == TIMER_POPOUT_ID && idPtr) {
                auto it = g_popouts.find(*idPtr);
                if (it != g_popouts.end()) update_popout_window(it->second);
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ oldBmp = SelectObject(mem, bmp);

            HBRUSH bg = CreateSolidBrush(RGB(248, 249, 251));
            FillRect(mem, &rc, bg);
            DeleteObject(bg);

            turbobond::DownloadRecord rec{};
            bool found = false;
            if (idPtr && g_orchestrator) {
                for (const auto& dl : g_orchestrator->get_all_downloads()) {
                    if (dl.id == *idPtr) {
                        rec = dl;
                        found = true;
                        break;
                    }
                }
            }

            SetBkMode(mem, TRANSPARENT);
            if (found) {
                SelectObject(mem, g_fontRegular);
                SetTextColor(mem, RGB(60, 65, 75));
                RECT urlRc{ 20, 16, 510, 36 };
                std::wstring wurl = utf8_to_wide(rec.source_url);
                DrawTextW(mem, wurl.c_str(), -1, &urlRc, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

                const wchar_t* labels[] = { L"Status", L"File size", L"Downloaded", L"Transfer rate", L"Time left" };
                std::wstring statusVal = (rec.status == "completed") ? L"Complete" :
                                         (rec.status == "paused") ? L"Paused" :
                                         (rec.status == "error") ? L"Error" : L"Receiving data...";
                std::wstring sizeVal = format_size(rec.total_size);
                wchar_t dlBuf[96];
                swprintf(dlBuf, 96, L"%.3f MB ( %.2f %% )", static_cast<double>(rec.downloaded_size) / (1024.0 * 1024.0), rec.progress);
                std::wstring speedVal = format_speed(rec.speed_bps, rec.status);
                std::wstring etaVal = utf8_to_wide(rec.eta.empty() ? "--:--:--" : rec.eta);
                std::wstring vals[] = { statusVal, sizeVal, dlBuf, speedVal, etaVal };

                for (int r = 0; r < 5; ++r) {
                    int y = 46 + r * 22;
                    SelectObject(mem, g_fontRegular);
                    SetTextColor(mem, RGB(100, 108, 120));
                    RECT lrc{ 20, y, 130, y + 20 };
                    DrawTextW(mem, labels[r], -1, &lrc, DT_LEFT | DT_SINGLELINE);

                    SelectObject(mem, (r == 0) ? g_fontSemibold : g_fontRegular);
                    SetTextColor(mem, (r == 0 && rec.status == "completed") ? RGB(24, 168, 72) :
                                      (r == 0 && rec.status == "downloading") ? RGB(0, 102, 235) :
                                      (r == 0 && rec.status == "error") ? RGB(215, 45, 55) : RGB(30, 34, 42));
                    RECT vrc{ 140, y, 510, y + 20 };
                    DrawTextW(mem, vals[r].c_str(), -1, &vrc, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
                }

                Gdiplus::Graphics g(mem);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                Gdiplus::RectF track(20.0f, 164.0f, 488.0f, 18.0f);
                Gdiplus::SolidBrush trackBr(Gdiplus::Color(225, 229, 235));
                draw_round_rect(g, track, 6.0f, &trackBr);

                float pct = std::clamp(static_cast<float>(rec.progress), 0.0f, 100.0f);
                if (pct > 0.0f) {
                    float fillW = std::max(12.0f, track.Width * (pct / 100.0f));
                    Gdiplus::RectF fill(track.X, track.Y, fillW, track.Height);
                    Gdiplus::SolidBrush fillBr(rec.status == "completed"
                        ? Gdiplus::Color(24, 184, 82)
                        : Gdiplus::Color(0, 122, 255));
                    draw_round_rect(g, fill, 6.0f, &fillBr);
                }
                SelectObject(mem, g_fontSemibold);
                SetTextColor(mem, pct > 45.0f ? RGB(255, 255, 255) : RGB(40, 45, 55));
                wchar_t pctText[32];
                swprintf(pctText, 32, L"%.1f%%", pct);
                RECT trc{ 20, 164, 508, 182 };
                DrawTextW(mem, pctText, -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, oldBmp);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_COMMAND: {
            int cid = LOWORD(wp);
            if (!idPtr || !g_orchestrator) break;
            if (cid == IDC_POP_PAUSE) {
                for (const auto& dl : g_orchestrator->get_all_downloads()) {
                    if (dl.id == *idPtr) {
                        if (dl.status == "paused") g_orchestrator->resume_download(*idPtr);
                        else g_orchestrator->pause_download(*idPtr);
                        break;
                    }
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (cid == IDC_POP_CANCEL) {
                bool completed = false;
                for (const auto& dl : g_orchestrator->get_all_downloads()) {
                    if (dl.id == *idPtr && dl.status == "completed") { completed = true; break; }
                }
                if (!completed) g_orchestrator->pause_download(*idPtr);
                DestroyWindow(hwnd);
            } else if (cid == IDC_POP_OPEN_FOLDER) {
                for (const auto& dl : g_orchestrator->get_all_downloads()) {
                    if (dl.id == *idPtr) {
                        ShellExecuteW(nullptr, L"open", utf8_to_wide(dl.destination_dir).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                        break;
                    }
                }
            }
            return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd, TIMER_POPOUT_ID);
            if (idPtr) {
                g_popouts.erase(*idPtr);
                delete idPtr;
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void open_popout_window(const std::string& dlId) {
    auto it = g_popouts.find(dlId);
    if (it != g_popouts.end() && IsWindow(it->second.hwnd)) {
        ShowWindow(it->second.hwnd, SW_RESTORE);
        SetForegroundWindow(it->second.hwnd);
        return;
    }
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = PopoutWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = g_appIconBig ? g_appIconBig : LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = g_appIconSmall ? g_appIconSmall : wc.hIcon;
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = L"UDMPopoutWindow";
        RegisterClassExW(&wc);
        reg = true;
    }
    PopoutState st;
    st.downloadId = dlId;
    g_popouts[dlId] = st;
    auto* idCopy = new std::string(dlId);
    HWND h = CreateWindowExW(0, L"UDMPopoutWindow", L"0% Download",
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE,
                             CW_USEDEFAULT, CW_USEDEFAULT, 540, 275,
                             nullptr, nullptr, GetModuleHandleW(nullptr), idCopy);
    g_popouts[dlId].hwnd = h;
    update_popout_window(g_popouts[dlId]);
}

// Browser Extension setup (copies bundled extension\ or downloads udm-extension.zip from GitHub Releases)
void on_download_extension_clicked(HWND parent) {
    std::thread([parent]() {
        wchar_t userProfile[MAX_PATH] = {0};
        DWORD upLen = GetEnvironmentVariableW(L"USERPROFILE", userProfile, MAX_PATH);
        std::filesystem::path baseDir = (upLen > 0)
            ? std::filesystem::path(userProfile) / L"Downloads" / L"UDM Downloads"
            : std::filesystem::temp_directory_path();
        std::filesystem::path extDir = baseDir / L"Extension";
        std::filesystem::path manifestPath = extDir / L"manifest.json";

        std::error_code ec;
        std::filesystem::create_directories(extDir, ec);

        // 1. Check if bundled extension\ exists next to UDM.exe
        if (!std::filesystem::exists(manifestPath, ec)) {
            wchar_t exePath[MAX_PATH] = {0};
            GetModuleFileNameW(nullptr, exePath, MAX_PATH);
            std::filesystem::path bundled = std::filesystem::path(exePath).parent_path() / L"extension";
            if (std::filesystem::exists(bundled / L"manifest.json", ec)) {
                std::filesystem::copy(bundled, extDir,
                    std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ec);
            }
        }

        // 2. Otherwise download udm-extension.zip from GitHub Releases and extract
        if (!std::filesystem::exists(manifestPath, ec)) {
            std::filesystem::path zipPath = std::filesystem::temp_directory_path() / L"udm-extension.zip";
            std::string zipUtf8 = wide_to_utf8(zipPath.wstring());
            FILE* fp = _wfopen(zipPath.c_str(), L"wb");
            bool downloaded = false;
            if (fp) {
                CURL* curl = curl_easy_init();
                if (curl) {
                    const char* url = "https://github.com/barrybhullar/Universal-Download-Manager/releases/latest/download/udm-extension.zip";
                    curl_easy_setopt(curl, CURLOPT_URL, url);
                    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
                    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
                    curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
                    curl_easy_setopt(curl, CURLOPT_USERAGENT, "UDM-Windows/2.2.9");
                    curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);
                    CURLcode res = curl_easy_perform(curl);
                    long code = 0;
                    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
                    curl_easy_cleanup(curl);
                    downloaded = (res == CURLE_OK && code >= 200 && code < 400);
                }
                fclose(fp);
            }

            if (downloaded) {
                std::wstring psCmd = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -Command \"Expand-Archive -Path '"
                    + zipPath.wstring() + L"' -DestinationPath '" + extDir.wstring() + L"' -Force\"";
                STARTUPINFOW si{};
                si.cb = sizeof(si);
                si.dwFlags = STARTF_USESHOWWINDOW;
                si.wShowWindow = SW_HIDE;
                PROCESS_INFORMATION pi{};
                std::vector<wchar_t> cmdBuf(psCmd.begin(), psCmd.end());
                cmdBuf.push_back(L'\0');
                if (CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                    WaitForSingleObject(pi.hProcess, 30000);
                    CloseHandle(pi.hProcess);
                    CloseHandle(pi.hThread);
                }
                std::filesystem::remove(zipPath, ec);
            }
        }

        if (std::filesystem::exists(manifestPath, ec)) {
            ShellExecuteW(nullptr, L"open", extDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            std::wstring msg = L"Browser Extension folder is ready:\n" + extDir.wstring() +
                L"\n\nChrome / Brave / Edge:\n"
                L"1. Open chrome://extensions (or edge://extensions)\n"
                L"2. Enable 'Developer mode' (top-right)\n"
                L"3. Click 'Load unpacked' and select the Extension folder.\n\n"
                L"Firefox:\n"
                L"1. Open about:debugging#/runtime/this-firefox\n"
                L"2. Click 'Load Temporary Add-on...' and select manifest.json.";
            MessageBoxW(parent, msg.c_str(), L"UDM Browser Extension Ready", MB_OK | MB_ICONINFORMATION);
        } else {
            ShellExecuteW(nullptr, L"open", L"https://github.com/barrybhullar/Universal-Download-Manager/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
            MessageBoxW(parent,
                L"Could not download udm-extension.zip automatically.\nOpened GitHub Releases in your browser so you can download it manually.",
                L"UDM Browser Extension", MB_OK | MB_ICONWARNING);
        }
    }).detach();
}

// Options / Preferences Window (6-tab parity with macOS PreferencesWindow)
void show_options_dialog(HWND parent) {
    if (!g_orchestrator) return;
    struct OptionsDlgState {
        HWND tabCtrl = nullptr;
        std::vector<HWND> tabs[6];
        int activeTab = 0;
    };

    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
            auto* st = reinterpret_cast<OptionsDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            auto switchTab = [&](int idx) {
                if (!st || idx < 0 || idx >= 6) return;
                st->activeTab = idx;
                for (int t = 0; t < 6; ++t) {
                    int cmd = (t == idx) ? SW_SHOW : SW_HIDE;
                    for (HWND h : st->tabs[t]) ShowWindow(h, cmd);
                }
            };

            switch (msg) {
                case WM_CREATE: {
                    st = new OptionsDlgState();
                    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
                    auto s = g_orchestrator->get_settings();

                    st->tabCtrl = CreateWindowExW(0, WC_TABCONTROLW, L"",
                        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                        12, 10, 616, 368, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_TAB)), nullptr, nullptr);
                    if (g_fontRegular) SendMessageW(st->tabCtrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);

                    const wchar_t* tabNames[6] = {
                        L"General", L"Connection & Bonding", L"Save To",
                        L"Downloads", L"File Types", L"Streaming & Sites"
                    };
                    for (int i = 0; i < 6; ++i) {
                        TCITEMW tie{};
                        tie.mask = TCIF_TEXT;
                        tie.pszText = const_cast<wchar_t*>(tabNames[i]);
                        TabCtrl_InsertItem(st->tabCtrl, i, &tie);
                    }

                    auto addCtrl = [&](int tab, HWND h) {
                        if (g_fontRegular) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
                        st->tabs[tab].push_back(h);
                        return h;
                    };
                    auto mkLbl = [&](int tab, const wchar_t* text, int x, int y, int w, int h = 20) {
                        return addCtrl(tab, CreateWindowW(L"STATIC", text, WS_CHILD, x, y, w, h, hwnd, nullptr, nullptr, nullptr));
                    };
                    auto mkChk = [&](int tab, int id, const wchar_t* text, int x, int y, int w, bool checked) {
                        HWND c = addCtrl(tab, CreateWindowW(L"BUTTON", text, WS_CHILD | BS_AUTOCHECKBOX,
                            x, y, w, 22, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), nullptr, nullptr));
                        SendMessageW(c, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
                        return c;
                    };

                    // --- Tab 0: General ---
                    mkLbl(0, L"Default Download Folder:", 28, 52, 175);
                    addCtrl(0, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", utf8_to_wide(s.default_download_dir).c_str(),
                        WS_CHILD | ES_AUTOHSCROLL, 205, 49, 315, 24, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_DIR)), nullptr, nullptr));
                    addCtrl(0, CreateWindowW(L"BUTTON", L"Browse...", WS_CHILD, 528, 48, 82, 26,
                        hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_BROWSE)), nullptr, nullptr));

                    mkChk(0, IDC_OPT_AUTOSTART, L"Auto-Start Downloads without confirmation dialog", 28, 90, 520, s.auto_start_downloads);

                    mkLbl(0, L"Browser Integration:", 28, 134, 175);
                    addCtrl(0, CreateWindowW(L"BUTTON", L"Download / Setup Browser Extension", WS_CHILD,
                        205, 130, 250, 28, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_GETEXT)), nullptr, nullptr));
                    mkLbl(0, L"Installs the UDM Chrome/Brave/Edge/Firefox extension into Downloads\\UDM Downloads\\Extension.",
                        205, 164, 405, 34);

                    mkLbl(0, L"Software Updates:", 28, 214, 175);
                    addCtrl(0, CreateWindowW(L"BUTTON", L"Check for Updates", WS_CHILD,
                        205, 210, 150, 28, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_CHECKUPD)), nullptr, nullptr));
                    std::wstring verTxt = L"Current version: v" + utf8_to_wide(turbobond::Updater::kCurrentVersion);
                    mkLbl(0, verTxt.c_str(), 365, 215, 240);

                    // --- Tab 1: Connection & Bonding ---
                    mkLbl(1, L"Max Concurrent Connections:", 28, 52, 185);
                    HWND connCombo = addCtrl(1, CreateWindowW(L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST,
                        215, 48, 130, 160, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_MAXCONN)), nullptr, nullptr));
                    const wchar_t* connOpts[] = { L"Auto", L"4", L"8", L"16", L"32" };
                    for (const auto* o : connOpts) SendMessageW(connCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(o));
                    int connSel = (s.max_connections == 4) ? 1 : (s.max_connections == 8) ? 2 : (s.max_connections == 16) ? 3 : (s.max_connections == 32) ? 4 : 0;
                    SendMessageW(connCombo, CB_SETCURSEL, connSel, 0);

                    mkLbl(1, L"Active Network Interfaces (Multi-NIC Bonding):", 28, 92, 360);
                    auto adapters = g_orchestrator->get_adapters();
                    std::wostringstream nicBuf;
                    if (adapters.empty()) {
                        nicBuf << L"No active network interfaces detected (using system default route).";
                    } else {
                        for (const auto& a : adapters) {
                            nicBuf << utf8_to_wide(a.name) << L"  [" << utf8_to_wide(a.type) << L"]  "
                                   << utf8_to_wide(a.ip.empty() ? "No IP" : a.ip)
                                   << (a.is_up ? L"  (UP)\r\n" : L"  (DOWN)\r\n");
                        }
                    }
                    addCtrl(1, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", nicBuf.str().c_str(),
                        WS_CHILD | ES_MULTILINE | ES_READONLY | WS_VSCROLL,
                        28, 118, 582, 220, hwnd, nullptr, nullptr, nullptr));

                    // --- Tab 2: Save To ---
                    mkChk(2, IDC_OPT_AUTOSUGGEST, L"Automatically organize downloads into category subfolders", 28, 52, 540, s.auto_suggest_folder);
                    mkLbl(2, L"When enabled, files are sorted into subfolders inside your Default Download Folder:\r\n"
                             L"  - Compressed\\ (zip, rar, 7z, tar, gz)\r\n"
                             L"  - Documents\\ (pdf, doc, docx, xls, ppt)\r\n"
                             L"  - Audio\\ (mp3, wav, flac, aac)\r\n"
                             L"  - Programs\\ (exe, msi, dmg, pkg)\r\n"
                             L"  - Video\\ (mp4, mkv, mov, webm)\r\n"
                             L"  - Torrents\\ (torrent)",
                        28, 88, 560, 140);

                    // --- Tab 3: Downloads ---
                    mkChk(3, IDC_OPT_AUTORETRY,  L"Automatically retry failed segments", 28, 52, 520, s.auto_retry_failed);
                    mkChk(3, IDC_OPT_AUTOREMOVE, L"Remove completed items from list automatically", 28, 86, 520, s.auto_remove_completed);
                    mkLbl(3, L"Completed files remain saved on disk even if removed from the list.", 28, 124, 520);

                    // --- Tab 4: File Types ---
                    mkLbl(4, L"Intercept these file extensions from browser (space-separated):", 28, 50, 440);
                    addCtrl(4, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", utf8_to_wide(s.capture_file_types).c_str(),
                        WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL,
                        28, 76, 582, 220, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_FILETYPES)), nullptr, nullptr));
                    addCtrl(4, CreateWindowW(L"BUTTON", L"Reset to Defaults", WS_CHILD,
                        28, 308, 150, 28, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_RESETTYPES)), nullptr, nullptr));

                    // --- Tab 5: Streaming & Sites ---
                    mkLbl(5, L"Streaming Extraction Method:", 28, 50, 195);
                    HWND methCombo = addCtrl(5, CreateWindowW(L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST,
                        228, 46, 150, 120, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_METHOD)), nullptr, nullptr));
                    SendMessageW(methCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"auto"));
                    SendMessageW(methCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"direct"));
                    SendMessageW(methCombo, CB_SETCURSEL, (s.streaming_method == "direct") ? 1 : 0, 0);

                    mkLbl(5, L"Preferred Video Quality:", 28, 84, 195);
                    HWND qualCombo = addCtrl(5, CreateWindowW(L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST,
                        228, 80, 150, 200, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_QUALITY)), nullptr, nullptr));
                    const wchar_t* quals[] = { L"best", L"4320p", L"2160p", L"1440p", L"1080p", L"720p", L"480p", L"audio_only" };
                    int qSel = 0;
                    for (int qi = 0; qi < 8; ++qi) {
                        SendMessageW(qualCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(quals[qi]));
                        if (utf8_to_wide(s.streaming_quality) == quals[qi]) qSel = qi;
                    }
                    SendMessageW(qualCombo, CB_SETCURSEL, qSel, 0);

                    mkLbl(5, L"Browser Cookies Source:", 28, 118, 195);
                    HWND cookCombo = addCtrl(5, CreateWindowW(L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST,
                        228, 114, 150, 160, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_COOKIES)), nullptr, nullptr));
                    const wchar_t* cookies[] = { L"none", L"brave", L"chrome", L"edge", L"firefox" };
                    int cSel = 0;
                    for (int ci = 0; ci < 5; ++ci) {
                        SendMessageW(cookCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(cookies[ci]));
                        if (utf8_to_wide(s.browser_cookies) == cookies[ci]) cSel = ci;
                    }
                    SendMessageW(cookCombo, CB_SETCURSEL, cSel, 0);

                    mkLbl(5, L"Streaming Domains (comma-separated):", 28, 152, 260);
                    addCtrl(5, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", utf8_to_wide(s.streaming_domains).c_str(),
                        WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL,
                        28, 174, 582, 86, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_DOMAINS)), nullptr, nullptr));
                    addCtrl(5, CreateWindowW(L"BUTTON", L"Reset Sites", WS_CHILD,
                        490, 146, 120, 24, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_RESETSITES)), nullptr, nullptr));

                    mkLbl(5, L"yt-dlp Path (optional):", 28, 274, 155);
                    addCtrl(5, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", utf8_to_wide(s.ytdlp_path).c_str(),
                        WS_CHILD | ES_AUTOHSCROLL, 190, 270, 420, 24, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_YTDLP)), nullptr, nullptr));

                    mkLbl(5, L"ffmpeg Path (optional):", 28, 308, 155);
                    addCtrl(5, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", utf8_to_wide(s.ffmpeg_path).c_str(),
                        WS_CHILD | ES_AUTOHSCROLL, 190, 304, 420, 24, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_FFMPEG)), nullptr, nullptr));

                    // Bottom Save / Cancel buttons (always visible)
                    HWND saveBtn = CreateWindowW(L"BUTTON", L"Save Settings", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                        396, 390, 116, 32, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_SAVE)), nullptr, nullptr);
                    HWND cancelBtn = CreateWindowW(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE,
                        520, 390, 108, 32, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_OPT_CANCEL)), nullptr, nullptr);
                    if (g_fontRegular) {
                        SendMessageW(saveBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
                        SendMessageW(cancelBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
                    }

                    switchTab(0);
                    return 0;
                }
                case WM_NOTIFY: {
                    auto* nm = reinterpret_cast<NMHDR*>(lp);
                    if (nm && nm->idFrom == IDC_OPT_TAB && nm->code == TCN_SELCHANGE && st) {
                        int sel = TabCtrl_GetCurSel(st->tabCtrl);
                        switchTab(sel);
                    }
                    return 0;
                }
                case WM_CTLCOLORSTATIC: {
                    SetBkMode(reinterpret_cast<HDC>(wp), TRANSPARENT);
                    return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
                }
                case WM_COMMAND: {
                    int id = LOWORD(wp);
                    if (id == IDC_OPT_BROWSE) {
                        std::wstring picked = browse_for_folder(hwnd, L"Select Default Download Folder");
                        if (!picked.empty()) {
                            SetWindowTextW(GetDlgItem(hwnd, IDC_OPT_DIR), picked.c_str());
                        }
                    } else if (id == IDC_OPT_GETEXT) {
                        on_download_extension_clicked(hwnd);
                    } else if (id == IDC_OPT_CHECKUPD) {
                        PostMessageW(g_hwnd, WM_COMMAND, IDC_BTN_UPDATE, 0);
                    } else if (id == IDC_OPT_RESETTYPES) {
                        SetWindowTextW(GetDlgItem(hwnd, IDC_OPT_FILETYPES),
                            L"EXE ZIP RAR 7Z DMG ISO TAR GZ PKG BIN APK MSI PDF DOC DOCX XLS XLSX PPT PPTX TORRENT");
                    } else if (id == IDC_OPT_RESETSITES) {
                        SetWindowTextW(GetDlgItem(hwnd, IDC_OPT_DOMAINS),
                            L"youtube.com,youtu.be,googlevideo.com,vimeo.com,dailymotion.com,twitch.tv,tiktok.com,twitter.com,x.com,instagram.com,facebook.com,fb.watch,soundcloud.com,bilibili.com,rumble.com,kick.com,reddit.com,streamable.com");
                    } else if (id == IDC_OPT_SAVE) {
                        auto s = g_orchestrator->get_settings();
                        auto readText = [&](int ctrlId, int maxLen) -> std::string {
                            std::vector<wchar_t> buf(static_cast<size_t>(maxLen) + 1, L'\0');
                            GetWindowTextW(GetDlgItem(hwnd, ctrlId), buf.data(), maxLen);
                            return wide_to_utf8(buf.data());
                        };

                        std::string dir = readText(IDC_OPT_DIR, MAX_PATH);
                        if (!dir.empty()) s.default_download_dir = dir;

                        int connIdx = static_cast<int>(SendMessageW(GetDlgItem(hwnd, IDC_OPT_MAXCONN), CB_GETCURSEL, 0, 0));
                        int connVals[] = { 0, 4, 8, 16, 32 };
                        if (connIdx >= 0 && connIdx < 5) s.max_connections = connVals[connIdx];

                        s.auto_start_downloads  = (SendMessageW(GetDlgItem(hwnd, IDC_OPT_AUTOSTART), BM_GETCHECK, 0, 0) == BST_CHECKED);
                        s.auto_suggest_folder   = (SendMessageW(GetDlgItem(hwnd, IDC_OPT_AUTOSUGGEST), BM_GETCHECK, 0, 0) == BST_CHECKED);
                        s.auto_retry_failed     = (SendMessageW(GetDlgItem(hwnd, IDC_OPT_AUTORETRY), BM_GETCHECK, 0, 0) == BST_CHECKED);
                        s.auto_remove_completed = (SendMessageW(GetDlgItem(hwnd, IDC_OPT_AUTOREMOVE), BM_GETCHECK, 0, 0) == BST_CHECKED);

                        std::string ftypes = readText(IDC_OPT_FILETYPES, 2048);
                        if (!ftypes.empty()) s.capture_file_types = ftypes;

                        int mIdx = static_cast<int>(SendMessageW(GetDlgItem(hwnd, IDC_OPT_METHOD), CB_GETCURSEL, 0, 0));
                        s.streaming_method = (mIdx == 1) ? "direct" : "auto";

                        const char* qVals[] = { "best", "4320p", "2160p", "1440p", "1080p", "720p", "480p", "audio_only" };
                        int qIdx = static_cast<int>(SendMessageW(GetDlgItem(hwnd, IDC_OPT_QUALITY), CB_GETCURSEL, 0, 0));
                        if (qIdx >= 0 && qIdx < 8) s.streaming_quality = qVals[qIdx];

                        const char* cVals[] = { "none", "brave", "chrome", "edge", "firefox" };
                        int cIdx = static_cast<int>(SendMessageW(GetDlgItem(hwnd, IDC_OPT_COOKIES), CB_GETCURSEL, 0, 0));
                        if (cIdx >= 0 && cIdx < 5) s.browser_cookies = cVals[cIdx];

                        std::string doms = readText(IDC_OPT_DOMAINS, 4096);
                        if (!doms.empty()) s.streaming_domains = doms;

                        s.ytdlp_path  = readText(IDC_OPT_YTDLP, MAX_PATH);
                        s.ffmpeg_path = readText(IDC_OPT_FFMPEG, MAX_PATH);

                        g_orchestrator->save_settings(s);
                        update_autostart_button_label();
                        DestroyWindow(hwnd);
                    } else if (id == IDC_OPT_CANCEL) {
                        DestroyWindow(hwnd);
                    }
                    return 0;
                }
                case WM_CLOSE:
                    DestroyWindow(hwnd);
                    return 0;
                case WM_NCDESTROY:
                    if (st) {
                        delete st;
                        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
                    }
                    break;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        };
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = g_appIconBig ? g_appIconBig : LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = g_appIconSmall ? g_appIconSmall : wc.hIcon;
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = L"UDMOptionsDialog";
        RegisterClassExW(&wc);
        reg = true;
    }
    RECT rc{};
    GetWindowRect(parent, &rc);
    int w = 646, h = 468;
    int x = rc.left + (rc.right - rc.left - w) / 2;
    int y = rc.top + (rc.bottom - rc.top - h) / 2;
    CreateWindowExW(WS_EX_DLGMODALFRAME, L"UDMOptionsDialog", L"UDM Options & Preferences",
                    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                    x, y, w, h, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
}

// Download Confirmation Dialog (shown when Auto-Start is OFF)
void show_confirm_dialog(HWND parent, PendingConfirmData* data) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
            auto* p = reinterpret_cast<PendingConfirmData*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            switch (msg) {
                case WM_CREATE: {
                    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
                    p = reinterpret_cast<PendingConfirmData*>(cs->lpCreateParams);
                    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(p));

                    auto mkLbl = [&](const wchar_t* txt, int x, int y, int w) {
                        HWND h = CreateWindowW(L"STATIC", txt, WS_CHILD | WS_VISIBLE, x, y, w, 20, hwnd, nullptr, nullptr, nullptr);
                        if (g_fontRegular) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
                    };
                    mkLbl(L"URL:", 16, 16, 70);
                    mkLbl(utf8_to_wide(p->url).c_str(), 94, 16, 420);
                    mkLbl(L"File Name:", 16, 46, 70);
                    HWND fnEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", utf8_to_wide(p->filename).c_str(),
                                                  WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 94, 43, 420, 24,
                                                  hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_CONF_FN)), nullptr, nullptr);
                    mkLbl(L"Save To:", 16, 78, 70);
                    HWND dirEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", utf8_to_wide(p->destDir).c_str(),
                                                   WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 94, 75, 336, 24,
                                                   hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_CONF_DIR)), nullptr, nullptr);
                    HWND brBtn = CreateWindowW(L"BUTTON", L"Browse...", WS_CHILD | WS_VISIBLE, 436, 74, 78, 26,
                                               hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_CONF_BROWSE)), nullptr, nullptr);
                    HWND startBtn = CreateWindowW(L"BUTTON", L"Start Download", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                                  194, 118, 124, 30, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_CONF_START)), nullptr, nullptr);
                    HWND laterBtn = CreateWindowW(L"BUTTON", L"Download Later", WS_CHILD | WS_VISIBLE,
                                                  324, 118, 112, 30, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_CONF_LATER)), nullptr, nullptr);
                    HWND cancelBtn = CreateWindowW(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE,
                                                   442, 118, 72, 30, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_CONF_CANCEL)), nullptr, nullptr);
                    if (g_fontRegular) {
                        for (HWND h : { fnEdit, dirEdit, brBtn, startBtn, laterBtn, cancelBtn }) {
                            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
                        }
                    }
                    return 0;
                }
                case WM_COMMAND: {
                    int id = LOWORD(wp);
                    if (!p || !g_orchestrator) break;
                    if (id == IDC_CONF_BROWSE) {
                        std::wstring picked = browse_for_folder(hwnd, L"Select Destination Folder");
                        if (!picked.empty()) SetWindowTextW(GetDlgItem(hwnd, IDC_CONF_DIR), picked.c_str());
                    } else if (id == IDC_CONF_START || id == IDC_CONF_LATER) {
                        wchar_t fnBuf[MAX_PATH] = {0}, dirBuf[MAX_PATH] = {0};
                        GetWindowTextW(GetDlgItem(hwnd, IDC_CONF_FN), fnBuf, MAX_PATH);
                        GetWindowTextW(GetDlgItem(hwnd, IDC_CONF_DIR), dirBuf, MAX_PATH);
                        std::string fn = wcslen(fnBuf) > 0 ? wide_to_utf8(fnBuf) : p->filename;
                        std::string dir = wcslen(dirBuf) > 0 ? wide_to_utf8(dirBuf) : p->destDir;
                        if (id == IDC_CONF_START) {
                            g_orchestrator->commit_download(p->id, fn, dir);
                            open_popout_window(p->id);
                        } else {
                            g_orchestrator->download_later(p->id, fn, dir);
                        }
                        refresh_downloads_ui(true);
                        DestroyWindow(hwnd);
                    } else if (id == IDC_CONF_CANCEL) {
                        g_orchestrator->discard_download(p->id);
                        refresh_downloads_ui(true);
                        DestroyWindow(hwnd);
                    }
                    return 0;
                }
                case WM_DESTROY:
                    delete p;
                    return 0;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        };
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = g_appIconBig ? g_appIconBig : LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = g_appIconSmall ? g_appIconSmall : wc.hIcon;
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = L"UDMConfirmDialog";
        RegisterClassExW(&wc);
        reg = true;
    }
    RECT rc{};
    GetWindowRect(parent, &rc);
    int x = rc.left + (rc.right - rc.left - 540) / 2;
    int y = rc.top + (rc.bottom - rc.top - 195) / 2;
    CreateWindowExW(WS_EX_DLGMODALFRAME, L"UDMConfirmDialog", L"Download File Info",
                    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                    x, y, 540, 195, parent, nullptr, GetModuleHandleW(nullptr), data);
}

void update_autostart_button_label() {
    if (!g_orchestrator) return;
    auto settings = g_orchestrator->get_settings();
    for (size_t i = 0; i < std::size(g_toolbarSpecs); ++i) {
        if (g_toolbarSpecs[i].id == IDC_BTN_AUTOSTART) {
            g_toolbarSpecs[i].label = settings.auto_start_downloads ? L"Auto: ON" : L"Auto: OFF";
            g_toolbarSpecs[i].accentColor = settings.auto_start_downloads ? RGB(40, 185, 85) : RGB(130, 140, 155);
            if (i < g_toolbarBtns.size() && g_toolbarBtns[i]) {
                InvalidateRect(g_toolbarBtns[i], nullptr, TRUE);
            }
            break;
        }
    }
}

bool matches_filter(const turbobond::DownloadRecord& dl, FilterMode f) {
    if (f == FilterMode::All) return true;
    if (f == FilterMode::Unfinished) return dl.status != "completed";
    if (f == FilterMode::Finished) return dl.status == "completed";
    auto cat = turbobond::Orchestrator::get_category(dl.filename);
    return static_cast<int>(cat) == static_cast<int>(f);
}

void update_status_bar_text(int64_t total_speed, int active_count, bool forcePaint) {
    double mb_s = static_cast<double>(total_speed) / (1024.0 * 1024.0);
    char b1[64], b2[64], b3[64];
    snprintf(b1, sizeof(b1), "Total: %zu files", g_allDownloads.size());
    snprintf(b2, sizeof(b2), "Active: %d downloading", active_count);
    snprintf(b3, sizeof(b3), "Speed: %.2f MB/s", mb_s);
    if (forcePaint || g_pane1 != b1 || g_pane2 != b2 || g_pane3 != b3) {
        g_pane1 = b1;
        g_pane2 = b2;
        g_pane3 = b3;
        auto adapters = g_orchestrator ? g_orchestrator->get_adapters() : std::vector<turbobond::NetworkAdapter>{};
        if (adapters.size() >= 2) {
            g_pane4 = "Bonded: " + adapters[0].name + " + " + adapters[1].name + " (Multi-NIC)";
        } else if (adapters.size() == 1) {
            g_pane4 = "Bonded: " + adapters[0].name + " (Active)";
        } else {
            g_pane4 = "Bonded: Default Route";
        }
        if (g_statusBar) InvalidateRect(g_statusBar, nullptr, FALSE);
    }
}

void refresh_downloads_ui(bool forceReload) {
    if (!g_orchestrator || !g_listView) return;
    g_allDownloads = g_orchestrator->get_all_downloads();

    if (g_firstLoad) {
        for (const auto& dl : g_allDownloads) g_seenIds.insert(dl.id);
        g_firstLoad = false;
    } else {
        for (const auto& dl : g_allDownloads) {
            if (g_seenIds.find(dl.id) == g_seenIds.end()) {
                g_seenIds.insert(dl.id);
                if (dl.status == "downloading" || dl.status == "connecting") {
                    open_popout_window(dl.id);
                }
            }
        }
    }

    int counts[9] = {0};
    int64_t total_speed = 0;
    int active_count = 0;
    for (const auto& dl : g_allDownloads) {
        if (dl.status == "downloading") {
            total_speed += dl.speed_bps;
            active_count++;
        }
        for (int i = 0; i < 9; ++i) {
            if (matches_filter(dl, g_sidebarRows[i].filter)) counts[i]++;
        }
    }
    bool sidebarChanged = false;
    for (int i = 0; i < 9; ++i) {
        if (g_sidebarRows[i].count != counts[i]) {
            g_sidebarRows[i].count = counts[i];
            sidebarChanged = true;
        }
    }
    if (sidebarChanged && g_sidebar) {
        InvalidateRect(g_sidebar, nullptr, FALSE);
    }

    update_status_bar_text(total_speed, active_count, forceReload);

    std::vector<turbobond::DownloadRecord> filtered;
    filtered.reserve(g_allDownloads.size());
    std::wstring qLower = g_searchQuery;
    std::transform(qLower.begin(), qLower.end(), qLower.begin(), ::towlower);

    for (const auto& dl : g_allDownloads) {
        if (!matches_filter(dl, g_activeFilter)) continue;
        if (!qLower.empty()) {
            std::wstring fn = utf8_to_wide(dl.filename);
            std::wstring u = utf8_to_wide(dl.source_url);
            std::transform(fn.begin(), fn.end(), fn.begin(), ::towlower);
            std::transform(u.begin(), u.end(), u.begin(), ::towlower);
            if (fn.find(qLower) == std::wstring::npos && u.find(qLower) == std::wstring::npos) continue;
        }
        filtered.push_back(dl);
    }

    bool changed = forceReload || (filtered.size() != g_lastRendered.size());
    if (!changed) {
        for (size_t i = 0; i < filtered.size(); ++i) {
            const auto& a = filtered[i];
            const auto& b = g_lastRendered[i];
            if (a.id != b.id || a.status != b.status || a.downloaded_size != b.downloaded_size ||
                a.total_size != b.total_size || a.speed_bps != b.speed_bps ||
                a.filename != b.filename || a.eta != b.eta ||
                std::abs(a.progress - b.progress) > 0.05) {
                changed = true;
                break;
            }
        }
    }
    if (!changed) return;

    int selected_idx = ListView_GetNextItem(g_listView, -1, LVNI_SELECTED);
    std::string selected_id = (selected_idx >= 0 && selected_idx < static_cast<int>(g_displayed.size()))
        ? g_displayed[selected_idx].id : "";

    g_displayed = std::move(filtered);
    g_lastRendered = g_displayed;

    SendMessageW(g_listView, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_listView);

    int restore_row = -1;
    for (size_t i = 0; i < g_displayed.size(); ++i) {
        const auto& dl = g_displayed[i];
        if (dl.id == selected_id) restore_row = static_cast<int>(i);

        std::wstring fname = utf8_to_wide(dl.filename);
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(i);
        item.pszText = fname.data();
        ListView_InsertItem(g_listView, &item);

        std::wstring sz = format_size(dl.total_size);
        ListView_SetItemText(g_listView, static_cast<int>(i), 1, sz.data());

        wchar_t st[64];
        if (dl.status == "completed") wcscpy_s(st, L"Complete");
        else if (dl.status == "paused") swprintf(st, 64, L"Paused (%.1f%%)", dl.progress);
        else if (dl.status == "error") wcscpy_s(st, L"Error");
        else swprintf(st, 64, L"%.1f%%", dl.progress);
        ListView_SetItemText(g_listView, static_cast<int>(i), 2, st);

        std::wstring eta = utf8_to_wide(dl.eta.empty() ? "--:--:--" : dl.eta);
        ListView_SetItemText(g_listView, static_cast<int>(i), 3, eta.data());

        std::wstring spd = format_speed(dl.speed_bps, dl.status);
        ListView_SetItemText(g_listView, static_cast<int>(i), 4, spd.data());

        std::wstring dt = utf8_to_wide(dl.created_at);
        ListView_SetItemText(g_listView, static_cast<int>(i), 5, dt.data());

        std::wstring url = utf8_to_wide(dl.source_url);
        ListView_SetItemText(g_listView, static_cast<int>(i), 6, url.data());
    }

    if (restore_row >= 0) {
        ListView_SetItemState(g_listView, restore_row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }

    SendMessageW(g_listView, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_listView, nullptr, FALSE);
}

void show_add_url_dialog(HWND parent, const wchar_t* titleText, const wchar_t* promptText) {
    struct DlgPrompt { const wchar_t* title; const wchar_t* prompt; };
    static DlgPrompt s_prompt{};
    s_prompt = { titleText, promptText };

    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
            switch (msg) {
                case WM_CREATE: {
                    HWND lbl = CreateWindowW(L"STATIC", s_prompt.prompt,
                                             WS_CHILD | WS_VISIBLE, 16, 14, 440, 20, hwnd, nullptr, nullptr, nullptr);
                    HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                                16, 38, 452, 24, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_DLG_EDIT_URL)), nullptr, nullptr);
                    HWND okBtn = CreateWindowW(L"BUTTON", L"Download",
                                               WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                               290, 76, 86, 28, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_DLG_OK)), nullptr, nullptr);
                    HWND cancelBtn = CreateWindowW(L"BUTTON", L"Cancel",
                                                   WS_CHILD | WS_VISIBLE,
                                                   382, 76, 86, 28, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_DLG_CANCEL)), nullptr, nullptr);
                    if (g_fontRegular) {
                        SendMessageW(lbl, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
                        SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
                        SendMessageW(okBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
                        SendMessageW(cancelBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
                    }
                    SetFocus(edit);
                    return 0;
                }
                case WM_COMMAND: {
                    int id = LOWORD(wp);
                    if (id == IDC_DLG_OK) {
                        HWND edit = GetDlgItem(hwnd, IDC_DLG_EDIT_URL);
                        int len = GetWindowTextLengthW(edit);
                        if (len > 0) {
                            std::wstring wurl(static_cast<size_t>(len) + 1, L'\0');
                            GetWindowTextW(edit, wurl.data(), len + 1);
                            wurl.resize(static_cast<size_t>(len));
                            std::string url = wide_to_utf8(wurl);
                            if (!url.empty() && g_orchestrator) {
                                std::string dl_id;
                                if (url.rfind("magnet:", 0) == 0) {
                                    dl_id = g_orchestrator->add_magnet(url, "");
                                } else if (url.size() > 8 && url.substr(url.size() - 8) == ".torrent" && std::filesystem::exists(url)) {
                                    dl_id = g_orchestrator->add_torrent_file(url, "");
                                } else {
                                    dl_id = g_orchestrator->add_download(url, "", "", 0);
                                    g_orchestrator->commit_download(dl_id, "", "");
                                }
                                refresh_downloads_ui(true);
                                if (!dl_id.empty()) open_popout_window(dl_id);
                            }
                        }
                        DestroyWindow(hwnd);
                        return 0;
                    } else if (id == IDC_DLG_CANCEL) {
                        DestroyWindow(hwnd);
                        return 0;
                    }
                    break;
                }
                case WM_CLOSE:
                    DestroyWindow(hwnd);
                    return 0;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        };
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = g_appIconBig ? g_appIconBig : LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = g_appIconSmall ? g_appIconSmall : wc.hIcon;
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = L"UDMAddUrlDialog";
        RegisterClassExW(&wc);
        reg = true;
    }

    RECT rc{};
    GetWindowRect(parent, &rc);
    int x = rc.left + (rc.right - rc.left - 496) / 2;
    int y = rc.top + (rc.bottom - rc.top - 152) / 2;
    CreateWindowExW(WS_EX_DLGMODALFRAME, L"UDMAddUrlDialog", s_prompt.title,
                    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                    x, y, 496, 152, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
}

void layout_controls(int width, int height) {
    int btnX = 8;
    const int btnW = 76;
    for (size_t i = 0; i < g_toolbarBtns.size(); ++i) {
        if (g_toolbarBtns[i]) {
            MoveWindow(g_toolbarBtns[i], btnX, 6, btnW, TOOLBAR_H - 12, TRUE);
        }
        btnX += btnW + 2;
    }
    if (g_searchBox) {
        int sw = std::max(140, std::min(220, width - btnX - 18));
        int sx = std::max(btnX + 8, width - sw - 12);
        MoveWindow(g_searchBox, sx, 23, sw, 26, TRUE);
    }
    int bodyH = std::max(100, height - TOOLBAR_H - STATUSBAR_H);
    if (g_sidebarHdr) {
        MoveWindow(g_sidebarHdr, 0, TOOLBAR_H, SIDEBAR_W, SIDEBAR_HDR_H, TRUE);
    }
    if (g_sidebar) {
        MoveWindow(g_sidebar, 0, TOOLBAR_H + SIDEBAR_HDR_H, SIDEBAR_W, std::max(40, bodyH - SIDEBAR_HDR_H), TRUE);
    }
    if (g_listView) {
        MoveWindow(g_listView, SIDEBAR_W, TOOLBAR_H, std::max(100, width - SIDEBAR_W), bodyH, TRUE);
    }
    if (g_statusBar) {
        MoveWindow(g_statusBar, 0, height - STATUSBAR_H, width, STATUSBAR_H, TRUE);
        int parts[] = { 160, 340, 510, -1 };
        SendMessageW(g_statusBar, SB_SETPARTS, 4, reinterpret_cast<LPARAM>(parts));
        InvalidateRect(g_statusBar, nullptr, FALSE);
    }
}

void draw_toolbar_button(const DRAWITEMSTRUCT* dis) {
    int id = static_cast<int>(dis->CtlID);
    const ToolbarBtnSpec* spec = nullptr;
    for (const auto& s : g_toolbarSpecs) {
        if (s.id == id) { spec = &s; break; }
    }
    if (!spec) return;

    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;

    HBRUSH bg = CreateSolidBrush(pressed ? RGB(226, 232, 240) : RGB(246, 247, 249));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

    float cx = (rc.left + rc.right) / 2.0f;
    float r = 16.0f;
    float cy = rc.top + 22.0f;
    Gdiplus::Color accent(GetRValue(spec->accentColor), GetGValue(spec->accentColor), GetBValue(spec->accentColor));
    Gdiplus::SolidBrush circleBr(accent);
    g.FillEllipse(&circleBr, cx - r, cy - r, r * 2.0f, r * 2.0f);

    draw_toolbar_vector_icon(g, id, cx, cy, Gdiplus::Color(255, 255, 255));

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, g_fontSmall);
    SetTextColor(hdc, RGB(45, 50, 60));
    RECT txtRc{ rc.left + 1, rc.top + 43, rc.right - 1, rc.bottom - 1 };
    DrawTextW(hdc, spec->label, -1, &txtRc, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
}

void draw_sidebar_item(const DRAWITEMSTRUCT* dis) {
    int idx = static_cast<int>(dis->itemID);
    if (idx < 0 || idx >= 9) return;
    const auto& row = g_sidebarRows[idx];
    bool selected = (dis->itemState & ODS_SELECTED) != 0;

    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    HBRUSH bg = CreateSolidBrush(RGB(243, 244, 246));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

    if (selected) {
        Gdiplus::RectF pill(static_cast<float>(rc.left + 8), static_cast<float>(rc.top + 2),
                            static_cast<float>(rc.right - rc.left - 16), static_cast<float>(rc.bottom - rc.top - 4));
        Gdiplus::SolidBrush selBr(Gdiplus::Color(0, 102, 255));
        draw_round_rect(g, pill, 6.0f, &selBr);
    }

    int leftPad = row.indented ? 30 : 16;
    float iconCx = static_cast<float>(leftPad) + 8.0f;
    float iconCy = static_cast<float>(rc.top) + 16.0f;
    Gdiplus::SolidBrush icBr(selected ? Gdiplus::Color(255, 255, 255)
                                     : Gdiplus::Color(GetRValue(row.iconColor), GetGValue(row.iconColor), GetBValue(row.iconColor)));
    g.FillEllipse(&icBr, iconCx - 9.0f, iconCy - 9.0f, 18.0f, 18.0f);

    draw_sidebar_vector_icon(g, row.filter, iconCx, iconCy,
                             selected ? Gdiplus::Color(0, 102, 255) : Gdiplus::Color(255, 255, 255));

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, selected ? g_fontSemibold : g_fontRegular);
    SetTextColor(hdc, selected ? RGB(255, 255, 255) : RGB(38, 42, 50));
    RECT lrc{ leftPad + 25, rc.top, rc.right - 46, rc.bottom };
    DrawTextW(hdc, row.label, -1, &lrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    Gdiplus::RectF badge(static_cast<float>(rc.right - 42), static_cast<float>(rc.top + 7), 26.0f, 18.0f);
    Gdiplus::SolidBrush badgeBr(selected ? Gdiplus::Color(55, 138, 255) : Gdiplus::Color(224, 227, 232));
    draw_round_rect(g, badge, 9.0f, &badgeBr);

    wchar_t cbuf[16];
    swprintf(cbuf, 16, L"%d", row.count);
    SelectObject(hdc, g_fontSmall);
    SetTextColor(hdc, selected ? RGB(255, 255, 255) : RGB(80, 88, 100));
    RECT brc{ rc.right - 42, rc.top + 7, rc.right - 16, rc.top + 25 };
    DrawTextW(hdc, cbuf, -1, &brc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

LRESULT handle_listview_custom_draw(NMLVCUSTOMDRAW* cd) {
    switch (cd->nmcd.dwDrawStage) {
        case CDDS_PREPAINT:
            return CDRF_NOTIFYITEMDRAW;
        case CDDS_ITEMPREPAINT:
            return CDRF_NOTIFYSUBITEMDRAW;
        case CDDS_SUBITEM | CDDS_ITEMPREPAINT: {
            int row = static_cast<int>(cd->nmcd.dwItemSpec);
            int col = cd->iSubItem;
            bool isSelected = (ListView_GetItemState(g_listView, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;

            cd->clrTextBk = isSelected ? RGB(0, 102, 235) : ((row % 2 == 1) ? RGB(247, 248, 250) : RGB(255, 255, 255));
            cd->clrText = isSelected ? RGB(255, 255, 255) : RGB(32, 36, 44);

            if (col == 2 && row >= 0 && row < static_cast<int>(g_displayed.size())) {
                const auto& dl = g_displayed[row];
                HDC hdc = cd->nmcd.hdc;
                RECT rc{};
                ListView_GetSubItemRect(g_listView, row, col, LVIR_BOUNDS, &rc);

                HBRUSH rowBg = CreateSolidBrush(cd->clrTextBk);
                FillRect(hdc, &rc, rowBg);
                DeleteObject(rowBg);

                Gdiplus::Graphics g(hdc);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                Gdiplus::RectF track(static_cast<float>(rc.left + 6), static_cast<float>(rc.top + 3),
                                     static_cast<float>(std::max(24L, rc.right - rc.left - 12)),
                                     static_cast<float>(std::max(14L, rc.bottom - rc.top - 6)));
                Gdiplus::SolidBrush trackBr(Gdiplus::Color(224, 228, 234));
                draw_round_rect(g, track, 5.0f, &trackBr);

                float pct = std::clamp(static_cast<float>(dl.progress), 0.0f, 100.0f);
                if (dl.status == "completed") pct = 100.0f;
                if (pct > 0.0f) {
                    float fw = std::max(10.0f, track.Width * (pct / 100.0f));
                    Gdiplus::RectF fill(track.X, track.Y, fw, track.Height);
                    Gdiplus::Color fillCol = (dl.status == "completed") ? Gdiplus::Color(24, 184, 82)
                                           : (dl.status == "error") ? Gdiplus::Color(220, 55, 65)
                                           : (dl.status == "paused") ? Gdiplus::Color(235, 145, 30)
                                           : Gdiplus::Color(0, 122, 255);
                    Gdiplus::SolidBrush fillBr(fillCol);
                    draw_round_rect(g, fill, 5.0f, &fillBr);
                }

                wchar_t st[64];
                if (dl.status == "completed") wcscpy_s(st, L"Complete");
                else if (dl.status == "paused") swprintf(st, 64, L"Paused (%.1f%%)", dl.progress);
                else if (dl.status == "error") wcscpy_s(st, L"Error");
                else swprintf(st, 64, L"%.2f%%", dl.progress);

                SetBkMode(hdc, TRANSPARENT);
                SelectObject(hdc, g_fontSemibold);
                SetTextColor(hdc, (pct > 40.0f || dl.status == "completed") ? RGB(255, 255, 255) : RGB(40, 45, 55));
                DrawTextW(hdc, st, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return CDRF_SKIPDEFAULT;
            }
            if (col == 4 && !isSelected && row >= 0 && row < static_cast<int>(g_displayed.size())) {
                if (g_displayed[row].speed_bps > 0 && g_displayed[row].status == "downloading") {
                    cd->clrText = RGB(20, 155, 65);
                } else {
                    cd->clrText = RGB(120, 128, 140);
                }
            }
            return CDRF_NEWFONT;
        }
    }
    return CDRF_DODEFAULT;
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_fontRegular  = CreateFontW(-13, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            g_fontSemibold = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            g_fontBold     = CreateFontW(-15, 0, 0, 0, FW_BOLD,     FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            g_fontSmall    = CreateFontW(-11, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            g_sidebarBrush = CreateSolidBrush(RGB(243, 244, 246));
            g_toolbarBrush = CreateSolidBrush(RGB(246, 247, 249));

            for (const auto& spec : g_toolbarSpecs) {
                HWND b = CreateWindowW(L"BUTTON", spec.label, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                       0, 0, 76, TOOLBAR_H - 12, hwnd,
                                       reinterpret_cast<HMENU>(static_cast<intptr_t>(spec.id)), nullptr, nullptr);
                g_toolbarBtns.push_back(b);
            }
            update_autostart_button_label();

            g_searchBox = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                          WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                          0, 0, 200, 26, hwnd,
                                          reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_SEARCH)), nullptr, nullptr);
            SendMessageW(g_searchBox, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
            SendMessageW(g_searchBox, 0x1501 /* EM_SETCUEBANNER */, FALSE, reinterpret_cast<LPARAM>(L"Search downloads..."));

            g_sidebarHdr = CreateWindowW(L"STATIC", L"   CATEGORIES",
                                         WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE,
                                         0, TOOLBAR_H, SIDEBAR_W, SIDEBAR_HDR_H, hwnd,
                                         reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_SIDEBAR_HDR)), nullptr, nullptr);
            SendMessageW(g_sidebarHdr, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontSmall), TRUE);

            g_sidebar = CreateWindowW(L"LISTBOX", L"",
                                      WS_CHILD | WS_VISIBLE | LBS_OWNERDRAWFIXED | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                                      0, TOOLBAR_H + SIDEBAR_HDR_H, SIDEBAR_W, 450, hwnd,
                                      reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_SIDEBAR)), nullptr, nullptr);
            SendMessageW(g_sidebar, LB_SETITEMHEIGHT, 0, 32);
            for (int i = 0; i < 9; ++i) {
                SendMessageW(g_sidebar, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(g_sidebarRows[i].label));
            }
            SendMessageW(g_sidebar, LB_SETCURSEL, 0, 0);

            g_listView = CreateWindowExW(0, WC_LISTVIEWW, L"",
                                         WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                         SIDEBAR_W, TOOLBAR_H, 800, 480, hwnd,
                                         reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_LISTVIEW)), nullptr, nullptr);
            ListView_SetExtendedListViewStyle(g_listView, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES);
            SetWindowTheme(g_listView, L"Explorer", nullptr);
            SendMessageW(g_listView, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);

            struct ColDef { const wchar_t* title; int width; };
            ColDef cols[] = {
                { L"File Name",     230 },
                { L"Size",          88 },
                { L"Status",        150 },
                { L"Time Left",     86 },
                { L"Transfer Rate", 108 },
                { L"Last Try Date", 142 },
                { L"Description",   240 }
            };
            for (int c = 0; c < 7; ++c) {
                LVCOLUMNW col{};
                col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
                col.cx = cols[c].width;
                col.pszText = const_cast<wchar_t*>(cols[c].title);
                ListView_InsertColumn(g_listView, c, &col);
            }

            g_statusBar = CreateWindowW(STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                        0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_STATUSBAR)), nullptr, nullptr);
            for (int p = 0; p < 4; ++p) {
                SendMessageW(g_statusBar, SB_SETTEXTW, p | SBT_OWNERDRAW, p);
            }

            g_nid.cbSize = sizeof(g_nid);
            g_nid.hWnd = hwnd;
            g_nid.uID = 1;
            g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
            g_nid.uCallbackMessage = WM_TRAYICON;
            g_nid.hIcon = g_appIconSmall ? g_appIconSmall : LoadIconW(nullptr, IDI_APPLICATION);
            wcscpy_s(g_nid.szTip, L"Universal Download Manager (UDM)");
            Shell_NotifyIconW(NIM_ADD, &g_nid);

            SetTimer(hwnd, TIMER_REFRESH_ID, 500, nullptr);
            refresh_downloads_ui(true);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            RECT tbRc{ 0, 0, rc.right, TOOLBAR_H };
            FillRect(hdc, &tbRc, g_toolbarBrush);
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(220, 224, 230));
            HGDIOBJ oldPen = SelectObject(hdc, pen);
            MoveToEx(hdc, 0, TOOLBAR_H - 1, nullptr);
            LineTo(hdc, rc.right, TOOLBAR_H - 1);
            SelectObject(hdc, oldPen);
            DeleteObject(pen);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
            if (reinterpret_cast<HWND>(lp) == g_sidebarHdr) {
                SetBkColor(reinterpret_cast<HDC>(wp), RGB(243, 244, 246));
                SetTextColor(reinterpret_cast<HDC>(wp), RGB(115, 122, 134));
                return reinterpret_cast<LRESULT>(g_sidebarBrush);
            }
            break;
        case WM_CTLCOLORLISTBOX:
            if (reinterpret_cast<HWND>(lp) == g_sidebar) {
                return reinterpret_cast<LRESULT>(g_sidebarBrush);
            }
            break;
        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (dis->CtlID >= IDC_BTN_ADD_URL && dis->CtlID <= IDC_BTN_UPDATE) {
                draw_toolbar_button(dis);
                return TRUE;
            }
            if (dis->CtlID == IDC_SIDEBAR) {
                draw_sidebar_item(dis);
                return TRUE;
            }
            if (dis->CtlID == IDC_STATUSBAR) {
                int p = static_cast<int>(dis->itemID);
                std::wstring txt = (p == 0) ? utf8_to_wide(g_pane1)
                                 : (p == 1) ? utf8_to_wide(g_pane2)
                                 : (p == 2) ? utf8_to_wide(g_pane3)
                                 : utf8_to_wide(g_pane4);
                SetBkMode(dis->hDC, TRANSPARENT);
                SelectObject(dis->hDC, (p >= 2) ? g_fontSemibold : g_fontRegular);
                SetTextColor(dis->hDC, (p >= 2) ? RGB(20, 155, 65) : RGB(60, 66, 76));
                RECT tr = dis->rcItem;
                tr.left += 6;
                DrawTextW(dis->hDC, txt.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                return TRUE;
            }
            break;
        }
        case WM_NOTIFY: {
            auto* nm = reinterpret_cast<NMHDR*>(lp);
            if (nm->idFrom == IDC_LISTVIEW && nm->code == NM_CUSTOMDRAW) {
                return handle_listview_custom_draw(reinterpret_cast<NMLVCUSTOMDRAW*>(lp));
            }
            if (nm->idFrom == IDC_LISTVIEW && nm->code == NM_DBLCLK) {
                int sel = ListView_GetNextItem(g_listView, -1, LVNI_SELECTED);
                if (sel >= 0 && sel < static_cast<int>(g_displayed.size())) {
                    open_popout_window(g_displayed[sel].id);
                }
            }
            if (nm->idFrom == IDC_LISTVIEW && nm->code == NM_RCLICK) {
                int sel = ListView_GetNextItem(g_listView, -1, LVNI_SELECTED);
                if (sel >= 0 && sel < static_cast<int>(g_displayed.size())) {
                    POINT pt{};
                    GetCursorPos(&pt);
                    HMENU ctx = CreatePopupMenu();
                    AppendMenuW(ctx, MF_STRING, IDM_CTX_OPEN_FILE, L"Open File");
                    AppendMenuW(ctx, MF_STRING, IDM_CTX_OPEN_FOLDER, L"Open Containing Folder");
                    AppendMenuW(ctx, MF_SEPARATOR, 0, nullptr);
                    AppendMenuW(ctx, MF_STRING, IDM_CTX_RESUME, L"Resume");
                    AppendMenuW(ctx, MF_STRING, IDM_CTX_PAUSE, L"Pause");
                    AppendMenuW(ctx, MF_STRING, IDM_CTX_RESTART, L"Restart Download");
                    AppendMenuW(ctx, MF_SEPARATOR, 0, nullptr);
                    AppendMenuW(ctx, MF_STRING, IDM_CTX_COPY_URL, L"Copy URL");
                    AppendMenuW(ctx, MF_STRING, IDM_CTX_DELETE, L"Delete from List");
                    AppendMenuW(ctx, MF_STRING, IDM_CTX_DELETE_FILE, L"Delete with File on Disk");
                    TrackPopupMenu(ctx, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
                    DestroyMenu(ctx);
                }
            }
            break;
        }
        case WM_SIZE:
            layout_controls(LOWORD(lp), HIWORD(lp));
            return 0;
        case WM_TIMER:
            if (wp == TIMER_REFRESH_ID) refresh_downloads_ui(false);
            return 0;
        case WM_NEW_DL_REQUEST: {
            auto* data = reinterpret_cast<PendingConfirmData*>(lp);
            ShowWindow(hwnd, SW_RESTORE);
            SetForegroundWindow(hwnd);
            if (data) {
                show_confirm_dialog(hwnd, data);
            }
            refresh_downloads_ui(true);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            if (id == IDC_SIDEBAR && code == LBN_SELCHANGE) {
                int selIdx = static_cast<int>(SendMessageW(g_sidebar, LB_GETCURSEL, 0, 0));
                if (selIdx >= 0 && selIdx < 9) {
                    g_activeFilter = g_sidebarRows[selIdx].filter;
                    refresh_downloads_ui(true);
                }
                return 0;
            }
            if (id == IDC_SEARCH && code == EN_CHANGE) {
                int len = GetWindowTextLengthW(g_searchBox);
                std::wstring q(static_cast<size_t>(len) + 1, L'\0');
                if (len > 0) GetWindowTextW(g_searchBox, q.data(), len + 1);
                q.resize(static_cast<size_t>(len));
                g_searchQuery = q;
                refresh_downloads_ui(true);
                return 0;
            }

            int sel = ListView_GetNextItem(g_listView, -1, LVNI_SELECTED);
            std::string sel_id = (sel >= 0 && sel < static_cast<int>(g_displayed.size())) ? g_displayed[sel].id : "";

            if (id == IDC_BTN_ADD_URL) {
                show_add_url_dialog(hwnd, L"Enter new address to download", L"Address (URL, Magnet, or local .torrent path):");
            } else if (id == IDC_BTN_TORRENT) {
                show_add_url_dialog(hwnd, L"Add Magnet / Torrent", L"Paste Magnet URI (magnet:?xt=...) or .torrent file path:");
            } else if ((id == IDC_BTN_RESUME || id == IDM_CTX_RESUME) && !sel_id.empty() && g_orchestrator) {
                g_orchestrator->resume_download(sel_id);
                refresh_downloads_ui(true);
                open_popout_window(sel_id);
            } else if ((id == IDC_BTN_STOP || id == IDM_CTX_PAUSE) && !sel_id.empty() && g_orchestrator) {
                g_orchestrator->pause_download(sel_id);
                refresh_downloads_ui(true);
            } else if (id == IDM_CTX_RESTART && !sel_id.empty() && g_orchestrator) {
                g_orchestrator->restart_download(sel_id);
                refresh_downloads_ui(true);
                open_popout_window(sel_id);
            } else if (id == IDM_CTX_OPEN_FILE && sel >= 0 && sel < static_cast<int>(g_displayed.size())) {
                std::string fp = g_displayed[sel].destination_dir + "\\" + g_displayed[sel].filename;
                ShellExecuteW(nullptr, L"open", utf8_to_wide(fp).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            } else if (id == IDM_CTX_COPY_URL && sel >= 0 && sel < static_cast<int>(g_displayed.size())) {
                if (OpenClipboard(hwnd)) {
                    EmptyClipboard();
                    std::wstring wurl = utf8_to_wide(g_displayed[sel].source_url);
                    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, (wurl.size() + 1) * sizeof(wchar_t));
                    if (hMem) {
                        memcpy(GlobalLock(hMem), wurl.c_str(), (wurl.size() + 1) * sizeof(wchar_t));
                        GlobalUnlock(hMem);
                        SetClipboardData(CF_UNICODETEXT, hMem);
                    }
                    CloseClipboard();
                }
            } else if (id == IDC_BTN_STOP_ALL && g_orchestrator) {
                g_orchestrator->pause_all();
                refresh_downloads_ui(true);
            } else if ((id == IDC_BTN_DELETE || id == IDM_CTX_DELETE) && !sel_id.empty() && g_orchestrator) {
                g_orchestrator->delete_download(sel_id, false);
                refresh_downloads_ui(true);
            } else if (id == IDM_CTX_DELETE_FILE && !sel_id.empty() && g_orchestrator) {
                g_orchestrator->delete_download(sel_id, true);
                refresh_downloads_ui(true);
            } else if (id == IDC_BTN_DELETE_COMP && g_orchestrator) {
                g_orchestrator->delete_completed();
                refresh_downloads_ui(true);
            } else if ((id == IDC_BTN_OPEN_FOLDER || id == IDM_CTX_OPEN_FOLDER) && g_orchestrator) {
                std::string dir = g_orchestrator->get_settings().default_download_dir;
                if (sel >= 0 && sel < static_cast<int>(g_displayed.size()) && !g_displayed[sel].destination_dir.empty()) {
                    dir = g_displayed[sel].destination_dir;
                }
                ShellExecuteW(nullptr, L"open", utf8_to_wide(dir).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            } else if (id == IDC_BTN_OPTIONS) {
                show_options_dialog(hwnd);
            } else if (id == IDC_BTN_EXTENSION) {
                on_download_extension_clicked(hwnd);
            } else if (id == IDC_BTN_AUTOSTART && g_orchestrator) {
                auto s = g_orchestrator->get_settings();
                s.auto_start_downloads = !s.auto_start_downloads;
                g_orchestrator->save_settings(s);
                update_autostart_button_label();
            } else if (id == IDC_BTN_UPDATE) {
                std::thread([hwnd]() {
                    auto info = turbobond::Updater::check_for_updates();
                    std::wstring msg_w;
                    if (!info.check_succeeded) {
                        msg_w = L"Could not check for updates: " + utf8_to_wide(info.error_message);
                    } else if (info.update_available) {
                        msg_w = L"Update v" + utf8_to_wide(info.latest_version) + L" is available on GitHub Releases.";
                    } else {
                        msg_w = L"You are running the latest version (v" + utf8_to_wide(turbobond::Updater::kCurrentVersion) + L").";
                    }
                    MessageBoxW(hwnd, msg_w.c_str(), L"UDM Software Update", MB_OK | MB_ICONINFORMATION);
                }).detach();
            } else if (id == IDM_TRAY_SHOW) {
                ShowWindow(hwnd, SW_RESTORE);
                SetForegroundWindow(hwnd);
            } else if (id == IDM_TRAY_EXIT) {
                DestroyWindow(hwnd);
            }
            return 0;
        }
        case WM_TRAYICON:
            if (lp == WM_LBUTTONDBLCLK) {
                ShowWindow(hwnd, SW_RESTORE);
                SetForegroundWindow(hwnd);
            } else if (lp == WM_RBUTTONUP) {
                POINT pt{};
                GetCursorPos(&pt);
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, IDM_TRAY_SHOW, L"Open Universal Download Manager");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, L"Exit UDM");
                SetForegroundWindow(hwnd);
                TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
                DestroyMenu(menu);
            }
            return 0;
        case WM_CLOSE:
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, TIMER_REFRESH_ID);
            Shell_NotifyIconW(NIM_DELETE, &g_nid);
            if (g_fontRegular) DeleteObject(g_fontRegular);
            if (g_fontSemibold) DeleteObject(g_fontSemibold);
            if (g_fontBold) DeleteObject(g_fontBold);
            if (g_fontSmall) DeleteObject(g_fontSmall);
            if (g_sidebarBrush) DeleteObject(g_sidebarBrush);
            if (g_toolbarBrush) DeleteObject(g_toolbarBrush);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Global\\UniversalDownloadManagerSingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"UDMMainWindowClass", nullptr);
        if (existing) {
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        if (hMutex) CloseHandle(hMutex);
        CoUninitialize();
        return 0;
    }

    g_appIconBig = static_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
    g_appIconSmall = static_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));

    Gdiplus::GdiplusStartupInput gdiplusStartupInput{};
    Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusStartupInput, nullptr);

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    const char* local_app = std::getenv("LOCALAPPDATA");
    std::filesystem::path data_dir = local_app
        ? (std::filesystem::path(local_app) / "Universal Download Manager")
        : std::filesystem::current_path();
    std::error_code ec;
    std::filesystem::create_directories(data_dir, ec);

    std::string db_path = (data_dir / "udm.db").string();
    g_orchestrator = std::make_shared<turbobond::Orchestrator>(db_path);
    g_orchestrator->init();

    g_orchestrator->register_new_download_request_callback([](std::string id, std::string url, std::string fn, std::string dir) {
        if (g_hwnd) {
            auto* data = new PendingConfirmData{ id, url, fn, dir };
            PostMessageW(g_hwnd, WM_NEW_DL_REQUEST, 0, reinterpret_cast<LPARAM>(data));
        } else if (g_orchestrator) {
            g_orchestrator->commit_download(id, fn, dir);
        }
    });

    g_bridge = std::make_unique<turbobond::ExtensionBridge>(g_orchestrator, 41785);
    g_bridge->start();

    register_native_messaging_hosts();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = g_appIconBig ? g_appIconBig : LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = g_appIconSmall ? g_appIconSmall : wc.hIcon;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"UDMMainWindowClass";
    RegisterClassExW(&wc);

    g_hwnd = CreateWindowExW(0, L"UDMMainWindowClass", L"Universal Download Manager (UDM)",
                             WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1200, 680,
                             nullptr, nullptr, hInstance, nullptr);
    ShowWindow(g_hwnd, nCmdShow);
    UpdateWindow(g_hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_bridge) g_bridge->stop();
    if (g_orchestrator) g_orchestrator->pause_all();
    Gdiplus::GdiplusShutdown(g_gdiplusToken);
    if (hMutex) CloseHandle(hMutex);
    CoUninitialize();
    return static_cast<int>(msg.wParam);
}
