// OpenNeoUA Windows launcher: native Win32 UI with zero external runtime DLLs.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include "launcher_core.h"

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <vector>

namespace Launcher
{
namespace
{

enum ControlId
{
    ID_TITLE_LABEL = 1000,
    ID_DATA_EDIT = 1001,
    ID_BROWSE_BTN = 1002,
    ID_OPEN_DATA_BTN = 1003,
    ID_STATUS_LABEL = 1004,
    ID_SUBTITLE_LABEL = 1005,
    ID_THEME_BTN = 1006,
    ID_DATA_CARD_TITLE = 1007,
    ID_SETTINGS_CARD_TITLE = 1008,
    ID_VSYNC_COMBO = 1010,
    ID_MAXFPS_EDIT = 1011,
    ID_SHADOW_EDIT = 1012,
    ID_BLOOM_EDIT = 1013,
    ID_DYNLIGHTS_CHK = 1020,
    ID_MIPMAPS_CHK = 1021,
    ID_RETROUI_CHK = 1022,
    ID_RETROCUR_CHK = 1023,
    ID_COCKPIT_CHK = 1024,
    ID_ALLFACTIONS_CHK = 1025,
    ID_CRASHDIAG_CHK = 1026,
    ID_SAVE_BTN = 1030,
    ID_PLAY_BTN = 1031,
    ID_STUDIO_BTN = 1032,
    ID_VERSION_LABEL = 1033,
};

struct ThemePalette
{
    COLORREF windowBg;
    COLORREF cardBg;
    COLORREF cardBorder;
    COLORREF inputBg;
    COLORREF inputBorder;
    COLORREF text;
    COLORREF mutedText;
    COLORREF btnBg;
    COLORREF btnHover;
    COLORREF btnPressed;
    COLORREF btnBorder;
    COLORREF accentBg;
    COLORREF accentHover;
    COLORREF accentPressed;
    COLORREF accentText;
    COLORREF statusReady;
    COLORREF statusWarn;
    COLORREF statusErr;
};

ThemePalette GetPalette(Theme theme)
{
    if (theme == Theme::Light)
    {
        return ThemePalette{
            RGB(242, 244, 248), // windowBg
            RGB(255, 255, 255), // cardBg
            RGB(210, 216, 226), // cardBorder
            RGB(255, 255, 255), // inputBg
            RGB(184, 192, 206), // inputBorder
            RGB(24, 28, 36),    // text
            RGB(98, 108, 124),  // mutedText
            RGB(236, 240, 246), // btnBg
            RGB(224, 230, 240), // btnHover
            RGB(210, 218, 230), // btnPressed
            RGB(188, 196, 210), // btnBorder
            RGB(28, 108, 192),  // accentBg
            RGB(40, 124, 212),  // accentHover
            RGB(20, 88, 164),   // accentPressed
            RGB(255, 255, 255), // accentText
            RGB(20, 125, 48),   // statusReady
            RGB(175, 105, 0),   // statusWarn
            RGB(185, 35, 35),   // statusErr
        };
    }
    return ThemePalette{
        RGB(24, 26, 32),    // windowBg
        RGB(33, 36, 44),    // cardBg
        RGB(54, 59, 72),    // cardBorder
        RGB(22, 24, 30),    // inputBg
        RGB(64, 70, 86),    // inputBorder
        RGB(234, 238, 246), // text
        RGB(152, 161, 178), // mutedText
        RGB(45, 50, 62),    // btnBg
        RGB(58, 64, 80),    // btnHover
        RGB(36, 40, 50),    // btnPressed
        RGB(74, 82, 100),   // btnBorder
        RGB(38, 122, 206),  // accentBg
        RGB(54, 140, 226),  // accentHover
        RGB(28, 100, 176),  // accentPressed
        RGB(255, 255, 255), // accentText
        RGB(92, 214, 128),  // statusReady
        RGB(242, 182, 64),  // statusWarn
        RGB(242, 98, 98),   // statusErr
    };
}

std::wstring ToWide(const std::string &utf8)
{
    if (utf8.empty())
        return std::wstring();
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0);
    if (needed <= 0)
        return std::wstring();
    std::wstring out(needed, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &out[0], needed);
    return out;
}

std::string ToUtf8(const std::wstring &wide)
{
    if (wide.empty())
        return std::string();
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
    if (needed <= 0)
        return std::string();
    std::string out(needed, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), &out[0], needed, nullptr, nullptr);
    return out;
}

std::string FormatWinError(DWORD err)
{
    wchar_t *msg = nullptr;
    const DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPWSTR)&msg, 0, nullptr);
    std::string text = (len > 0 && msg) ? ToUtf8(std::wstring(msg, len)) : ("Win32 error " + std::to_string(err));
    if (msg)
        LocalFree(msg);
    while (!text.empty() && (text.back() == '\r' || text.back() == '\n'))
        text.pop_back();
    return text;
}

