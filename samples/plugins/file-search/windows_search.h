#pragma once
// Asks the Windows Search index through its OLE DB provider. COM has to be initialized on the calling thread.
#include "query.h"
#include "search.h"
#define DBINITCONSTANTS // The constants of oledb.h that are used here.
#include <oledb.h>
#include <oledberr.h>
#include <wrl/client.h>

// "file:C:/a/b.txt" or "file://server/share/b.txt" as the index writes a file. Signs such as "%" and "#" are
// part of the name, so nothing is decoded.
inline std::optional<Found> foundFromUrl(std::wstring_view url) {
    if (url.size() < 6 || url.size() > pathUnits || _wcsnicmp(url.data(), L"file:", 5) != 0) return std::nullopt;
    std::wstring path(url.substr(5));
    std::replace(path.begin(), path.end(), L'/', L'\\');
    const size_t letter = path.find_first_not_of(L'\\');
    if (letter != std::wstring::npos && letter + 1 < path.size() && path[letter + 1] == L':') path.erase(0, letter);
    const size_t last = path.find_last_of(L'\\');
    if (last == std::wstring::npos) return std::nullopt;
    Found found;
    found.folder = path.substr(0, last);
    found.name = path.substr(last + 1);
    if (!usable(found)) return std::nullopt;
    return found;
}

// A VARIANT of the provider, cleared when done with.
struct Variant : VARIANT {
    Variant() { VariantInit(this); }
    ~Variant() { VariantClear(this); }
    Variant(const Variant&) = delete;
    Variant& operator=(const Variant&) = delete;
};

// The rows of windowsSearchSql, in the order of its columns. Nothing when they cannot be read.
inline IndexAnswer readRows(IRowset* rows, HANDLE cancel) {
    using Microsoft::WRL::ComPtr;
    constexpr size_t columns = 4;
    struct Data {
        DBSTATUS status[columns];
        VARIANT value[columns];
    };
    ComPtr<IAccessor> accessor;
    if (FAILED(rows->QueryInterface(IID_PPV_ARGS(&accessor)))) return {IndexState::failed, {}};
    DBBINDING bindings[columns]{};
    for (size_t i = 0; i < columns; ++i) {
        auto& binding = bindings[i];
        binding.iOrdinal = i + 1;
        binding.obValue = offsetof(Data, value) + i * sizeof(VARIANT);
        binding.obStatus = offsetof(Data, status) + i * sizeof(DBSTATUS);
        binding.dwPart = DBPART_VALUE | DBPART_STATUS;
        binding.dwMemOwner = DBMEMOWNER_CLIENTOWNED;
        binding.eParamIO = DBPARAMIO_NOTPARAM;
        binding.cbMaxLen = sizeof(VARIANT);
        binding.wType = DBTYPE_VARIANT;
    }
    HACCESSOR handle{};
    if (FAILED(accessor->CreateAccessor(DBACCESSOR_ROWDATA, columns, bindings, sizeof(Data), &handle, nullptr)))
        return {IndexState::failed, {}};
    IndexAnswer answer{IndexState::used, {}};
    size_t read = 0; // Rows looked at, so that a provider that never ends cannot keep this going.
    while (read < foundLimit) {
        if (WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0) {
            answer.state = IndexState::cancelled;
            break;
        }
        HROW handles[foundLimit]{};
        HROW* first = handles;
        DBCOUNTITEM got = 0;
        const HRESULT fetched = rows->GetNextRows(DB_NULL_HCHAPTER, 0, static_cast<DBROWCOUNT>(foundLimit - read), &got,
            &first);
        if (FAILED(fetched)) {
            answer.state = IndexState::failed;
            break;
        }
        for (DBCOUNTITEM row = 0; row < got; ++row) {
            Data data{};
            Variant values[columns]; // Owns what GetData fills in.
            const HRESULT result = rows->GetData(first[row], handle, &data);
            for (size_t i = 0; i < columns; ++i)
                if (SUCCEEDED(result) && data.status[i] == DBSTATUS_S_OK)
                    static_cast<VARIANT&>(values[i]) = data.value[i];
            if (values[0].vt != VT_BSTR || !values[0].bstrVal) continue;
            auto found = foundFromUrl(values[0].bstrVal);
            if (!found) continue;
            Variant number;
            found->directory = SUCCEEDED(VariantChangeType(&number, &values[3], 0, VT_UI4)) &&
                (number.ulVal & FILE_ATTRIBUTE_DIRECTORY) != 0;
            Variant size;
            if (!found->directory && values[1].vt != VT_EMPTY && values[1].vt != VT_NULL &&
                SUCCEEDED(VariantChangeType(&size, &values[1], 0, VT_UI8))) found->size = size.ullVal;
            // The index keeps its dates in UTC.
            SYSTEMTIME utc{};
            FILETIME time{};
            if (values[2].vt == VT_DATE && VariantTimeToSystemTime(values[2].date, &utc) &&
                SystemTimeToFileTime(&utc, &time))
                found->modified = static_cast<unsigned long long>(time.dwHighDateTime) << 32 | time.dwLowDateTime;
            else if (values[2].vt == VT_FILETIME) found->modified = values[2].ullVal;
            answer.items.push_back(std::move(*found));
        }
        if (got) rows->ReleaseRows(got, first, nullptr, nullptr, nullptr);
        read += got;
        if (!got || fetched == DB_S_ENDOFROWSET) break;
    }
    accessor->ReleaseAccessor(handle, nullptr);
    if (answer.state != IndexState::used) answer.items.clear();
    return answer;
}

