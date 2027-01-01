#include "app/accessibility.h"
#include <windows.h>
#include <commctrl.h>
#include <oleacc.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cwchar>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>

namespace dx {
namespace {
using Microsoft::WRL::ComPtr;

// Set on a window once a client has asked about it. A handle can be used again after its window is gone, so an
// object that outlives its window compares the mark rather than the handle.
constexpr wchar_t windowMark[] = L"DesktopExtension.AccessibleMark";
HANDLE markWindow(HWND window) {
    if (const auto known = GetPropW(window, windowMark)) return known;
    static std::atomic<UINT_PTR> last{};
    const auto mark = reinterpret_cast<HANDLE>(++last);
    return SetPropW(window, windowMark, mark) ? mark : nullptr;
}
bool isClass(HWND window, const wchar_t* name) {
    wchar_t type[32]{};
    GetClassNameW(window, type, static_cast<int>(std::size(type)));
    return CompareStringOrdinal(type, -1, name, -1, TRUE) == CSTR_EQUAL;
}
bool isButton(HWND window) { return isClass(window, L"Button"); }

// A press may open a menu or replace the button, so do not do that on a client's call stack.
HRESULT postButtonPress(HWND window) {
    return PostMessageW(GetParent(window), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(window), BN_CLICKED),
        reinterpret_cast<LPARAM>(window)) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}
// Scrolled or clipped away, though Windows still counts it as visible.
bool outsideParent(HWND window) {
    if (!(GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD)) return false;
    RECT own{}, parent{}, shared{};
    const auto holder = GetParent(window);
    if (!holder || !GetWindowRect(window, &own) || !GetClientRect(holder, &parent)) return false;
    MapWindowPoints(holder, HWND_DESKTOP, reinterpret_cast<POINT*>(&parent), 2);
    return !IntersectRect(&shared, &own, &parent);
}
BSTR copy(const std::wstring& value) { return SysAllocStringLen(value.data(), static_cast<UINT>(value.size())); }
bool isSelf(const VARIANT& child) { return child.vt == VT_I4 && child.lVal == CHILDID_SELF; }

// Clients may keep several independent MSAA objects for one HWND (#394). The window only
// observes them. Releasing the client first still frees the readers and the child enumeration.
struct Response {
    bool closed{};
    virtual void drop() = 0;
protected:
    ~Response() = default;
};
struct Responses {
    bool closing{};
    std::vector<std::weak_ptr<Response>> items;
};
LRESULT CALLBACK releaseResponses(HWND window, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR context) {
    auto& responses = *reinterpret_cast<Responses*>(context);
    if (responses.closing && msg == WM_GETOBJECT) return 0;
    if (msg != WM_NCDESTROY || responses.closing) return DefSubclassProc(window, msg, w, l);
    std::unique_ptr<Responses> cleanup(&responses);
    responses.closing = true;
    // Releasing even one standard object can dispatch messages. Invalidate every response first.
    for (const auto& weak : responses.items)
        if (auto item = weak.lock()) item->closed = true;
    for (const auto& weak : responses.items)
        if (auto item = weak.lock()) item->drop();
    RemovePropW(window, windowMark);
    RemoveWindowSubclass(window, releaseResponses, id);
    return DefSubclassProc(window, msg, w, l);
}
bool observe(HWND window, HANDLE mark, const std::shared_ptr<Response>& response) {
    if (!mark || GetPropW(window, windowMark) != mark) return false;
    DWORD_PTR context{};
    if (!GetWindowSubclass(window, releaseResponses, 1, &context)) {
        auto responses = std::make_unique<Responses>();
        context = reinterpret_cast<DWORD_PTR>(responses.get());
        if (!SetWindowSubclass(window, releaseResponses, 1, context)) return false;
        responses.release();
    }
    auto& responses = *reinterpret_cast<Responses*>(context);
    if (responses.closing) return false;
    auto& items = responses.items;
    if (items.size() == items.capacity())
        std::erase_if(items, [](const auto& weak) { return weak.expired(); });
    items.push_back(response);
    return true;
}

// Only this small link lives as long as the COM object. Calls on the window STA take their
// own reference so that reentrant destruction cannot free data still in use on the stack.
template<class T>
class WindowData {
    struct Link final : Response {
        std::shared_ptr<T> value;
        void drop() override { value.reset(); }
    };
    std::shared_ptr<Link> link_;

public:
    WindowData(HWND window, HANDLE mark, T value) {
        link_ = std::make_shared<Link>();
        link_->value = std::make_shared<T>(std::move(value));
        if (!observe(window, mark, link_)) link_.reset();
    }
    std::shared_ptr<T> get() const { return link_ && !link_->closed ? link_->value : nullptr; }
};

// IAccessible without the parts that only containers and late-bound clients use.
class AccessibleBase : public IAccessible {
public:
    virtual ~AccessibleBase() = default;
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto left = --references_;
        if (!left) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* count) override {
        if (!count) return E_POINTER;
        *count = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*, EXCEPINFO*, UINT*) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR*, VARIANT, long*) override { return DISP_E_MEMBERNOTFOUND; }
    HRESULT STDMETHODCALLTYPE put_accName(VARIANT, BSTR) override { return DISP_E_MEMBERNOTFOUND; }
    HRESULT STDMETHODCALLTYPE put_accValue(VARIANT, BSTR) override { return DISP_E_MEMBERNOTFOUND; }