std::wstring BuildChildEnvironmentWithVar(const std::wstring &key, const std::wstring &value)
{
    std::vector<std::wstring> entries;
    LPWCH rawEnv = GetEnvironmentStringsW();
    if (rawEnv)
    {
        for (const wchar_t *p = rawEnv; *p != L'\0'; p += std::wcslen(p) + 1)
        {
            const std::wstring entry(p);
            const size_t eq = entry.find(L'=');
            if (eq != std::wstring::npos && _wcsicmp(entry.substr(0, eq).c_str(), key.c_str()) == 0)
                continue;
            entries.push_back(entry);
        }
        FreeEnvironmentStringsW(rawEnv);
    }
    entries.push_back(key + L"=" + value);

    std::wstring block;
    for (const std::wstring &e : entries)
    {
        block += e;
        block.push_back(L'\0');
    }
    block.push_back(L'\0');
    return block;
}

bool SpawnDetached(const std::wstring &cmdLine, const std::wstring &workDir, const std::wstring *envBlock, std::string *error)
{
    std::wstring mutableCmd = cmdLine;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    const DWORD flags = CREATE_UNICODE_ENVIRONMENT;
    const LPVOID envPtr = envBlock ? (LPVOID)envBlock->data() : nullptr;
    const LPCWSTR cwdPtr = workDir.empty() ? nullptr : workDir.c_str();

    if (!CreateProcessW(nullptr, &mutableCmd[0], nullptr, nullptr, FALSE, flags, envPtr, cwdPtr, &si, &pi))
    {
        if (error)
            *error = FormatWinError(GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

std::wstring BrowseFolderDialog(HWND owner, const std::wstring &initialDir)
{
    std::wstring chosen;
    IFileOpenDialog *dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (SUCCEEDED(hr) && dialog)
    {
        DWORD opts = 0;
        if (SUCCEEDED(dialog->GetOptions(&opts)))
            dialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
        dialog->SetTitle(L"Select OpenNeoUA Data Folder");

        if (!initialDir.empty())
        {
            IShellItem *folderItem = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(initialDir.c_str(), nullptr, IID_PPV_ARGS(&folderItem))) && folderItem)
            {
                dialog->SetFolder(folderItem);
                folderItem->Release();
            }
        }

        if (SUCCEEDED(dialog->Show(owner)))
        {
            IShellItem *item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item)) && item)
            {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path)
                {
                    chosen = path;
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dialog->Release();
        return chosen;
    }

    BROWSEINFOW bi{};
    bi.hwndOwner = owner;
    bi.lpszTitle = L"Select OpenNeoUA Data Folder";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (pidl)
    {
        wchar_t buf[MAX_PATH] = {};
        if (SHGetPathFromIDListW(pidl, buf))
            chosen = buf;
        CoTaskMemFree(pidl);
    }
    return chosen;
}

void SetTitleBarDarkMode(HWND hwnd, bool dark)
{
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm)
        return;
    using DwmSetWindowAttributeFn = HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
    auto fn = reinterpret_cast<DwmSetWindowAttributeFn>(GetProcAddress(dwm, "DwmSetWindowAttribute"));
    if (fn)
    {
        const BOOL val = dark ? TRUE : FALSE;
        // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE (Win11 / Win10 20H1+), 19 = older Win10
        if (FAILED(fn(hwnd, 20, &val, sizeof(val))))
            fn(hwnd, 19, &val, sizeof(val));
    }
    FreeLibrary(dwm);
}

void ApplyControlTheme(HWND ctrl, const wchar_t *themeName)
{
    HMODULE ux = LoadLibraryW(L"uxtheme.dll");
    if (!ux)
        return;
    using SetWindowThemeFn = HRESULT(WINAPI *)(HWND, LPCWSTR, LPCWSTR);
    auto fn = reinterpret_cast<SetWindowThemeFn>(GetProcAddress(ux, "SetWindowTheme"));
    if (fn)
        fn(ctrl, themeName, nullptr);
    FreeLibrary(ux);
}

struct WindowState
{
    fs::path exeDir;
    fs::path dataDir;
    std::string version;
    Theme theme = Theme::Dark;
    DataStatus dataStatus = DataStatus::InvalidFolder;
    int dpi = 96;

    HFONT titleFont = nullptr;
    HFONT sectionFont = nullptr;
    HFONT uiFont = nullptr;
    HFONT boldUiFont = nullptr;
    HFONT smallFont = nullptr;

    HBRUSH windowBrush = nullptr;
    HBRUSH cardBrush = nullptr;
    HBRUSH inputBrush = nullptr;

    HWND hwnd = nullptr;
    HWND themeBtn = nullptr;
    HWND dataEdit = nullptr;
    HWND statusLabel = nullptr;
    HWND vsyncCombo = nullptr;
    HWND maxFpsEdit = nullptr;
    HWND shadowEdit = nullptr;
    HWND bloomEdit = nullptr;
    HWND dynLightsChk = nullptr;
    HWND mipmapsChk = nullptr;
    HWND retroUiChk = nullptr;
    HWND retroCurChk = nullptr;
    HWND cockpitChk = nullptr;
    HWND allFactionsChk = nullptr;
    HWND crashDiagChk = nullptr;
    HWND playBtn = nullptr;

