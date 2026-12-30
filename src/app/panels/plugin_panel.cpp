#include "app/app.h"
#include "plugins/plugin_reason.h"

// The dropdown a plugin's button opens: a header the app draws, then the view the plugin describes, or why
// there is none yet. The plugin is only asked to draw while this is open.
namespace dx {
namespace {
constexpr int panelWide=360,headerHigh=40,panelHighest=600,messageHigh=150;
constexpr int bottomRoom=10;  // Keeps the scroll bar off the rounded corner.
constexpr int viewMargin=16; // The margin the view pane keeps around its parts.
ViewNode* editablePart(ViewNode& root,std::wstring_view id) {
    return const_cast<ViewNode*>(viewPart(root,id)); // viewPart() only reads; the tree here is ours.
}
}

void App::openPluginPanel(int slot) {
    const auto& shown=pluginSlots[static_cast<size_t>(slot)];
    if(full||!plugins||shown.item.panel.empty())return;
    if(pluginPanel.open&&requestedPanel==Panel::plugin&&pluginPanel.plugin==shown.plugin&&
        pluginPanel.panel==shown.item.panel){
        setPanel(Panel::closed);
        return;
    }
    tellPluginPanelTyping(); // Another panel takes the place of one that is still open.
    RECT anchor{};
    GetWindowRect(pluginButtons[static_cast<size_t>(slot)].button,&anchor);
    const auto found=std::find_if(pluginSeen.begin(),pluginSeen.end(),
        [&](const PluginStatus& status){return status.id==shown.plugin;});
    pluginPanel={};
    pluginPanel.plugin=shown.plugin;
    pluginPanel.panel=shown.item.panel;
    pluginPanel.name=found!=pluginSeen.end()&&!found->name.empty()?found->name:shown.plugin;
    pluginPanel.anchor=anchor;
    pluginPanel.generation=shown.generation;
    pluginPanel.open=true;
    plugins->openPanel(shown.plugin,shown.item.panel);
    // A plugin panel already on screen is refilled in place; setPanel() alone would leave it as it was.
    const bool refill=panel==Panel::plugin;
    setPanel(Panel::plugin);
    if(refill&&panel==Panel::plugin){
        SetWindowTextW(dropdown,(L"Luardex "+pluginPanel.name).c_str());
        panelWidgets();
        layoutDropdown();
    }
    invalidatePluginButtons();
}

void App::tellPluginPanelTyping() {
    if(const auto typed=leaveViewTyping(pluginPane))
        if(pluginPanel.open&&plugins)plugins->panelInput(pluginPanel.plugin,*typed);
}

// The one place that tells the manager the panel is gone; setPanel() calls it for every way of leaving.
void App::closePluginPanel() {
    if(!pluginPanel.open)return;
    tellPluginPanelTyping();
    pluginPanel.open=false;
    pluginPanel.held.clear();
    if(plugins)plugins->closePanel();
    invalidatePluginButtons();
}

void App::invalidatePluginButtons() {
    for(const auto& control:pluginButtons)if(control.button)InvalidateRect(control.button,nullptr,FALSE);
}

RECT App::pluginPanelAnchor() const {
    for(int slot=0;slot<pluginBarSlots;++slot){
        const auto& shown=pluginSlots[static_cast<size_t>(slot)];
        const auto button=pluginButtons[static_cast<size_t>(slot)].button;
        if(button&&shown.plugin==pluginPanel.plugin&&shown.item.panel==pluginPanel.panel&&IsWindowVisible(button)){
            RECT area{};
            if(GetWindowRect(button,&area))return area;
        }
    }
    return pluginPanel.anchor; // The buttons of a stopped plugin are gone.
}

SIZE App::pluginPanelSize() const {
    int content=messageHigh;
    if(pluginPanel.view){
        const auto layout=layoutPluginView(*pluginPanel.view,p(panelWide)-2*p(viewMargin),viewMetrics());
        // Rounded up: a pane one pixel short would show a scroll bar.
        const int unit=std::max(1,p(96));
        content=((layout.height+2*p(viewMargin))*96+unit-1)/unit+1;
    }
    return {panelWide,std::min(headerHigh+content+bottomRoom,panelHighest)};
}

// The view with the values the user set since the plugin drew it, so that they do not jump back meanwhile.
ViewNode App::pluginPanelRoot() const {
    ViewNode root=*pluginPanel.view;
    for(const auto& [id,held]:pluginPanel.held){
        auto* part=editablePart(root,id);
        if(!part||part->type!=held.type)continue;
        if(held.type==ViewType::toggle)part->on=held.on;
        else if(held.type==ViewType::field)part->typed=held.text;
        else if(held.type==ViewType::slider)part->value=std::clamp(held.number,part->minimum,part->maximum);
        else if(held.type==ViewType::list&&std::any_of(part->entries.begin(),part->entries.end(),
            [&](const ViewEntry& entry){return entry.id==held.item;}))part->selected=held.item;
    }
    return root;
}

void App::pluginPanelWidgets() {
    const SIZE size=pluginPanelSize();
    if(pluginPanel.view){
        const RECT area{0,p(headerHigh),p(size.cx),p(size.cy-bottomRoom)};
        if(!createViewPane(pluginPane,dropdown,area))return;
        panelChildren.push_back(pluginPane.window);
        pluginPane.act=[this](const ViewEvent& event){pluginPanelInput(event);};
        showView(pluginPane,pluginPanelRoot());
    }else if(!pluginPanel.error.empty()){
        panelChildren.push_back(button(dropdown,L"再試行",detail,(panelWide-120)/2,
            headerHigh+messageHigh-52,120,34));
    }
}

void App::layoutPluginPanel(int w,int h) {
    // A scroll bar stays clear of the rounded bottom corner.
    const int inset=pluginPanelSize().cy>=panelHighest?p(8):0;
    if(pluginPane.window)SetWindowPos(pluginPane.window,nullptr,0,p(headerHigh),w-inset,
        std::max(0,h-p(headerHigh+bottomRoom)),SWP_NOZORDER|SWP_NOACTIVATE);
}

void App::pluginPanelInput(const ViewEvent& event) {
    if(!pluginPanel.open||!plugins||!pluginPanel.view)return;
    const auto* part=viewPart(pluginPane.root,event.id);
    if(!part)return;
    const auto type=part->type;
    const auto number=plugins->panelInput(pluginPanel.plugin,event);
    if(!number){
        // An entry that was not taken stays in its field, to be entered again.
        if(const auto* given=viewPart(*pluginPanel.view,event.id);given&&event.committed)
            pluginPane.drafts[event.id]={*event.text,given->typed};
        showView(pluginPane,pluginPanelRoot()); // Not taken: show what the plugin last said again.
        return;
    }
    if(event.text&&!event.committed)return; // The pane keeps what is still being typed.
    if(type!=ViewType::button)pluginPanel.held[event.id]={number,type,event.number.value_or(0),
        event.on.value_or(false),event.item,event.text.value_or(std::wstring{})};
}

// Called whenever the manager's status changed.
void App::updatePluginPanel() {
    if(!pluginPanel.open)return;
    const auto found=std::find_if(pluginSeen.begin(),pluginSeen.end(),
        [&](const PluginStatus& status){return status.id==pluginPanel.plugin;});
    if(found==pluginSeen.end()){setPanel(Panel::closed);return;} // Turned off.
    std::shared_ptr<const ViewNode> view;
    std::wstring error;
    uint64_t answered=0;
    if(found->state==PluginState::failed||found->state==PluginState::recovering||
        (found->state==PluginState::idle&&found->hold!=PluginHold::none))
        error=found->error.empty()?std::wstring(L"停止しました"):found->error;
    else if(found->panel&&found->panel->id==pluginPanel.panel){
        view=found->panel->view;
        answered=found->panel->inputs;
    }
    // Numbers of inputs start over with a new process.
    if(found->generation!=pluginPanel.generation){
        pluginPanel.generation=found->generation;
        pluginPanel.held.clear();
    }
    if(view==pluginPanel.view&&error==pluginPanel.error)return;
    const bool rebuild=!view!=!pluginPanel.view||error.empty()!=pluginPanel.error.empty();
    const SIZE before=pluginPanelSize();
    std::erase_if(pluginPanel.held,[&](const auto& entry){return entry.second.input<=answered;});
    pluginPanel.view=std::move(view);
    pluginPanel.error=std::move(error);
    if(panel!=Panel::plugin)return; // Still on the way in; changePanel() fills it.
    if(rebuild){
        panelWidgets();
        layoutDropdown();
        InvalidateRect(dropdown,nullptr,FALSE);
    }else if(pluginPanel.view){
        // The height follows the view. Laying out the dropdown repaints all of it, so only when it moved.
        if(updateView(pluginPane,pluginPanelRoot())&&pluginPanelSize().cy!=before.cy)layoutDropdown();
    }else InvalidateRect(dropdown,nullptr,FALSE);
}

void App::pluginPanelCommand(int id,int event) {
    if(id!=0||event!=BN_CLICKED||!pluginPanel.open||!plugins||pluginPanel.error.empty())return;
    plugins->restart(pluginPanel.plugin); // The request to open stays, so the panel comes back with it.
    pluginPanel.error.clear();
    panelWidgets();
    layoutDropdown();
    InvalidateRect(dropdown,nullptr,FALSE);
}

void App::drawPluginPanel(HDC dc,RECT area) {
    const auto& c=palette();
    drawPanelTitle(dc,pluginPanel.name,area.right-p(ui::panelInset));
    if(pluginPanel.view)return;
    const auto line=DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS;
    if(pluginPanel.error.empty()){
        ui::label(dc,L"読み込み中…",{p(20),p(headerHigh+30),area.right-p(20),p(headerHigh+64)},font,c.quiet,line);
        return;
    }
    const auto is=[&](PluginState state){
        return std::any_of(pluginSeen.begin(),pluginSeen.end(),[&](const PluginStatus& status){
            return status.id==pluginPanel.plugin&&status.state==state;
        });
    };
    ui::label(dc,is(PluginState::recovering)?L"まもなく再開します":is(PluginState::idle)?L"プラグインは待機しています":
        L"プラグインが停止しました",
        {p(20),p(headerHigh+6),area.right-p(20),p(headerHigh+32)},bold,c.text,line);
    ui::label(dc,describePluginReason(pluginPanel.error),{p(20),p(headerHigh+36),area.right-p(20),p(headerHigh+90)},smallFont,c.quiet,
        DT_WORDBREAK|DT_CENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
}
} // namespace dx
