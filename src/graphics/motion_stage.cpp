#include "graphics/motion_stage.h"
#include "graphics/dib_canvas.h"

#include <dcomp.h>
#include <dwmapi.h>
#include <vector>
#include <wrl/client.h>

namespace dx::ui {
namespace {
using Microsoft::WRL::ComPtr;
constexpr wchar_t stageClass[] = L"DesktopExtension.MotionStage", layerClass[] = L"DesktopExtension.MotionLayer";

// Only the movements of whole windows need the library, so it is loaded with the first of them. Null without it.
using CreateDevice = HRESULT(WINAPI*)(IUnknown* renderingDevice, REFIID, void**);
CreateDevice deviceCreator() {
    static const auto create = [] {
        const auto library = LoadLibraryExW(L"dcomp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return library ? reinterpret_cast<CreateDevice>(
            reinterpret_cast<void*>(GetProcAddress(library, "DCompositionCreateDevice2"))) : nullptr;
    }();
    return create;
}

bool registered(const wchar_t* name) {
    WNDCLASSW type{};
    type.hInstance = instance(); type.lpszClassName = name; type.lpfnWndProc = DefWindowProcW;
    return RegisterClassW(&type) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

}

struct MotionStage::State {
    struct Layer {
        HWND window{}; // Never shown itself: the compositor shows its picture where the pose says.
        ComPtr<IDCompositionVisual3> visual;
        ComPtr<IDCompositionVisual2> frame; // Holds the clip, which stays while the picture moves.
        int width{}, height{};
    };
    HWND window{};
    RECT bounds{};
    ComPtr<IDCompositionDesktopDevice> device;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual2> root;
    std::vector<Layer> layers;
    // The windows of removed layers. The compositor takes a commit with the next frame, so a picture is on the
    // screen until then: the window goes with the commit after the one that took its picture away.
    std::vector<HWND> removed, gone;
    bool shown{}, failed{};

