#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "../core/Orchestrator.hpp"
#include "../core/Updater.hpp"
#include "../net/ExtensionBridge.hpp"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")

namespace {

constexpr UINT WM_TRAYICON = WM_USER + 1;
constexpr UINT WM_NEW_DL_REQUEST = WM_USER + 2;
constexpr UINT_PTR TIMER_REFRESH_ID = 1;

constexpr int IDC_LISTVIEW = 101;
constexpr int IDC_BTN_ADD_URL = 102;
constexpr int IDC_BTN_RESUME = 103;
constexpr int IDC_BTN_PAUSE = 104;
constexpr int IDC_BTN_DELETE = 105;
constexpr int IDC_BTN_OPEN_FOLDER = 106;
constexpr int IDC_BTN_AUTOSTART = 107;
constexpr int IDC_BTN_UPDATE = 108;
constexpr int IDC_STATUSBAR = 109;

constexpr int IDM_TRAY_SHOW = 201;
constexpr int IDM_TRAY_EXIT = 202;

// Add URL dialog controls
constexpr int IDC_DLG_EDIT_URL = 301;
constexpr int IDC_DLG_OK = 302;
constexpr int IDC_DLG_CANCEL = 303;

HWND g_hwnd = nullptr;
HWND g_listView = nullptr;
HWND g_statusBar = nullptr;
HWND g_btnAutoStart = nullptr;
HFONT g_uiFont = nullptr;
NOTIFYICONDATAW g_nid{};

std::shared_ptr<turbobond::Orchestrator> g_orchestrator;
std::unique_ptr<turbobond::ExtensionBridge> g_bridge;
std::vector<turbobond::DownloadRecord> g_downloads;
std::vector<turbobond::DownloadRecord> g_lastRendered;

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

std::wstring format_size(int64_t bytes) {
    if (bytes <= 0) return L"--";
    wchar_t buf[64];
    double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    if (mb >= 1024.0) {
        swprintf(buf, 64, L"%.2f GB", mb / 1024.0);
    } else if (mb >= 1.0) {
        swprintf(buf, 64, L"%.2f MB", mb);
    } else {
        swprintf(buf, 64, L"%.1f KB", static_cast<double>(bytes) / 1024.0);
    }
    return buf;
}

std::wstring format_speed(int64_t bps, const std::string& status) {
    if (status == "completed" || status == "paused" || status == "error") return L"--";
    wchar_t buf[64];
    double kbps = static_cast<double>(bps) / 1024.0;
    if (kbps >= 1024.0) {
        swprintf(buf, 64, L"%.2f MB/s", kbps / 1024.0);
    } else {
        swprintf(buf, 64, L"%.1f KB/s", kbps);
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

void update_autostart_button_label() {
    if (!g_btnAutoStart || !g_orchestrator) return;
    auto settings = g_orchestrator->get_settings();
    SetWindowTextW(g_btnAutoStart, settings.auto_start_downloads ? L"Auto-Start: ON" : L"Auto-Start: OFF");
}

void refresh_downloads_ui() {
    if (!g_orchestrator || !g_listView) return;
    auto current = g_orchestrator->get_all_downloads();

    bool changed = (current.size() != g_lastRendered.size());
    if (!changed) {
        for (size_t i = 0; i < current.size(); ++i) {
            const auto& a = current[i];
            const auto& b = g_lastRendered[i];
            if (a.id != b.id || a.status != b.status || a.downloaded_size != b.downloaded_size ||
                a.total_size != b.total_size || a.speed_bps != b.speed_bps ||
                a.filename != b.filename || a.eta != b.eta) {
                changed = true;
                break;
            }
        }
    }
    if (!changed) return;

    int selected_idx = ListView_GetNextItem(g_listView, -1, LVNI_SELECTED);
    std::string selected_id = (selected_idx >= 0 && selected_idx < static_cast<int>(g_downloads.size()))
        ? g_downloads[selected_idx].id : "";

    g_downloads = current;
    g_lastRendered = current;

    SendMessageW(g_listView, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_listView);

    int64_t total_speed = 0;
    int active_count = 0;
    int restore_row = -1;

    for (size_t i = 0; i < g_downloads.size(); ++i) {
        const auto& dl = g_downloads[i];
        if (dl.id == selected_id) restore_row = static_cast<int>(i);
        if (dl.status == "downloading") {
            total_speed += dl.speed_bps;
            active_count++;
        }

        std::wstring fname = utf8_to_wide(dl.filename);
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(i);
        item.pszText = fname.data();
        ListView_InsertItem(g_listView, &item);

        std::wstring sz = format_size(dl.total_size);
        ListView_SetItemText(g_listView, static_cast<int>(i), 1, sz.data());

        wchar_t st[64];
        if (dl.status == "completed") {
            wcscpy_s(st, L"Complete");
        } else if (dl.status == "paused") {
            swprintf(st, 64, L"Paused (%.1f%%)", dl.progress);
        } else if (dl.status == "error") {
            wcscpy_s(st, L"Error");
        } else {
            swprintf(st, 64, L"%.1f%%", dl.progress);
        }
        ListView_SetItemText(g_listView, static_cast<int>(i), 2, st);

        std::wstring eta = utf8_to_wide(dl.eta.empty() ? "--:--:--" : dl.eta);
        ListView_SetItemText(g_listView, static_cast<int>(i), 3, eta.data());

        std::wstring spd = format_speed(dl.speed_bps, dl.status);
        ListView_SetItemText(g_listView, static_cast<int>(i), 4, spd.data());

        std::wstring url = utf8_to_wide(dl.source_url);
        ListView_SetItemText(g_listView, static_cast<int>(i), 5, url.data());
    }

    if (restore_row >= 0) {
        ListView_SetItemState(g_listView, restore_row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }

    SendMessageW(g_listView, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_listView, nullptr, FALSE);

    if (g_statusBar) {
        wchar_t sb_text[256];
        double mb_s = static_cast<double>(total_speed) / (1024.0 * 1024.0);
        swprintf(sb_text, 256, L"Total: %zu files  |  Active: %d downloading  |  Speed: %.2f MB/s  |  Bridge: 127.0.0.1:41785",
                 g_downloads.size(), active_count, mb_s);
        SendMessageW(g_statusBar, SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(sb_text));
    }
}

void show_add_url_dialog(HWND parent) {
    // Simple modal input window for adding a URL
    WNDCLASSW wc{};
    wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
        switch (msg) {
            case WM_CREATE: {
                HWND lbl = CreateWindowW(L"STATIC", L"Enter URL or Magnet link:",
                                         WS_CHILD | WS_VISIBLE, 14, 12, 420, 20, hwnd, nullptr, nullptr, nullptr);
                HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                            14, 36, 450, 24, hwnd, reinterpret_cast<HMENU>(IDC_DLG_EDIT_URL), nullptr, nullptr);
                HWND okBtn = CreateWindowW(L"BUTTON", L"Download",
                                           WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                           284, 74, 88, 28, hwnd, reinterpret_cast<HMENU>(IDC_DLG_OK), nullptr, nullptr);
                HWND cancelBtn = CreateWindowW(L"BUTTON", L"Cancel",
                                               WS_CHILD | WS_VISIBLE,
                                               378, 74, 86, 28, hwnd, reinterpret_cast<HMENU>(IDC_DLG_CANCEL), nullptr, nullptr);
                if (g_uiFont) {
                    SendMessageW(lbl, WM_SETFONT, reinterpret_cast<WPARAM>(g_uiFont), TRUE);
                    SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(g_uiFont), TRUE);
                    SendMessageW(okBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_uiFont), TRUE);
                    SendMessageW(cancelBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_uiFont), TRUE);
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
                            if (url.rfind("magnet:", 0) == 0) {
                                g_orchestrator->add_torrent(url, "");
                            } else {
                                std::string dl_id = g_orchestrator->add_download(url, "", "", 0);
                                g_orchestrator->commit_download(dl_id, "", "");
                            }
                            refresh_downloads_ui();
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
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"UDMAddUrlDialog";
    RegisterClassW(&wc);

    RECT rc{};
    GetWindowRect(parent, &rc);
    int x = rc.left + (rc.right - rc.left - 490) / 2;
    int y = rc.top + (rc.bottom - rc.top - 150) / 2;
    CreateWindowExW(WS_EX_DLGMODALFRAME, L"UDMAddUrlDialog", L"Add Download URL",
                    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                    x, y, 490, 150, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
}

void layout_controls(int width, int height) {
    const int toolbar_h = 40;
    const int status_h = 24;
    if (g_listView) {
        MoveWindow(g_listView, 8, toolbar_h + 4, std::max(100, width - 16), std::max(100, height - toolbar_h - status_h - 8), TRUE);
    }
    if (g_statusBar) {
        SendMessageW(g_statusBar, WM_SIZE, 0, 0);
    }
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_uiFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

            struct BtnDef { int id; const wchar_t* label; int x; int w; };
            BtnDef btns[] = {
                { IDC_BTN_ADD_URL, L"+ Add URL", 8, 92 },
                { IDC_BTN_RESUME, L"Resume", 106, 76 },
                { IDC_BTN_PAUSE, L"Pause", 188, 72 },
                { IDC_BTN_DELETE, L"Delete", 266, 72 },
                { IDC_BTN_OPEN_FOLDER, L"Open Folder", 344, 100 },
                { IDC_BTN_AUTOSTART, L"Auto-Start: ON", 450, 120 },
                { IDC_BTN_UPDATE, L"Check Updates", 576, 114 }
            };
            for (const auto& b : btns) {
                HWND h = CreateWindowW(L"BUTTON", b.label, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                       b.x, 8, b.w, 28, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(b.id)),
                                       nullptr, nullptr);
                if (g_uiFont) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_uiFont), TRUE);
                if (b.id == IDC_BTN_AUTOSTART) g_btnAutoStart = h;
            }
            update_autostart_button_label();

            g_listView = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                         WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                         8, 44, 960, 480, hwnd, reinterpret_cast<HMENU>(IDC_LISTVIEW), nullptr, nullptr);
            ListView_SetExtendedListViewStyle(g_listView, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES);
            if (g_uiFont) SendMessageW(g_listView, WM_SETFONT, reinterpret_cast<WPARAM>(g_uiFont), TRUE);

