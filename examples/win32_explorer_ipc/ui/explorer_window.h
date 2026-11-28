#pragma once

// Pure Win32 UI Shell for the Seer IPC & Simulated Tree/List Explorer sample.
// Business logic lives in seer_ipc_service.h and file_browser.h.

// clang-format off
#include <Windows.h>
#include <CommCtrl.h>
// clang-format on

#include <string>
#include <vector>

#include "../seer_ipc_service.h"
#include "file_browser.h"

namespace seer_example {

class ExplorerWindow {
public:
    explicit ExplorerWindow(HINSTANCE hInst);
    ~ExplorerWindow();

    ExplorerWindow(const ExplorerWindow &)            = delete;
    ExplorerWindow &operator=(const ExplorerWindow &) = delete;

    bool createAndShow(const std::wstring &initialRoot);
    int runMessageLoop();

private:
    struct TabItem {
        HWND hwnd    = nullptr;
        int tabIndex = 0;
    };

    static LRESULT CALLBACK staticWndProc(HWND hwnd,
                                          UINT msg,
                                          WPARAM wParam,
                                          LPARAM lParam);
    LRESULT wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT onNotify(NMHDR *nm);
    void onCommand(int id, int notifyCode);

    HWND ctrl(int id) const
    {
        return GetDlgItem(m_hwnd, id);
    }
    int dpiScale(int px) const;
    void updateDpi();
    void applyFonts();
    void updateListColumnsForDpi();

    HWND addControl(const wchar_t *cls,
                    const wchar_t *text,
                    DWORD style,
                    DWORD exStyle,
                    int id,
                    int tabIdx = -1);
    HWND addBtn(const wchar_t *text, int id, int tabIdx = -1);
    HWND addChk(const wchar_t *text,
                int id,
                int tabIdx   = -1,
                bool checked = false);
    HWND addLabel(const wchar_t *text, int id, int tabIdx = -1);
    HWND addEdit(const wchar_t *text, int id, int tabIdx = -1);
    HWND addCombo(int id, int tabIdx, bool editable);

    void initControls();
    void syncTabVisibility();
    void layoutControls();

    HTREEITEM insertTreeNode(HTREEITEM parent,
                             const std::wstring &label,
                             const std::wstring &fullPath,
                             bool assumeChildren = false);
    void populateTreeWithRoot(const std::wstring &rootPath);
    void populateTreeWithDrives();
    void expandTreeNode(HTREEITEM item);
    void renderCurrentEntriesInList(bool selectDefault = true);
    void renderDirectoryInList(const std::wstring &dirPath);
    void navigateToDirectory(const std::wstring &dirPath);
    void syncSelectionFromTree();
    void syncSelectionFromList();
    void activateSelectedListItem();
    void browseForDirectory();
    void browseForZipFile();

    void appendLog(const std::wstring &line);
    void updateStatusBar();
    PreviewOpenRequest collectPreviewOpenRequest() const;

    HINSTANCE m_hInst      = nullptr;
    HWND m_hwnd            = nullptr;
    HFONT m_uiFont         = nullptr;
    bool m_ownsUiFont      = false;
    HFONT m_monoFont       = nullptr;
    int m_dpi              = 96;
    UINT m_msgSeerReady    = 0;
    bool m_suppressTreeSel = false;

    FileBrowserModel m_browser;
    SeerIpcService m_ipc;

    HWND m_tree    = nullptr;
    HWND m_list    = nullptr;
    HWND m_tab     = nullptr;
    HWND m_editLog = nullptr;
    std::vector<HWND> m_allControls;
    std::vector<TabItem> m_tabItems;
};

}  // namespace seer_example