    int S(int px) const { return MulDiv(px, dpi, 96); }
    int uiTextHeight = 16;
};

WNDPROC g_origBtnProc = nullptr;

LRESULT CALLBACK HoverBtnProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_MOUSEMOVE)
    {
        if (GetWindowLongPtrW(hwnd, GWLP_USERDATA) == 0)
        {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 1);
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }
    else if (msg == WM_MOUSELEAVE)
    {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    return CallWindowProcW(g_origBtnProc, hwnd, msg, wParam, lParam);
}

std::wstring GetControlText(HWND ctrl)
{
    const int len = GetWindowTextLengthW(ctrl);
    if (len <= 0)
        return std::wstring();
    std::wstring buf(len + 1, L'\0');
    GetWindowTextW(ctrl, &buf[0], len + 1);
    buf.resize(len);
    return buf;
}

void SetControlText(HWND ctrl, const std::string &utf8)
{
    SetWindowTextW(ctrl, ToWide(utf8).c_str());
}

void SetChecked(HWND chk, bool value)
{
    SendMessageW(chk, BM_SETCHECK, value ? BST_CHECKED : BST_UNCHECKED, 0);
}

bool IsChecked(HWND chk)
{
    return SendMessageW(chk, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

fs::path ResolveIniPath(const fs::path &dataDir)
{
    const fs::path found = FindChildCI(dataDir, "OpenNeoUA.ini");
    return found.empty() ? (dataDir / "OpenNeoUA.ini") : found;
}

void RefreshFromDataDir(WindowState &st)
{
    st.dataDir = fs::u8path(ToUtf8(GetControlText(st.dataEdit)));
    const DataCheck chk = CheckDataDir(st.dataDir);
    st.dataStatus = chk.status;
    SetControlText(st.statusLabel, chk.message);

    const fs::path iniPath = ResolveIniPath(st.dataDir);
    const QuickSettings qs = LoadQuickSettings(iniPath);

    SendMessageW(st.vsyncCombo, CB_SETCURSEL, (WPARAM)qs.vsync, 0);
    SetControlText(st.maxFpsEdit, std::to_string(qs.maxFps));
    SetControlText(st.shadowEdit, std::to_string(qs.shadowDistance));

    char bloomBuf[32];
    std::snprintf(bloomBuf, sizeof(bloomBuf), "%.2f", qs.bloom);
    SetControlText(st.bloomEdit, bloomBuf);

    SetChecked(st.dynLightsChk, qs.dynamicLights);
    SetChecked(st.mipmapsChk, qs.mipmaps);
    SetChecked(st.retroUiChk, qs.retroInterface);
    SetChecked(st.retroCurChk, qs.retroCursors);
    SetChecked(st.cockpitChk, qs.cockpitCamera);
    SetChecked(st.allFactionsChk, qs.playAsOtherFactions);
    SetChecked(st.crashDiagChk, qs.crashDiagnostics);

    InvalidateRect(st.statusLabel, nullptr, TRUE);
}

QuickSettings ReadUiSettings(const WindowState &st)
{
    QuickSettings qs;
    const LRESULT sel = SendMessageW(st.vsyncCombo, CB_GETCURSEL, 0, 0);
    qs.vsync = (sel >= 0 && sel <= 2) ? (int)sel : 2;
    qs.maxFps = std::atoi(ToUtf8(GetControlText(st.maxFpsEdit)).c_str());
    qs.shadowDistance = std::atoi(ToUtf8(GetControlText(st.shadowEdit)).c_str());
    qs.bloom = std::atof(ToUtf8(GetControlText(st.bloomEdit)).c_str());
    qs.dynamicLights = IsChecked(st.dynLightsChk);
    qs.mipmaps = IsChecked(st.mipmapsChk);
    qs.retroInterface = IsChecked(st.retroUiChk);
    qs.retroCursors = IsChecked(st.retroCurChk);
    qs.cockpitCamera = IsChecked(st.cockpitChk);
    qs.playAsOtherFactions = IsChecked(st.allFactionsChk);
    qs.crashDiagnostics = IsChecked(st.crashDiagChk);
    return ClampSettings(qs);
}

bool PersistUiState(WindowState &st, std::string *error)
{
    st.dataDir = fs::u8path(ToUtf8(GetControlText(st.dataEdit)));
    SaveDataDir(st.exeDir, st.dataDir);
    const fs::path iniPath = ResolveIniPath(st.dataDir);
    std::error_code ec;
    if (!fs::is_directory(st.dataDir, ec))
    {
        if (error)
            *error = "Selected Data folder does not exist.";
        return false;
    }
    return SaveQuickSettings(iniPath, ReadUiSettings(st), error);
}

void ShowErrorBox(HWND owner, const std::string &title, const std::string &msg)
{
    MessageBoxW(owner, ToWide(msg).c_str(), ToWide(title).c_str(), MB_OK | MB_ICONERROR);
}

void ApplyTheme(WindowState &st)
{
    const ThemePalette pal = GetPalette(st.theme);
    if (st.windowBrush) DeleteObject(st.windowBrush);
    if (st.cardBrush) DeleteObject(st.cardBrush);
    if (st.inputBrush) DeleteObject(st.inputBrush);

    st.windowBrush = CreateSolidBrush(pal.windowBg);
    st.cardBrush = CreateSolidBrush(pal.cardBg);
    st.inputBrush = CreateSolidBrush(pal.inputBg);

    const bool isDark = (st.theme == Theme::Dark);
    SetTitleBarDarkMode(st.hwnd, isDark);

    if (st.vsyncCombo)
        ApplyControlTheme(st.vsyncCombo, isDark ? L"DarkMode_CFD" : L"Explorer");

    if (st.themeBtn)
        SetWindowTextW(st.themeBtn, isDark ? L"Theme: Dark" : L"Theme: Light");

    RedrawWindow(st.hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

void CreateControls(HWND hwnd, WindowState &st, HINSTANCE hInst)
{
    auto makeCtrl = [&](const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id,
                        DWORD exStyle = 0) -> HWND {
        HWND c = CreateWindowExW(exStyle, cls, text, WS_CHILD | WS_VISIBLE | style,
                                 st.S(x), st.S(y), st.S(w), st.S(h),
                                 hwnd, (HMENU)(INT_PTR)id, hInst, nullptr);
        SendMessageW(c, WM_SETFONT, (WPARAM)st.uiFont, TRUE);
        return c;
    };

    auto makeBtn = [&](const wchar_t *text, int x, int y, int w, int h, int id, HFONT font = nullptr) -> HWND {
        HWND b = makeCtrl(L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, x, y, w, h, id);
        if (font)
            SendMessageW(b, WM_SETFONT, (WPARAM)font, TRUE);
        WNDPROC prev = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(b, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HoverBtnProc)));
        if (!g_origBtnProc)
            g_origBtnProc = prev;
        return b;
    };

    auto makeEdit = [&](const wchar_t *text, DWORD extraStyle, int x, int y, int w, int h, int id) -> HWND {
        const int visualH = st.S(h);
        const int editH = (st.uiTextHeight > 0 && st.uiTextHeight + st.S(2) < visualH)
                              ? (st.uiTextHeight + st.S(2))
                              : visualH;
        const int offsetY = (visualH - editH) / 2;
        HWND e = CreateWindowExW(0, L"EDIT", text,
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP | extraStyle,
                                 st.S(x), st.S(y) + offsetY, st.S(w), editH,
                                 hwnd, (HMENU)(INT_PTR)id, hInst, nullptr);
        SendMessageW(e, WM_SETFONT, (WPARAM)st.uiFont, TRUE);
        SendMessageW(e, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(st.S(6), st.S(6)));
        return e;
    };

    auto makeChk = [&](const wchar_t *text, int x, int y, int w, int h, int id) -> HWND {
        HWND c = makeCtrl(L"BUTTON", text, BS_AUTOCHECKBOX | WS_TABSTOP, x, y, w, h, id);
        ApplyControlTheme(c, L"");
        return c;
    };

    // Header
    HWND hdr = makeCtrl(L"STATIC", L"OpenNeoUA", SS_LEFT | SS_NOPREFIX, 24, 16, 280, 34, ID_TITLE_LABEL);
    SendMessageW(hdr, WM_SETFONT, (WPARAM)st.titleFont, TRUE);

    HWND sub = makeCtrl(L"STATIC", L"Urban Assault Evolution  \u2022  Engine & Studio", SS_LEFT | SS_NOPREFIX,
                        24, 50, 420, 20, ID_SUBTITLE_LABEL);
    SendMessageW(sub, WM_SETFONT, (WPARAM)st.smallFont, TRUE);

    st.themeBtn = makeBtn(L"Theme: Dark", 536, 22, 120, 32, ID_THEME_BTN);

    // Card 1: Game Data (24, 82, 632, 110)
    HWND dataTitle = makeCtrl(L"STATIC", L"Game Data", SS_LEFT | SS_NOPREFIX, 40, 92, 200, 20, ID_DATA_CARD_TITLE);
    SendMessageW(dataTitle, WM_SETFONT, (WPARAM)st.sectionFont, TRUE);

    st.dataEdit = makeEdit(ToWide(st.dataDir.u8string()).c_str(), 0, 40, 119, 416, 28, ID_DATA_EDIT);
    makeBtn(L"Browse...", 466, 119, 92, 28, ID_BROWSE_BTN);
    makeBtn(L"Open", 566, 119, 74, 28, ID_OPEN_DATA_BTN);

    st.statusLabel = makeCtrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 40, 154, 600, 28, ID_STATUS_LABEL);
    SendMessageW(st.statusLabel, WM_SETFONT, (WPARAM)st.smallFont, TRUE);

    // Card 2: Quick Settings (24, 206, 632, 256)
    HWND settingsTitle = makeCtrl(L"STATIC", L"Quick Settings (OpenNeoUA.ini)", SS_LEFT | SS_NOPREFIX,
                                  40, 216, 320, 20, ID_SETTINGS_CARD_TITLE);
    SendMessageW(settingsTitle, WM_SETFONT, (WPARAM)st.sectionFont, TRUE);

    makeCtrl(L"STATIC", L"VSync:", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, 40, 248, 105, 26, 0);
    st.vsyncCombo = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 148, 248, 178, 140, ID_VSYNC_COMBO);
    SendMessageW(st.vsyncCombo, CB_ADDSTRING, 0, (LPARAM)L"0 - Off");
    SendMessageW(st.vsyncCombo, CB_ADDSTRING, 0, (LPARAM)L"1 - On");
    SendMessageW(st.vsyncCombo, CB_ADDSTRING, 0, (LPARAM)L"2 - Low Latency");

    makeCtrl(L"STATIC", L"Max FPS:", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, 356, 248, 115, 26, 0);
    st.maxFpsEdit = makeEdit(L"240", ES_NUMBER, 476, 248, 100, 26, ID_MAXFPS_EDIT);

    makeCtrl(L"STATIC", L"Shadow dist.:", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, 40, 284, 105, 26, 0);
    st.shadowEdit = makeEdit(L"4052", ES_NUMBER, 148, 284, 100, 26, ID_SHADOW_EDIT);

    makeCtrl(L"STATIC", L"Bloom (0..1):", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, 356, 284, 115, 26, 0);
    st.bloomEdit = makeEdit(L"0.60", 0, 476, 284, 100, 26, ID_BLOOM_EDIT);

    st.dynLightsChk = makeChk(L"Dynamic Lights", 40, 326, 290, 22, ID_DYNLIGHTS_CHK);
    st.mipmapsChk = makeChk(L"Mipmaps (16x Anisotropic)", 40, 354, 290, 22, ID_MIPMAPS_CHK);
    st.retroUiChk = makeChk(L"Retro Interface", 40, 382, 290, 22, ID_RETROUI_CHK);
    st.retroCurChk = makeChk(L"Retro Cursors", 40, 410, 290, 22, ID_RETROCUR_CHK);

    st.cockpitChk = makeChk(L"Cockpit Camera", 356, 326, 280, 22, ID_COCKPIT_CHK);
    st.allFactionsChk = makeChk(L"Play All Factions", 356, 354, 280, 22, ID_ALLFACTIONS_CHK);
    st.crashDiagChk = makeChk(L"Crash Diagnostics", 356, 382, 280, 22, ID_CRASHDIAG_CHK);

    makeBtn(L"Save Settings", 504, 418, 136, 30, ID_SAVE_BTN);

    // Footer actions
    st.playBtn = makeBtn(L"Play OpenNeoUA", 24, 478, 290, 44, ID_PLAY_BTN, st.boldUiFont);
    makeBtn(L"Open Studio", 328, 478, 196, 44, ID_STUDIO_BTN);

    const std::wstring verText = ToWide("v" + st.version);
    HWND verLbl = makeCtrl(L"STATIC", verText.c_str(), SS_RIGHT | SS_NOPREFIX, 532, 492, 124, 20, ID_VERSION_LABEL);
    SendMessageW(verLbl, WM_SETFONT, (WPARAM)st.smallFont, TRUE);
}

