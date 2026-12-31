// The requests of the GitHub sample against a stand-in on this computer: a redirect is not followed, no sign-in and
// no cookie is sent, an answer has a largest size, and neither a slow one nor a silent one is waited for. Nothing
// leaves this computer. That the program asks api.github.com over TLS is checked from what the request starts as.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "../samples/plugins/github/http.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
void require(bool held, const char* what) {
    if (held) return;
    std::printf("failed: %s\n", what);
    std::fflush(stdout);
    std::_Exit(1); // The threads of the stand-in are not waited for.
}

bool put(SOCKET client, const std::string& bytes) {
    for (size_t sent = 0; sent < bytes.size();) {
        const int now = send(client, bytes.data() + sent, static_cast<int>(bytes.size() - sent), 0);
        if (now <= 0) return false;
        sent += now;
    }
    return true;
}

// Answers by the last part of the path, which is the name of a repository.
class StandIn {
public:
    StandIn() {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
        int length = sizeof(address);
        listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        require(listener_ != INVALID_SOCKET &&
            !bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) && !listen(listener_, 8) &&
            !getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &length), "the stand-in listens");
        port_ = ntohs(address.sin_port);
        accepting_ = std::thread([this] {
            for (;;) {
                const SOCKET client = accept(listener_, nullptr, nullptr);
                if (client == INVALID_SOCKET) return;
                clients_.emplace_back([this, client] {
                    serve(client);
                    closesocket(client);
                });
            }
        });
    }
    ~StandIn() {
        closesocket(listener_);
        accepting_.join();
        for (auto& client : clients_) client.join();
    }
    INTERNET_PORT port() const { return port_; }
    int handshakes() const { return handshakes_; }
    std::vector<std::string> heads() {
        const std::lock_guard lock(mutex_);
        return heads_;
    }
    size_t asked(const std::string& name) {
        size_t count = 0;
        for (const auto& head : heads()) count += head.starts_with("GET /repos/example/" + name + " ") ? 1 : 0;
        return count;
    }

private:
    void serve(SOCKET client) {
        const DWORD patience = 30000; // Longer than any check below waits.
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&patience), sizeof(patience));
        std::string buffer;
        for (;;) { // A connection may be used for another request, as a sign-in would be.
            size_t end = 0;
            while ((end = buffer.find("\r\n\r\n")) == std::string::npos) {
                char part[2048];
                const int read = recv(client, part, sizeof(part), 0);
                if (read <= 0) return;
                buffer.append(part, read);
                if (buffer[0] == 0x16) { // The first byte of TLS: not spoken here.
                    ++handshakes_;
                    return;
                }
            }
            const auto head = buffer.substr(0, end + 4);
            buffer.erase(0, end + 4);
            {
                const std::lock_guard lock(mutex_);
                heads_.push_back(head);
            }
            if (!answer(client, head)) break;
        }
        shutdown(client, SD_SEND);
    }
    // False when the connection is to be closed.
    bool answer(SOCKET client, const std::string& head) {
        const auto is = [&](const char* name) {
            return head.starts_with(std::string("GET /repos/example/") + name + " ");
        };
        const std::string none = "Set-Cookie: seen=yes\r\nContent-Length: 0\r\n\r\n";
        if (is("moved"))
            return put(client, "HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:" + std::to_string(port_) +
                "/repos/example/followed\r\n" + none);
        if (is("signin"))
            return put(client, "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Negotiate\r\n"
                "WWW-Authenticate: NTLM\r\n" + none);
        if (is("full") || is("big")) { // No length: the limit has to hold as the bytes arrive.
            put(client, "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" +
                std::string(gh::replyLimit + (is("big") ? 1 : 0), 'x'));
            return false;
        }
        if (is("slow")) { // A byte now and then, for longer than it may take.
            if (put(client, "HTTP/1.1 200 OK\r\nContent-Length: 40\r\nConnection: close\r\n\r\n"))
                for (int byte = 0; byte < 40 && put(client, "x"); ++byte) Sleep(200);
            return false;
        }
        if (is("silent")) { // Nothing, until the other side gives up.
            char part[64];
            while (recv(client, part, sizeof(part), 0) > 0) {}
            return false;
        }
        return put(client, "HTTP/1.1 200 OK\r\nETag: W/\"abc\"\r\nLink: <next>; rel=\"next\"\r\n"
            "x-ratelimit-remaining: 59\r\nx-ratelimit-reset: 4000000000\r\nretry-after: 7\r\n"
            "Set-Cookie: seen=yes\r\nContent-Length: 2\r\n\r\n{}");
    }

    SOCKET listener_ = INVALID_SOCKET;
    INTERNET_PORT port_ = 0;
    std::thread accepting_;
    std::vector<std::thread> clients_; // Added to by accepting_ only, and read after it has ended.
    std::mutex mutex_;
    std::vector<std::string> heads_;
    std::atomic<int> handshakes_ = 0;
};
}