private:
    std::atomic<ULONG> references_{1};
};

class PaintedText final : public AccessibleBase {
public:
    static HRESULT create(IAccessible* parent, HWND window, HANDLE mark, const AccessibleText& value,
        IDispatch** output) try {
        ComPtr<PaintedText> object;
        object.Attach(new PaintedText(parent, window, mark, value));
        if (!object->data_.get()) return CO_E_OBJNOTCONNECTED;
        *output = object.Detach();
        return S_OK;
    } catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
    PaintedText(IAccessible* parent, HWND window, HANDLE mark, AccessibleText value)
        : window_(window), data_(window, mark, {parent, std::move(value)}) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (id != __uuidof(IUnknown) && id != __uuidof(IDispatch) && id != __uuidof(IAccessible)) return E_NOINTERFACE;
        *object = static_cast<IAccessible*>(this);
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** parent) override {
        if (!parent) return E_POINTER;
        *parent = nullptr;
        const auto data = data_.get();
        return data ? data->parent.CopyTo(parent) : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accChildCount(long* count) override {
        if (!count) return E_POINTER;
        *count = 0;
        return data_.get() ? S_OK : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT, IDispatch** child) override {
        if (!child) return E_POINTER;
        *child = nullptr;
        return data_.get() ? S_FALSE : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT child, BSTR* name) override {
        if (!name) return E_POINTER;
        *name = nullptr;
        if (!isSelf(child)) return E_INVALIDARG;
        const auto data = data_.get();
        if (!data) return CO_E_OBJNOTCONNECTED;
        *name = copy(data->value.text);
        return *name ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT, BSTR* value) override { return none(value); }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT, BSTR* value) override { return none(value); }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT, BSTR* value) override { return none(value); }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT, BSTR* value) override { return none(value); }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT, BSTR* value) override { return none(value); }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT, VARIANT* role) override { return number(role, ROLE_SYSTEM_STATICTEXT); }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT, VARIANT* state) override {
        if (!data_.get()) return CO_E_OBJNOTCONNECTED;
        return number(state, STATE_SYSTEM_READONLY | (IsWindowVisible(window_) ? 0 : STATE_SYSTEM_INVISIBLE));
    }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* child) override { return empty(child); }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* child) override { return empty(child); }
    HRESULT STDMETHODCALLTYPE accSelect(long, VARIANT) override { return DISP_E_MEMBERNOTFOUND; }
    HRESULT STDMETHODCALLTYPE accLocation(long* left, long* top, long* wide, long* high, VARIANT) override {
        if (!left || !top || !wide || !high) return E_POINTER;
        *left = *top = *wide = *high = 0;
        const auto data = data_.get();
        if (!data) return CO_E_OBJNOTCONNECTED;
        auto area = data->value.area;
        MapWindowPoints(window_, HWND_DESKTOP, reinterpret_cast<POINT*>(&area), 2);
        *left = area.left; *top = area.top; *wide = width(area); *high = height(area);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accNavigate(long, VARIANT, VARIANT* end) override { return empty(end); }
    HRESULT STDMETHODCALLTYPE accHitTest(long, long, VARIANT* child) override {
        return data_.get() ? number(child, CHILDID_SELF) : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT) override { return DISP_E_MEMBERNOTFOUND; }

private:
    HRESULT none(BSTR* value) const {
        if (!value) return E_POINTER;
        *value = nullptr;
        return data_.get() ? S_FALSE : CO_E_OBJNOTCONNECTED;
    }
    HRESULT empty(VARIANT* value) const {
        if (!value) return E_POINTER;
        VariantInit(value);
        return data_.get() ? S_FALSE : CO_E_OBJNOTCONNECTED;
    }
    HRESULT number(VARIANT* value, LONG content) const {
        if (!value) return E_POINTER;
        if (!data_.get()) return CO_E_OBJNOTCONNECTED;
        value->vt = VT_I4;
        value->lVal = content;
        return S_OK;
    }
    struct Contents {
        ComPtr<IAccessible> parent;
        AccessibleText value;
    };
    HWND window_;
    WindowData<Contents> data_;
};

