#include "update/http.h"
#include <winhttp.h>
#include <algorithm>
#include <cwchar>
#include <ctime>

namespace dx::update {
namespace {
struct Handle {
    HINTERNET value{};
    ~Handle() { if (value) WinHttpCloseHandle(value); }
};
struct Url {
    bool secure{};
    std::wstring host, path;
    INTERNET_PORT port{};
};
bool parse(const std::wstring& text, Url& url) {
    if (text.size() > 2048) return false;
    URL_COMPONENTS parts{sizeof(parts)};
    wchar_t host[256]{}, path[2048]{}, extra[2048]{}, user[2]{};
    parts.lpszHostName = host; parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
    parts.lpszUrlPath = path; parts.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    parts.lpszExtraInfo = extra; parts.dwExtraInfoLength = static_cast<DWORD>(std::size(extra));
    parts.lpszUserName = user; parts.dwUserNameLength = static_cast<DWORD>(std::size(user));
    // A user name in a URL only serves to make one host look like another.
    if (!WinHttpCrackUrl(text.c_str(), 0, 0, &parts) || parts.dwUserNameLength) return false;
    url.secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    url.host = host;
    url.port = parts.nPort;
    url.path = std::wstring(path) + extra;
    return !url.host.empty();
}
bool permitted(const Url& url, const HttpOptions& options) {
    if (options.loopbackHttp && !url.secure && url.host == L"127.0.0.1") return true;
    return url.secure && url.port == INTERNET_DEFAULT_HTTPS_PORT &&
        std::any_of(options.hosts.begin(), options.hosts.end(), [&](const std::wstring& host) {
            return _wcsicmp(host.c_str(), url.host.c_str()) == 0;
        });
}
std::wstring header(HINTERNET request, DWORD query, const wchar_t* name = WINHTTP_HEADER_NAME_BY_INDEX) {
    wchar_t value[2048]{};
    DWORD size = sizeof(value);
    if (!WinHttpQueryHeaders(request, query, name, value, &size, WINHTTP_NO_HEADER_INDEX)) return {};
    return value;
}
HttpFailure failureOf(DWORD error) {
    if (error == ERROR_WINHTTP_TIMEOUT) return HttpFailure::timeout;
    if (error == ERROR_WINHTTP_SECURE_FAILURE) return HttpFailure::tls;
    return HttpFailure::offline;
}
bool cancelled(HANDLE cancel) { return cancel && WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0; }
}
bool allowedRequestUrl(const std::wstring& url, const HttpOptions& options) {
    Url parsed;
    return parse(url, parsed) && permitted(parsed, options);
}
HttpResult WinHttpTransport::get(const HttpRequest& input, const HttpSink& sink, HANDLE cancel) {
    HttpResult result;
    Handle session{WinHttpOpen(options_.agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value) return result;
    WinHttpSetTimeouts(session.value, options_.connectTimeout, options_.connectTimeout, options_.receiveTimeout,
        options_.receiveTimeout);
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(session.value, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
        protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(session.value, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    }
    std::wstring url = input.url;
    for (int hop = 0; hop < 6; ++hop) {
        Url target;
        if (!parse(url, target) || !permitted(target, options_)) {
            result.failure = HttpFailure::redirect;
            return result;
        }
        if (cancelled(cancel)) { result.failure = HttpFailure::cancelled; return result; }
        Handle connection{WinHttpConnect(session.value, target.host.c_str(), target.port, 0)};
        if (!connection.value) return result;
        Handle request{WinHttpOpenRequest(connection.value, L"GET", target.path.c_str(), nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES, target.secure ? WINHTTP_FLAG_SECURE : 0)};
        if (!request.value) return result;
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if (!WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never))) return result;
        // The wait for the response headers has its own limit, 90 seconds unless set.
        DWORD responseTimeout = options_.receiveTimeout;
        if (!WinHttpSetOption(request.value, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &responseTimeout,
                sizeof(responseTimeout))) return result;
        std::wstring headers;
        if (!input.etag.empty() && input.etag.find_first_of(L"\r\n") == std::wstring::npos && hop == 0)
            headers = L"If-None-Match: " + input.etag + L"\r\n";
        if (!input.accept.empty() && input.accept.find_first_of(L"\r\n") == std::wstring::npos)
            headers += L"Accept: " + input.accept + L"\r\n";
        if (!WinHttpSendRequest(request.value, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                headers.empty() ? 0 : static_cast<DWORD>(headers.size()), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(request.value, nullptr)) {
            result.failure = failureOf(GetLastError());
            return result;
        }
        DWORD status{}, size = sizeof(status);
        if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) return result;
        result.status = static_cast<int>(status);
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            url = header(request.value, WINHTTP_QUERY_LOCATION);
            continue;
        }
        result.etag = header(request.value, WINHTTP_QUERY_ETAG);
        if (status == 304) { result.failure = HttpFailure::none; return result; }
        if (status == 403 || status == 429) {
            const auto remaining = header(request.value, WINHTTP_QUERY_CUSTOM, L"x-ratelimit-remaining");
            const auto reset = header(request.value, WINHTTP_QUERY_CUSTOM, L"x-ratelimit-reset");
            const auto after = header(request.value, WINHTTP_QUERY_CUSTOM, L"retry-after");
            if (status == 429 || remaining == L"0" || !after.empty()) {
                result.failure = HttpFailure::rateLimited;
                result.retryAt = !reset.empty() && remaining == L"0" ? _wtoi64(reset.c_str())
                    : _time64(nullptr) + std::clamp<long long>(after.empty() ? 60 : _wtoi64(after.c_str()), 1, 86400);
                return result;
            }
        }
        if (status != 200) { result.failure = HttpFailure::status; return result; }
        const auto length = header(request.value, WINHTTP_QUERY_CONTENT_LENGTH);
        const unsigned long long total = length.empty() ? 0 : _wcstoui64(length.c_str(), nullptr, 10);
        if (total > input.limit) { result.failure = HttpFailure::tooLarge; return result; }
        std::vector<char> chunk(64 * 1024);
        unsigned long long received = 0;
        // A read that fails. One that was still waiting when the transfer was given up counts as cancelled.
        const auto broken = [&] {
            result.failure = failureOf(GetLastError());
            if (result.failure == HttpFailure::offline) result.failure = HttpFailure::truncated;
            if (cancelled(cancel)) result.failure = HttpFailure::cancelled;
            return result;
        };
        for (;;) {
            if (cancelled(cancel)) { result.failure = HttpFailure::cancelled; return result; }
            // Asking for no more than is there keeps a read from waiting to fill the buffer, so that a cancel, or
            // a limit kept by the sink, is looked at while a slow body comes.
            DWORD available{}, read{};
            if (!WinHttpQueryDataAvailable(request.value, &available)) return broken();
            if (!available) break;
            const DWORD wanted = std::min(available, static_cast<DWORD>(chunk.size()));
            if (!WinHttpReadData(request.value, chunk.data(), wanted, &read)) return broken();
            if (!read) break;
            received += read;
            if (received > input.limit) { result.failure = HttpFailure::tooLarge; return result; }
            if (!sink(chunk.data(), read, total)) { result.failure = HttpFailure::sink; return result; }
        }
        result.failure = total && received != total ? HttpFailure::truncated : HttpFailure::none;
        return result;
    }
    result.failure = HttpFailure::redirect;
    return result;
}
std::wstring httpFailureText(const HttpResult& result) {
    switch (result.failure) {
    case HttpFailure::none: return {};
    case HttpFailure::offline: return L"配布元に接続できません。ネットワークを確認してください";
    case HttpFailure::timeout: return L"配布元の応答がありません";
    case HttpFailure::tls: return L"配布元の証明書を確認できません";
    case HttpFailure::redirect: return L"許可していない配布元へ案内されたため中止しました";
    case HttpFailure::tooLarge: return L"受け取る内容が大きすぎます";
    case HttpFailure::truncated: return L"ダウンロードが途中で切れました";
    case HttpFailure::cancelled: return L"取り消しました";
    case HttpFailure::rateLimited: return L"確認の回数が上限に達しました。しばらくしてから再試行してください";
    case HttpFailure::status: return L"配布元がエラーを返しました（" + std::to_wstring(result.status) + L"）";
    case HttpFailure::sink: return L"受け取った内容を保存できません。空き容量を確認してください";
    }
    return {};
}
}
