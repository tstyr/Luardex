#pragma once
// Shows or opens one result. The path is that of a row of the current list (Searcher::pick), never text from
// elsewhere. Both ask Explorer to do it: what a plugin starts itself stays in the plugin's job, which limits its
// memory and ends it with the plugin. COM has to be initialized on the calling thread.
#include <windows.h>
#include <ole2.h> // Left out of windows.h by WIN32_LEAN_AND_MEAN; the headers below need it.
#include <shellapi.h>
#include <exdisp.h>
#include <shldisp.h>
#include <shlguid.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <functional>
#include <string>
#include <string_view>

// Opens the folder with the item selected. Nothing is run.
inline bool showInFolder(const std::wstring& path) {
    PIDLIST_ABSOLUTE item{};
    if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr))) return false;
    const HRESULT shown = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    CoTaskMemFree(item);
    return SUCCEEDED(shown);
}

// The Shell.Application of the desktop's Explorer, or nothing. What it starts is outside this job:
// https://devblogs.microsoft.com/oldnewthing/20131118-00/?p=2643
inline Microsoft::WRL::ComPtr<IShellDispatch2> explorerShell() {
    using Microsoft::WRL::ComPtr;
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows)))) return {};
    VARIANT none{};
    long desktop = 0;
    ComPtr<IDispatch> dispatch, background, application;
    ComPtr<IServiceProvider> services;
    ComPtr<IShellBrowser> browser;
    ComPtr<IShellView> view;
    ComPtr<IShellFolderViewDual> folder;
    ComPtr<IShellDispatch2> shell;
    if (windows->FindWindowSW(&none, &none, SWC_DESKTOP, &desktop, SWFO_NEEDDISPATCH, &dispatch) != S_OK ||
        FAILED(dispatch.As(&services)) ||
        FAILED(services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) ||
        FAILED(browser->QueryActiveShellView(&view)) ||
        FAILED(view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(&background))) || FAILED(background.As(&folder)) ||
        FAILED(folder->get_Application(&application)) || FAILED(application.As(&shell))) return {};
    return shell;
}

// A string of a VARIANT for a call of the shell, freed when done with.
struct ShellText : VARIANT {
    explicit ShellText(const std::wstring& text) {
        VariantInit(this);
        bstrVal = SysAllocStringLen(text.data(), static_cast<UINT>(text.size()));
        if (bstrVal) vt = VT_BSTR;
    }
    ~ShellText() { VariantClear(this); }
    ShellText(const ShellText&) = delete;
    ShellText& operator=(const ShellText&) = delete;
};

// Opens the path as a double click in Explorer does, so that a program or a script runs, starting in folder.
// Only for a file whose name has an extension: the shell completes a name without one into a program beside it,
// so that "setup" would run "setup.exe".
inline bool openByPath(const std::wstring& path, const std::wstring& folder) {
    const auto shell = explorerShell();
    const ShellText file(path), start(folder);
    if (!shell || file.vt != VT_BSTR || start.vt != VT_BSTR) return false;
    VARIANT none{};
    VARIANT show{};
    show.vt = VT_I4;
    show.lVal = SW_SHOWNORMAL;
    // No arguments or verb: the path alone, with its default action.
    return shell->ShellExecute(file.bstrVal, none, start, none, show) == S_OK;
}

// Opens the item of that name in folder itself, with its default action: nothing is made of its name. A program
// opened this way would not start in its folder, so this is for what is not one by its name.
inline bool openItself(const std::wstring& folder, const std::wstring& name) {
    using Microsoft::WRL::ComPtr;
    const auto shell = explorerShell();
    const ShellText where(folder), leaf(name);
    ComPtr<Folder> space;
    ComPtr<FolderItem> item;
    if (!shell || where.vt != VT_BSTR || leaf.vt != VT_BSTR || shell->NameSpace(where, &space) != S_OK || !space ||
        space->ParseName(leaf.bstrVal, &item) != S_OK || !item) return false;
    VARIANT none{};
    return item->InvokeVerb(none) == S_OK;
}

// How a press reaches the shell. A test stands in for these, which opens windows and runs programs.
struct ShellWays {
    std::function<bool(const std::wstring& path)> show = showInFolder;
    std::function<bool(const std::wstring& path, const std::wstring& folder)> byPath = openByPath;
    std::function<bool(const std::wstring& folder, const std::wstring& name)> itself = openItself;
};

// The folder that holds the item of a full path. The root of a drive keeps its backslash: "C:" alone is not it.
inline std::wstring folderOf(std::wstring_view path) {
    std::wstring folder(path.substr(0, path.find_last_of(L'\\')));
    if (folder.size() == 2 && folder[1] == L':') folder += L'\\';
    return folder;
}

// An extension as the shell sees one: a dot with no space after it.
inline bool hasExtension(std::wstring_view name) {
    const size_t dot = name.find_last_of(L'.');
    return dot != std::wstring_view::npos && name.find(L' ', dot) == std::wstring_view::npos;
}

// What a press does with the full path of a row. open: what a double click does, and otherwise the item is only
// shown in its folder. False when it could not be done.
inline bool actOn(bool open, const std::wstring& path, const ShellWays& shell = {}) {
    // Gone since it was found: said here, so that Explorer does not bring up its own dialog.
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return false;
    if (!open) return shell.show(path);
    const std::wstring folder = folderOf(path), name = path.substr(path.find_last_of(L'\\') + 1);
    // A folder or a file without an extension is never handed over as a path (see openByPath).
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 || !hasExtension(name)) return shell.itself(folder, name);
    return shell.byPath(path, folder);
}
