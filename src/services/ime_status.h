#pragma once

#include "core/common.h"
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

namespace dx {
struct ImeFocus {
    HWND window{};
    HKL keyboard{};
    bool operator==(const ImeFocus&) const = default;
};

std::optional<ImeFocus> foregroundJapaneseIme();
std::optional<bool> shellJapaneseMode(std::wstring_view name);

class ImeStatusReader {
public:
    ImeStatusReader(HWND owner, UINT changed);
    void request(ImeFocus focus);
    std::optional<bool> mode(ImeFocus focus);

private:
    void run(std::stop_token stop, HWND owner, UINT changed);

    struct Result {
        ImeFocus focus;
        std::optional<bool> mode;
        bool operator==(const Result&) const = default;
    };

    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::optional<ImeFocus> pending_;
    std::optional<Result> result_;
    std::jthread worker_;
};
}
