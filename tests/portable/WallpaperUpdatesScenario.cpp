#include "app/panels/wallpaper_updates.h"
#include <cstdio>
#include <cstdlib>
#include <semaphore>
#include <thread>

namespace {
void require(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
}

int main() {
    dx::WallpaperUpdates updates;
    int posts = 0;
    const auto post = [&] { ++posts; return true; };
    require(updates.publish(L"first", post) && updates.publish(L"latest", post) && posts == 1,
        "two updates before delivery need only one notification");
    require(updates.take() == L"latest" && !updates.take(), "deliver the latest path exactly once");
    require(!updates.publish(L"rejected", [] { return false; }) && !updates.take(), "failed post kept its path");
    require(updates.publish(L"", post) && posts == 2 && updates.take() == L"", "empty wallpaper is a result");

    // Pause a shell lookup across a close and reopen. The UI must never wait for the lookup.
    std::binary_semaphore querying(0), resume(0);
    std::jthread worker([&] {
        querying.release();
        resume.acquire();
        require(!updates.publish(L"late", post), "old monitor query posted after closing");
    });
    querying.acquire();
    require(updates.publish(L"queued", post), "last event before close");
    updates.close();
    dx::WallpaperUpdates reopened;
    resume.release();
    worker.join();
    require(posts == 3 && !updates.take() && !reopened.take(), "discard pending and late updates");
    require(reopened.publish(L"new", post) && reopened.take() == L"new", "new pane is independent");
}
