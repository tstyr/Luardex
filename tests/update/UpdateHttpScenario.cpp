// The WinHTTP transport against a small server on the loopback address: redirects, ETag, size limits,
// truncation, rate limits, timeouts and cancellation. TLS itself is left to Windows.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "test_support.h"
#include "update/http.h"
#include <atomic>
#include <thread>

using namespace dx::update;

namespace {
std::atomic<int> requests{};
// What "/drip" sent before the other end went away: 100 bytes each time, under 64 KiB in all.
constexpr int dripPieces = 200;
std::atomic<int> dripped{};
std::string reply(const std::string& status, const std::string& headers, const std::string& body) {
    return "HTTP/1.1 " + status + "\r\n" + headers + "Content-Length: " + std::to_string(body.size()) +
        "\r\nConnection: close\r\n\r\n" + body;
}
void serve(SOCKET listener, const std::string& base) {
    for (;;) {
        const SOCKET client = accept(listener, nullptr, nullptr);
        if (client == INVALID_SOCKET) return;
        std::string request;
        char buffer[2048];
        while (request.find("\r\n\r\n") == std::string::npos) {
            const int read = recv(client, buffer, sizeof(buffer), 0);
            if (read <= 0) break;
            request.append(buffer, read);
        }
        ++requests;
        const auto path = request.substr(4, request.find(' ', 4) - 4);
        std::string response;
        if (path == "/ok") response = reply("200 OK", "ETag: \"abc\"\r\n", "hello");
        else if (path == "/etag")
            response = request.find("If-None-Match: \"abc\"") != std::string::npos
                ? "HTTP/1.1 304 Not Modified\r\nETag: \"abc\"\r\nConnection: close\r\n\r\n"
                : reply("200 OK", "ETag: \"abc\"\r\n", "fresh");
        else if (path == "/moved") response = reply("302 Found", "Location: " + base + "/ok\r\n", "");
        else if (path == "/away") response = reply("302 Found", "Location: http://example.invalid/x\r\n", "");
        else if (path == "/loop") response = reply("302 Found", "Location: " + base + "/loop\r\n", "");
        else if (path == "/big") response = reply("200 OK", "", std::string(5000, 'x'));
        // No length: the limit has to hold as the bytes arrive.
        else if (path == "/endless") response = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" + std::string(5000, 'x');
        else if (path == "/short")
            response = "HTTP/1.1 200 OK\r\nContent-Length: 100\r\nConnection: close\r\n\r\nshort";
        else if (path == "/limited")
            response = reply("403 Forbidden", "x-ratelimit-remaining: 0\r\nx-ratelimit-reset: 4000000000\r\n", "");
        else if (path == "/forbidden") response = reply("403 Forbidden", "x-ratelimit-remaining: 10\r\n", "");
        else if (path == "/silent") Sleep(5000);
        else if (path == "/chunked-cut")
            response = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n5\r\nshort\r\n";
        else if (path == "/drip") {
            const std::string head = "HTTP/1.1 200 OK\r\nContent-Length: 1000000\r\nConnection: close\r\n\r\n";
            const std::string piece(100, 'x');
            send(client, head.data(), static_cast<int>(head.size()), 0);
            while (dripped < dripPieces && send(client, piece.data(), static_cast<int>(piece.size()), 0) > 0) {
                ++dripped;
                Sleep(50);
            }
        } else if (path == "/stall-body") {
            // Some of the body, then nothing until the other end goes away.
            const std::string part = "HTTP/1.1 200 OK\r\nContent-Length: 100000\r\nConnection: close\r\n\r\n" +
                std::string(1000, 'x');
            send(client, part.data(), static_cast<int>(part.size()), 0);
            const DWORD longest = 10000;
            setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&longest), sizeof(longest));
            while (recv(client, buffer, sizeof(buffer), 0) > 0) {}
        }
        else response = reply("404 Not Found", "", "");
        send(client, response.data(), static_cast<int>(response.size()), 0);
        shutdown(client, SD_SEND);
        closesocket(client);
    }
}
}

