#include "app/accessibility.h"
#include <windows.h>
#include <commctrl.h>
#include <oleacc.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cmath>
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
    static INT_PTR last = 0;
    const auto mark = reinterpret_cast<HANDLE>(++last);
    return SetPropW(window, windowMark, mark) ? mark : nullptr;
}
bool isClass(HWND window, const wchar_t* name) {
    wchar_t type[16]{};
    GetClassNameW(window, type, static_cast<int>(std::size(type)));
    return CompareStringOrdinal(type, -1, name, -1, TRUE) == CSTR_EQUAL;
}
bool isButton(HWND window) { return isClass(window, L"Button"); }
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
    PaintedText(IAccessible* parent, HWND window, HANDLE mark, AccessibleText value)
        : parent_(parent), window_(window), mark_(mark), value_(std::move(value)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (id != __uuidof(IUnknown) && id != __uuidof(IDispatch) && id != __uuidof(IAccessible)) return E_NOINTERFACE;
        *object = static_cast<IAccessible*>(this);
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** parent) override { return parent_.CopyTo(parent); }
    HRESULT STDMETHODCALLTYPE get_accChildCount(long* count) override {
        if (!count) return E_POINTER;
        *count = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT, IDispatch** child) override {
        if (!child) return E_POINTER;
        *child = nullptr;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT child, BSTR* name) override {
        if (!name) return E_POINTER;
        *name = nullptr;
        if (!isSelf(child)) return E_INVALIDARG;
        *name = copy(value_.text);
        return *name ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT, BSTR* value) override { return none(value); }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT, BSTR* value) override { return none(value); }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT, BSTR* value) override { return none(value); }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT, BSTR* value) override { return none(value); }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT, BSTR* value) override { return none(value); }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT, VARIANT* role) override { return number(role, ROLE_SYSTEM_STATICTEXT); }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT, VARIANT* state) override {
        return number(state, STATE_SYSTEM_READONLY | (IsWindowVisible(window_) ? 0 : STATE_SYSTEM_INVISIBLE));
    }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* child) override { return empty(child); }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* child) override { return empty(child); }
    HRESULT STDMETHODCALLTYPE accSelect(long, VARIANT) override { return DISP_E_MEMBERNOTFOUND; }
    HRESULT STDMETHODCALLTYPE accLocation(long* left, long* top, long* wide, long* high, VARIANT) override {
        if (!left || !top || !wide || !high) return E_POINTER;
        *left = *top = *wide = *high = 0;
        if (GetPropW(window_, windowMark) != mark_) return CO_E_OBJNOTCONNECTED;
        auto area = value_.area;
        MapWindowPoints(window_, HWND_DESKTOP, reinterpret_cast<POINT*>(&area), 2);
        *left = area.left; *top = area.top; *wide = width(area); *high = height(area);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accNavigate(long, VARIANT, VARIANT* end) override { return empty(end); }
    HRESULT STDMETHODCALLTYPE accHitTest(long, long, VARIANT* child) override { return number(child, CHILDID_SELF); }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT) override { return DISP_E_MEMBERNOTFOUND; }

private:
    static HRESULT none(BSTR* value) {
        if (!value) return E_POINTER;
        *value = nullptr;
        return S_FALSE;
    }
    static HRESULT empty(VARIANT* value) {
        if (!value) return E_POINTER;
        VariantInit(value);
        return S_FALSE;
    }
    static HRESULT number(VARIANT* value, LONG content) {
        if (!value) return E_POINTER;
        value->vt = VT_I4;
        value->lVal = content;
        return S_OK;
    }
    ComPtr<IAccessible> parent_;
    HWND window_;
    HANDLE mark_;
    AccessibleText value_;
};

