// Win32 entry point. No CLR, WinForms or network initialization until the panel is needed.
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <oleauto.h>
#include <wrl/client.h>
#include <strsafe.h>
#include <stdlib.h>
#import "mscoree.tlb" raw_interfaces_only named_guids no_implementation exclude("IMarshal", "IStream", "ISequentialStream", "_LARGE_INTEGER", "_ULARGE_INTEGER", "tagSTATSTG", "_FILETIME")
#import "mscorlib.tlb" raw_interfaces_only no_implementation rename("ReportEvent", "InteropReportEvent")
using Microsoft::WRL::ComPtr;

// Host the embedded C# entry point on the same STA thread. Neither a second process
// nor an extracted assembly is needed. The type libraries ship with .NET Framework.
#define CHECK(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) return hr_; } while (0)
static HRESULT RunPanel(HWND strip) {
    CHECK(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    HMODULE shim = LoadLibraryExW(L"mscoree.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!shim) return HRESULT_FROM_WIN32(GetLastError());
    using Bind = HRESULT (STDAPICALLTYPE *)(LPCWSTR, LPCWSTR, DWORD, REFCLSID, REFIID, void**);
    auto bind = reinterpret_cast<Bind>(GetProcAddress(shim, "CorBindToRuntimeEx"));
    if (!bind) return E_NOINTERFACE;
    ComPtr<mscoree::ICorRuntimeHost> host;
    CHECK(bind(L"v4.0.30319", L"wks", 0, mscoree::CLSID_CorRuntimeHost, IID_PPV_ARGS(&host)));
    CHECK(host->Start());
    ComPtr<IUnknown> unknown;
    CHECK(host->GetDefaultDomain(&unknown));
    ComPtr<mscorlib::_AppDomain> domain;
    CHECK(unknown.As(&domain));

    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(1), RT_RCDATA);
    const void* image = LockResource(LoadResource(nullptr, resource));
    DWORD size = SizeofResource(nullptr, resource);
    if (!image || !size) return E_FAIL;
    SAFEARRAY* bytes = SafeArrayCreateVector(VT_UI1, 0, size);
    if (!bytes) return E_OUTOFMEMORY;
    CopyMemory(bytes->pvData, image, size);
    ComPtr<mscorlib::_Assembly> assembly;
    HRESULT loaded = domain->Load_3(bytes, &assembly);
    SafeArrayDestroy(bytes);
    CHECK(loaded);
    ComPtr<mscorlib::_MethodInfo> main;
    CHECK(assembly->get_EntryPoint(&main));
    if (!main) return E_FAIL;
    // The managed message loop closes the strip once the form has been created.
    if (strip) PostMessageW(strip, WM_CLOSE, 0, 0);
    VARIANT empty = {}, result = {};
    return main->Invoke_3(empty, nullptr, &result);
}

static void EnsureAutoStart() {
    if (GetEnvironmentVariableW(L"MILKMAN_DATA_DIR", nullptr, 0)) return; // isolated desktop tests
    constexpr auto key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    wchar_t desired[MAX_PATH + 3] = L"\"", current[MAX_PATH + 3];
    DWORD n = GetModuleFileNameW(nullptr, desired + 1, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    desired[n + 1] = L'"';
    DWORD len = sizeof current;
    if (RegGetValueW(HKEY_CURRENT_USER, key, L"Milkman", RRF_RT_REG_SZ, nullptr, current, &len) == ERROR_SUCCESS
        && wcscmp(desired, current) == 0) return;
    RegSetKeyValueW(HKEY_CURRENT_USER, key, L"Milkman", REG_SZ, desired, (n + 3) * sizeof(wchar_t));
}

// Fast path for the small UTF-8 config written by Config.SaveTo. Read only
// top-level placement fields; any unsupported layout goes to Config.Load.
struct Placement {
    wchar_t monitor[CCHDEVICENAME] = {};
    int x = -1, y = -1;
    bool docked = false;
};

static bool ReadPlacement(Placement& pos) {
    wchar_t path[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"MILKMAN_DATA_DIR", path, MAX_PATH);
    if (!n) {
        n = GetEnvironmentVariableW(L"LOCALAPPDATA", path, MAX_PATH);
        if (!n || n >= MAX_PATH || FAILED(StringCchCatW(path, MAX_PATH, L"\\Milkman"))) return false;
    }
    if (n >= MAX_PATH || FAILED(StringCchCatW(path, MAX_PATH, L"\\config.json"))) return false;
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    char data[16384];
    DWORD count;
    BOOL ok = ReadFile(file, data, sizeof data, &count, nullptr);
    CloseHandle(file);
    if (!ok || !count || count >= sizeof data || memchr(data, 0, count)) return false;
    data[count] = 0;
    const char* p = data;
    if (count >= 3 && !memcmp(p, "\xef\xbb\xbf", 3)) p += 3;
    constexpr auto space = " \t\r\n";
    p += strspn(p, space);
    if (*p != '{') return false;
    int depth = 0;
    while (*p) {
        char c = *p++;
        if (c == '{' || c == '[') ++depth;
        if (c == '}' || c == ']') {
            if (--depth == 0) return c == '}' && !p[strspn(p, space)] && pos.docked && *pos.monitor && pos.x >= 0 && pos.y >= 0;
        }
        if (c != '"') continue;
        const char* key = p;
        while (*p && *p != '"') {
            if (*p == '\\' && p[1]) ++p;
            ++p;
        }
        if (!*p) return false;
        ++p;
        if (depth != 1) continue;
        p += strspn(p, space);
        if (*p != ':') continue;
        ++p;
        p += strspn(p, space);
        if (!strncmp(key, "Docked\"", 7)) pos.docked = !strncmp(p, "true", 4);
        else if (!strncmp(key, "OffsetX\"", 8) || !strncmp(key, "OffsetY\"", 8)) {
            char* end;
            long value = strtol(p, &end, 10);
            if (end == p || value < 0 || value == LONG_MAX || !strchr(",}", end[strspn(end, space)])) return false;
            (key[6] == 'X' ? pos.x : pos.y) = value;
        } else if (!strncmp(key, "Monitor\"", 8)) {
            if (*p++ != '"') return false;
            int i = 0;
            while (*p && *p != '"') {
                if (*p == '\\' && *++p != '\\') return false;
                if (i >= CCHDEVICENAME - 1 || *p < ' ') return false;
                pos.monitor[i++] = *p++;
            }
            if (!*p) return false;
            pos.monitor[i] = 0;
            ++p;
        }
    }
    return false;
}

// Match ScreenLayout.CanDock: no other screen may sit above the target
// within its horizontal span. Defer unusual display layouts to WinForms.
static BOOL CALLBACK FindScreen(HMONITOR monitor, HDC, LPRECT, LPARAM param) {
    auto& target = *reinterpret_cast<MONITORINFOEXW*>(param);
    MONITORINFOEXW info = {};
    info.cbSize = sizeof info;
    if (GetMonitorInfoW(monitor, &info) && !_wcsicmp(info.szDevice, target.szDevice)) {
        target = info;
        return FALSE;
    }
    return TRUE;
}
static BOOL CALLBACK CanDock(HMONITOR, HDC, LPRECT other, LPARAM param) {
    const RECT& r = *reinterpret_cast<RECT*>(param);
    return other->bottom > r.top || other->right <= r.left || other->left >= r.right;
}

// The visible strip is the bottom five pixels of a larger rounded panel.
// Draw it once per layout, using premultiplied BGRA for UpdateLayeredWindow.
static constexpr int Peek = 5;
static bool DrawStrip(HWND strip, int x, int y, int width, int dpi) {
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -Peek; // top down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) return false;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) { DeleteObject(bitmap); return false; }
    HGDIOBJ old = SelectObject(dc, bitmap);
    const int radius = MulDiv(8, dpi, 96);
    constexpr DWORD milk = 0xCCC9C6C2, border = 0x68262626;
    for (int row = 0; row < Peek; ++row) {
        DWORD* line = static_cast<DWORD*>(bits) + row * width;
        for (int i = 0; i < width; ++i) line[i] = row == Peek - 1 ? border : milk;
        // Only the two short arcs need antialiasing. Sample one and mirror it.
        for (int i = 0; i < radius; ++i) {
            int fill = 0, edge = 0;
            for (int sy = 1; sy < 8; sy += 2) for (int sx = 1; sx < 8; sx += 2) {
                int dx = (radius - i) * 8 - sx, dy = (radius - Peek + row) * 8 + sy;
                int d2 = dx * dx + dy * dy;
                if (d2 < (radius-1) * (radius-1) * 64) ++fill;
                else if (d2 < radius * radius * 64) ++edge;
            }
            DWORD pixel = 0;
            for (int shift = 0; shift < 32; shift += 8) {
                DWORD sum = ((milk >> shift) & 255) * fill + ((border >> shift) & 255) * edge;
                pixel |= ((sum + 8) / 16) << shift;
            }
            line[i] = line[width - 1 - i] = pixel;
        }
    }
    POINT dest = {x, y}, origin = {};
    SIZE size = {width, Peek};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    BOOL drawn = UpdateLayeredWindow(strip, nullptr, &dest, &size, dc, &origin, 0, &blend, ULW_ALPHA);
    SelectObject(dc, old);
    DeleteDC(dc);
    DeleteObject(bitmap);
    return drawn && SetWindowPos(strip, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static bool PositionStrip(HWND strip, const Placement& pos, RECT& screen) {
    MONITORINFOEXW info = {};
    StringCchCopyW(info.szDevice, CCHDEVICENAME, pos.monitor);
    EnumDisplayMonitors(nullptr, nullptr, FindScreen, reinterpret_cast<LPARAM>(&info));
    if (!info.cbSize) return false;
    screen = info.rcMonitor;
    if (!EnumDisplayMonitors(nullptr, nullptr, CanDock, reinterpret_cast<LPARAM>(&screen))) return false;
    const auto& area = info.rcWork;
    if (!SetWindowPos(strip, HWND_TOPMOST, area.left, screen.top, 1, Peek, SWP_NOACTIVATE)) return false;
    auto dpi = reinterpret_cast<decltype(&GetDpiForWindow)>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    if (!dpi) return false;
    int scale = dpi(strip);
    int width = MulDiv(520, scale, 144);
    int x = area.left + max(0L, min(pos.x, area.right - area.left - width));
    return width > 0 && DrawStrip(strip, x, screen.top, width, scale);
}

static bool Fullscreen(const RECT& screen) {
    HWND fg = GetForegroundWindow();
    RECT r;
    return fg && fg != GetShellWindow() && GetWindowRect(fg, &r) && r.left <= screen.left && r.top <= screen.top
        && r.right >= screen.right && r.bottom >= screen.bottom;
}

static LRESULT CALLBACK StripProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_DISPLAYCHANGE || msg == WM_DPICHANGED || (msg == WM_SETTINGCHANGE && wp == SPI_SETWORKAREA)) {
        PostMessageW(h, WM_APP, 0, 0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static HRESULT Start(HINSTANCE instance) {
    Placement pos;
    if (!ReadPlacement(pos)) return RunPanel(nullptr);
    WNDCLASSW wc = {};
    wc.hInstance = instance;
    wc.lpszClassName = L"Milkman.Peek";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpfnWndProc = StripProc;
    if (!RegisterClassW(&wc)) return RunPanel(nullptr);
    HWND strip = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_LAYERED,
        wc.lpszClassName, L"Milkman", WS_POPUP, 0, 0, 1, Peek, nullptr, nullptr, instance, nullptr);
    if (!strip) return RunPanel(nullptr);
    RECT screen;
    if (!PositionStrip(strip, pos, screen)) return RunPanel(strip);
    // Only actual mouse contact wakes the panel. No polling timer while waiting.
    MSG msg;
    while (IsWindow(strip) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.hwnd == strip) {
            if (msg.message == WM_APP && !PositionStrip(strip, pos, screen)) return RunPanel(strip);
            if ((msg.message == WM_MOUSEMOVE || msg.message == WM_LBUTTONDOWN) && !Fullscreen(screen))
                return RunPanel(strip);
        }
        DispatchMessageW(&msg);
    }
    return S_OK;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    EnsureAutoStart();
    HMODULE user = GetModuleHandleW(L"user32.dll");
    auto enableDpi = reinterpret_cast<decltype(&SetProcessDpiAwarenessContext)>(
        GetProcAddress(user, "SetProcessDpiAwarenessContext"));
    bool perMonitor = enableDpi && enableDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!perMonitor) SetProcessDPIAware();
    HRESULT hr = perMonitor ? Start(instance) : RunPanel(nullptr);
    if (FAILED(hr)) {
        wchar_t error[128];
        StringCchPrintfW(error, ARRAYSIZE(error), L"无法打开用量浮窗 (0x%08X)", hr);
        MessageBoxW(nullptr, error, L"Milkman", MB_ICONERROR);
        return 1;
    }
    return 0;
}