// The standard object of a window with the traits and the painted text of ours. The standard one counts the child
// windows but does not hand them out by number, which some clients rely on. Here the visible child windows come
// first and the texts after them, and both are read again each time they are counted.
class AccessibleWindow final : public AccessibleBase, public IOleWindow {
public:
    AccessibleWindow(HWND window, HANDLE mark, ComPtr<IAccessible> standard, AccessibleReaders readers, HWND covered)
        : window_(window), mark_(mark), data_(window, mark, {std::move(standard), std::move(readers), covered}) {}
    bool connected() const { return data_.get() != nullptr; }
    ULONG STDMETHODCALLTYPE AddRef() override { return AccessibleBase::AddRef(); }
    ULONG STDMETHODCALLTYPE Release() override { return AccessibleBase::Release(); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (id == __uuidof(IUnknown) || id == __uuidof(IDispatch) || id == __uuidof(IAccessible))
            *object = static_cast<IAccessible*>(this);
        else if (id == __uuidof(IOleWindow)) *object = static_cast<IOleWindow*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetWindow(HWND* window) override {
        if (!window) return E_POINTER;
        *window = connected() ? window_ : nullptr;
        return *window ? S_OK : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** parent) override {
        if (!parent) return E_POINTER;
        *parent = nullptr;
        const auto data = data_.get();
        return data ? data->standard->get_accParent(parent) : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accChildCount(long* count) override {
        if (!count) return E_POINTER;
        *count = 0;
        const auto data = data_.get();
        if (!data) return CO_E_OBJNOTCONNECTED;
        data->children.clear();
        for (auto child = ::GetWindow(window_, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT))
            if (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) data->children.push_back(child);
        data->texts = data->readers.texts ? data->readers.texts(window_) : std::vector<AccessibleText>{};
        if (!connected()) return CO_E_OBJNOTCONNECTED;
        *count = static_cast<long>(data->children.size() + data->texts.size());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT child, IDispatch** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        const auto data = data_.get();
        if (!data) return CO_E_OBJNOTCONNECTED;
        if (const auto* text = data->textAt(child)) return PaintedText::create(this, window_, mark_, *text, object);
        const auto at = child.vt == VT_I4 && child.lVal > 0 ? child.lVal - 1 : -1;
        if (at < 0 || static_cast<size_t>(at) >= data->children.size()) return data->standard->get_accChild(child, object);
        const auto target = data->children[static_cast<size_t>(at)];
        // The handle may be another window's by now.
        if (GetParent(target) != window_) return S_FALSE;
        return AccessibleObjectFromWindow(target, static_cast<DWORD>(OBJID_CLIENT), __uuidof(IDispatch),
            reinterpret_cast<void**>(object));
    }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT child, BSTR* name) override {
        if (!name) return E_POINTER;
        *name = nullptr;
        const auto data = data_.get();
        if (!data) return CO_E_OBJNOTCONNECTED;
        const auto* text = data->textAt(child);
        const auto own = isSelf(child) ? data->traits(window_).name : text ? text->text : std::wstring{};
        if (!connected()) return CO_E_OBJNOTCONNECTED;
        if (own.empty()) return data->standard->get_accName(child, name);
        *name = copy(own);
        return *name ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT child, BSTR* value) override {
        if (!value) return E_POINTER;
        *value = nullptr;
        const auto data = data_.get();
        if (!data) return CO_E_OBJNOTCONNECTED;
        const auto own = isSelf(child) ? data->traits(window_).value : std::wstring{};
        if (!connected()) return CO_E_OBJNOTCONNECTED;
        if (own.empty()) return data->standard->get_accValue(child, value);
        *value = copy(own);
        return *value ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT child, BSTR* value) override {
        if (!value) return E_POINTER;
        *value = nullptr;
        const auto data = data_.get();
        return data ? data->standard->get_accDescription(child, value) : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT child, BSTR* value) override {
        if (!value) return E_POINTER;
        *value = nullptr;
        const auto data = data_.get();
        return data ? data->standard->get_accHelp(child, value) : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT child, BSTR* value) override {
        if (!value) return E_POINTER;
        *value = nullptr;
        const auto data = data_.get();
        return data ? data->standard->get_accKeyboardShortcut(child, value) : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT child, BSTR* value) override {
        if (!value) return E_POINTER;
        *value = nullptr;
        const auto data = data_.get();
        return data ? data->standard->get_accDefaultAction(child, value) : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT child, VARIANT* role) override {
        if (!role) return E_POINTER;
        const auto data = data_.get();
        if (!data) return CO_E_OBJNOTCONNECTED;
        const LONG own = isSelf(child) ? data->traits(window_).role : data->textAt(child) ? ROLE_SYSTEM_STATICTEXT : 0;
        if (!connected()) return CO_E_OBJNOTCONNECTED;
        if (!own) return data->standard->get_accRole(child, role);
        role->vt = VT_I4;
        role->lVal = own;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT child, VARIANT* state) override {
        if (!state) return E_POINTER;
        const auto data = data_.get();
        if (!data) return CO_E_OBJNOTCONNECTED;
        const auto status = data->standard->get_accState(child, state);
        if (!connected()) return CO_E_OBJNOTCONNECTED;
        if (SUCCEEDED(status) && isSelf(child) && state->vt == VT_I4)
            state->lVal |= data->traits(window_).states | (outsideParent(window_) ? STATE_SYSTEM_OFFSCREEN : 0);
        return status;
    }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* child) override {
        const auto data = data_.get();
        return data ? data->standard->get_accFocus(child) : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* child) override {
        const auto data = data_.get();
        return data ? data->standard->get_accSelection(child) : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE accSelect(long flags, VARIANT child) override {
        const auto data = data_.get();
        if (!data) return CO_E_OBJNOTCONNECTED;
        if (isSelf(child) && (flags & (SELFLAG_TAKESELECTION | SELFLAG_ADDSELECTION))) {
            const auto current = data->traits(window_);
            if (current.role == ROLE_SYSTEM_RADIOBUTTON || current.role == ROLE_SYSTEM_PAGETAB)
                return current.states & (STATE_SYSTEM_CHECKED | STATE_SYSTEM_SELECTED) ? S_OK : press();
        }
        return data->standard->accSelect(flags, child);
    }
    HRESULT STDMETHODCALLTYPE accLocation(long* left, long* top, long* wide, long* high, VARIANT child) override {
        const auto data = data_.get();
        return data ? data->standard->accLocation(left, top, wide, high, child) : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE accNavigate(long direction, VARIANT start, VARIANT* end) override {
        const auto data = data_.get();
        return data ? data->standard->accNavigate(direction, start, end) : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE accHitTest(long x, long y, VARIANT* child) override {
        if (!child) return E_POINTER;
        VariantInit(child);
        const auto data = data_.get();
        if (!data) return CO_E_OBJNOTCONNECTED;
        if (data->covered) {
            ComPtr<IAccessible> below;
            if (FAILED(AccessibleObjectFromWindow(data->covered, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&below))))
                return S_FALSE;
            const auto status = below->accHitTest(x, y, child);
            // The other window itself: its number would be taken for ours.
            if (status == S_OK && isSelf(*child)) {
                child->vt = VT_DISPATCH;
                child->pdispVal = below.Detach();
            }
            return status;
        }
        const auto status = data->standard->accHitTest(x, y, child);
        if (status != S_OK || !isSelf(*child) || !data->readers.texts || !connected()) return status;
        POINT point{x, y};
        ScreenToClient(window_, &point);
        for (auto& text : data->readers.texts(window_)) {
            if (!PtInRect(&text.area, point)) continue;
            IDispatch* object{};
            const auto result = PaintedText::create(this, window_, mark_, text, &object);
            if (FAILED(result)) return result;
            child->vt = VT_DISPATCH;
            child->pdispVal = object;
            break;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT child) override {
        const auto data = data_.get();
        if (!data) return CO_E_OBJNOTCONNECTED;
        return isSelf(child) && isButton(window_) ? press() : data->standard->accDoDefaultAction(child);
    }

private:
    struct Contents {
        ComPtr<IAccessible> standard;
        AccessibleReaders readers;
        HWND covered;
        std::vector<HWND> children;
        std::vector<AccessibleText> texts;

        const AccessibleText* textAt(const VARIANT& child) const {
            if (child.vt != VT_I4 || child.lVal <= 0 || static_cast<size_t>(child.lVal) <= children.size()) return nullptr;
            const auto at = static_cast<size_t>(child.lVal - 1) - children.size();
            return at < texts.size() ? &texts[at] : nullptr;
        }
        AccessibleTraits traits(HWND window) const {
            return readers.traits ? readers.traits(window) : AccessibleTraits{};
        }
    };
    HRESULT press() const {
        if (!connected()) return CO_E_OBJNOTCONNECTED;
        if (!IsWindowEnabled(window_) || !IsWindowVisible(window_)) return E_FAIL;
        return postButtonPress(window_);
    }
    HWND window_;
    HANDLE mark_;
    WindowData<Contents> data_;
};

// What Windows says of a window, with one pattern of ours instead of what it has for the class.
template<class Pattern, PATTERNID patternId, CONTROLTYPEID controlType>
class PatternWindow : public IRawElementProviderSimple, public Pattern {
public:
    PatternWindow(HWND window, HANDLE mark) : window_(window), mark_(mark) {}
    virtual ~PatternWindow() = default;
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto left = --references_;
        if (!left) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (id == __uuidof(IUnknown) || id == __uuidof(IRawElementProviderSimple))
            *object = static_cast<IRawElementProviderSimple*>(this);
        else if (id == __uuidof(Pattern)) *object = static_cast<Pattern*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* options) override {
        if (!options) return E_POINTER;
        *options = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID id, IUnknown** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (id == patternId) {
            *object = static_cast<Pattern*>(this);
            AddRef();
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* value) override {
        if (!value) return E_POINTER;
        VariantInit(value);
        if (id == UIA_ControlTypePropertyId) {
            value->vt = VT_I4;
            value->lVal = controlType;
        } else if (!gone()) {
            const auto flag = [&](bool on) {
                value->vt = VT_BOOL;
                value->boolVal = on ? VARIANT_TRUE : VARIANT_FALSE;
            };
            const bool stop = IsWindowEnabled(window_) && (GetWindowLongPtrW(window_, GWL_STYLE) & WS_TABSTOP);
            if (id == UIA_IsOffscreenPropertyId && outsideParent(window_)) flag(true);
            if (id == UIA_IsKeyboardFocusablePropertyId) flag(stop);
            if (id == UIA_HasKeyboardFocusPropertyId) flag(GetFocus() == window_);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** provider) override {
        return gone() ? UIA_E_ELEMENTNOTAVAILABLE : UiaHostProviderFromHwnd(window_, provider);
    }

protected:
    bool gone() const { return GetPropW(window_, windowMark) != mark_; }
    template<class T> static HRESULT give(T* target, T value) {
        if (!target) return E_POINTER;
        *target = value;
        return S_OK;
    }
    HWND window_;

private:
    std::atomic<ULONG> references_{1};
    HANDLE mark_;
};

class ScrollWindow final : public PatternWindow<IScrollProvider, UIA_ScrollPatternId, UIA_PaneControlTypeId> {
public:
    ScrollWindow(HWND window, HANDLE mark, AccessibleScroller scroller)
        : PatternWindow(window, mark), scroller_(std::move(scroller)) {}
    HRESULT STDMETHODCALLTYPE Scroll(ScrollAmount horizontal, ScrollAmount vertical) override {
        if (gone()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (horizontal != ScrollAmount_NoAmount) return UIA_E_INVALIDOPERATION;
        const auto now = scroller_.read(window_);
        int by{};
        switch (vertical) {
        case ScrollAmount_LargeDecrement: by = -now.view; break;
        case ScrollAmount_SmallDecrement: by = -now.line; break;
        case ScrollAmount_LargeIncrement: by = now.view; break;
        case ScrollAmount_SmallIncrement: by = now.line; break;
        default: return S_OK;
        }
        return move(now, now.position + by);
    }
    HRESULT STDMETHODCALLTYPE SetScrollPercent(double horizontal, double vertical) override {
        if (gone()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (horizontal != UIA_ScrollPatternNoScroll) return UIA_E_INVALIDOPERATION;
        if (vertical == UIA_ScrollPatternNoScroll) return S_OK;
        if (!(vertical >= 0 && vertical <= 100)) return E_INVALIDARG;
        const auto now = scroller_.read(window_);
        return move(now, static_cast<int>(vertical * now.maximum() / 100 + .5));
    }
    HRESULT STDMETHODCALLTYPE get_HorizontalScrollPercent(double* value) override { return give(value, UIA_ScrollPatternNoScroll); }
    HRESULT STDMETHODCALLTYPE get_VerticalScrollPercent(double* value) override {
        if (gone()) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto now = scroller_.read(window_);
        return give(value, now.maximum() ? 100. * now.position / now.maximum() : UIA_ScrollPatternNoScroll);
    }
    HRESULT STDMETHODCALLTYPE get_HorizontalViewSize(double* value) override { return give(value, 100.); }
    HRESULT STDMETHODCALLTYPE get_VerticalViewSize(double* value) override {
        if (gone()) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto now = scroller_.read(window_);
        return give(value, now.maximum() ? 100. * now.view / now.extent : 100.);
    }
    HRESULT STDMETHODCALLTYPE get_HorizontallyScrollable(BOOL* value) override { return give(value, FALSE); }
    HRESULT STDMETHODCALLTYPE get_VerticallyScrollable(BOOL* value) override {
        if (gone()) return UIA_E_ELEMENTNOTAVAILABLE;
        return give(value, scroller_.read(window_).maximum() > 0 ? TRUE : FALSE);
    }

private:
    HRESULT move(const AccessibleScroll& now, int position) const {
        if (!now.maximum()) return UIA_E_INVALIDOPERATION;
        scroller_.move(window_, std::clamp(position, 0, now.maximum()));
        return S_OK;
    }
    AccessibleScroller scroller_;
};

class ButtonWindow final : public PatternWindow<IInvokeProvider, UIA_InvokePatternId, UIA_ButtonControlTypeId> {
public:
    using PatternWindow::PatternWindow;
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* value) override {
        if (id != UIA_NamePropertyId) return PatternWindow::GetPropertyValue(id, value);
        if (!value) return E_POINTER;
        VariantInit(value);
        if (gone()) return UIA_E_ELEMENTNOTAVAILABLE;
        value->vt = VT_BSTR;
        value->bstrVal = copy(windowText(window_));
        return value->bstrVal ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE Invoke() override {
        if (gone() || !IsWindowVisible(window_)) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!IsWindowEnabled(window_)) return UIA_E_ELEMENTNOTENABLED;
        return postButtonPress(window_);
    }
};

class EditWindow final : public PatternWindow<IValueProvider, UIA_ValuePatternId, UIA_EditControlTypeId> {
public:
    EditWindow(HWND window, HANDLE mark, std::function<std::wstring(HWND)> name)
        : PatternWindow(window, mark), name_(window, mark, std::move(name)) {}
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* value) override {
        if (id != UIA_NamePropertyId) return PatternWindow::GetPropertyValue(id, value);
        if (!value) return E_POINTER;
        VariantInit(value);
        if (const auto name = name_.get()) {
            value->vt = VT_BSTR;
            value->bstrVal = copy((*name)(window_));
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR value) override {
        if (gone()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!IsWindowEnabled(window_)) return UIA_E_ELEMENTNOTENABLED;
        if (GetWindowLongPtrW(window_, GWL_STYLE) & ES_READONLY) return UIA_E_INVALIDOPERATION;
        if (!value) return E_INVALIDARG;
        const auto limit = static_cast<size_t>(SendMessageW(window_, EM_GETLIMITTEXT, 0, 0));
        const size_t bound = limit < (std::numeric_limits<size_t>::max)() ? limit + 1 : limit;
        if (::wcsnlen(value, bound) > limit) return E_INVALIDARG;
        return SetWindowTextW(window_, value) ? S_OK : UIA_E_INVALIDOPERATION;
    }
    HRESULT STDMETHODCALLTYPE get_Value(BSTR* value) override {
        if (!value) return E_POINTER;
        *value = nullptr;
        if (gone()) return UIA_E_ELEMENTNOTAVAILABLE;
        std::wstring text(static_cast<size_t>(GetWindowTextLengthW(window_)) + 1, L'\0');
        text.resize(static_cast<size_t>(GetWindowTextW(window_, text.data(), static_cast<int>(text.size()))));
        *value = copy(text);
        return *value ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* value) override {
        if (gone()) return UIA_E_ELEMENTNOTAVAILABLE;
        return give(value, !IsWindowEnabled(window_) || (GetWindowLongPtrW(window_, GWL_STYLE) & ES_READONLY) ? TRUE : FALSE);
    }

private:
    WindowData<std::function<std::wstring(HWND)>> name_;
};

constexpr UINT_PTR rangeId = 0x55494133;
LRESULT CALLBACK keepRange(HWND window, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR range) {
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(window, keepRange, id);
        delete reinterpret_cast<SliderRange*>(range);
    }
    return DefSubclassProc(window, msg, w, l);
}
// Without a range of its own, a position stands for itself.
SliderRange rangeOf(HWND slider) {
    DWORD_PTR known{};
    if (GetWindowSubclass(slider, keepRange, rangeId, &known) && known) return *reinterpret_cast<SliderRange*>(known);
    return {static_cast<double>(SendMessageW(slider, TBM_GETRANGEMIN, 0, 0)),
        static_cast<double>(SendMessageW(slider, TBM_GETRANGEMAX, 0, 0)), 1};
}
double sliderValue(HWND slider, LRESULT position) {
    const auto range = rangeOf(slider);
    if (position >= SendMessageW(slider, TBM_GETRANGEMAX, 0, 0)) return range.maximum;
    const auto steps = position - SendMessageW(slider, TBM_GETRANGEMIN, 0, 0);
    const double value = range.minimum + static_cast<double>(steps) * range.step;
    return std::abs(value) < range.step * 1e-9 ? 0 : value; // Binary fractions leave a trace where zero is meant.
}

// A trackbar set from outside does not tell its parent, so the value would show without taking effect.
class SliderWindow final : public PatternWindow<IRangeValueProvider, UIA_RangeValuePatternId, UIA_SliderControlTypeId> {
public:
    using PatternWindow::PatternWindow;
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* value) override {
        if (id != UIA_NamePropertyId) return PatternWindow::GetPropertyValue(id, value);
        if (!value) return E_POINTER;
        VariantInit(value);
        // The name from nameControl is kept with the MSAA object.
        ComPtr<IAccessible> object;
        VARIANT self{};
        self.vt = VT_I4;
        BSTR name{};
        if (gone() || FAILED(AccessibleObjectFromWindow(window_, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&object))) ||
            object->get_accName(self, &name) != S_OK) return S_OK;
        value->vt = VT_BSTR;
        value->bstrVal = name;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(double value) override {
        if (gone()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!IsWindowEnabled(window_)) return UIA_E_ELEMENTNOTENABLED;
        const auto range = rangeOf(window_);
        if (!(value >= range.minimum && value <= range.maximum)) return E_INVALIDARG;
        const auto first = ask(TBM_GETRANGEMIN), last = ask(TBM_GETRANGEMAX);
        SendMessageW(window_, TBM_SETPOS, TRUE, value >= range.maximum ? last :
            std::min<LRESULT>(last, first + std::lround((value - range.minimum) / range.step)));
        // As after a turn of the wheel. Posted, since the parent may replace the control.
        return PostMessageW(GetParent(window_), WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, ask(TBM_GETPOS)),
            reinterpret_cast<LPARAM>(window_)) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    }
    HRESULT STDMETHODCALLTYPE get_Value(double* value) override {
        return gone() ? UIA_E_ELEMENTNOTAVAILABLE : give(value, sliderValue(window_, ask(TBM_GETPOS)));
    }
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* value) override { return give(value, IsWindowEnabled(window_) ? FALSE : TRUE); }
    HRESULT STDMETHODCALLTYPE get_Maximum(double* value) override {
        return gone() ? UIA_E_ELEMENTNOTAVAILABLE : give(value, rangeOf(window_).maximum);
    }
    HRESULT STDMETHODCALLTYPE get_Minimum(double* value) override {
        return gone() ? UIA_E_ELEMENTNOTAVAILABLE : give(value, rangeOf(window_).minimum);
    }
    HRESULT STDMETHODCALLTYPE get_LargeChange(double* value) override { return tell(value, TBM_GETPAGESIZE); }
    HRESULT STDMETHODCALLTYPE get_SmallChange(double* value) override { return tell(value, TBM_GETLINESIZE); }

private:
    LRESULT ask(UINT message) const { return SendMessageW(window_, message, 0, 0); }
    HRESULT tell(double* value, UINT message) const { // A number of steps.
        return gone() ? UIA_E_ELEMENTNOTAVAILABLE : give(value, static_cast<double>(ask(message)) * rangeOf(window_).step);
    }
};
} // namespace