void DrawRoundedCard(HDC hdc, const RECT &rc, int radius, COLORREF fill, COLORREF border)
{
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBr = SelectObject(hdc, br);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

void DrawEditBox(const WindowState &st, HDC hdc, int x, int y, int w, int h, COLORREF fill, COLORREF border)
{
    RECT rc{st.S(x) - 1, st.S(y) - 1, st.S(x + w) + 1, st.S(y + h) + 1};
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBr = SelectObject(hdc, br);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

void DrawOwnerButton(const WindowState &st, const DRAWITEMSTRUCT *dis)
{
    const ThemePalette pal = GetPalette(st.theme);
    const bool isAccent = (dis->CtlID == ID_PLAY_BTN);
    const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    const bool hovered = GetWindowLongPtrW(dis->hwndItem, GWLP_USERDATA) != 0;
    const bool focused = (dis->itemState & ODS_FOCUS) != 0;

    COLORREF bg = isAccent ? pal.accentBg : pal.btnBg;
    if (pressed)
        bg = isAccent ? pal.accentPressed : pal.btnPressed;
    else if (hovered)
        bg = isAccent ? pal.accentHover : pal.btnHover;

    const COLORREF border = isAccent ? bg : pal.btnBorder;
    const COLORREF fg = isAccent ? pal.accentText : pal.text;

    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;

    // Fill behind rounded corners with parent background
    const bool inCard = (dis->CtlID == ID_BROWSE_BTN || dis->CtlID == ID_OPEN_DATA_BTN || dis->CtlID == ID_SAVE_BTN);
    HBRUSH parentBr = inCard ? st.cardBrush : st.windowBrush;
    FillRect(hdc, &rc, parentBr);

    DrawRoundedCard(hdc, rc, st.S(6), bg, border);

    if (focused && !(dis->itemState & ODS_NOFOCUSRECT))
    {
        RECT focusRc = rc;
        InflateRect(&focusRc, -st.S(3), -st.S(3));
        DrawFocusRect(hdc, &focusRc);
    }

    const std::wstring text = GetControlText(dis->hwndItem);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, fg);
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(dis->hwndItem, WM_GETFONT, 0, 0));
    HGDIOBJ oldFont = font ? SelectObject(hdc, font) : nullptr;
    DrawTextW(hdc, text.c_str(), (int)text.size(), &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (oldFont)
        SelectObject(hdc, oldFont);
}

LRESULT CALLBACK LauncherWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    auto *st = reinterpret_cast<WindowState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg)
    {
    case WM_CREATE:
    {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = reinterpret_cast<WindowState *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hwnd = hwnd;

        HDC hdc = GetDC(hwnd);
        st->dpi = GetDeviceCaps(hdc, LOGPIXELSX);
        if (st->dpi <= 0)
            st->dpi = 96;
        ReleaseDC(hwnd, hdc);

        NONCLIENTMETRICSW ncm{};
        ncm.cbSize = sizeof(ncm);
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);

        st->uiFont = CreateFontIndirectW(&ncm.lfMessageFont);
        {
            HDC fontDc = GetDC(hwnd);
            HGDIOBJ oldF = SelectObject(fontDc, st->uiFont);
            TEXTMETRICW tm{};
            if (GetTextMetricsW(fontDc, &tm))
                st->uiTextHeight = tm.tmHeight;
            SelectObject(fontDc, oldF);
            ReleaseDC(hwnd, fontDc);
        }
        LOGFONTW boldLf = ncm.lfMessageFont;
        boldLf.lfWeight = FW_SEMIBOLD;
        st->boldUiFont = CreateFontIndirectW(&boldLf);

        LOGFONTW titleLf = ncm.lfMessageFont;
        titleLf.lfHeight = -st->S(24);
        titleLf.lfWeight = FW_BOLD;
        st->titleFont = CreateFontIndirectW(&titleLf);

        LOGFONTW secLf = ncm.lfMessageFont;
        secLf.lfHeight = -st->S(13);
        secLf.lfWeight = FW_SEMIBOLD;
        st->sectionFont = CreateFontIndirectW(&secLf);

        LOGFONTW smallLf = ncm.lfMessageFont;
        smallLf.lfHeight = -st->S(12);
        st->smallFont = CreateFontIndirectW(&smallLf);

        CreateControls(hwnd, *st, cs->hInstance);
        ApplyTheme(*st);
        RefreshFromDataDir(*st);
        return 0;
    }

    case WM_ERASEBKGND:
    {
        if (st && st->windowBrush)
        {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, st->windowBrush);
            return 1;
        }
        break;
    }

    case WM_PAINT:
    {
        if (st)
        {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            const ThemePalette pal = GetPalette(st->theme);

            RECT dataCard{st->S(24), st->S(82), st->S(656), st->S(192)};
            DrawRoundedCard(hdc, dataCard, st->S(8), pal.cardBg, pal.cardBorder);

            RECT settingsCard{st->S(24), st->S(206), st->S(656), st->S(462)};
            DrawRoundedCard(hdc, settingsCard, st->S(8), pal.cardBg, pal.cardBorder);

            DrawEditBox(*st, hdc, 40, 119, 416, 28, pal.inputBg, pal.inputBorder);
            DrawEditBox(*st, hdc, 476, 248, 100, 26, pal.inputBg, pal.inputBorder);
            DrawEditBox(*st, hdc, 148, 284, 100, 26, pal.inputBg, pal.inputBorder);
            DrawEditBox(*st, hdc, 476, 284, 100, 26, pal.inputBg, pal.inputBorder);

            EndPaint(hwnd, &ps);
            return 0;
        }
        break;
    }

    case WM_DRAWITEM:
    {
        if (st)
        {
            const auto *dis = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
            if (dis && dis->CtlType == ODT_BUTTON)
            {
                DrawOwnerButton(*st, dis);
                return TRUE;
            }
        }
        break;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    {
        if (st)
        {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            HWND ctrl = reinterpret_cast<HWND>(lParam);
            const int id = GetDlgCtrlID(ctrl);
            const ThemePalette pal = GetPalette(st->theme);
            const bool onWindow = (id == ID_TITLE_LABEL || id == ID_SUBTITLE_LABEL || id == ID_VERSION_LABEL);

            SetBkMode(hdc, OPAQUE);
            SetBkColor(hdc, onWindow ? pal.windowBg : pal.cardBg);

            if (ctrl == st->statusLabel)
            {
                if (st->dataStatus == DataStatus::Ready)
                    SetTextColor(hdc, pal.statusReady);
                else if (st->dataStatus == DataStatus::MissingOriginalGame)
                    SetTextColor(hdc, pal.statusWarn);
                else
                    SetTextColor(hdc, pal.statusErr);
            }
            else if (id == ID_SUBTITLE_LABEL || id == ID_VERSION_LABEL)
            {
                SetTextColor(hdc, pal.mutedText);
            }
            else
            {
                SetTextColor(hdc, pal.text);
            }
            return reinterpret_cast<LRESULT>(onWindow ? st->windowBrush : st->cardBrush);
        }
        break;
    }

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    {
        if (st)
        {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            const ThemePalette pal = GetPalette(st->theme);
            SetTextColor(hdc, pal.text);
            SetBkColor(hdc, pal.inputBg);
            return reinterpret_cast<LRESULT>(st->inputBrush);
        }
        break;
    }

    case WM_COMMAND:
    {
        if (!st)
            break;
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);

        if (id == ID_DATA_EDIT && code == EN_KILLFOCUS)
        {
            RefreshFromDataDir(*st);
            return 0;
        }
        if (id == ID_THEME_BTN)
        {
            st->theme = (st->theme == Theme::Dark) ? Theme::Light : Theme::Dark;
            SaveTheme(st->exeDir, st->theme);
            ApplyTheme(*st);
            return 0;
        }
        if (id == ID_BROWSE_BTN)
        {
            const std::wstring picked = BrowseFolderDialog(hwnd, ToWide(st->dataDir.u8string()));
            if (!picked.empty())
            {
                SetWindowTextW(st->dataEdit, picked.c_str());
                SaveDataDir(st->exeDir, fs::u8path(ToUtf8(picked)));
                RefreshFromDataDir(*st);
            }
            return 0;
        }
        if (id == ID_OPEN_DATA_BTN)
        {
            OpenFolder(fs::u8path(ToUtf8(GetControlText(st->dataEdit))));
            return 0;
        }
        if (id == ID_SAVE_BTN)
        {
            std::string err;
            if (!PersistUiState(*st, &err))
                ShowErrorBox(hwnd, "OpenNeoUA", err);
            else
                RefreshFromDataDir(*st);
            return 0;
        }
        if (id == ID_PLAY_BTN)
        {
            std::string err;
            if (!PersistUiState(*st, &err))
            {
                ShowErrorBox(hwnd, "OpenNeoUA", err);
                return 0;
            }
            if (!LaunchEngine(st->exeDir, st->dataDir, &err))
                ShowErrorBox(hwnd, "OpenNeoUA", err);
            return 0;
        }
        if (id == ID_STUDIO_BTN)
        {
            st->dataDir = fs::u8path(ToUtf8(GetControlText(st->dataEdit)));
            SaveDataDir(st->exeDir, st->dataDir);
            std::string err;
            if (!LaunchStudio(st->exeDir, st->dataDir, &err))
                ShowErrorBox(hwnd, "OpenNeoUA Studio", err);
            return 0;
        }
        break;
    }

    case WM_DESTROY:
        if (st)
        {
            if (st->titleFont) DeleteObject(st->titleFont);
            if (st->sectionFont) DeleteObject(st->sectionFont);
            if (st->uiFont) DeleteObject(st->uiFont);
            if (st->boldUiFont) DeleteObject(st->boldUiFont);
            if (st->smallFont) DeleteObject(st->smallFont);
            if (st->windowBrush) DeleteObject(st->windowBrush);
            if (st->cardBrush) DeleteObject(st->cardBrush);
            if (st->inputBrush) DeleteObject(st->inputBrush);
        }
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

