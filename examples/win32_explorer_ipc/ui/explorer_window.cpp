#include "explorer_window.h"

// clang-format off
#include <Windows.h>
#include <CommCtrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
// clang-format on

#include <algorithm>
#include <charconv>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace seer_example {
namespace {

constexpr UINT WM_APP_PIPE_RESPONSE     = WM_APP + 1;
constexpr UINT WM_APP_PIPE_EVENT        = WM_APP + 2;
constexpr UINT WM_APP_PIPE_DISCONNECTED = WM_APP + 3;

enum ControlId : int {
    // Top bar & panes
    IDC_EDIT_ROOT_PATH = 1001,
    IDC_BTN_GO,
    IDC_BTN_BROWSE,
    IDC_BTN_REFRESH,
    IDC_BTN_DRIVE_ROOTS,
    IDC_STATIC_STATUS,
    IDC_TREE_EXPLORER,
    IDC_LIST_EXPLORER,
    IDC_TAB_IPC,
    IDC_EDIT_LOG,
    IDC_BTN_CLEAR_LOG,

    // Tab 0: Pipe / Explorer
    IDC_CHK_USE_6000 = 2001,
    IDC_BTN_PIPE_CONNECT,
    IDC_BTN_PIPE_DISCONNECT,
    IDC_BTN_REG_4002,
    IDC_BTN_UNREG_4003,
    IDC_BTN_RPC_EXPLORER_REG,
    IDC_BTN_RPC_EXPLORER_UNREG,
    IDC_BTN_RPC_SUSPEND_ON,
    IDC_BTN_RPC_SUSPEND_OFF,
    IDC_BTN_EVENTS_SUB_ALL,
    IDC_BTN_EVENTS_UNSUB_ALL,
    IDC_BTN_GET_INFO,
    IDC_BTN_APP_GET_STATE,
    IDC_BTN_VIEWERS_LIST,
    IDC_CHK_INCLUDE_DISABLED,
    IDC_BTN_VIEWERS_RESOLVE,
    IDC_CHK_DETECT_MIME,

    // Tab 1: Preview / Actions
    IDC_LBL_MODE = 3001,
    IDC_COMBO_MODE,
    IDC_LBL_IF_OPEN,
    IDC_COMBO_IF_OPEN,
    IDC_LBL_SESSION,
    IDC_EDIT_SESSION_ID,
    IDC_BTN_CLEAR_SESSION,
    IDC_LBL_VIEWER,
    IDC_COMBO_VIEWER,
    IDC_LBL_SEEK_MS,
    IDC_EDIT_SEEK_MS,
    IDC_CHK_OPEN_FOCUS,
    IDC_BTN_PREVIEW_OPEN,
    IDC_BTN_PREVIEW_CLOSE,
    IDC_BTN_PREVIEW_GET_STATE,
    IDC_BTN_PREVIEW_LIST,
    IDC_BTN_SWITCH_VIEWER,
    IDC_BTN_RELOAD,
    IDC_BTN_SEPARATE,
    IDC_BTN_CLOSE_ALL_SUB,
    IDC_BTN_REVEAL,
    IDC_BTN_OPEN_DEFAULT,
    IDC_BTN_GET_PROPS,
    IDC_BTN_CAPTURE,
    IDC_BTN_LIST_CONTROLS,
    IDC_EDIT_CONTROL_ID,
    IDC_BTN_TRIGGER_CONTROL,
    IDC_BTN_LIST_ACTIONS,
    IDC_COMBO_ACTION_ID,
    IDC_BTN_TRIGGER_ACTION,

    // Tab 2: Window / Plugins
    IDC_BTN_WND_FOCUS = 4001,
    IDC_EDIT_TOAST_MSG,
    IDC_BTN_WND_TOAST,
    IDC_BTN_WND_PIN,
    IDC_BTN_WND_WAGGLE,
    IDC_LBL_RECT,
    IDC_EDIT_RECT_X,
    IDC_EDIT_RECT_Y,
    IDC_EDIT_RECT_W,
    IDC_EDIT_RECT_H,
    IDC_BTN_WND_SET_BOUNDS,
    IDC_BTN_WND_FULL_ON,
    IDC_BTN_WND_FULL_OFF,
    IDC_BTN_WND_INSP_ON,
    IDC_BTN_WND_INSP_OFF,
    IDC_BTN_PLUGINS_LIST,
    IDC_LBL_ZIP_PATH,
    IDC_EDIT_ZIP_PATH,
    IDC_BTN_BROWSE_ZIP,
    IDC_CHK_DRY_RUN,
    IDC_LBL_PLUGIN_ID,
    IDC_EDIT_PLUGIN_ID,
    IDC_BTN_PLUGINS_INSTALL,
    IDC_BTN_PLUGINS_UPGRADE,
    IDC_BTN_PLUGINS_REMOVE,

    // Tab 3: Legacy (5000-5010)
    IDC_BTN_LEG_BASE = 5001,
};

struct PairRowSpec {
    int leftId;
    const wchar_t *leftText;
    bool leftIsChk;
    int rightId;
    const wchar_t *rightText;
};

constexpr PairRowSpec kTab0Pairs[] = {
    {IDC_BTN_PIPE_CONNECT, L"Connect Pipe", false, IDC_BTN_PIPE_DISCONNECT,
     L"Disconnect Pipe"},
    {IDC_BTN_REG_4002, L"4002 Register", false, IDC_BTN_UNREG_4003,
     L"4003 Unregister"},
    {IDC_BTN_RPC_EXPLORER_REG, L"RPC explorer.register", false,
     IDC_BTN_RPC_EXPLORER_UNREG, L"RPC explorer.unregister"},
    {IDC_BTN_RPC_SUSPEND_ON, L"RPC suspend(true)", false,
     IDC_BTN_RPC_SUSPEND_OFF, L"RPC suspend(false)"},
    {IDC_BTN_EVENTS_SUB_ALL, L"events.subscribe (All)", false,
     IDC_BTN_EVENTS_UNSUB_ALL, L"events.unsubscribe (All)"},
    {IDC_BTN_GET_INFO, L"seer.getInfo", false, IDC_BTN_APP_GET_STATE,
     L"seer.app.getState"},
    {IDC_CHK_INCLUDE_DISABLED, L"includeDisabled", true, IDC_BTN_VIEWERS_LIST,
     L"viewers.list"},
    {IDC_CHK_DETECT_MIME, L"detectMime", true, IDC_BTN_VIEWERS_RESOLVE,
     L"viewers.resolve"},
};

struct BtnSpec {
    int id;
    const wchar_t *label;
};

constexpr BtnSpec kTab1Triples[4][3] = {
    {{IDC_BTN_PREVIEW_OPEN, L"preview.open"},
     {IDC_BTN_PREVIEW_CLOSE, L"preview.close"},
     {IDC_BTN_PREVIEW_GET_STATE, L"preview.getState"}},
    {{IDC_BTN_PREVIEW_LIST, L"preview.list"},
     {IDC_BTN_SWITCH_VIEWER, L"switchViewer"},
     {IDC_BTN_RELOAD, L"preview.reload"}},
    {{IDC_BTN_SEPARATE, L"preview.separate"},
     {IDC_BTN_CLOSE_ALL_SUB, L"closeAllSub"},
     {IDC_BTN_REVEAL, L"preview.reveal"}},
    {{IDC_BTN_OPEN_DEFAULT, L"openDefault"},
     {IDC_BTN_GET_PROPS, L"getProperties"},
     {IDC_BTN_CAPTURE, L"preview.capture"}},
};

struct SimpleRpcSpec {
    int id;
    const char *method;
    bool withSession;
};

constexpr SimpleRpcSpec kSimpleRpcButtons[] = {
    {IDC_BTN_GET_INFO, "seer.getInfo", false},
    {IDC_BTN_APP_GET_STATE, "seer.app.getState", false},
    {IDC_BTN_PREVIEW_CLOSE, "seer.preview.close", true},
    {IDC_BTN_PREVIEW_GET_STATE, "seer.preview.getState", true},
    {IDC_BTN_PREVIEW_LIST, "seer.preview.list", false},
    {IDC_BTN_RELOAD, "seer.preview.reload", true},
    {IDC_BTN_SEPARATE, "seer.preview.separate", true},
    {IDC_BTN_CLOSE_ALL_SUB, "seer.preview.closeAllSub", false},
    {IDC_BTN_REVEAL, "seer.preview.reveal", true},
    {IDC_BTN_OPEN_DEFAULT, "seer.preview.openDefault", true},
    {IDC_BTN_GET_PROPS, "seer.preview.getProperties", true},
    {IDC_BTN_CAPTURE, "seer.preview.capture", true},
    {IDC_BTN_LIST_CONTROLS, "seer.preview.listControls", true},
    {IDC_BTN_LIST_ACTIONS, "seer.preview.listViewerActions", true},
    {IDC_BTN_WND_FOCUS, "seer.window.focus", true},
    {IDC_BTN_WND_PIN, "seer.window.pin", true},
    {IDC_BTN_WND_WAGGLE, "seer.window.waggle", true},
};

struct LegacyBtnSpec {
    int cmd;
    const wchar_t *label;
    bool isInvoke;
};

constexpr LegacyBtnSpec kLegacyButtons[] = {
    {SEER_INVOKE_W32, L"5000 SEER_INVOKE_W32 (Main)", true},
    {SEER_INVOKE_W32_SEP, L"5001 SEER_INVOKE_W32_SEP (Separated)", true},
    {SEER_INVOKE_W32_STANDALONE, L"5009 SEER_INVOKE_W32_STANDALONE", true},
    {SEER_INVOKE_W32_PIN, L"5010 SEER_INVOKE_W32_PIN (Pinned)", true},
    {SEER_IS_VISIBLE, L"5004 SEER_IS_VISIBLE", false},
    {SEER_HIDE, L"5005 SEER_HIDE", false},
    {SEER_GET_CURRENT_FILE, L"5006 SEER_GET_CURRENT_FILE", false},
    {SEER_GET_VERSION, L"5007 SEER_GET_VERSION", false},
    {SEER_IS_TRACKING_ENABLED, L"5008 SEER_IS_TRACKING_ENABLED", false},
};

struct RowLayout {
    int x;
    int y;
    int w;
    int bh;
    int gap;

