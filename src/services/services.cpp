#include "services/services_state.h"
#include "core/storage.h"
#include <appmodel.h>
#include <combaseapi.h>

namespace dx {
using namespace winrt;
using namespace winrt::Windows::UI::Notifications::Management;

namespace {
bool packageIdentity() {
    UINT32 size{};
    return GetCurrentPackageFullName(&size, nullptr) == ERROR_INSUFFICIENT_BUFFER;
}
}

Services::State::State(HWND target) : owner(target) { values.identity = packageIdentity(); }
Services::Services(HWND owner) : state_(std::make_shared<State>(owner)) {
    // Notification reads continue on thread pool threads, which need the MTA to exist.
    static CO_MTA_USAGE_COOKIE mta{};
    if(!mta&&FAILED(CoIncrementMTAUsage(&mta)))log(L"MTA could not be kept alive");
}
Services::~Services() {
    service_detail::flushHistory(*state_);
    std::lock_guard guard(state_->lock);
    state_->owner = nullptr;
    try {
        if(state_->manager){state_->manager.CurrentSessionChanged(state_->current);state_->manager.SessionsChanged(state_->sessions);}
        if (state_->listener && state_->notification.value) state_->listener.NotificationChanged(state_->notification);
    } catch (...) {}
    service_detail::unbind(*state_);
}
void Services::start(bool notifications) {
    service_detail::initMedia(state_);
    log(state_->values.identity ? L"Package identity present" : L"No package identity");
    if (!notifications) return;
    try {
        auto listener = UserNotificationListener::Current();
        const auto access = listener.GetAccessStatus();
        {
            std::lock_guard lock(state_->lock);
            state_->listener = listener;
            state_->values.notificationEnabled = true;
            state_->values.access = static_cast<int>(access);
        }
        log(L"Notification access on startup=" + std::to_wstring(static_cast<int>(access)));
        if (access == UserNotificationListenerAccessStatus::Allowed) service_detail::bindNotices(state_);
    } catch (const hresult_error& e) {
        std::lock_guard lock(state_->lock);
        state_->values.notificationEnabled = true;
        state_->values.access = -2;
        state_->changed(2);
        log(L"Notification startup probe " + errorHex(e.code()));
    }
}
ServiceSnapshot Services::snapshot() const { std::lock_guard guard(state_->lock); return state_->values; }
}
