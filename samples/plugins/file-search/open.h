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
#include <string>

// Opens the folder with the item selected. Nothing is run.
inline bool showInFolder(const std::wstring& path) {
    PIDLIST_ABSOLUTE item{};
    if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr))) return false;
    const HRESULT shown = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    CoTaskMemFree(item);
    return SUCCEEDED(shown);
}

// Opens the item as a double click in Explorer does, so that a program or a script runs. Through the desktop's
// Explorer, whose ShellExecute starts it outside this job:
// https://devblogs.microsoft.com/oldnewthing/20131118-00/?p=2643
inline bool openItem(const std::wstring& path) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows)))) return false;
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
        FAILED(folder->get_Application(&application)) || FAILED(application.As(&shell))) return false;
    const BSTR file = SysAllocStringLen(path.data(), static_cast<UINT>(path.size()));
    if (!file) return false;
    VARIANT show{};
    show.vt = VT_I4;
    show.lVal = SW_SHOWNORMAL;
    // No arguments, folder or verb: the path alone, with its default action.
    const HRESULT opened = shell->ShellExecute(file, none, none, none, show);
    SysFreeString(file);
    return opened == S_OK;
}