namespace {
std::optional<LRESULT> answer(HWND window, WPARAM w, LPARAM l, const AccessibleReaders& readers, HWND covered) try {
    if (static_cast<LONG>(l) != OBJID_CLIENT) return std::nullopt;
    const auto mark = markWindow(window);
    ComPtr<IAccessible> standard;
    // The generic object knows neither the role nor the action of a control.
    const auto* type = isButton(window) ? L"Button" : isClass(window, L"Static") ? L"Static" :
        isClass(window, TRACKBAR_CLASSW) ? TRACKBAR_CLASSW : nullptr;
    const auto status = type ? CreateStdAccessibleProxyW(window, type, OBJID_CLIENT, IID_PPV_ARGS(&standard)) :
        CreateStdAccessibleObject(window, OBJID_CLIENT, IID_PPV_ARGS(&standard));
    if (!mark || FAILED(status) || !standard) return std::nullopt;
    ComPtr<AccessibleWindow> object;
    object.Attach(new (std::nothrow) AccessibleWindow(window, mark, std::move(standard), readers, covered));
    if (!object || !object->connected()) return std::nullopt;
    return LresultFromObject(__uuidof(IAccessible), w, static_cast<IAccessible*>(object.Get()));
} catch (const std::bad_alloc&) { return std::nullopt; }
// Put on a window once it has handed out a provider: UI Automation keeps what it knows of the window until it is
// told that the window is gone. A slider also reports its value, as Windows does for a trackbar it answers for itself.
constexpr UINT_PTR watchId = 0x55494131, sliderWatchId = 0x55494132;
LRESULT CALLBACK watch(HWND window, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) {
        UiaReturnRawElementProvider(window, 0, 0, nullptr);
        RemovePropW(window, windowMark);
        RemoveWindowSubclass(window, watch, id);
        return DefSubclassProc(window, msg, w, l);
    }
    const auto result = DefSubclassProc(window, msg, w, l);
    if (id != sliderWatchId || !(msg == TBM_SETPOS || msg == TBM_SETRANGE || msg == WM_KEYDOWN ||
        (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST))) return result;
    const auto mark = GetPropW(window, windowMark); // None once the message has cost the window its life.
    DWORD_PTR last{};
    if (!mark || !GetWindowSubclass(window, watch, id, &last)) return result;
    const auto now = static_cast<DWORD_PTR>(SendMessageW(window, TBM_GETPOS, 0, 0));
    if (now == last) return result;
    SetWindowSubclass(window, watch, id, now);
    if (!UiaClientsAreListening()) return result;
    ComPtr<IRawElementProviderSimple> provider;
    provider.Attach(new (std::nothrow) SliderWindow(window, mark));
    VARIANT before{}, after{};
    before.vt = after.vt = VT_R8;
    before.dblVal = sliderValue(window, static_cast<LRESULT>(last));
    after.dblVal = sliderValue(window, static_cast<LRESULT>(now));
    if (provider) UiaRaiseAutomationPropertyChangedEvent(provider.Get(), UIA_RangeValueValuePropertyId, before, after);
    return result;
}

