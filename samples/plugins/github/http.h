#pragma once
// One GET to the public API of GitHub over HTTPS, without a token. The host is fixed, a redirect is not followed,
// no cookie is kept, no sign-in of Windows is offered, and an answer has a largest size. The only thing told about
// the user is the name of the repository in the path.
#include "fetch.h"
#include <winhttp.h>

namespace gh {
namespace detail {
struct Handle {
    HINTERNET value{};
    ~Handle() {
        if (value) WinHttpCloseHandle(value);
    }
};
inline std::wstring header(HINTERNET request, const wchar_t* name) {
    wchar_t value[2048]{};
    DWORD size = sizeof(value);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, name, value, &size, WINHTTP_NO_HEADER_INDEX)) return {};
    return value;
}
inline bool set(HINTERNET handle, DWORD option, DWORD value) {
    return WinHttpSetOption(handle, option, &value, sizeof(value)) != FALSE;
}

// Where to ask and how long to wait. The program only ever asks what these start as; the other values that are
// taken are those of the test, which asks a stand-in on this computer.
struct Target {
    const wchar_t* host = gh::host;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    bool secure = true;
    DWORD receive = 10000; // Milliseconds without anything arriving.
    DWORD body = 20000;    // Milliseconds for the whole body.
};

// GitHub over TLS on its port, or a stand-in on this computer. Nothing else is asked.
inline bool permitted(const Target& target) {
    const std::wstring_view name = target.host;
    return name == L"127.0.0.1" || (name == gh::host && target.port == INTERNET_DEFAULT_HTTPS_PORT && target.secure);
}

inline Reply get(const Target& target, const std::wstring& path, const std::wstring& etag) {
    Reply reply;
    if (!permitted(target) || !allowedPath(path) || etag.find_first_of(L"\r\n") != std::wstring::npos) return reply;
    Handle session{WinHttpOpen(L"Luardex-GitHub-Sample/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    const int receive = static_cast<int>(target.receive);
    if (!session.value || !WinHttpSetTimeouts(session.value, 5000, 5000, 5000, receive)) return reply;
    Handle connection{WinHttpConnect(session.value, target.host, target.port, 0)};
    if (!connection.value) return reply;
    Handle call{WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, target.secure ? WINHTTP_FLAG_SECURE : 0)};
    // Without any of these the request is not sent.
    if (!call.value ||
        !set(call.value, WINHTTP_OPTION_REDIRECT_POLICY, WINHTTP_OPTION_REDIRECT_POLICY_NEVER) ||
        !set(call.value, WINHTTP_OPTION_DISABLE_FEATURE,
            WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION) ||
        !set(call.value, WINHTTP_OPTION_AUTOLOGON_POLICY, WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH) ||
        !set(call.value, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, target.receive)) return reply;
    std::wstring headers = L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
    if (!etag.empty()) headers += L"If-None-Match: " + etag + L"\r\n";
    if (!WinHttpSendRequest(call.value, headers.c_str(), static_cast<DWORD>(headers.size()), WINHTTP_NO_REQUEST_DATA,
            0, 0, 0) || !WinHttpReceiveResponse(call.value, nullptr)) return reply;
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(call.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) return reply;
    const ULONGLONG began = GetTickCount64();
    std::string body;
    // The body matters with 200 only. Only what has arrived is asked for: a read of a whole block waits until the
    // block is full, however slowly it comes, and the time is not looked at meanwhile. Headers that arrive bit by
    // bit are not cut off by this.
    while (status == 200) {
        DWORD waiting = 0;
        if (GetTickCount64() - began > target.body || !WinHttpQueryDataAvailable(call.value, &waiting)) return reply;
        if (!waiting) break;
        char chunk[16 * 1024];
        DWORD read = 0;
        if (!WinHttpReadData(call.value, chunk, std::min<DWORD>(waiting, sizeof(chunk)), &read)) return reply;
        if (!read) break;
        if (body.size() + read > replyLimit) {
            body.clear(); // An answer with nothing in it, which is then said to be unreadable and not unreachable.
            break;
        }
        body.append(chunk, read);
    }
    reply.reached = true;
    reply.status = static_cast<int>(status);
    reply.body = std::move(body);
    reply.etag = header(call.value, L"etag");
    reply.link = header(call.value, L"link");
    reply.remaining = header(call.value, L"x-ratelimit-remaining");
    reply.reset = header(call.value, L"x-ratelimit-reset");
    reply.retryAfter = header(call.value, L"retry-after");
    return reply;
}
}

inline Reply request(const std::wstring& path, const std::wstring& etag) {
    return detail::get(detail::Target{}, path, etag);
}
}