// The standard object of a window with the traits and the painted text of ours. The standard one counts the child
// windows but does not hand them out by number, which some clients rely on. Here the visible child windows come
// first and the texts after them, and both are read again each time they are counted.
class AccessibleWindow final : public AccessibleBase, public IOleWindow {
public:
    AccessibleWindow(HWND window, HANDLE mark, ComPtr<IAccessible> standard, AccessibleReaders readers, HWND covered)
        : window_(window), mark_(mark), standard_(std::move(standard)), readers_(std::move(readers)), covered_(covered) {}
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
        *window = gone() ? nullptr : window_;
        return *window ? S_OK : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** parent) override { return standard_->get_accParent(parent); }
    HRESULT STDMETHODCALLTYPE get_accChildCount(long* count) override {
        if (!count) return E_POINTER;
        *count = 0;
        if (gone()) return CO_E_OBJNOTCONNECTED;
        children_.clear();
        for (auto child = ::GetWindow(window_, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT))
            if (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) children_.push_back(child);
        texts_ = readers_.texts ? readers_.texts(window_) : std::vector<AccessibleText>{};
        *count = static_cast<long>(children_.size() + texts_.size());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT child, IDispatch** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (gone()) return CO_E_OBJNOTCONNECTED;
        if (const auto* text = textAt(child)) {
            *object = new (std::nothrow) PaintedText(this, window_, mark_, *text);
            return *object ? S_OK : E_OUTOFMEMORY;
        }
        const auto at = child.vt == VT_I4 ? child.lVal - 1 : -1;
        if (at < 0 || static_cast<size_t>(at) >= children_.size()) return standard_->get_accChild(child, object);
        const auto target = children_[static_cast<size_t>(at)];
        // The handle may be another window's by now.
        if (GetParent(target) != window_) return S_FALSE;
        return AccessibleObjectFromWindow(target, static_cast<DWORD>(OBJID_CLIENT), __uuidof(IDispatch),
            reinterpret_cast<void**>(object));
    }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT child, BSTR* name) override {
        if (!name) return E_POINTER;
        *name = nullptr;
        if (gone()) return CO_E_OBJNOTCONNECTED;
        const auto* text = textAt(child);
        const auto own = isSelf(child) ? traits().name : text ? text->text : std::wstring{};
        if (own.empty()) return standard_->get_accName(child, name);
        *name = copy(own);
        return *name ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT child, BSTR* value) override { return standard_->get_accValue(child, value); }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT child, BSTR* value) override { return standard_->get_accDescription(child, value); }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT child, BSTR* value) override { return standard_->get_accHelp(child, value); }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT child, BSTR* value) override {
        return standard_->get_accKeyboardShortcut(child, value);
    }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT child, BSTR* value) override {
        return standard_->get_accDefaultAction(child, value);
    }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT child, VARIANT* role) override {
        if (!role) return E_POINTER;
        if (gone()) return CO_E_OBJNOTCONNECTED;
        const LONG own = isSelf(child) ? traits().role : textAt(child) ? ROLE_SYSTEM_STATICTEXT : 0;
        if (!own) return standard_->get_accRole(child, role);
        role->vt = VT_I4;
        role->lVal = own;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT child, VARIANT* state) override {
        if (!state) return E_POINTER;
        if (gone()) return CO_E_OBJNOTCONNECTED;
        const auto status = standard_->get_accState(child, state);
        if (SUCCEEDED(status) && isSelf(child) && state->vt == VT_I4)
            state->lVal |= traits().states | (outsideParent(window_) ? STATE_SYSTEM_OFFSCREEN : 0);
        return status;
    }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* child) override { return standard_->get_accFocus(child); }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* child) override { return standard_->get_accSelection(child); }
    HRESULT STDMETHODCALLTYPE accSelect(long flags, VARIANT child) override {
        if (gone()) return CO_E_OBJNOTCONNECTED;
        if (isSelf(child) && (flags & (SELFLAG_TAKESELECTION | SELFLAG_ADDSELECTION))) {
            const auto current = traits();
            if (current.role == ROLE_SYSTEM_RADIOBUTTON || current.role == ROLE_SYSTEM_PAGETAB)
                return current.states & (STATE_SYSTEM_CHECKED | STATE_SYSTEM_SELECTED) ? S_OK : press();
        }
        return standard_->accSelect(flags, child);
    }
    HRESULT STDMETHODCALLTYPE accLocation(long* left, long* top, long* wide, long* high, VARIANT child) override {
        return standard_->accLocation(left, top, wide, high, child);
    }
    HRESULT STDMETHODCALLTYPE accNavigate(long direction, VARIANT start, VARIANT* end) override {
        return standard_->accNavigate(direction, start, end);
    }
    HRESULT STDMETHODCALLTYPE accHitTest(long x, long y, VARIANT* child) override {
        if (!child) return E_POINTER;
        if (covered_) {
            VariantInit(child);
            ComPtr<IAccessible> below;
            if (gone() || FAILED(AccessibleObjectFromWindow(covered_, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&below))))
                return S_FALSE;
            const auto status = below->accHitTest(x, y, child);
            // The other window itself: its number would be taken for ours.
            if (status == S_OK && isSelf(*child)) {
                child->vt = VT_DISPATCH;
                child->pdispVal = below.Detach();
            }
            return status;
        }
        const auto status = standard_->accHitTest(x, y, child);
        if (status != S_OK || !isSelf(*child) || !readers_.texts || gone()) return status;
        POINT point{x, y};
        ScreenToClient(window_, &point);
        for (auto& text : readers_.texts(window_)) {
            if (!PtInRect(&text.area, point)) continue;
            const auto object = new (std::nothrow) PaintedText(this, window_, mark_, std::move(text));
            if (!object) return E_OUTOFMEMORY;
            child->vt = VT_DISPATCH;
            child->pdispVal = object;
            break;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT child) override {
        if (gone()) return CO_E_OBJNOTCONNECTED;
        return isSelf(child) && isButton(window_) ? press() : standard_->accDoDefaultAction(child);
    }