template<class Provider, class... Extra>
std::optional<LRESULT> answerPattern(HWND window, WPARAM w, LPARAM l, const Extra&... extra) {
    if (static_cast<LONG>(l) != UiaRootObjectId) return std::nullopt;
    const auto mark = markWindow(window);
    if (!mark) return std::nullopt;
    ComPtr<IRawElementProviderSimple> provider;
    provider.Attach(new (std::nothrow) Provider(window, mark, extra...));
    if (!provider) return std::nullopt;
    constexpr bool slider = std::is_same_v<Provider, SliderWindow>;
    constexpr auto id = slider ? sliderWatchId : watchId;
    DWORD_PTR known{};
    if (!GetWindowSubclass(window, watch, id, &known))
        SetWindowSubclass(window, watch, id, slider ? static_cast<DWORD_PTR>(SendMessageW(window, TBM_GETPOS, 0, 0)) : 0);
    return UiaReturnRawElementProvider(window, w, l, provider.Get());
}
} // namespace

std::optional<LRESULT> answerAccessible(HWND window, WPARAM w, LPARAM l, const AccessibleReaders& readers) {
    return answer(window, w, l, readers, nullptr);
}

std::optional<LRESULT> answerCover(HWND window, HWND covered, WPARAM w, LPARAM l) {
    return answer(window, w, l, {}, covered);
}

