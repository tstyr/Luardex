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
}

inline Reply request(const std::wstring& path, const std::wstring& etag) {
    Reply reply;
    if (!allowedPath(path) || etag.find_first_of(L"\r\n") != std::wstring::npos) return reply;
    detail::Handle session{WinHttpOpen(L"Luardex-GitHub-Sample/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value || !WinHttpSetTimeouts(session.value, 5000, 5000, 5000, 10000)) return reply;
    detail::Handle connection{WinHttpConnect(session.value, host, INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!connection.value) return reply;
    detail::Handle request{WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    // Without any of these the request is not sent.
    if (!request.value ||
        !detail::set(request.value, WINHTTP_OPTION_REDIRECT_POLICY, WINHTTP_OPTION_REDIRECT_POLICY_NEVER) ||
        !detail::set(request.value, WINHTTP_OPTION_DISABLE_FEATURE,
            WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION) ||
        !detail::set(request.value, WINHTTP_OPTION_AUTOLOGON_POLICY, WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH) ||
        !detail::set(request.value, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, 10000)) return reply;
    std::wstring headers = L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
    if (!etag.empty()) headers += L"If-None-Match: " + etag + L"\r\n";
    if (!WinHttpSendRequest(request.value, headers.c_str(), static_cast<DWORD>(headers.size()), WINHTTP_NO_REQUEST_DATA,
            0, 0, 0) || !WinHttpReceiveResponse(request.value, nullptr)) return reply;
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) return reply;
    const ULONGLONG began = GetTickCount64();
    std::string body;
    // The body matters with 200 only.
    while (status == 200) {
        char chunk[16 * 1024];
        DWORD read = 0;
        if (GetTickCount64() - began > 20000 || !WinHttpReadData(request.value, chunk, sizeof(chunk), &read)) return reply;
        if (!read) break;
        if (body.size() + read > replyLimit) return reply;
        body.append(chunk, read);
    }
    reply.reached = true;
    reply.status = static_cast<int>(status);
    reply.body = std::move(body);
    reply.etag = detail::header(request.value, L"etag");
    reply.link = detail::header(request.value, L"link");
    reply.remaining = detail::header(request.value, L"x-ratelimit-remaining");
    reply.reset = detail::header(request.value, L"x-ratelimit-reset");
    reply.retryAfter = detail::header(request.value, L"retry-after");
    return reply;
}
}
