#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <vector>

namespace dx::update {
struct HttpRequest {
    std::wstring url;
    std::wstring etag;          // Sent as If-None-Match when set.
    unsigned long long limit{}; // A longer body fails the request.
};
enum class HttpFailure { none, offline, timeout, tls, redirect, tooLarge, truncated, cancelled, rateLimited, status, sink };
struct HttpResult {
    HttpFailure failure{HttpFailure::offline};
    int status{};
    std::wstring etag;
    long long retryAt{}; // When rate limited: seconds since 1970 to wait for.
    bool notModified() const { return failure == HttpFailure::none && status == 304; }
    bool ok() const { return failure == HttpFailure::none && status == 200; }
};
// Receives the body in pieces; total is 0 when the server did not say. Returning false stops.
using HttpSink = std::function<bool(const char* data, size_t size, unsigned long long total)>;
class Transport {
public:
    virtual ~Transport() = default;
    // cancel: an event that stops the transfer when set; may be null.
    virtual HttpResult get(const HttpRequest& request, const HttpSink& sink, HANDLE cancel) = 0;
};
// https to the hosts that GitHub serves releases from, every redirect checked against them.
// The system's certificate validation and proxy settings apply.
struct HttpOptions {
    std::vector<std::wstring> hosts{L"api.github.com", L"github.com", L"objects.githubusercontent.com",
        L"release-assets.githubusercontent.com"};
    bool loopbackHttp{}; // For tests only: plain http to 127.0.0.1.
    int connectTimeout{10000}, receiveTimeout{15000};
    // Hand each piece to the sink when it comes, so that a cancel, or a limit kept by the sink, is looked at
    // while a slow body comes. Without it a piece is handed over when 64 KiB of it have come.
    bool readAsItArrives{true};
};
class WinHttpTransport : public Transport {
public:
    explicit WinHttpTransport(HttpOptions options = {}) : options_(std::move(options)) {}
    HttpResult get(const HttpRequest& request, const HttpSink& sink, HANDLE cancel) override;
private:
    HttpOptions options_;
};
// Whether a URL may be requested under these options.
bool allowedRequestUrl(const std::wstring& url, const HttpOptions& options);
std::wstring httpFailureText(const HttpResult& result); // Japanese.
}
