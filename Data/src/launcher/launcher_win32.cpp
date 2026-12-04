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
    ID_DATA_EDIT = 1001,
    ID_BROWSE_BTN = 1002,
    ID_OPEN_DATA_BTN = 1003,
    ID_STATUS_LABEL = 1004,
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

struct WindowState
{
    fs::path exeDir;
    fs::path dataDir;
    std::string version;
    DataStatus dataStatus = DataStatus::InvalidFolder;
    HFONT titleFont = nullptr;
    HFONT uiFont = nullptr;
    HFONT smallFont = nullptr;
    HBRUSH bgBrush = nullptr;
    HWND hwnd = nullptr;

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
};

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

void CreateControls(HWND hwnd, WindowState &st, HINSTANCE hInst)
{
    auto makeCtrl = [&](const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id,
                        DWORD exStyle = 0) -> HWND {
        HWND c = CreateWindowExW(exStyle, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, hwnd,
                                 (HMENU)(INT_PTR)id, hInst, nullptr);
        SendMessageW(c, WM_SETFONT, (WPARAM)st.uiFont, TRUE);
        return c;
    };

    HWND hdr = makeCtrl(L"STATIC", L"OpenNeoUA", SS_LEFT, 20, 14, 240, 26, 0);
    SendMessageW(hdr, WM_SETFONT, (WPARAM)st.titleFont, TRUE);
    HWND sub = makeCtrl(L"STATIC", L"Urban Assault Evolution  \u2022  Engine & Studio", SS_LEFT, 20, 42, 420, 18, 0);
    SendMessageW(sub, WM_SETFONT, (WPARAM)st.smallFont, TRUE);

    makeCtrl(L"STATIC", L"Game Data:", SS_LEFT, 20, 74, 78, 20, 0);
    st.dataEdit = makeCtrl(L"EDIT", ToWide(st.dataDir.u8string()).c_str(),
                           ES_AUTOHSCROLL | WS_TABSTOP, 102, 70, 286, 24, ID_DATA_EDIT, WS_EX_CLIENTEDGE);
    makeCtrl(L"BUTTON", L"Browse...", BS_PUSHBUTTON | WS_TABSTOP, 396, 69, 80, 26, ID_BROWSE_BTN);
    makeCtrl(L"BUTTON", L"Open", BS_PUSHBUTTON | WS_TABSTOP, 482, 69, 74, 26, ID_OPEN_DATA_BTN);

    st.statusLabel = makeCtrl(L"STATIC", L"", SS_LEFT, 102, 100, 454, 32, ID_STATUS_LABEL);
    SendMessageW(st.statusLabel, WM_SETFONT, (WPARAM)st.smallFont, TRUE);

    makeCtrl(L"BUTTON", L"Quick Settings (OpenNeoUA.ini)", BS_GROUPBOX, 20, 138, 536, 232, 0);

    makeCtrl(L"STATIC", L"VSync:", SS_LEFT, 36, 166, 70, 20, 0);
    st.vsyncCombo = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 112, 162, 150, 120, ID_VSYNC_COMBO);
    SendMessageW(st.vsyncCombo, CB_ADDSTRING, 0, (LPARAM)L"0 - Off");
    SendMessageW(st.vsyncCombo, CB_ADDSTRING, 0, (LPARAM)L"1 - On");
    SendMessageW(st.vsyncCombo, CB_ADDSTRING, 0, (LPARAM)L"2 - Low Latency");

    makeCtrl(L"STATIC", L"Max FPS:", SS_LEFT, 296, 166, 84, 20, 0);
    st.maxFpsEdit = makeCtrl(L"EDIT", L"240", ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP, 396, 163, 76, 22, ID_MAXFPS_EDIT,
                             WS_EX_CLIENTEDGE);

    makeCtrl(L"STATIC", L"Shadow dist.:", SS_LEFT, 36, 198, 74, 20, 0);
    st.shadowEdit = makeCtrl(L"EDIT", L"4052", ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP, 112, 195, 86, 22, ID_SHADOW_EDIT,
                             WS_EX_CLIENTEDGE);

    makeCtrl(L"STATIC", L"Bloom (0..1):", SS_LEFT, 296, 198, 86, 20, 0);
    st.bloomEdit = makeCtrl(L"EDIT", L"0.60", ES_AUTOHSCROLL | WS_TABSTOP, 396, 195, 76, 22, ID_BLOOM_EDIT,
                            WS_EX_CLIENTEDGE);

    st.dynLightsChk = makeCtrl(L"BUTTON", L"Dynamic Lights", BS_AUTOCHECKBOX | WS_TABSTOP, 36, 234, 220, 22, ID_DYNLIGHTS_CHK);
    st.mipmapsChk = makeCtrl(L"BUTTON", L"Mipmaps (16x Anisotropic)", BS_AUTOCHECKBOX | WS_TABSTOP, 36, 260, 220, 22, ID_MIPMAPS_CHK);
    st.retroUiChk = makeCtrl(L"BUTTON", L"Retro Interface", BS_AUTOCHECKBOX | WS_TABSTOP, 36, 286, 220, 22, ID_RETROUI_CHK);
    st.retroCurChk = makeCtrl(L"BUTTON", L"Retro Cursors", BS_AUTOCHECKBOX | WS_TABSTOP, 36, 312, 220, 22, ID_RETROCUR_CHK);

    st.cockpitChk = makeCtrl(L"BUTTON", L"Cockpit Camera", BS_AUTOCHECKBOX | WS_TABSTOP, 296, 234, 240, 22, ID_COCKPIT_CHK);
    st.allFactionsChk = makeCtrl(L"BUTTON", L"Play All Factions", BS_AUTOCHECKBOX | WS_TABSTOP, 296, 260, 240, 22, ID_ALLFACTIONS_CHK);
    st.crashDiagChk = makeCtrl(L"BUTTON", L"Crash Diagnostics", BS_AUTOCHECKBOX | WS_TABSTOP, 296, 286, 240, 22, ID_CRASHDIAG_CHK);

    makeCtrl(L"BUTTON", L"Save Settings", BS_PUSHBUTTON | WS_TABSTOP, 424, 332, 114, 26, ID_SAVE_BTN);

    makeCtrl(L"BUTTON", L"Play OpenNeoUA", BS_DEFPUSHBUTTON | WS_TABSTOP, 20, 386, 252, 42, ID_PLAY_BTN);
    makeCtrl(L"BUTTON", L"Open Studio", BS_PUSHBUTTON | WS_TABSTOP, 286, 386, 170, 42, ID_STUDIO_BTN);

    const std::wstring verText = ToWide("v" + st.version);
    HWND verLbl = makeCtrl(L"STATIC", verText.c_str(), SS_RIGHT, 380, 434, 176, 18, ID_VERSION_LABEL);
    SendMessageW(verLbl, WM_SETFONT, (WPARAM)st.smallFont, TRUE);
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

        NONCLIENTMETRICSW ncm{};
        ncm.cbSize = sizeof(ncm);
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        st->uiFont = CreateFontIndirectW(&ncm.lfMessageFont);
        LOGFONTW titleLf = ncm.lfMessageFont;
        titleLf.lfHeight = -22;
        titleLf.lfWeight = FW_SEMIBOLD;
        st->titleFont = CreateFontIndirectW(&titleLf);
        LOGFONTW smallLf = ncm.lfMessageFont;
        smallLf.lfHeight = -12;
        st->smallFont = CreateFontIndirectW(&smallLf);
        st->bgBrush = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));

        CreateControls(hwnd, *st, cs->hInstance);
        RefreshFromDataDir(*st);
        return 0;
    }

    case WM_CTLCOLORSTATIC:
    {
        if (st)
        {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            HWND ctrl = reinterpret_cast<HWND>(lParam);
            SetBkMode(hdc, TRANSPARENT);
            if (ctrl == st->statusLabel)
            {
                if (st->dataStatus == DataStatus::Ready)
                    SetTextColor(hdc, RGB(20, 120, 45));
                else if (st->dataStatus == DataStatus::MissingOriginalGame)
                    SetTextColor(hdc, RGB(175, 105, 0));
                else
                    SetTextColor(hdc, RGB(180, 35, 35));
            }
            else if (GetDlgCtrlID(ctrl) == ID_VERSION_LABEL)
            {
                SetTextColor(hdc, GetSysColor(COLOR_GRAYTEXT));
            }
            else
            {
                SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
            }
            return reinterpret_cast<LRESULT>(st->bgBrush);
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
            if (st->uiFont) DeleteObject(st->uiFont);
            if (st->smallFont) DeleteObject(st->smallFont);
            if (st->bgBrush) DeleteObject(st->bgBrush);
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

    const wchar_t *className = L"OpenNeoUALauncherWnd";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = LauncherWndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, L"id");
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = className;
    RegisterClassExW(&wc);

    const int width = 584;
    const int height = 492;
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
