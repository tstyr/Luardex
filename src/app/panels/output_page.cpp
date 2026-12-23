#include "app/app.h"
#include "app/panels/output_rows.h"

namespace dx {
void App::outputWidgets() {
    listWidgets(L"出力デバイス");
    if(!outputs.isOpen())outputs.open(bar,outputsReady,{.apps=false});
}

void App::outputsChanged() {
    if(!outputPage()||!listPane.window)return;
    auto shown=outputRows(*outputs.snapshot());
    showList(std::move(shown.rows),std::move(shown.empty));
}

void App::outputAction(const ListRow& pressed) {
    const auto now=outputs.snapshot();
    // Another program may have muted it at the moment of the press: the button does only what it said.
    if(!stillOffered(outputRows(*now).rows,pressed))return;
    for(const auto& device:now->devices)
        if(device.id==pressed.key)outputs.setMuted(device.id,{},!device.muted);
}
} // namespace dx