int main() {
    // What the program asks: nothing else can be given to gh::request.
    const gh::detail::Target shipped;
    require(std::wstring_view(shipped.host) == L"api.github.com" && shipped.port == 443 && shipped.secure,
        "api.github.com, over TLS");
    require(shipped.receive == 10000 && shipped.body == 20000, "with these times");

    WSADATA data{};
    require(!WSAStartup(MAKEWORD(2, 2), &data), "sockets");
    {
        StandIn server;
        const gh::detail::Target here{L"127.0.0.1", server.port(), false};
        const auto ask = [&](std::string_view name, const gh::detail::Target& target, const std::wstring& etag = {}) {
            return gh::detail::get(target, L"/repos/example/" + std::wstring(name.begin(), name.end()), etag);
        };

        auto reply = ask("plain", here, L"W/\"old\"");
        require(reply.reached && reply.status == 200 && reply.body == "{}" && reply.etag == L"W/\"abc\"" &&
            reply.link == L"<next>; rel=\"next\"" && reply.remaining == L"59" && reply.reset == L"4000000000" &&
            reply.retryAfter == L"7", "the answer and its headers");
        const auto first = server.heads().at(0);
        for (const auto* line : {"\r\nUser-Agent: Luardex-GitHub-Sample/1.0\r\n",
                 "\r\nAccept: application/vnd.github+json\r\n", "\r\nX-GitHub-Api-Version: 2022-11-28\r\n",
                 "\r\nIf-None-Match: W/\"old\"\r\n"})
            require(first.find(line) != std::string::npos, "the headers of a request");
        require(ask("plain", here).reached && server.heads().at(1).find("If-None-Match") == std::string::npos,
            "no ETag where none is given");

        reply = ask("moved", here);
        require(reply.reached && reply.status == 302 && !server.asked("followed"), "a redirect is not followed");
        reply = ask("signin", here);
        require(reply.reached && reply.status == 401 && server.asked("signin") == 1, "a sign-in is not answered");
        for (const auto& head : server.heads())
            for (const auto* name : {"\r\nAuthorization:", "\r\nProxy-Authorization:", "\r\nCookie:", "\r\nReferer:"})
                require(head.find(name) == std::string::npos, "nothing of the user is sent");

        reply = ask("full", here);
        require(reply.reached && reply.body.size() == gh::replyLimit, "an answer of the largest size");
        reply = ask("big", here);
        require(reply.reached && reply.status == 200 && reply.body.empty(),
            "a larger one is an answer that cannot be read, not a server that cannot be reached");

        auto hurried = here;
        hurried.body = 1500;
        auto began = GetTickCount64();
        reply = ask("slow", hurried);
        require(!reply.reached && GetTickCount64() - began < 5000, "a slow body is not waited for");
        hurried = here;
        hurried.receive = 1000;
        began = GetTickCount64();
        reply = ask("silent", hurried);
        require(!reply.reached && GetTickCount64() - began < 15000, "nor a silent server");

        auto secure = here;
        secure.secure = true;
        const auto clear = server.heads().size();
        const bool refused = !ask("plain", secure).reached;
        require(refused && server.handshakes() > 0 && server.heads().size() == clear,
            "with TLS, nothing is said in the clear");

        // Asked of the rule itself, so that nothing leaves this computer even without it.
        require(gh::detail::permitted(shipped) && gh::detail::permitted(here), "GitHub over TLS, and this computer");
        for (const auto& elsewhere : {gh::detail::Target{L"example.com"}, gh::detail::Target{gh::host, 80},
                 gh::detail::Target{gh::host, 8443}, gh::detail::Target{gh::host, 443, false},
                 gh::detail::Target{L"api.github.com.example.com"}, gh::detail::Target{L"localhost", server.port(), false}})
            require(!gh::detail::permitted(elsewhere), "nothing else is asked");
        const auto before = server.heads().size();
        require(!ask("plain", {L"localhost", server.port(), false}).reached && server.heads().size() == before,
            "not even this computer by another name");
        require(!gh::detail::get(here, L"/user", {}).reached && !ask("plain", here, L"a\r\nX-Added: yes").reached &&
            server.heads().size() == before, "only paths of a repository, and no header through an ETag");
    }
    WSACleanup();
    return 0;
}