std::optional<LRESULT> answerScroll(HWND window, WPARAM w, LPARAM l, const AccessibleScroller& scroller) {
    return answerPattern<ScrollWindow>(window, w, l, scroller);
}

std::optional<LRESULT> answerSlider(HWND window, WPARAM w, LPARAM l) {
    return answerPattern<SliderWindow>(window, w, l);
}

void rangeSlider(HWND slider, const SliderRange& range) {
    if (!slider || !(range.step > 0)) return;
    DWORD_PTR known{};
    if (GetWindowSubclass(slider, keepRange, rangeId, &known) && known) {
        *reinterpret_cast<SliderRange*>(known) = range;
        return;
    }
    auto* kept = new (std::nothrow) SliderRange(range);
    if (kept && !SetWindowSubclass(slider, keepRange, rangeId, reinterpret_cast<DWORD_PTR>(kept))) delete kept;
}

std::optional<LRESULT> answerButton(HWND window, WPARAM w, LPARAM l) {
    return answerPattern<ButtonWindow>(window, w, l);
}

std::optional<LRESULT> answerEdit(HWND window, WPARAM w, LPARAM l,
    const std::function<std::wstring(HWND)>& name) {
    return answerPattern<EditWindow>(window, w, l, name);
}

void nameControl(HWND control, const std::wstring& name) {
    ComPtr<IAccPropServices> services;
    if (!control || FAILED(CoCreateInstance(CLSID_AccPropServices, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&services)))) return;
    if (name.empty()) {
        const MSAAPROPID property = PROPID_ACC_NAME;
        services->ClearHwndProps(control, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF, &property, 1);
    } else services->SetHwndPropStr(control, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF, PROPID_ACC_NAME, name.c_str());
}
} // namespace dx