fs::path ExecutableDir()
{
    wchar_t buf[32768] = {};
    const DWORD len = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    if (len == 0)
        return fs::current_path();
    return fs::path(std::wstring(buf, len)).parent_path();
}

bool LaunchEngine(const fs::path &exeDir, const fs::path &dataDir, std::string *error)
{
    const fs::path engineExe = exeDir / "bin" / "OpenNeoUA_Engine.exe";
    std::error_code ec;
    if (!fs::is_regular_file(engineExe, ec))
    {
        if (error)
            *error = "Engine executable not found: " + engineExe.u8string();
        return false;
    }
    const fs::path gameRoot = GameRootFromDataDir(dataDir);
    const std::wstring cmd = L"\"" + engineExe.wstring() + L"\" --gamedir \"" + gameRoot.wstring() + L"\"";
    return SpawnDetached(cmd, gameRoot.wstring(), nullptr, error);
}

bool LaunchStudio(const fs::path &exeDir, const fs::path &dataDir, std::string *error)
{
    const fs::path studioDir = exeDir / "OpenNeoUAStudio";
    const fs::path studioExe = studioDir / "OpenNeoUAStudio.exe";
    const std::wstring env = BuildChildEnvironmentWithVar(L"ONUA_DATA", dataDir.wstring());

    std::error_code ec;
    if (fs::is_regular_file(studioExe, ec))
    {
        const std::wstring cmd = L"\"" + studioExe.wstring() + L"\"";
        return SpawnDetached(cmd, studioDir.wstring(), &env, error);
    }

    const fs::path mainPy = studioDir / "main.py";
    if (!fs::is_regular_file(mainPy, ec))
    {
        if (error)
            *error = "OpenNeoUA Studio not found in: " + studioDir.u8string();
        return false;
    }

    // Source fallback when OpenNeoUAStudio.exe has not been built yet.
    const wchar_t *pyLaunchers[] = {L"py", L"python"};
    for (const wchar_t *py : pyLaunchers)
    {
        wchar_t resolved[MAX_PATH] = {};
        if (SearchPathW(nullptr, py, L".exe", MAX_PATH, resolved, nullptr) > 0)
        {
            const std::wstring cmd = L"\"" + std::wstring(resolved) + L"\" \"" + mainPy.wstring() + L"\"";
            return SpawnDetached(cmd, studioDir.wstring(), &env, error);
        }
    }
    if (error)
        *error = "Neither OpenNeoUAStudio.exe nor Python was found.";
    return false;
}

