#include "app/tool/launcher_icons.h"
#include "core/background.h"
#include <objbase.h>
#include <deque>
#include <mutex>

namespace dx::launcher {
std::vector<BYTE> IconPacker::pack(const DockImages::Image& image) {
    const auto bytes = DockImages::bytes(image);
    if (!bytes || (!packer_ && !CreateCompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &packer_))) return {};
    // Pixels without any order take a little more than their own size.
    if (room_.size() < bytes + 4096) room_.resize(bytes + 4096);
    SIZE_T size{};
    if (!Compress(packer_, image.pixels.get(), bytes, room_.data(), room_.size(), &size) || !size) return {};
    return {room_.begin(), room_.begin() + static_cast<std::ptrdiff_t>(size)};
}

DockImages::Image IconPacker::unpack(const std::vector<BYTE>& packed, const RECT& visible) {
    DockImages::Image image{nullptr, visible};
    if (packed.empty() || IsRectEmpty(&visible) ||
        (!unpacker_ && !CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &unpacker_))) return image;
    const auto bytes = static_cast<size_t>(width(visible)) * height(visible) * 4;
    auto pixels = std::make_unique<BYTE[]>(bytes);
    SIZE_T size{};
    if (Decompress(unpacker_, packed.data(), packed.size(), pixels.get(), bytes, &size) && size == bytes) image.pixels = std::move(pixels);
    return image;
}

void IconPacker::release() {
    if (packer_) CloseCompressor(std::exchange(packer_, nullptr));
    if (unpacker_) CloseDecompressor(std::exchange(unpacker_, nullptr));
    std::vector<BYTE>().swap(room_);
}

struct SharpIcons::State {
    struct Wanted {
        std::wstring target;
        int side{};
    };
    std::mutex mutex;
    std::deque<Wanted> waiting;
    std::vector<Icon> done;
    HWND owner{};
    UINT message{};
    unsigned generation{}; // Raised by cancel(): what a thread loaded for an earlier one is dropped.
    bool running{}, posted{};
};

SharpIcons::SharpIcons() : state_(std::make_shared<State>()) {}
SharpIcons::~SharpIcons() { cancel(); }

void SharpIcons::attach(HWND owner, UINT message) {
    std::lock_guard lock(state_->mutex);
    state_->owner = owner;
    state_->message = message;
}

bool SharpIcons::ask(const std::wstring& target, int side) {
    if (target.empty() || side <= 0) return false;
    {
        std::lock_guard lock(state_->mutex);
        // The tile that was drawn last is the one on screen now.
        state_->waiting.push_front({target, sideFor(side)});
        if (state_->running) return true;
        state_->running = true;
    }
    // The thread keeps the state alive, not this object: a slow answer of the shell may come after the
    // launcher, or the app, has gone.
    if (!runInBackground(L"launcher icons", [state = state_] {
            // The shell gives its icons only to a thread that has joined COM.
            const bool apartment = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
            {
                DockImages images;
                for (;;) {
                    State::Wanted wanted;
                    unsigned generation{};
                    {
                        std::lock_guard lock(state->mutex);
                        if (state->waiting.empty() || !apartment) {
                            state->waiting.clear();
                            state->running = false;
                            break;
                        }
                        wanted = std::move(state->waiting.front());
                        state->waiting.pop_front();
                        generation = state->generation;
                    }
                    Icon icon{wanted.target, wanted.side, {}};
                    try {
                        icon.image = images.load(wanted.target, wanted.side);
                    } catch (...) {
                        // Answered without a picture: the tile keeps the smaller icon that it shows already.
                    }
                    std::lock_guard lock(state->mutex);
                    if (generation != state->generation) continue;
                    state->done.push_back(std::move(icon));
                    if (!state->posted && state->owner) state->posted = PostMessageW(state->owner, state->message, 0, 0) != FALSE;
                }
            }
            if (apartment) CoUninitialize();
        })) {
        std::lock_guard lock(state_->mutex);
        state_->waiting.clear();
        state_->running = false;
        return false;
    }
    return true;
}

std::vector<SharpIcons::Icon> SharpIcons::take() {
    std::lock_guard lock(state_->mutex);
    state_->posted = false;
    return std::exchange(state_->done, {});
}

void SharpIcons::cancel() {
    std::lock_guard lock(state_->mutex);
    ++state_->generation;
    state_->waiting.clear();
    state_->done.clear();
    state_->posted = false;
}
}