            struct ColDef { const wchar_t* title; int width; };
            ColDef cols[] = {
                { L"File Name", 250 },
                { L"Size", 90 },
                { L"Status", 120 },
                { L"Time Left", 95 },
                { L"Transfer Rate", 110 },
                { L"URL", 280 }
            };
            for (int c = 0; c < 6; ++c) {
                LVCOLUMNW col{};
                col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
                col.cx = cols[c].width;
                col.pszText = const_cast<wchar_t*>(cols[c].title);
                ListView_InsertColumn(g_listView, c, &col);
            }

            g_statusBar = CreateWindowW(STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                        0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_STATUSBAR), nullptr, nullptr);

            g_nid.cbSize = sizeof(g_nid);
            g_nid.hWnd = hwnd;
            g_nid.uID = 1;
            g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
            g_nid.uCallbackMessage = WM_TRAYICON;
            g_nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
            wcscpy_s(g_nid.szTip, L"Universal Download Manager (UDM)");
            Shell_NotifyIconW(NIM_ADD, &g_nid);

            SetTimer(hwnd, TIMER_REFRESH_ID, 500, nullptr);
            refresh_downloads_ui();
            return 0;
        }
        case WM_SIZE:
            layout_controls(LOWORD(lp), HIWORD(lp));
            return 0;
        case WM_TIMER:
            if (wp == TIMER_REFRESH_ID) {
                refresh_downloads_ui();
            }
            return 0;
        case WM_NEW_DL_REQUEST: {
            ShowWindow(hwnd, SW_RESTORE);
            SetForegroundWindow(hwnd);
            refresh_downloads_ui();
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            int sel = ListView_GetNextItem(g_listView, -1, LVNI_SELECTED);
            std::string sel_id = (sel >= 0 && sel < static_cast<int>(g_downloads.size())) ? g_downloads[sel].id : "";

            if (id == IDC_BTN_ADD_URL) {
                show_add_url_dialog(hwnd);
            } else if (id == IDC_BTN_RESUME && !sel_id.empty() && g_orchestrator) {
                g_orchestrator->resume_download(sel_id);
                refresh_downloads_ui();
            } else if (id == IDC_BTN_PAUSE && !sel_id.empty() && g_orchestrator) {
                g_orchestrator->pause_download(sel_id);
                refresh_downloads_ui();
            } else if (id == IDC_BTN_DELETE && !sel_id.empty() && g_orchestrator) {
                g_orchestrator->delete_download(sel_id, false);
                refresh_downloads_ui();
            } else if (id == IDC_BTN_OPEN_FOLDER && g_orchestrator) {
                std::string dir = g_orchestrator->get_settings().default_download_dir;
                if (sel >= 0 && sel < static_cast<int>(g_downloads.size()) && !g_downloads[sel].destination_dir.empty()) {
                    dir = g_downloads[sel].destination_dir;
                }
                ShellExecuteW(nullptr, L"open", utf8_to_wide(dir).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            } else if (id == IDC_BTN_AUTOSTART && g_orchestrator) {
                auto s = g_orchestrator->get_settings();
                s.auto_start_downloads = !s.auto_start_downloads;
                g_orchestrator->update_settings(s);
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
                        msg_w = L"You are running the latest version (" + utf8_to_wide(turbobond::Updater::current_version()) + L").";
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
            if (g_uiFont) DeleteObject(g_uiFont);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Global\\UniversalDownloadManagerSingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"UDMMainWindowClass", nullptr);
        if (existing) {
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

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

    // Ensure confirmation requests auto-commit or notify UI cleanly on Windows
    g_orchestrator->register_new_download_request_callback([](std::string id, std::string, std::string fn, std::string dir) {
        if (g_orchestrator) {
            g_orchestrator->commit_download(id, fn, dir);
        }
        if (g_hwnd) {
            PostMessageW(g_hwnd, WM_NEW_DL_REQUEST, 0, 0);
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
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"UDMMainWindowClass";
    RegisterClassExW(&wc);

    g_hwnd = CreateWindowExW(0, L"UDMMainWindowClass", L"Universal Download Manager (UDM)",
                             WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1000, 620,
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
    if (hMutex) CloseHandle(hMutex);
    return static_cast<int>(msg.wParam);
}