    void full(HWND hwnd, int h = 0)
    {
        const int useH = (h > 0) ? h : bh;
        MoveWindow(hwnd, x, y, w, useH, TRUE);
        y += useH + gap;
    }

    void pair(HWND left, HWND right)
    {
        const int halfW = (w - gap) / 2;
        MoveWindow(left, x, y, halfW, bh, TRUE);
        MoveWindow(right, x + halfW + gap, y, w - halfW - gap, bh, TRUE);
        y += bh + gap;
    }

    void triple(HWND a, HWND b, HWND c)
    {
        const int thirdW = (w - gap * 2) / 3;
        MoveWindow(a, x, y, thirdW, bh, TRUE);
        MoveWindow(b, x + thirdW + gap, y, thirdW, bh, TRUE);
        MoveWindow(c, x + (thirdW + gap) * 2, y, w - (thirdW + gap) * 2, bh,
                   TRUE);
        y += bh + gap;
    }

    void cols3(HWND a, int w1, HWND b, HWND c, int w3, int hB = 0)
    {
        const int w2 = (std::max)(w / 6, w - w1 - w3 - gap * 2);
        MoveWindow(a, x, y, w1, bh, TRUE);
        MoveWindow(b, x + w1 + gap, y, w2, hB > 0 ? hB : bh, TRUE);
        MoveWindow(c, x + w1 + gap + w2 + gap, y, w3, bh, TRUE);
        y += bh + gap;
    }
};

std::wstring getWindowTextString(HWND hwnd)
{
    const int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) {
        return {};
    }
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    const int copied = GetWindowTextW(hwnd, buf.data(), len + 1);
    buf.resize(copied > 0 ? static_cast<size_t>(copied) : 0);
    return buf;
}

std::string getWindowTextUtf8(HWND hwnd)
{
    return seer::v2::wideToUtf8(getWindowTextString(hwnd));
}

bool isCheckboxChecked(HWND chk)
{
    return SendMessageW(chk, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

bool parseStrictInt(const std::wstring &text, int &out)
{
    const std::string trimmed = detail::trimAscii(seer::v2::wideToUtf8(text));
    if (trimmed.empty()) {
        return false;
    }
    const char *begin = trimmed.data();
    const char *end   = begin + trimmed.size();
    int val           = 0;
    const auto res    = std::from_chars(begin, end, val, 10);
    if (res.ec != std::errc{} || res.ptr != end) {
        return false;
    }
    out = val;
    return true;
}

int CALLBACK browseCallbackProc(HWND hwnd, UINT uMsg, LPARAM, LPARAM lpData)
{
    if (uMsg == BFFM_INITIALIZED && lpData != 0) {
        SendMessageW(hwnd, BFFM_SETSELECTIONW, TRUE, lpData);
    }
    return 0;
}

int getSystemDpi()
{
    using GetDpiForSystemFn = UINT(WINAPI *)();
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        auto fn = reinterpret_cast<GetDpiForSystemFn>(
            GetProcAddress(user32, "GetDpiForSystem"));
        if (fn) {
            const int dpi = static_cast<int>(fn());
            return dpi >= 96 ? dpi : 96;
        }
    }
    HDC hdc = GetDC(nullptr);
    int dpi = 96;
    if (hdc) {
        dpi = GetDeviceCaps(hdc, LOGPIXELSX);
        ReleaseDC(nullptr, hdc);
    }
    return dpi >= 96 ? dpi : 96;
}

RECT getWorkAreaForWindow(HWND hwnd)
{
    RECT wa{0, 0, 1920, 1080};
    HMONITOR mon
        = hwnd ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST)
               : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    if (mon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            return mi.rcWork;
        }
    }
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    return wa;
}

}  // namespace

ExplorerWindow::ExplorerWindow(HINSTANCE hInst) : m_hInst(hInst) {}

ExplorerWindow::~ExplorerWindow()
{
    if (m_uiFont && m_ownsUiFont) {
        DeleteObject(m_uiFont);
    }
    if (m_monoFont) {
        DeleteObject(m_monoFont);
    }
}