    ~State() {
        for (auto& layer : layers) drop(layer);
        destroy(removed); destroy(gone);
        root.Reset(); target.Reset(); device.Reset();
        if (window && IsWindow(window)) DestroyWindow(window);
    }
    static void drop(Layer& layer) {
        layer.visual.Reset(); layer.frame.Reset();
        if (layer.window && IsWindow(layer.window)) DestroyWindow(layer.window);
        layer.window = nullptr;
    }
    static void destroy(std::vector<HWND>& windows) {
        for (const auto one : windows) if (IsWindow(one)) DestroyWindow(one);
        windows.clear();
    }
    Layer* find(int index) {
        if (index < 0 || static_cast<size_t>(index) >= layers.size() || !layers[index].visual) return nullptr;
        return &layers[index];
    }
};

MotionStage::MotionStage() = default;
MotionStage::~MotionStage() = default;
void MotionStage::close() { state_.reset(); }
bool MotionStage::active() const { return state_ != nullptr; }
RECT MotionStage::bounds() const { return state_ ? state_->bounds : RECT{}; }

bool MotionStage::open(HWND owner, const RECT& bounds) {
    close();
    if (!owner || !IsWindow(owner) || IsRectEmpty(&bounds) || !registered(stageClass) || !registered(layerClass)) return false;
    auto state = std::make_unique<State>();
    state->bounds = bounds;
    // Without a rendering device: the layers are pictures that the window manager already holds.
    const auto create = deviceCreator();
    if (!create || FAILED(create(nullptr, IID_PPV_ARGS(&state->device)))) return false;
    // Owned, so that it stays just above the window. Layered and transparent, so that clicks reach the window.
    state->window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        stageClass, L"", WS_POPUP, bounds.left, bounds.top, width(bounds), height(bounds), owner, nullptr, instance(), nullptr);
    if (!state->window || !SetLayeredWindowAttributes(state->window, 0, 255, LWA_ALPHA)) return false;
    if (FAILED(state->device->CreateTargetForHwnd(state->window, TRUE, &state->target)) ||
        FAILED(state->device->CreateVisual(&state->root)) || FAILED(state->target->SetRoot(state->root.Get()))) return false;
    state_ = std::move(state);
    return true;
}

int MotionStage::add(int width, int height, const Paint& paint, const Pose& pose) {
    if (!state_ || width <= 0 || height <= 0 || static_cast<unsigned long long>(width) * height > 40'000'000) return -1;
    State::Layer layer;
    layer.width = width; layer.height = height;
    {
        DibCanvas canvas(width, height);
        if (!canvas || !paint(canvas.dc, canvas.pixels, width, height)) return -1;
        GdiFlush();
        layer.window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            layerClass, L"", WS_POPUP, state_->bounds.left, state_->bounds.top, width, height, state_->window, nullptr, instance(), nullptr);
        if (!layer.window) return -1;
        const BOOL cloak = TRUE;
        POINT at{state_->bounds.left, state_->bounds.top}, origin{};
        SIZE extent{width, height};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        // Were it not cloaked, the picture would also be seen where the window is.
        if (FAILED(DwmSetWindowAttribute(layer.window, DWMWA_CLOAK, &cloak, sizeof(cloak))) ||
            !UpdateLayeredWindow(layer.window, nullptr, &at, &extent, canvas.dc, &origin, 0, &blend, ULW_ALPHA)) {
            State::drop(layer);
            return -1;
        }
        ShowWindow(layer.window, SW_SHOWNOACTIVATE);
    } // The window manager has its own copy now.
    ComPtr<IUnknown> picture;
    ComPtr<IDCompositionVisual2> visual;
    const bool ready = SUCCEEDED(state_->device->CreateSurfaceFromHwnd(layer.window, &picture)) &&
        SUCCEEDED(state_->device->CreateVisual(&visual)) && SUCCEEDED(visual.As(&layer.visual)) &&
        SUCCEEDED(state_->device->CreateVisual(&layer.frame)) && SUCCEEDED(layer.visual->SetContent(picture.Get())) &&
        SUCCEEDED(layer.visual->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR)) &&
        SUCCEEDED(layer.visual->SetBorderMode(DCOMPOSITION_BORDER_MODE_SOFT)) &&
        SUCCEEDED(layer.frame->AddVisual(layer.visual.Get(), FALSE, nullptr)) &&
        SUCCEEDED(state_->root->AddVisual(layer.frame.Get(), FALSE, nullptr)); // Without another one: above all.
    if (!ready) { State::drop(layer); return -1; }
    state_->layers.push_back(std::move(layer));
    const int index = static_cast<int>(state_->layers.size()) - 1;
    if (!place(index, pose)) { remove(index); return -1; }
    return index;
}

bool MotionStage::clip(int index, const std::optional<RECT>& area) {
    const auto layer = state_ ? state_->find(index) : nullptr;
    if (!layer) return false;
    if (!area) return SUCCEEDED(layer->frame->SetClip(static_cast<IDCompositionClip*>(nullptr)));
    return SUCCEEDED(layer->frame->SetClip(D2D_RECT_F{static_cast<float>(area->left), static_cast<float>(area->top),
        static_cast<float>(area->right), static_cast<float>(area->bottom)}));
}

bool MotionStage::place(int index, const Pose& pose) {
    const auto layer = state_ ? state_->find(index) : nullptr;
    if (!layer) return false;
    const double left = pose.x + layer->width * pose.anchorX * (1 - pose.scaleX);
    const double top = pose.y + layer->height * pose.anchorY * (1 - pose.scaleY);
    D2D_MATRIX_3X2_F matrix{};
    matrix._11 = static_cast<float>(pose.scaleX); matrix._22 = static_cast<float>(pose.scaleY);
    matrix._31 = static_cast<float>(left); matrix._32 = static_cast<float>(top);
    // The visual with an opacity takes 4x4 matrices by that name, which hides the flat one.
    const bool placed = SUCCEEDED(static_cast<IDCompositionVisual*>(layer->visual.Get())->SetTransform(matrix)) &&
        SUCCEEDED(layer->visual->SetOpacity(static_cast<float>(std::clamp(pose.opacity, 0.0, 1.0))));
    if (!placed) state_->failed = true;
    return placed;
}