// The last moment a search can be given up: the provider cannot be interrupted while execute runs the query.
inline IndexAnswer runQuery(HANDLE cancel, const std::function<HRESULT(Microsoft::WRL::ComPtr<IRowset>&)>& execute) {
    if (WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0) return {IndexState::cancelled, {}};
    Microsoft::WRL::ComPtr<IRowset> rows;
    if (FAILED(execute(rows)) || !rows) return {IndexState::failed, {}};
    return readRows(rows.Get(), cancel);
}

// True only when the service is known not to run. Asked before a search, so that nothing waits on a stopped one.
inline bool searchServiceStopped() {
    const SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) return false;
    bool stopped = false;
    if (const SC_HANDLE service = OpenServiceW(manager, L"WSearch", SERVICE_QUERY_STATUS)) {
        SERVICE_STATUS status{};
        stopped = QueryServiceStatus(service, &status) && status.dwCurrentState != SERVICE_RUNNING;
        CloseServiceHandle(service);
    } else {
        stopped = GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST;
    }
    CloseServiceHandle(manager);
    return stopped;
}

inline IndexAnswer askWindowsSearch(const std::vector<std::wstring>& words, HANDLE cancel) {
    using Microsoft::WRL::ComPtr;
    if (searchServiceStopped()) return {IndexState::stopped, {}};
    const IndexAnswer failed{IndexState::failed, {}};
    CLSID provider{};
    ComPtr<IDBInitialize> source;
    if (FAILED(CLSIDFromProgID(L"Search.CollatorDSO", &provider)) ||
        FAILED(CoCreateInstance(provider, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&source)))) return failed;
    ComPtr<IDBProperties> properties;
    if (FAILED(source.As(&properties))) return failed;
    Variant application;
    application.vt = VT_BSTR;
    application.bstrVal = SysAllocString(L"Application=Windows");
    DBPROP property{};
    property.dwPropertyID = DBPROP_INIT_PROVIDERSTRING;
    property.dwOptions = DBPROPOPTIONS_REQUIRED;
    property.vValue = application; // Still owned by application.
    DBPROPSET set{&property, 1, DBPROPSET_DBINIT};
    if (FAILED(properties->SetProperties(1, &set)) || FAILED(source->Initialize())) return failed;
    ComPtr<IDBCreateSession> sessions;
    ComPtr<IDBCreateCommand> commands;
    ComPtr<ICommandText> command;
    if (FAILED(source.As(&sessions)) ||
        FAILED(sessions->CreateSession(nullptr, __uuidof(IDBCreateCommand), &commands)) ||
        FAILED(commands->CreateCommand(nullptr, __uuidof(ICommandText), &command)) ||
        FAILED(command->SetCommandText(DBGUID_DEFAULT, windowsSearchSql(words).c_str()))) return failed;
    // A query that hangs ends by itself. A provider that does not take the limit searches without it.
    ComPtr<ICommandProperties> limits;
    if (SUCCEEDED(command.As(&limits))) {
        DBPROP timeout{};
        timeout.dwPropertyID = DBPROP_COMMANDTIMEOUT;
        timeout.dwOptions = DBPROPOPTIONS_OPTIONAL;
        timeout.vValue.vt = VT_I4;
        timeout.vValue.lVal = 10; // Seconds.
        DBPROPSET rowset{&timeout, 1, DBPROPSET_ROWSET};
        limits->SetProperties(1, &rowset);
    }
    return runQuery(cancel, [&](ComPtr<IRowset>& rows) {
        DBROWCOUNT affected = 0;
        return command->Execute(nullptr, __uuidof(IRowset), nullptr, &affected, &rows);
    });
}