private:
    bool gone() const { return GetPropW(window_, windowMark) != mark_; }
    AccessibleTraits traits() const { return readers_.traits ? readers_.traits(window_) : AccessibleTraits{}; }
    const AccessibleText* textAt(const VARIANT& child) const {
        const auto at = child.vt == VT_I4 ? child.lVal - static_cast<long>(children_.size()) - 1 : -1;
        return at >= 0 && static_cast<size_t>(at) < texts_.size() ? &texts_[static_cast<size_t>(at)] : nullptr;
    }
    // Posted, as a press on the glass is: the command may open a menu or replace the button.
    HRESULT press() const {
        if (!IsWindowEnabled(window_) || !IsWindowVisible(window_)) return E_FAIL;
        return PostMessageW(GetParent(window_), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(window_), BN_CLICKED),
            reinterpret_cast<LPARAM>(window_)) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    }
    HWND window_;
    HANDLE mark_;
    ComPtr<IAccessible> standard_;
    AccessibleReaders readers_;
    HWND covered_;
    std::vector<HWND> children_;
    std::vector<AccessibleText> texts_;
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
        if (!(value >= ask(TBM_GETRANGEMIN) && value <= ask(TBM_GETRANGEMAX))) return E_INVALIDARG;
        SendMessageW(window_, TBM_SETPOS, TRUE, std::lround(value));
        // As after a turn of the wheel. Posted, since the parent may replace the control.
        return PostMessageW(GetParent(window_), WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, ask(TBM_GETPOS)),
            reinterpret_cast<LPARAM>(window_)) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    }
    HRESULT STDMETHODCALLTYPE get_Value(double* value) override { return tell(value, TBM_GETPOS); }
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* value) override { return give(value, IsWindowEnabled(window_) ? FALSE : TRUE); }
    HRESULT STDMETHODCALLTYPE get_Maximum(double* value) override { return tell(value, TBM_GETRANGEMAX); }
    HRESULT STDMETHODCALLTYPE get_Minimum(double* value) override { return tell(value, TBM_GETRANGEMIN); }
    HRESULT STDMETHODCALLTYPE get_LargeChange(double* value) override { return tell(value, TBM_GETPAGESIZE); }
    HRESULT STDMETHODCALLTYPE get_SmallChange(double* value) override { return tell(value, TBM_GETLINESIZE); }

private:
    LRESULT ask(UINT message) const { return SendMessageW(window_, message, 0, 0); }
    HRESULT tell(double* value, UINT message) const {
        return gone() ? UIA_E_ELEMENTNOTAVAILABLE : give(value, static_cast<double>(ask(message)));
    }
};
} // namespace

namespace {
std::optional<LRESULT> answer(HWND window, WPARAM w, LPARAM l, const AccessibleReaders& readers, HWND covered) {
    if (static_cast<LONG>(l) != OBJID_CLIENT) return std::nullopt;
    const auto mark = markWindow(window);
    ComPtr<IAccessible> standard;
    // The generic object knows neither the role nor the action of a control.
    const auto* type = isButton(window) ? L"Button" : isClass(window, L"Static") ? L"Static" : nullptr;
    const auto status = type ? CreateStdAccessibleProxyW(window, type, OBJID_CLIENT, IID_PPV_ARGS(&standard)) :
        CreateStdAccessibleObject(window, OBJID_CLIENT, IID_PPV_ARGS(&standard));
    if (!mark || FAILED(status) || !standard) return std::nullopt;
    ComPtr<IAccessible> object;
    object.Attach(new (std::nothrow) AccessibleWindow(window, mark, std::move(standard), readers, covered));
    if (!object) return std::nullopt;
    return LresultFromObject(__uuidof(IAccessible), w, object.Get());
}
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
    before.dblVal = static_cast<double>(last);
    after.dblVal = static_cast<double>(now);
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

void nameControl(HWND control, const std::wstring& name) {
    ComPtr<IAccPropServices> services;
    if (!control || FAILED(CoCreateInstance(CLSID_AccPropServices, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&services)))) return;
    if (name.empty()) {
        const MSAAPROPID property = PROPID_ACC_NAME;
        services->ClearHwndProps(control, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF, &property, 1);
    } else services->SetHwndPropStr(control, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF, PROPID_ACC_NAME, name.c_str());
}
} // namespace dx