void OpenFolder(const fs::path &folder)
{
    std::error_code ec;
    if (fs::exists(folder, ec))
        ShellExecuteW(nullptr, L"open", folder.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

} // namespace Launcher

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow)
{
    using namespace Launcher;

    int argc = 0;
    LPWSTR *wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> cliArgs;
    if (wargv)
    {
        for (int i = 1; i < argc; ++i)
            cliArgs.push_back(ToUtf8(wargv[i]));
        LocalFree(wargv);
    }

    const Args args = ParseArgs(cliArgs);
    const fs::path exeDir = ExecutableDir();
    const std::string version = ReadVersion(exeDir);

    if (!args.error.empty())
    {
        MessageBoxW(nullptr, ToWide(args.error + "\n\n" + HelpText()).c_str(), L"OpenNeoUA", MB_OK | MB_ICONERROR);
        return 1;
    }
    if (args.help)
    {
        MessageBoxW(nullptr, ToWide(HelpText()).c_str(), L"OpenNeoUA", MB_OK | MB_ICONINFORMATION);
        return 0;
    }
    if (args.version)
    {
        if (AttachConsole(ATTACH_PARENT_PROCESS))
        {
            FILE *fp = nullptr;
            freopen_s(&fp, "CONOUT$", "w", stdout);
            std::printf("%s\n", version.c_str());
        }
        else
        {
            MessageBoxW(nullptr, ToWide("OpenNeoUA " + version).c_str(), L"OpenNeoUA", MB_OK | MB_ICONINFORMATION);
        }
        return 0;
    }

    fs::path dataDir = args.dataGiven ? args.dataDir : LoadDataDir(exeDir);
    if (args.dataGiven)
        SaveDataDir(exeDir, dataDir);

    if (args.play || args.studio)
    {
        std::string err;
        if (args.play && !LaunchEngine(exeDir, dataDir, &err))
        {
            ShowErrorBox(nullptr, "OpenNeoUA", err);
            return 1;
        }
        if (args.studio && !LaunchStudio(exeDir, dataDir, &err))
        {
            ShowErrorBox(nullptr, "OpenNeoUA Studio", err);
            return 1;
        }
        return 0;
    }

    SetProcessDPIAware();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES};
    InitCommonControlsEx(&icc);

    WindowState state;
    state.exeDir = exeDir;
    state.dataDir = dataDir;
    state.version = version;
    state.theme = LoadTheme(exeDir);

    const wchar_t *className = L"OpenNeoUALauncherWnd";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = LauncherWndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, L"id");
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = className;
    RegisterClassExW(&wc);

    HDC screenDc = GetDC(nullptr);
    const int screenDpi = screenDc ? GetDeviceCaps(screenDc, LOGPIXELSX) : 96;
    if (screenDc)
        ReleaseDC(nullptr, screenDc);

    const int width = MulDiv(680, screenDpi > 0 ? screenDpi : 96, 96);
    const int height = MulDiv(548, screenDpi > 0 ? screenDpi : 96, 96);
    RECT rc{0, 0, width, height};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&rc, style, FALSE);
    const int winW = rc.right - rc.left;
    const int winH = rc.bottom - rc.top;
    const int posX = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    const int posY = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;

    const std::wstring title = ToWide("OpenNeoUA Launcher");
    HWND hwnd = CreateWindowExW(0, className, title.c_str(), style, posX, posY, winW, winH,
                                nullptr, nullptr, hInst, &state);
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        if (!IsDialogMessageW(hwnd, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    CoUninitialize();
    return 0;
}
