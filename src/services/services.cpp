#include "services/services_state.h"
#include "core/storage.h"
#include <appmodel.h>
#include <combaseapi.h>

namespace dx {
using namespace winrt;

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
    {
        std::lock_guard guard(state_->lock);
        state_->owner = nullptr;
    }
    stopNotifications();
    state_->writer.finish();
    std::lock_guard guard(state_->lock);
    try {
        if(state_->manager){state_->manager.CurrentSessionChanged(state_->current);state_->manager.SessionsChanged(state_->sessions);}
    } catch (...) {}
    service_detail::unbind(*state_);
}
void Services::start(bool notifications) {
    service_detail::initMedia(state_);
    log(state_->values.identity ? L"Package identity present" : L"No package identity");
    if (notifications) service_detail::connectNotices(state_, false);
}
ServiceSnapshot Services::snapshot() const { std::lock_guard guard(state_->lock); return state_->values; }
}