bool MotionStage::remove(int index) {
    const auto layer = state_ ? state_->find(index) : nullptr;
    if (!layer) return false;
    state_->root->RemoveVisual(layer->frame.Get());
    state_->removed.push_back(std::exchange(layer->window, nullptr));
    State::drop(*layer); // Its number stays taken, so that those of the others hold.
    return true;
}

bool MotionStage::commit() {
    if (!state_) return false;
    // The window goes when its owner is destroyed. What cannot move on must not stay over the final look.
    if (state_->failed || !IsWindow(state_->window) || FAILED(state_->device->Commit())) {
        close();
        return false;
    }
    State::destroy(state_->gone);
    state_->gone.swap(state_->removed);
    if (!std::exchange(state_->shown, true)) ShowWindow(state_->window, SW_SHOWNOACTIVATE);
    return true;
}

struct WindowPicture::State {
    HWND window{}, holder{}; // The holder has the picture and is never seen itself.
    ComPtr<IDCompositionDesktopDevice> device;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual2> visual;
    ~State() {
        visual.Reset(); target.Reset(); device.Reset();
        if (holder && IsWindow(holder)) DestroyWindow(holder);
    }
};

WindowPicture::WindowPicture() = default;
WindowPicture::~WindowPicture() = default;
void WindowPicture::close() { state_.reset(); }

bool WindowPicture::show(HWND window, HDC dc, SIZE size, BYTE opacity) {
    const auto give = [&](HWND holder) {
        POINT origin{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, opacity, AC_SRC_ALPHA};
        return UpdateLayeredWindow(holder, nullptr, nullptr, &size, dc, &origin, 0, &blend, ULW_ALPHA) != FALSE;
    };
    if (state_ && state_->window == window) return give(state_->holder);
    close();
    const auto create = deviceCreator();
    auto state = std::make_unique<State>();
    state->window = window;
    if (!create || !registered(layerClass) || FAILED(create(nullptr, IID_PPV_ARGS(&state->device)))) return false;
    state->holder = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        layerClass, L"", WS_POPUP, 0, 0, size.cx, size.cy, nullptr, nullptr, instance(), nullptr);
    const BOOL cloak = TRUE;
    if (!state->holder || FAILED(DwmSetWindowAttribute(state->holder, DWMWA_CLOAK, &cloak, sizeof(cloak))) ||
        !give(state->holder)) return false;
    ShowWindow(state->holder, SW_SHOWNOACTIVATE);
    ComPtr<IUnknown> picture;
    if (FAILED(state->device->CreateSurfaceFromHwnd(state->holder, &picture)) ||
        FAILED(state->device->CreateVisual(&state->visual)) || FAILED(state->visual->SetContent(picture.Get())) ||
        FAILED(state->device->CreateTargetForHwnd(window, TRUE, &state->target)) ||
        FAILED(state->target->SetRoot(state->visual.Get())) || FAILED(state->device->Commit())) return false;
    state_ = std::move(state);
    return true;
}

bool paintTransparent(DWORD* pixels, int width, int height, const std::function<void(HDC, COLORREF)>& draw) {
    if (!pixels || width <= 0 || height <= 0) return false;
    const size_t count = static_cast<size_t>(width) * height;
    const RECT area{0, 0, width, height};
    DibCanvas black(width, height), white(width, height);
    if (!black || !white) return false;
    for (auto [canvas, under] : {std::pair{&black, RGB(0, 0, 0)}, std::pair{&white, RGB(255, 255, 255)}}) {
        SetDCBrushColor(canvas->dc, under);
        FillRect(canvas->dc, &area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        draw(canvas->dc, under);
    }
    GdiFlush();
    for (size_t i = 0; i < count; ++i) pixels[i] = transparentPixel(black.pixels[i], white.pixels[i]);
    return true;
}
}