bool ExplorerWindow::createAndShow(const std::wstring &initialRoot)
{
    m_msgSeerReady = RegisterWindowMessageW(SEER_CORE_READY_MSG);

    constexpr wchar_t kClassName[] = L"SeerWin32ExplorerIpcClass";
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = ExplorerWindow::staticWndProc;
    wc.hInstance     = m_hInst;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) {
        return false;
    }

    const int sysDpi = getSystemDpi();
    m_dpi            = sysDpi;
    const RECT wa    = getWorkAreaForWindow(nullptr);
    const int initW
        = (std::min)(dpiScale(1340),
                     static_cast<int>((std::max)(480L, wa.right - wa.left)));
    const int initH
        = (std::min)(dpiScale(860),
                     static_cast<int>((std::max)(360L, wa.bottom - wa.top)));

    m_hwnd = CreateWindowExW(0, kClassName,
                             L"Seer Win32 Explorer + Full IPC Sample "
                             L"(Press Spacebar on a selected item)",
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, initW, initH,
                             nullptr, nullptr, m_hInst, this);
    if (!m_hwnd) {
        return false;
    }
    if (m_dpi != sysDpi) {
        const RECT monWa = getWorkAreaForWindow(m_hwnd);
        SetWindowPos(m_hwnd, nullptr, 0, 0,
                     (std::min)(dpiScale(1340),
                                static_cast<int>((
                                    std::max)(480L, monWa.right - monWa.left))),
                     (std::min)(dpiScale(860),
                                static_cast<int>((
                                    std::max)(360L, monWa.bottom - monWa.top))),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    ChangeWindowMessageFilterEx(m_hwnd, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
    if (m_msgSeerReady != 0) {
        ChangeWindowMessageFilterEx(m_hwnd, m_msgSeerReady, MSGFLT_ALLOW,
                                    nullptr);
    }

    SeerIpcCallbacks cb;
    cb.onLog           = [this](const std::wstring &line) { appendLog(line); };
    cb.onStatusChanged = [this]() { updateStatusBar(); };
    cb.onSessionIdUpdated = [this](const std::string &sid) {
        SetWindowTextW(ctrl(IDC_EDIT_SESSION_ID),
                       seer::v2::utf8ToWide(sid).c_str());
    };
    cb.onViewerActionsUpdated
        = [this](const std::vector<std::string> &actions) {
              HWND combo = ctrl(IDC_COMBO_ACTION_ID);
              SendMessageW(combo, CB_RESETCONTENT, 0, 0);
              for (const auto &a : actions) {
                  const std::wstring waStr = seer::v2::utf8ToWide(a);
                  SendMessageW(combo, CB_ADDSTRING, 0,
                               reinterpret_cast<LPARAM>(waStr.c_str()));
              }
              if (!actions.empty()) {
                  SendMessageW(combo, CB_SETCURSEL, 0, 0);
              }
              else {
                  SetWindowTextW(combo, L"");
              }
          };
    cb.postPipeResponse = [hwnd = m_hwnd](const std::string &resp) {
        auto *copy = new std::string(resp);
        if (!PostMessageW(hwnd, WM_APP_PIPE_RESPONSE, 0,
                          reinterpret_cast<LPARAM>(copy))) {
            delete copy;
        }
    };
    cb.postPipeEvent = [hwnd = m_hwnd](const std::string &evt) {
        auto *copy = new std::string(evt);
        if (!PostMessageW(hwnd, WM_APP_PIPE_EVENT, 0,
                          reinterpret_cast<LPARAM>(copy))) {
            delete copy;
        }
    };
    cb.postPipeDisconnected = [hwnd = m_hwnd](DWORD err) {
        PostMessageW(hwnd, WM_APP_PIPE_DISCONNECTED, static_cast<WPARAM>(err),
                     0);
    };
    m_ipc.attachHost(m_hwnd, std::move(cb));

    ShowWindow(m_hwnd, SW_SHOW);
    UpdateWindow(m_hwnd);

    navigateToDirectory(resolveInitialDirectory(initialRoot));
    m_ipc.startup();
    return true;
}

int ExplorerWindow::runMessageLoop()
{
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            const HWND focused = GetFocus();
            if (focused == m_list) {
                activateSelectedListItem();
                continue;
            }
            if (focused == ctrl(IDC_EDIT_ROOT_PATH)) {
                navigateToDirectory(getWindowTextString(focused));
                continue;
            }
        }
        if (!IsDialogMessageW(m_hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK ExplorerWindow::staticWndProc(HWND hwnd,
                                               UINT msg,
                                               WPARAM wParam,
                                               LPARAM lParam)
{
    ExplorerWindow *self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto *cs = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        self           = static_cast<ExplorerWindow *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    }
    else {
        self = reinterpret_cast<ExplorerWindow *>(
            GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        const LRESULT res = self->wndProc(hwnd, msg, wParam, lParam);
        if (msg == WM_NCDESTROY) {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            self->m_hwnd = nullptr;
        }
        return res;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int ExplorerWindow::dpiScale(int px) const
{
    return MulDiv(px, m_dpi, 96);
}

void ExplorerWindow::updateDpi()
{
    using GetDpiForWindowFn = UINT(WINAPI *)(HWND);
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        auto fn = reinterpret_cast<GetDpiForWindowFn>(
            GetProcAddress(user32, "GetDpiForWindow"));
        if (fn && m_hwnd) {
            m_dpi = static_cast<int>(fn(m_hwnd));
            if (m_dpi < 96) {
                m_dpi = 96;
            }
        }
    }
}

void ExplorerWindow::applyFonts()
{
    HFONT newUiFont = nullptr;
    bool ownsNewUi  = false;
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        ncm.lfMessageFont.lfHeight = -MulDiv(9, m_dpi, 72);
        newUiFont                  = CreateFontIndirectW(&ncm.lfMessageFont);
        ownsNewUi                  = (newUiFont != nullptr);
    }
    if (!newUiFont) {
        newUiFont = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    }

    HFONT newMonoFont = CreateFontW(
        -MulDiv(9, m_dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

    HFONT oldUiFont = m_uiFont;
    bool oldOwnsUi  = m_ownsUiFont;
    HFONT oldMono   = m_monoFont;
    m_uiFont        = newUiFont;
    m_ownsUiFont    = ownsNewUi;
    m_monoFont      = newMonoFont;

    for (HWND h : m_allControls) {
        if (h) {
            HFONT f = (h == m_editLog && m_monoFont) ? m_monoFont : m_uiFont;
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
        }
    }

    if (oldUiFont && oldOwnsUi) {
        DeleteObject(oldUiFont);
    }
    if (oldMono) {
        DeleteObject(oldMono);
    }
}

void ExplorerWindow::updateListColumnsForDpi()
{
    if (!m_list) {
        return;
    }
    const int widths[] = {220, 70, 80, 125};
    for (int i = 0; i < 4; ++i) {
        ListView_SetColumnWidth(m_list, i, dpiScale(widths[i]));
    }
}

HWND ExplorerWindow::addControl(const wchar_t *cls,
                                const wchar_t *text,
                                DWORD style,
                                DWORD exStyle,
                                int id,
                                int tabIdx)
{
    HWND h = CreateWindowExW(
        exStyle, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_hInst, nullptr);
    SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(m_uiFont), TRUE);
    m_allControls.push_back(h);
    if (tabIdx >= 0) {
        m_tabItems.push_back({h, tabIdx});
    }
    return h;
}

HWND ExplorerWindow::addBtn(const wchar_t *text, int id, int tabIdx)
{
    return addControl(L"BUTTON", text, BS_PUSHBUTTON | WS_TABSTOP, 0, id,
                      tabIdx);
}

HWND ExplorerWindow::addChk(const wchar_t *text,
                            int id,
                            int tabIdx,
                            bool checked)
{
    HWND h = addControl(L"BUTTON", text, BS_AUTOCHECKBOX | WS_TABSTOP, 0, id,
                        tabIdx);
    if (checked) {
        SendMessageW(h, BM_SETCHECK, BST_CHECKED, 0);
    }
    return h;
}

HWND ExplorerWindow::addLabel(const wchar_t *text, int id, int tabIdx)
{
    return addControl(L"STATIC", text, SS_LEFT | SS_CENTERIMAGE, 0, id, tabIdx);
}

HWND ExplorerWindow::addEdit(const wchar_t *text, int id, int tabIdx)
{
    return addControl(L"EDIT", text, ES_AUTOHSCROLL | WS_TABSTOP,
                      WS_EX_CLIENTEDGE, id, tabIdx);
}

HWND ExplorerWindow::addCombo(int id, int tabIdx, bool editable)
{
    const DWORD style = (editable ? CBS_DROPDOWN : CBS_DROPDOWNLIST)
                        | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP;
    return addControl(L"COMBOBOX", L"", style, 0, id, tabIdx);
}

void ExplorerWindow::initControls()
{
    updateDpi();
    applyFonts();

    auto fillCombo = [](HWND combo,
                        std::initializer_list<const wchar_t *> items) {
        for (const wchar_t *s : items) {
            SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));
        }
        SendMessageW(combo, CB_SETCURSEL, 0, 0);
    };

    // Top path bar
    addEdit(L"", IDC_EDIT_ROOT_PATH);
    addBtn(L"Go", IDC_BTN_GO);
    addBtn(L"Browse...", IDC_BTN_BROWSE);
    addBtn(L"Refresh", IDC_BTN_REFRESH);
    addBtn(L"Drives", IDC_BTN_DRIVE_ROOTS);
    addControl(L"STATIC", L"Status: initializing...", SS_LEFT | SS_PATHELLIPSIS,
               0, IDC_STATIC_STATUS);

    // TreeView (left) & ListView (center)
    m_tree = addControl(WC_TREEVIEWW, L"",
                        WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES
                            | TVS_LINESATROOT | TVS_SHOWSELALWAYS,
                        WS_EX_CLIENTEDGE, IDC_TREE_EXPLORER);
    m_list = addControl(
        WC_LISTVIEWW, L"",
        WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        WS_EX_CLIENTEDGE, IDC_LIST_EXPLORER);
    ListView_SetExtendedListViewStyle(
        m_list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

    const struct {
        const wchar_t *title;
        int width;
        int fmt;
    } cols[] = {
        {L"Name", 220, LVCFMT_LEFT},
        {L"Type", 70, LVCFMT_LEFT},
        {L"Size", 80, LVCFMT_RIGHT},
        {L"Modified", 125, LVCFMT_LEFT},
    };
    for (int i = 0; i < 4; ++i) {
        LVCOLUMNW col{};
        col.mask    = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        col.fmt     = cols[i].fmt;
        col.cx      = dpiScale(cols[i].width);
        col.pszText = const_cast<wchar_t *>(cols[i].title);
        ListView_InsertColumn(m_list, i, &col);
    }

    // IPC Tab Control (right)
    m_tab = addControl(WC_TABCONTROLW, L"", WS_TABSTOP | WS_CLIPSIBLINGS, 0,
                       IDC_TAB_IPC);
    const wchar_t *tabNames[] = {
        L"Pipe / Explorer",
        L"Preview / Actions",
        L"Window / Plugins",
        L"Legacy (5000-5010)",
    };
    for (int i = 0; i < 4; ++i) {
        TCITEMW tie{};
        tie.mask    = TCIF_TEXT;
        tie.pszText = const_cast<wchar_t *>(tabNames[i]);
        TabCtrl_InsertItem(m_tab, i, &tie);
    }

    // --- Tab 0: Pipe / Explorer ---
    addChk(L"Use WM_COPYDATA 6000 (instead of Pipe)", IDC_CHK_USE_6000, 0);
    for (const auto &row : kTab0Pairs) {
        if (row.leftIsChk) {
            addChk(row.leftText, row.leftId, 0);
        }
        else {
            addBtn(row.leftText, row.leftId, 0);
        }
        addBtn(row.rightText, row.rightId, 0);
    }

    // --- Tab 1: Preview / Actions ---
    addLabel(L"Mode:", IDC_LBL_MODE, 1);
    fillCombo(addCombo(IDC_COMBO_MODE, 1, false),
              {L"main", L"separated", L"pinned", L"standalone"});
    addLabel(L"IfOpen:", IDC_LBL_IF_OPEN, 1);
    fillCombo(addCombo(IDC_COMBO_IF_OPEN, 1, false), {L"noop", L"toggle"});

    addLabel(L"SessionId:", IDC_LBL_SESSION, 1);
    addEdit(L"", IDC_EDIT_SESSION_ID, 1);
    addBtn(L"Clear", IDC_BTN_CLEAR_SESSION, 1);

    addLabel(L"Viewer:", IDC_LBL_VIEWER, 1);
    fillCombo(addCombo(IDC_COMBO_VIEWER, 1, true),
              {L"", L"Text", L"Image", L"Media", L"PDF", L"HTML", L"Folder",
               L"Plugin_System", L"Plugin_Convert"});
    addLabel(L"seekMs:", IDC_LBL_SEEK_MS, 1);
    addEdit(L"", IDC_EDIT_SEEK_MS, 1);
    addChk(L"focus:true", IDC_CHK_OPEN_FOCUS, 1, true);

    for (const auto &triple : kTab1Triples) {
        for (const auto &b : triple) {
            addBtn(b.label, b.id, 1);
        }
    }
    addBtn(L"listControls", IDC_BTN_LIST_CONTROLS, 1);
    addEdit(L"", IDC_EDIT_CONTROL_ID, 1);
    addBtn(L"triggerControl", IDC_BTN_TRIGGER_CONTROL, 1);

    addBtn(L"listViewerActions", IDC_BTN_LIST_ACTIONS, 1);
    fillCombo(
        addCombo(IDC_COMBO_ACTION_ID, 1, true),
        {L"image.rotateRight", L"image.zoomIn", L"image.actualSize",
         L"pdf.nextPage", L"pdf.prevPage", L"media.playPause", L"media.mute"});
    addBtn(L"triggerAction", IDC_BTN_TRIGGER_ACTION, 1);

    // --- Tab 2: Window / Plugins ---
    addBtn(L"window.focus", IDC_BTN_WND_FOCUS, 2);
    addBtn(L"window.pin", IDC_BTN_WND_PIN, 2);
    addBtn(L"window.waggle", IDC_BTN_WND_WAGGLE, 2);
    addEdit(L"Hello from Win32 Explorer IPC!", IDC_EDIT_TOAST_MSG, 2);
    addBtn(L"window.showToast", IDC_BTN_WND_TOAST, 2);

    addLabel(L"Rect:", IDC_LBL_RECT, 2);
    addEdit(L"120", IDC_EDIT_RECT_X, 2);
    addEdit(L"120", IDC_EDIT_RECT_Y, 2);
    addEdit(L"900", IDC_EDIT_RECT_W, 2);
    addEdit(L"680", IDC_EDIT_RECT_H, 2);
    addBtn(L"setBounds", IDC_BTN_WND_SET_BOUNDS, 2);

    addBtn(L"Fullscreen ON", IDC_BTN_WND_FULL_ON, 2);
    addBtn(L"Fullscreen OFF", IDC_BTN_WND_FULL_OFF, 2);
    addBtn(L"Inspector ON", IDC_BTN_WND_INSP_ON, 2);
    addBtn(L"Inspector OFF", IDC_BTN_WND_INSP_OFF, 2);

    addBtn(L"plugins.list", IDC_BTN_PLUGINS_LIST, 2);
    addChk(L"dryRun (safe preflight)", IDC_CHK_DRY_RUN, 2, true);
    addLabel(L"Zip:", IDC_LBL_ZIP_PATH, 2);
    addEdit(L"", IDC_EDIT_ZIP_PATH, 2);
    addBtn(L"...", IDC_BTN_BROWSE_ZIP, 2);
    addLabel(L"ID:", IDC_LBL_PLUGIN_ID, 2);
    addEdit(L"", IDC_EDIT_PLUGIN_ID, 2);
    addBtn(L"plugins.install", IDC_BTN_PLUGINS_INSTALL, 2);
    addBtn(L"plugins.upgrade", IDC_BTN_PLUGINS_UPGRADE, 2);
    addBtn(L"plugins.remove", IDC_BTN_PLUGINS_REMOVE, 2);

    // --- Tab 3: Legacy (5000-5010) ---
    for (int i = 0; i < static_cast<int>(std::size(kLegacyButtons)); ++i) {
        addBtn(kLegacyButtons[i].label, IDC_BTN_LEG_BASE + i, 3);
    }

    // Bottom log box
    m_editLog = addControl(
        L"EDIT", L"",
        WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
        WS_EX_CLIENTEDGE, IDC_EDIT_LOG);
    if (m_monoFont) {
        SendMessageW(m_editLog, WM_SETFONT,
                     reinterpret_cast<WPARAM>(m_monoFont), TRUE);
    }
    SendMessageW(m_editLog, EM_SETLIMITTEXT, 0, 0);
    addBtn(L"Clear Log", IDC_BTN_CLEAR_LOG);

    // Keep the Tab control behind its sibling tab-page controls in Z-order.
    SetWindowPos(m_tab, HWND_BOTTOM, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    syncTabVisibility();
}

void ExplorerWindow::syncTabVisibility()
{
    const int active = TabCtrl_GetCurSel(m_tab);
    for (const auto &item : m_tabItems) {
        ShowWindow(item.hwnd, item.tabIndex == active ? SW_SHOW : SW_HIDE);
    }
}

void ExplorerWindow::layoutControls()
{
    if (!m_hwnd || !m_tree) {
        return;
    }
    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    const int W = rc.right - rc.left;
    const int H = rc.bottom - rc.top;
    if (W <= 0 || H <= 0) {
        return;
    }

    const int pad        = dpiScale(8);
    const int rowH       = dpiScale(26);
    const int statusH    = dpiScale(20);
    const int topBarH    = pad + rowH + dpiScale(4) + statusH + pad;
    const int availH     = (std::max)(0, H - topBarH - pad * 2);
    const int neededMidH = dpiScale(336);
    const int minLogH    = dpiScale(80);
    int midH             = 0;
    int logH             = 0;
    if (availH >= neededMidH + minLogH) {
        midH = (std::max)(neededMidH, availH - (std::max)(minLogH, H / 4));
        logH = availH - midH;
    }
    else if (availH >= dpiScale(160) + minLogH) {
        logH = minLogH;
        midH = availH - logH;
    }
    else {
        midH = (availH * 2) / 3;
        logH = availH - midH;
    }
    const int midTop = topBarH;
    const int logTop = midTop + midH + pad;

    // Top bar
    const int btnW      = dpiScale(74);
    const int goW       = dpiScale(44);
    const int rightBtns = goW + btnW * 3 + pad * 4;
    const int editW     = (std::max)(dpiScale(120), W - pad - rightBtns);

    MoveWindow(ctrl(IDC_EDIT_ROOT_PATH), pad, pad, editW, rowH, TRUE);
    int x = pad + editW + pad;
    for (auto item : std::initializer_list<std::pair<int, int>>{
             {IDC_BTN_GO, goW},
             {IDC_BTN_BROWSE, btnW},
             {IDC_BTN_REFRESH, btnW},
             {IDC_BTN_DRIVE_ROOTS, btnW},
         }) {
        MoveWindow(ctrl(item.first), x, pad, item.second, rowH, TRUE);
        x += item.second + pad;
    }
    MoveWindow(ctrl(IDC_STATIC_STATUS), pad, pad + rowH + dpiScale(4),
               (std::max)(100, W - pad * 2), statusH, TRUE);

    // Middle 3 panes
    const int minBrowsersW = dpiScale(220);
    const int maxPanelW = (std::max)(dpiScale(220), W - minBrowsersW - pad * 4);
    const int panelW
        = (std::min)(maxPanelW, (std::min)(dpiScale(420),
                                           (std::max)(dpiScale(350), W / 3)));
    const int remW  = (std::max)(dpiScale(160), W - panelW - pad * 4);
    const int treeW = (std::max)(dpiScale(80), (remW * 36) / 100);
    const int listW = (std::max)(dpiScale(80), remW - treeW);

    MoveWindow(m_tree, pad, midTop, treeW, midH, TRUE);
    MoveWindow(m_list, pad * 2 + treeW, midTop, listW, midH, TRUE);
    const int tabX = pad * 3 + treeW + listW;
    MoveWindow(m_tab, tabX, midTop, panelW, midH, TRUE);

    RECT tabRc{tabX, midTop, tabX + panelW, midTop + midH};
    TabCtrl_AdjustRect(m_tab, FALSE, &tabRc);
    const int tx = tabRc.left + dpiScale(6);
    const int ty = tabRc.top + dpiScale(6);
    const int tw
        = (std::max)(dpiScale(120),
                     static_cast<int>(tabRc.right - tabRc.left) - dpiScale(12));
    const int gap = dpiScale(6);
    const int bh  = dpiScale(26);
    const int cbH = dpiScale(180);

    // Tab 0
    {
        RowLayout lay{tx, ty, tw, bh, gap};
        lay.full(ctrl(IDC_CHK_USE_6000), dpiScale(22));
        for (const auto &row : kTab0Pairs) {
            lay.pair(ctrl(row.leftId), ctrl(row.rightId));
        }
    }

    // Tab 1
    {
        RowLayout lay{tx, ty, tw, bh, gap};
        const int lblW   = dpiScale(56);
        const int splitX = tx + lblW + gap;
        const int ifLblW = dpiScale(42);
        const int mW
            = (std::min)(dpiScale(88),
                         (std::max)(dpiScale(48),
                                    (tw - lblW - ifLblW - gap * 3) / 2));
        const int ifOpenX = splitX + mW + gap + ifLblW + gap;
        const int ifOpenW = (std::max)(dpiScale(40), tx + tw - ifOpenX);
        MoveWindow(ctrl(IDC_LBL_MODE), tx, lay.y, lblW, bh, TRUE);
        MoveWindow(ctrl(IDC_COMBO_MODE), splitX, lay.y, mW, cbH, TRUE);
        MoveWindow(ctrl(IDC_LBL_IF_OPEN), splitX + mW + gap, lay.y, ifLblW, bh,
                   TRUE);
        MoveWindow(ctrl(IDC_COMBO_IF_OPEN), ifOpenX, lay.y, ifOpenW, cbH, TRUE);
        lay.y += bh + gap;

        lay.cols3(ctrl(IDC_LBL_SESSION), lblW, ctrl(IDC_EDIT_SESSION_ID),
                  ctrl(IDC_BTN_CLEAR_SESSION), dpiScale(52));

        const int focusW
            = (std::min)(dpiScale(72), (std::max)(dpiScale(52), tw / 5));
        const int seekLblW = dpiScale(44);
        const int minSeekW = dpiScale(24);
        const int availVW  = tw - lblW - seekLblW - focusW - minSeekW - gap * 4;
        const int vW
            = (std::max)(dpiScale(48), (std::min)(dpiScale(102), availVW));
        const int focusX = tx + tw - focusW;
        const int seekX  = splitX + vW + gap + seekLblW + gap;
        const int seekW  = (std::max)(dpiScale(20), focusX - gap - seekX);
        MoveWindow(ctrl(IDC_LBL_VIEWER), tx, lay.y, lblW, bh, TRUE);
        MoveWindow(ctrl(IDC_COMBO_VIEWER), splitX, lay.y, vW, cbH, TRUE);
        MoveWindow(ctrl(IDC_LBL_SEEK_MS), splitX + vW + gap, lay.y, seekLblW,
                   bh, TRUE);
        MoveWindow(ctrl(IDC_EDIT_SEEK_MS), seekX, lay.y, seekW, bh, TRUE);
        MoveWindow(ctrl(IDC_CHK_OPEN_FOCUS), focusX, lay.y, focusW, bh, TRUE);
        lay.y += bh + gap;

        for (const auto &triple : kTab1Triples) {
            lay.triple(ctrl(triple[0].id), ctrl(triple[1].id),
                       ctrl(triple[2].id));
        }

        const int colW
            = (std::min)(dpiScale(98), (std::max)(dpiScale(64), tw / 3));
        lay.cols3(ctrl(IDC_BTN_LIST_CONTROLS), colW, ctrl(IDC_EDIT_CONTROL_ID),
                  ctrl(IDC_BTN_TRIGGER_CONTROL), colW);
        lay.cols3(ctrl(IDC_BTN_LIST_ACTIONS), colW, ctrl(IDC_COMBO_ACTION_ID),
                  ctrl(IDC_BTN_TRIGGER_ACTION), colW, cbH);
    }

    // Tab 2
    {
        RowLayout lay{tx, ty, tw, bh, gap};
        lay.triple(ctrl(IDC_BTN_WND_FOCUS), ctrl(IDC_BTN_WND_PIN),
                   ctrl(IDC_BTN_WND_WAGGLE));

        const int toastBtnW = dpiScale(116);
        MoveWindow(ctrl(IDC_EDIT_TOAST_MSG), tx, lay.y,
                   (std::max)(dpiScale(40), tw - toastBtnW - gap), bh, TRUE);
        MoveWindow(ctrl(IDC_BTN_WND_TOAST), tx + tw - toastBtnW, lay.y,
                   toastBtnW, bh, TRUE);
        lay.y += bh + gap;

        const int rLblW = dpiScale(34);
        const int rBtnW
            = (std::min)(dpiScale(80), (std::max)(dpiScale(58), tw / 4));
        const int rBoxW
            = (std::max)(dpiScale(22), (tw - rLblW - rBtnW - gap * 5) / 4);
        int rx = tx;
        MoveWindow(ctrl(IDC_LBL_RECT), rx, lay.y, rLblW, bh, TRUE);
        rx += rLblW + gap;
        for (int id : {IDC_EDIT_RECT_X, IDC_EDIT_RECT_Y, IDC_EDIT_RECT_W,
                       IDC_EDIT_RECT_H}) {
            MoveWindow(ctrl(id), rx, lay.y, rBoxW, bh, TRUE);
            rx += rBoxW + gap;
        }
        MoveWindow(ctrl(IDC_BTN_WND_SET_BOUNDS), tx + tw - rBtnW, lay.y, rBtnW,
                   bh, TRUE);
        lay.y += bh + gap;

        lay.pair(ctrl(IDC_BTN_WND_FULL_ON), ctrl(IDC_BTN_WND_FULL_OFF));
        lay.pair(ctrl(IDC_BTN_WND_INSP_ON), ctrl(IDC_BTN_WND_INSP_OFF));
        lay.y += gap;

        lay.pair(ctrl(IDC_BTN_PLUGINS_LIST), ctrl(IDC_CHK_DRY_RUN));

        const int pLblW = dpiScale(32);
        const int dotW  = dpiScale(32);
        lay.cols3(ctrl(IDC_LBL_ZIP_PATH), pLblW, ctrl(IDC_EDIT_ZIP_PATH),
                  ctrl(IDC_BTN_BROWSE_ZIP), dotW);

        MoveWindow(ctrl(IDC_LBL_PLUGIN_ID), tx, lay.y, pLblW, bh, TRUE);
        MoveWindow(ctrl(IDC_EDIT_PLUGIN_ID), tx + pLblW + gap, lay.y,
                   (std::max)(dpiScale(40), tw - pLblW - gap), bh, TRUE);
        lay.y += bh + gap;

        lay.triple(ctrl(IDC_BTN_PLUGINS_INSTALL), ctrl(IDC_BTN_PLUGINS_UPGRADE),
                   ctrl(IDC_BTN_PLUGINS_REMOVE));
    }

    // Tab 3
    {
        RowLayout lay{tx, ty, tw, bh, gap};
        for (int i = 0; i < static_cast<int>(std::size(kLegacyButtons)); ++i) {
            lay.full(ctrl(IDC_BTN_LEG_BASE + i));
        }
    }

    // Bottom log pane
    const int clrBtnW = dpiScale(84);
    MoveWindow(m_editLog, pad, logTop,
               (std::max)(dpiScale(100), W - pad * 3 - clrBtnW),
               (std::max)(dpiScale(40), logH), TRUE);
    MoveWindow(ctrl(IDC_BTN_CLEAR_LOG), W - pad - clrBtnW, logTop, clrBtnW, bh,
               TRUE);
}

HTREEITEM ExplorerWindow::insertTreeNode(HTREEITEM parent,
                                         const std::wstring &label,
                                         const std::wstring &fullPath,
                                         bool assumeChildren)
{
    auto *pathCopy = new std::wstring(fullPath);

    TVINSERTSTRUCTW tvis{};
    tvis.hParent      = parent;
    tvis.hInsertAfter = TVI_LAST;
    tvis.item.mask    = TVIF_TEXT | TVIF_PARAM | TVIF_CHILDREN;
    tvis.item.pszText = const_cast<wchar_t *>(label.c_str());
    tvis.item.lParam  = reinterpret_cast<LPARAM>(pathCopy);
    tvis.item.cChildren
        = (assumeChildren || hasSubdirectories(fullPath)) ? 1 : 0;
    HTREEITEM hItem = TreeView_InsertItem(m_tree, &tvis);
    if (!hItem) {
        delete pathCopy;
    }
    return hItem;
}

void ExplorerWindow::populateTreeWithRoot(const std::wstring &rootPath)
{
    TreeView_DeleteAllItems(m_tree);
    const std::wstring norm = normalizeDirPath(rootPath);
    insertTreeNode(TVI_ROOT, norm, norm);
    if (HTREEITEM rootItem = TreeView_GetRoot(m_tree)) {
        TreeView_Expand(m_tree, rootItem, TVE_EXPAND);
        TreeView_SelectItem(m_tree, rootItem);
    }
}

void ExplorerWindow::populateTreeWithDrives()
{
    TreeView_DeleteAllItems(m_tree);
    HTREEITEM first = nullptr;
    for (const auto &drive : listLogicalDrives()) {
        const UINT dtype     = GetDriveTypeW(drive.c_str());
        const bool lazyChild = (dtype != DRIVE_FIXED && dtype != DRIVE_RAMDISK);
        HTREEITEM item = insertTreeNode(TVI_ROOT, drive, drive, lazyChild);
        if (!first && item) {
            first = item;
        }
    }
    if (first) {
        TreeView_SelectItem(m_tree, first);
    }
}

void ExplorerWindow::expandTreeNode(HTREEITEM item)
{
    if (TreeView_GetChild(m_tree, item)) {
        return;
    }
    TVITEMW tvi{};
    tvi.mask  = TVIF_PARAM;
    tvi.hItem = item;
    if (!TreeView_GetItem(m_tree, &tvi) || !tvi.lParam) {
        return;
    }
    const std::wstring dir
        = *reinterpret_cast<const std::wstring *>(tvi.lParam);
    const auto subdirs = listSubdirectories(dir);
    if (subdirs.empty()) {
        TVITEMW update{};
        update.mask      = TVIF_HANDLE | TVIF_CHILDREN;
        update.hItem     = item;
        update.cChildren = 0;
        TreeView_SetItem(m_tree, &update);
        return;
    }
    SendMessageW(m_tree, WM_SETREDRAW, FALSE, 0);
    for (const auto &name : subdirs) {
        insertTreeNode(item, name, joinPath(dir, name));
    }
    SendMessageW(m_tree, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(m_tree, nullptr, TRUE);
}

void ExplorerWindow::renderCurrentEntriesInList(bool selectDefault)
{
    SetWindowTextW(ctrl(IDC_EDIT_ROOT_PATH), m_browser.currentDir().c_str());

    SendMessageW(m_list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(m_list);

    const auto &entries = m_browser.entries();
    for (int row = 0; row < static_cast<int>(entries.size()); ++row) {
        const auto &e = entries[static_cast<size_t>(row)];
        LVITEMW lvi{};
        lvi.mask    = LVIF_TEXT;
        lvi.iItem   = row;
        lvi.pszText = const_cast<wchar_t *>(e.name.c_str());
        const int i = ListView_InsertItem(m_list, &lvi);
        if (i >= 0) {
            ListView_SetItemText(m_list, i, 1,
                                 const_cast<wchar_t *>(e.typeLabel.c_str()));
            ListView_SetItemText(m_list, i, 2,
                                 const_cast<wchar_t *>(e.sizeText.c_str()));
            ListView_SetItemText(m_list, i, 3,
                                 const_cast<wchar_t *>(e.modifiedText.c_str()));
        }
    }

    SendMessageW(m_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(m_list, nullptr, TRUE);

    if (selectDefault) {
        const int defIdx = m_browser.defaultSelectedListIndex();
        if (defIdx >= 0) {
            ListView_SetItemState(m_list, defIdx, LVIS_SELECTED | LVIS_FOCUSED,
                                  LVIS_SELECTED | LVIS_FOCUSED);
        }
    }
    updateStatusBar();
}

void ExplorerWindow::renderDirectoryInList(const std::wstring &dirPath)
{
    if (!m_browser.loadDirectory(dirPath)) {
        appendLog(L"[UI] Invalid directory: " + dirPath);
        return;
    }
    renderCurrentEntriesInList(true);
}

void ExplorerWindow::navigateToDirectory(const std::wstring &dirPath)
{
    if (!m_browser.loadDirectory(dirPath)) {
        appendLog(L"[UI] Invalid directory: " + dirPath);
        return;
    }
    m_suppressTreeSel = true;
    populateTreeWithRoot(m_browser.currentDir());
    m_suppressTreeSel = false;
    renderCurrentEntriesInList(true);
}

void ExplorerWindow::syncSelectionFromTree()
{
    if (!m_tree) {
        return;
    }
    HTREEITEM sel = TreeView_GetSelection(m_tree);
    if (!sel) {
        return;
    }
    TVITEMW tvi{};
    tvi.mask  = TVIF_PARAM;
    tvi.hItem = sel;
    if (TreeView_GetItem(m_tree, &tvi) && tvi.lParam) {
        const auto &dir = *reinterpret_cast<const std::wstring *>(tvi.lParam);
        m_browser.selectDirectoryPath(
            isExistingDirectory(dir) ? dir : m_browser.currentDir());
        updateStatusBar();
    }
}

void ExplorerWindow::syncSelectionFromList()
{
    if (!m_list) {
        return;
    }
    m_browser.selectListIndex(ListView_GetNextItem(m_list, -1, LVNI_SELECTED));
    updateStatusBar();
}

void ExplorerWindow::activateSelectedListItem()
{
    const int sel       = ListView_GetNextItem(m_list, -1, LVNI_SELECTED);
    const auto &entries = m_browser.entries();
    if (sel < 0 || static_cast<size_t>(sel) >= entries.size()) {
        return;
    }
    const auto &entry = entries[static_cast<size_t>(sel)];
    if (entry.isDir) {
        navigateToDirectory(entry.fullPath);
    }
    else {
        m_browser.selectListIndex(sel);
        updateStatusBar();
        m_ipc.previewOpen(collectPreviewOpenRequest());
    }
}

void ExplorerWindow::browseForDirectory()
{
    BROWSEINFOW bi{};
    bi.hwndOwner = m_hwnd;
    bi.lpszTitle = L"Select root folder for simulated Explorer";
    bi.ulFlags   = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    bi.lpfn      = browseCallbackProc;
    bi.lParam    = reinterpret_cast<LPARAM>(m_browser.currentDir().c_str());
    if (PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi)) {
        wchar_t path[MAX_PATH]{};
        if (SHGetPathFromIDListW(pidl, path)) {
            navigateToDirectory(path);
        }
        CoTaskMemFree(pidl);
    }
}

void ExplorerWindow::browseForZipFile()
{
    std::vector<wchar_t> fileBuf(4096, L'\0');
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = m_hwnd;
    ofn.lpstrFilter = L"Plugin Packages (*.zip)\0*.zip\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile   = fileBuf.data();
    ofn.nMaxFile    = static_cast<DWORD>(fileBuf.size());
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        SetWindowTextW(ctrl(IDC_EDIT_ZIP_PATH), fileBuf.data());
    }
}

void ExplorerWindow::appendLog(const std::wstring &line)
{
    if (!m_editLog) {
        return;
    }
    if (GetWindowTextLengthW(m_editLog) > 400000) {
        SetWindowTextW(m_editLog, L"[Log trimmed]\r\n");
    }
    const int end = GetWindowTextLengthW(m_editLog);
    SendMessageW(m_editLog, EM_SETSEL, end, end);
    const std::wstring withNl = line + L"\r\n";
    SendMessageW(m_editLog, EM_REPLACESEL, FALSE,
                 reinterpret_cast<LPARAM>(withNl.c_str()));
}

void ExplorerWindow::updateStatusBar()
{
    HWND statusWnd = ctrl(IDC_STATIC_STATUS);
    if (!statusWnd) {
        return;
    }
    std::wstring status = L"Seer HWND: ";
    status += seer::v2::findSeerWindow() ? L"Found" : L"Not running";
    status += L" | Pipe: ";
    status += m_ipc.isPipeConnected() ? L"Connected" : L"Disconnected";
    status += L" | Explorer(4002): ";
    status += m_ipc.isRegistered4002() ? L"Registered" : L"Unregistered";
    status += L" | Selected: ";
    status += m_browser.effectivePath().empty() ? L"(none)"
                                                : m_browser.effectivePath();
    SetWindowTextW(statusWnd, status.c_str());
}

PreviewOpenRequest ExplorerWindow::collectPreviewOpenRequest() const
{
    PreviewOpenRequest req;
    req.path          = m_browser.effectivePath();
    req.mode          = getWindowTextUtf8(ctrl(IDC_COMBO_MODE));
    req.ifAlreadyOpen = getWindowTextUtf8(ctrl(IDC_COMBO_IF_OPEN));
    req.viewer        = getWindowTextUtf8(ctrl(IDC_COMBO_VIEWER));
    req.seekMs        = getWindowTextUtf8(ctrl(IDC_EDIT_SEEK_MS));
    req.focus         = isCheckboxChecked(ctrl(IDC_CHK_OPEN_FOCUS));
    return req;
}

void ExplorerWindow::onCommand(int id, int notifyCode)
{
    if (notifyCode != BN_CLICKED) {
        return;
    }
    constexpr int kLegCount = static_cast<int>(std::size(kLegacyButtons));
    if (id >= IDC_BTN_LEG_BASE && id < IDC_BTN_LEG_BASE + kLegCount) {
        const auto &spec = kLegacyButtons[id - IDC_BTN_LEG_BASE];
        if (spec.isInvoke) {
            m_ipc.legacyInvoke(spec.cmd, m_browser.effectivePath());
        }
        else {
            m_ipc.legacySimple(spec.cmd);
        }
        return;
    }

    const std::string sid = getWindowTextUtf8(ctrl(IDC_EDIT_SESSION_ID));
    for (const auto &spec : kSimpleRpcButtons) {
        if (spec.id == id) {
            if (spec.withSession) {
                m_ipc.sendSessionRpc(spec.method, sid);
            }
            else {
                m_ipc.sendRpc(spec.method);
            }
            return;
        }
    }

    const bool dryRun = isCheckboxChecked(ctrl(IDC_CHK_DRY_RUN));
    switch (id) {
    case IDC_BTN_GO:
        navigateToDirectory(getWindowTextString(ctrl(IDC_EDIT_ROOT_PATH)));
        break;
    case IDC_BTN_BROWSE:
        browseForDirectory();
        break;
    case IDC_BTN_REFRESH:
        renderDirectoryInList(m_browser.currentDir());
        break;
    case IDC_BTN_DRIVE_ROOTS:
        populateTreeWithDrives();
        break;
    case IDC_BTN_CLEAR_LOG:
        SetWindowTextW(m_editLog, L"");
        break;

    // Tab 0
    case IDC_CHK_USE_6000:
        m_ipc.setTransport(isCheckboxChecked(ctrl(IDC_CHK_USE_6000))
                               ? RpcTransport::WmCopyData6000
                               : RpcTransport::Pipe);
        break;
    case IDC_BTN_PIPE_CONNECT:
        m_ipc.connectPipe();
        break;
    case IDC_BTN_PIPE_DISCONNECT:
        m_ipc.disconnectPipe();
        break;
    case IDC_BTN_REG_4002:
        m_ipc.registerExplorer4002();
        break;
    case IDC_BTN_UNREG_4003:
        m_ipc.unregisterExplorer4003();
        break;
    case IDC_BTN_RPC_EXPLORER_REG:
        m_ipc.rpcExplorerRegister("Win32ExplorerIpcSample");
        break;
    case IDC_BTN_RPC_EXPLORER_UNREG:
        m_ipc.rpcExplorerUnregister();
        break;
    case IDC_BTN_RPC_SUSPEND_ON:
        m_ipc.rpcExplorerSuspend(true);
        break;
    case IDC_BTN_RPC_SUSPEND_OFF:
        m_ipc.rpcExplorerSuspend(false);
        break;
    case IDC_BTN_EVENTS_SUB_ALL:
        m_ipc.eventsSubscribeAll();
        break;
    case IDC_BTN_EVENTS_UNSUB_ALL:
        m_ipc.eventsUnsubscribeAll();
        break;
    case IDC_BTN_VIEWERS_LIST:
        m_ipc.viewersList(isCheckboxChecked(ctrl(IDC_CHK_INCLUDE_DISABLED)));
        break;
    case IDC_BTN_VIEWERS_RESOLVE:
        m_ipc.viewersResolve(m_browser.effectivePath(),
                             isCheckboxChecked(ctrl(IDC_CHK_DETECT_MIME)));
        break;

    // Tab 1
    case IDC_BTN_CLEAR_SESSION:
        SetWindowTextW(ctrl(IDC_EDIT_SESSION_ID), L"");
        break;
    case IDC_BTN_PREVIEW_OPEN:
        m_ipc.previewOpen(collectPreviewOpenRequest());
        break;
    case IDC_BTN_SWITCH_VIEWER:
        m_ipc.sendSessionStringRpc(
            "seer.preview.switchViewer", sid, "viewer",
            getWindowTextUtf8(ctrl(IDC_COMBO_VIEWER)),
            L"[UI] Select a Viewer name first (e.g. Text, Image, PDF, "
            L"Plugin_System).");
        break;
    case IDC_BTN_TRIGGER_CONTROL:
        m_ipc.sendSessionStringRpc(
            "seer.preview.triggerControl", sid, "id",
            getWindowTextUtf8(ctrl(IDC_EDIT_CONTROL_ID)),
            L"[UI] Enter a control ID from seer.preview.listControls.");
        break;
    case IDC_BTN_TRIGGER_ACTION:
        m_ipc.sendSessionStringRpc("seer.preview.triggerViewerAction", sid,
                                   "action",
                                   getWindowTextUtf8(ctrl(IDC_COMBO_ACTION_ID)),
                                   L"[UI] Select or enter an action ID.");
        break;

    // Tab 2
    case IDC_BTN_WND_TOAST:
        m_ipc.sendSessionStringRpc("seer.window.showToast", sid, "message",
                                   getWindowTextUtf8(ctrl(IDC_EDIT_TOAST_MSG)));
        break;
    case IDC_BTN_WND_SET_BOUNDS: {
        int rx = 0, ry = 0, rw = 0, rh = 0;
        if (parseStrictInt(getWindowTextString(ctrl(IDC_EDIT_RECT_X)), rx)
            && parseStrictInt(getWindowTextString(ctrl(IDC_EDIT_RECT_Y)), ry)
            && parseStrictInt(getWindowTextString(ctrl(IDC_EDIT_RECT_W)), rw)
            && parseStrictInt(getWindowTextString(ctrl(IDC_EDIT_RECT_H)), rh)) {
            m_ipc.windowSetBounds(sid, rx, ry, rw, rh);
        }
        else {
            appendLog(L"[UI] Invalid rect coordinates (enter integers).");
        }
        break;
    }
    case IDC_BTN_WND_FULL_ON:
        m_ipc.windowSetBool("seer.window.setFullscreen", sid, "fullscreen",
                            true);
        break;
    case IDC_BTN_WND_FULL_OFF:
        m_ipc.windowSetBool("seer.window.setFullscreen", sid, "fullscreen",
                            false);
        break;
    case IDC_BTN_WND_INSP_ON:
        m_ipc.windowSetBool("seer.window.setInspector", sid, "visible", true);
        break;
    case IDC_BTN_WND_INSP_OFF:
        m_ipc.windowSetBool("seer.window.setInspector", sid, "visible", false);
        break;
    case IDC_BTN_PLUGINS_LIST:
        m_ipc.pluginsList();
        break;
    case IDC_BTN_BROWSE_ZIP:
        browseForZipFile();
        break;
    case IDC_BTN_PLUGINS_INSTALL:
        m_ipc.pluginsInstall(getWindowTextString(ctrl(IDC_EDIT_ZIP_PATH)),
                             dryRun);
        break;
    case IDC_BTN_PLUGINS_UPGRADE:
        m_ipc.pluginsUpgrade(getWindowTextString(ctrl(IDC_EDIT_ZIP_PATH)),
                             getWindowTextUtf8(ctrl(IDC_EDIT_PLUGIN_ID)),
                             dryRun);
        break;
    case IDC_BTN_PLUGINS_REMOVE:
        m_ipc.pluginsRemove(getWindowTextUtf8(ctrl(IDC_EDIT_PLUGIN_ID)),
                            dryRun);
        break;
    default:
        break;
    }
}

LRESULT ExplorerWindow::onNotify(NMHDR *nm)
{
    if (!nm) {
        return 0;
    }
    if (nm->idFrom == IDC_TAB_IPC && nm->code == TCN_SELCHANGE) {
        syncTabVisibility();
        return 0;
    }

    if (nm->idFrom == IDC_TREE_EXPLORER) {
        const auto *ptv = reinterpret_cast<const NMTREEVIEWW *>(nm);
        if (nm->code == TVN_ITEMEXPANDINGW && ptv->action == TVE_EXPAND) {
            expandTreeNode(ptv->itemNew.hItem);
        }
        else if (nm->code == TVN_SELCHANGEDW && !m_suppressTreeSel
                 && ptv->itemNew.lParam) {
            const std::wstring dir
                = *reinterpret_cast<const std::wstring *>(ptv->itemNew.lParam);
            if (m_browser.loadDirectory(dir)) {
                renderCurrentEntriesInList(false);
                m_browser.selectDirectoryPath(dir);
                updateStatusBar();
            }
            else {
                appendLog(L"[UI] Cannot read directory: " + dir);
                if (ptv->itemOld.hItem) {
                    m_suppressTreeSel = true;
                    TreeView_SelectItem(m_tree, ptv->itemOld.hItem);
                    m_suppressTreeSel = false;
                }
                else {
                    m_browser.selectDirectoryPath(m_browser.currentDir());
                }
                updateStatusBar();
            }
        }
        else if (nm->code == NM_SETFOCUS) {
            syncSelectionFromTree();
        }
        else if (nm->code == TVN_DELETEITEMW && ptv->itemOld.lParam) {
            delete reinterpret_cast<std::wstring *>(ptv->itemOld.lParam);
        }
        return 0;
    }

    if (nm->idFrom == IDC_LIST_EXPLORER) {
        if (nm->code == LVN_ITEMCHANGED) {
            const auto *plv = reinterpret_cast<const NMLISTVIEW *>(nm);
            if (plv->uChanged & LVIF_STATE) {
                if (plv->uNewState & LVIS_SELECTED) {
                    m_browser.selectListIndex(plv->iItem);
                    updateStatusBar();
                }
                else if ((plv->uOldState & LVIS_SELECTED)
                         && ListView_GetNextItem(m_list, -1, LVNI_SELECTED)
                                == -1) {
                    m_browser.selectListIndex(-1);
                    updateStatusBar();
                }
            }
        }
        else if (nm->code == NM_SETFOCUS) {
            syncSelectionFromList();
        }
        else if (nm->code == NM_DBLCLK) {
            activateSelectedListItem();
        }
        return 0;
    }

    return 0;
}

LRESULT ExplorerWindow::wndProc(HWND hwnd,
                                UINT msg,
                                WPARAM wParam,
                                LPARAM lParam)
{
    if (m_msgSeerReady != 0 && msg == m_msgSeerReady) {
        m_ipc.onSeerCoreReady();
        return 0;
    }

    switch (msg) {
    case WM_CREATE:
        initControls();
        layoutControls();
        return 0;

    case WM_GETMINMAXINFO: {
        auto *mmi       = reinterpret_cast<MINMAXINFO *>(lParam);
        const RECT wa   = getWorkAreaForWindow(hwnd);
        const LONG maxW = (std::max)(480L, wa.right - wa.left);
        const LONG maxH = (std::max)(360L, wa.bottom - wa.top);
        mmi->ptMinTrackSize.x
            = (std::min)(static_cast<LONG>(dpiScale(1000)), maxW);
        mmi->ptMinTrackSize.y
            = (std::min)(static_cast<LONG>(dpiScale(600)), maxH);
        return 0;
    }

    case WM_DPICHANGED: {
        m_dpi = HIWORD(wParam);
        if (m_dpi < 96) {
            m_dpi = 96;
        }
        applyFonts();
        updateListColumnsForDpi();
        const auto *suggested = reinterpret_cast<const RECT *>(lParam);
        if (suggested) {
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        layoutControls();
        return 0;
    }

    case WM_SIZE:
        layoutControls();
        return 0;

    case WM_COMMAND:
        onCommand(LOWORD(wParam), HIWORD(wParam));
        return 0;

    case WM_NOTIFY:
        return onNotify(reinterpret_cast<NMHDR *>(lParam));

    case WM_COPYDATA:
        return m_ipc.handleWmCopyData(
            reinterpret_cast<const COPYDATASTRUCT *>(lParam),
            m_browser.effectivePath());

    case WM_APP_PIPE_RESPONSE: {
        std::string *ptr = reinterpret_cast<std::string *>(lParam);
        if (ptr) {
            m_ipc.handlePipeResponse(*ptr);
            delete ptr;
        }
        return 0;
    }

    case WM_APP_PIPE_EVENT: {
        std::string *ptr = reinterpret_cast<std::string *>(lParam);
        if (ptr) {
            m_ipc.handlePipeEvent(*ptr);
            delete ptr;
        }
        return 0;
    }

    case WM_APP_PIPE_DISCONNECTED:
        m_ipc.handlePipeDisconnected(static_cast<DWORD>(wParam));
        return 0;

    case WM_DESTROY: {
        m_ipc.shutdown();
        MSG queued{};
        while (PeekMessageW(&queued, hwnd, WM_APP_PIPE_RESPONSE,
                            WM_APP_PIPE_EVENT, PM_REMOVE)) {
            delete reinterpret_cast<std::string *>(queued.lParam);
        }
        PostQuitMessage(0);
        return 0;
    }

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace seer_example