int wmain() {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data)) return 2;
    const SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    int length = sizeof(address);
    if (listener == INVALID_SOCKET || bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) ||
        listen(listener, 8) || getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length)) return 2;
    const std::string base = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port));
    std::thread server(serve, listener, base);

    HttpOptions options;
    options.loopbackHttp = true;
    options.receiveTimeout = 500;
    WinHttpTransport transport(options);
    std::string body;
    const auto get = [&](const char* path, unsigned long long limit = 1000, const wchar_t* etag = L"",
        HANDLE cancel = nullptr) {
        body.clear();
        return transport.get({test::widen(base + path), etag, limit},
            [&](const char* bytes, size_t size, unsigned long long) { body.append(bytes, size); return true; }, cancel);
    };
    auto result = get("/ok");
    CHECK(result.ok() && body == "hello" && result.etag == L"\"abc\"");
    CHECK(get("/etag").ok() && body == "fresh");
    result = get("/etag", 1000, L"\"abc\"");
    CHECK(result.notModified() && body.empty());
    CHECK(get("/moved").ok() && body == "hello");
    CHECK(get("/away").failure == HttpFailure::redirect && body.empty());
    CHECK(get("/loop").failure == HttpFailure::redirect);
    CHECK(get("/big").failure == HttpFailure::tooLarge && body.empty());
    CHECK(get("/endless").failure == HttpFailure::tooLarge && body.size() <= 1000);
    CHECK(get("/short").failure == HttpFailure::truncated);
    CHECK(get("/chunked-cut").failure == HttpFailure::truncated);
    result = get("/limited");
    CHECK(result.failure == HttpFailure::rateLimited && result.retryAt == 4000000000);
    CHECK(get("/forbidden").failure == HttpFailure::status);
    CHECK(get("/missing").status == 404);
    CHECK(transport.get({test::widen(base + "/ok"), {}, 1000},
        [](const char*, size_t, unsigned long long) { return false; }, nullptr).failure == HttpFailure::sink);
    const HANDLE cancel = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    CHECK(get("/ok", 1000, L"", cancel).failure == HttpFailure::cancelled);
    CloseHandle(cancel);
    // A cancel is seen as the pieces come, not when 64 KiB of them have: these options are the updater's.
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    CHECK(transport.get({test::widen(base + "/drip"), {}, 1000000},
        [&](const char*, size_t, unsigned long long) { SetEvent(stop); return true; }, stop).failure ==
        HttpFailure::cancelled);
    // And while nothing more comes: the wait is not cut short, but it ends as cancelled. A longer wait, so that the
    // cancel comes first on a busy PC too.
    auto patient = options;
    patient.receiveTimeout = 3000;
    WinHttpTransport waiting(patient);
    ResetEvent(stop);
    const HANDLE some = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread stopper([&] {
        WaitForSingleObject(some, 5000);
        Sleep(100); // By now the transfer waits for the next piece.
        SetEvent(stop);
    });
    CHECK(waiting.get({test::widen(base + "/stall-body"), {}, 100000},
        [&](const char*, size_t, unsigned long long) { SetEvent(some); return true; }, stop).failure ==
        HttpFailure::cancelled);
    stopper.join();
    CloseHandle(some);
    CloseHandle(stop);
    CHECK(get("/stall-body", 100000).failure == HttpFailure::timeout && body.size() == 1000); // In the body.
    // Last: the server answers nothing else while it stays silent. WinHTTP rounds the limit up by
    // a second or two.
    CHECK(get("/silent").failure == HttpFailure::timeout);

    // Without the test option: https to the release hosts only.
    const HttpOptions strict;
    CHECK(allowedRequestUrl(L"https://api.github.com/repos/tstyr/Luardex/releases", strict));
    CHECK(allowedRequestUrl(L"https://release-assets.githubusercontent.com/a?sig=1", strict));
    for (const auto* url : {L"http://github.com/a", L"https://github.com.example.com/a", L"https://example.com/a",
             L"https://user@github.com/a", L"https://github.com:8443/a", L"file:///c:/a", L"github.com/a",
             L"https://127.0.0.1/a", L"http://127.0.0.1/a"})
        CHECK(!allowedRequestUrl(url, strict));
    WinHttpTransport production;
    CHECK(production.get({test::widen(base + "/ok"), {}, 1000},
        [](const char*, size_t, unsigned long long) { return true; }, nullptr).failure == HttpFailure::redirect);

    closesocket(listener);
    server.join();
    CHECK(requests >= 18);
    // The server was given up long before it had sent what it had.
    CHECK(dripped > 0 && dripped < dripPieces);
    // Nothing listens any more.
    CHECK(get("/ok").failure != HttpFailure::none);
    WSACleanup();
    std::printf("%d failure(s)\n", test::failures);
    return test::failures ? 1 : 0;
}
