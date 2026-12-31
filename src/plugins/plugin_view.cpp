#include "plugins/plugin_view.h"
#include <set>

namespace dx {
using namespace winrt::Windows::Data::Json;
namespace wire=luardex::wire;

bool viewContainer(ViewType type) {
    return type==ViewType::column||type==ViewType::row||type==ViewType::group||type==ViewType::card;
}
bool viewInteractive(ViewType type) {
    return type==ViewType::button||type==ViewType::toggle||type==ViewType::slider||type==ViewType::list||
        type==ViewType::field;
}

namespace {
struct Refused { std::wstring reason; };
[[noreturn]] void refuse(std::wstring reason) { throw Refused{std::move(reason)}; }

// A text key. Empty when absent and not required; wrong type, length or control characters refuse the view, and
// so does an empty text unless blank allows it.
std::wstring textField(const JsonObject& object,const wchar_t* key,size_t limit,bool required,bool blank=false) {
    if(!object.HasKey(key)){
        if(required)refuse(std::wstring(L"a part is missing ")+key);
        return {};
    }
    const auto value=object.GetNamedValue(key);
    if(value.ValueType()!=JsonValueType::String)refuse(std::wstring(L"not text: ")+key);
    std::wstring result{value.GetString()};
    if(!(blank?wire::plainText(result,limit):wire::itemText(result,limit)))refuse(std::wstring(L"invalid text: ")+key);
    return result;
}
std::wstring idField(const JsonObject& object,const wchar_t* key) {
    auto id=textField(object,key,wire::buttonUnits,true);
    if(!wire::buttonId(id))refuse(std::wstring(L"invalid id: ")+key);
    return id;
}
double numberField(const JsonObject& object,const wchar_t* key,std::optional<double> fallback={}) {
    if(!object.HasKey(key)){
        if(!fallback)refuse(std::wstring(L"a part is missing ")+key);
        return *fallback;
    }
    const auto value=object.GetNamedValue(key);
    if(value.ValueType()!=JsonValueType::Number)refuse(std::wstring(L"not a number: ")+key);
    const double result=value.GetNumber();
    if(!std::isfinite(result)||std::abs(result)>wire::viewMagnitude)refuse(std::wstring(L"number out of range: ")+key);
    return result;
}
// A whole number of a size, a count or a height.
int wholeField(const JsonObject& object,const wchar_t* key,int low,int high,std::optional<int> fallback={}) {
    if(fallback&&!object.HasKey(key))return *fallback;
    const double result=numberField(object,key);
    if(!wire::integral(result,low,high))refuse(std::wstring(L"number out of range: ")+key);
    return static_cast<int>(result);
}
bool flagField(const JsonObject& object,const wchar_t* key,std::optional<bool> fallback={}) {
    if(!object.HasKey(key)){
        if(!fallback)refuse(std::wstring(L"a part is missing ")+key);
        return *fallback;
    }
    const auto value=object.GetNamedValue(key);
    if(value.ValueType()!=JsonValueType::Boolean)refuse(std::wstring(L"not true or false: ")+key);
    return value.GetBoolean();
}
wchar_t glyphField(const JsonObject& object,bool required) {
    const auto glyph=textField(object,L"glyph",1,required);
    if(glyph.empty())return 0;
    if(glyph[0]<0xE000||glyph[0]>0xF8FF)refuse(L"invalid icon glyph");
    return glyph[0];
}
ViewTone toneField(const JsonObject& object) {
    const auto tone=textField(object,L"tone",wire::unitUnits,false);
    if(tone==L"accent")return ViewTone::accent;
    if(tone==L"warning")return ViewTone::warning;
    if(tone==L"danger")return ViewTone::danger;
    if(!tone.empty()&&tone!=L"neutral")refuse(L"invalid tone");
    return ViewTone::neutral;
}
JsonArray arrayField(const JsonObject& object,const wchar_t* key) {
    if(!object.HasKey(key)||object.GetNamedValue(key).ValueType()!=JsonValueType::Array)
        refuse(std::wstring(L"not a list: ")+key);
    return object.GetNamedArray(key);
}
JsonObject objectValue(const IJsonValue& value) {
    if(value.ValueType()!=JsonValueType::Object)refuse(L"a part is not an object");
    return value.GetObject();
}

struct Reader {
    std::set<std::wstring> ids;
    size_t nodes{},entries{},cells{},images{};

    ViewNode node(const JsonObject& object,int depth) {
        if(depth>wire::viewDepth)refuse(L"the view is nested too deeply");
        if(++nodes>wire::viewNodes)refuse(L"the view has too many parts");
        static constexpr std::pair<std::wstring_view,ViewType> types[]{
            {L"column",ViewType::column},{L"row",ViewType::row},{L"group",ViewType::group},{L"card",ViewType::card},
            {L"text",ViewType::text},{L"label",ViewType::label},{L"number",ViewType::number},{L"icon",ViewType::icon},
            {L"badge",ViewType::badge},{L"separator",ViewType::separator},{L"spacer",ViewType::spacer},
            {L"progress",ViewType::progress},{L"button",ViewType::button},{L"toggle",ViewType::toggle},
            {L"slider",ViewType::slider},{L"list",ViewType::list},{L"image",ViewType::image},
            {L"field",ViewType::field},{L"grid",ViewType::grid},{L"chart",ViewType::chart}};
        const auto name=textField(object,L"type",wire::labelUnits,true);
        const auto found=std::find_if(std::begin(types),std::end(types),[&](const auto& t){return t.first==name;});
        if(found==std::end(types))refuse(L"unknown view type: "+name);
        ViewNode result;
        result.type=found->second;
        if(viewInteractive(result.type)){
            result.id=idField(object,L"id");
            if(!ids.insert(result.id).second)refuse(L"two parts have the id "+result.id);
            result.disabled=flagField(object,L"disabled",false);
        }
        switch(result.type){
        case ViewType::column: case ViewType::row: case ViewType::card: case ViewType::group:
            if(result.type==ViewType::group)result.text=textField(object,L"title",wire::labelUnits,false);
            for(const auto& child:arrayField(object,L"children"))
                result.children.push_back(node(objectValue(child),depth+1));
            break;
        case ViewType::text: {
            result.text=textField(object,L"text",wire::textUnits,true);
            const auto style=textField(object,L"style",wire::unitUnits,false);
            if(style==L"strong")result.style=ViewStyle::strong;
            else if(style==L"title")result.style=ViewStyle::title;
            else if(!style.empty()&&style!=L"body")refuse(L"invalid style");
            break;
        }
        case ViewType::label:
            result.text=textField(object,L"text",wire::textUnits,true);
            break;
        case ViewType::number:
            result.value=numberField(object,L"value");
            result.text=textField(object,L"unit",wire::unitUnits,false);
            break;
        case ViewType::icon:
            result.glyph=glyphField(object,true);
            result.text=textField(object,L"label",wire::labelUnits,false); // For screen readers; an icon without it is decoration.
            break;
        case ViewType::badge:
            result.text=textField(object,L"text",wire::labelUnits,true);
            result.tone=toneField(object);
            break;
        case ViewType::separator:
            break;
        case ViewType::spacer:
            result.value=numberField(object,L"size",8.0);
            if(result.value<0||result.value>wire::viewSpacer||std::trunc(result.value)!=result.value)
                refuse(L"invalid spacer size");
            break;
        case ViewType::progress:
            result.value=numberField(object,L"value");
            if(result.value<0||result.value>1)refuse(L"progress is not between 0 and 1");
            result.text=textField(object,L"label",wire::labelUnits,false);
            break;
        case ViewType::button:
            result.text=textField(object,L"label",wire::labelUnits,true);
            result.glyph=glyphField(object,false);
            break;
        case ViewType::toggle:
            result.text=textField(object,L"label",wire::labelUnits,true);
            result.on=flagField(object,L"value");
            break;
        case ViewType::slider:
            result.text=textField(object,L"label",wire::labelUnits,true);
            result.minimum=numberField(object,L"min");
            result.maximum=numberField(object,L"max");
            result.value=numberField(object,L"value");
            if(!(result.minimum<result.maximum)||result.value<result.minimum||result.value>result.maximum)
                refuse(L"invalid slider range");
            result.valueShown=flagField(object,L"showValue",true);
            result.step=numberField(object,L"step",(result.maximum-result.minimum)/100);
            if(!(result.step>0)||result.step>result.maximum-result.minimum||
                (result.maximum-result.minimum)/result.step>wire::sliderSteps)refuse(L"invalid slider step");
            break;
        case ViewType::list: {
            result.text=textField(object,L"label",wire::labelUnits,true);
            std::set<std::wstring> rows;
            for(const auto& value:arrayField(object,L"items")){
                if(result.entries.size()>=wire::listEntries)refuse(L"too many list rows");
                ++entries;
                if(entries>wire::viewEntries)refuse(L"too many list rows");
                const auto row=objectValue(value);
                ViewEntry entry{idField(row,L"id"),textField(row,L"title",wire::textUnits,true),
                    textField(row,L"detail",wire::textUnits,false),glyphField(row,false)};
                if(!rows.insert(entry.id).second)refuse(L"two list rows have the id "+entry.id);
                result.entries.push_back(std::move(entry));
            }
            result.selected=textField(object,L"selected",wire::buttonUnits,false);
            if(!result.selected.empty()&&!rows.contains(result.selected))refuse(L"the chosen row is not in the list");
            break;
        }
        case ViewType::image: {
            if(++images>wire::viewImages)refuse(L"too many images");
            const auto source=textField(object,L"source",wire::labelUnits,true);
            if(source!=wire::artworkSource)refuse(L"unknown image source: "+source);
            result.value=wholeField(object,L"size",wire::imageLow,wire::imageHigh,wire::imageSize);
            result.text=textField(object,L"label",wire::labelUnits,false); // As with an icon.
            break;
        }
        case ViewType::field:
            result.text=textField(object,L"label",wire::labelUnits,true);
            result.typed=textField(object,L"value",wire::fieldUnits,false,true);
            result.hint=textField(object,L"placeholder",wire::placeholderUnits,false);
            result.live=flagField(object,L"live",false);
            break;
        case ViewType::grid:
            result.columns=wholeField(object,L"columns",1,static_cast<int>(wire::gridColumns));
            result.value=wholeField(object,L"rowHeight",wire::gridRowLow,wire::gridRowHigh,0);
            for(const auto& value:arrayField(object,L"cells")){
                if(result.cells.size()>=wire::gridCells)refuse(L"too many grid cells");
                ++cells;
                if(cells>wire::viewCells)refuse(L"too many grid cells");
                const auto cell=objectValue(value);
                result.cells.push_back({textField(cell,L"text",wire::labelUnits,true,true),toneField(cell),
                    flagField(cell,L"strong",false)});
            }
            break;
        case ViewType::chart:
            for(const auto& value:arrayField(object,L"values")){
                if(result.points.size()>=wire::chartMost)refuse(L"too many chart values");
                if(value.ValueType()!=JsonValueType::Number)refuse(L"a chart value is not a number");
                const double point=value.GetNumber();
                if(!(point>=0&&point<=1))refuse(L"a chart value is not between 0 and 1");
                result.points.push_back(point);
            }
            if(result.points.size()<wire::chartLeast)refuse(L"too few chart values");
            result.text=textField(object,L"label",wire::labelUnits,false);
            result.value=wholeField(object,L"height",wire::chartLow,wire::chartHigh,wire::chartHeight);
            break;
        }
        if(object.HasKey(L"color")&&(result.type==ViewType::text||result.type==ViewType::icon||
            result.type==ViewType::number||result.type==ViewType::chart)){
            result.color=wire::color(textField(object,L"color",7,true));
            if(!result.color)refuse(L"invalid color");
        }
        return result;
    }
};

struct Arranger {
    const ViewMetrics& metrics;
    ViewLayout layout;

    SIZE natural(const ViewNode& node,int width) const {
        SIZE size=metrics.measure?metrics.measure(node,width):SIZE{width,metrics.control};
        size.cx=std::clamp<LONG>(size.cx,0,width);
        size.cy=std::max<LONG>(size.cy,0);
        return size;
    }
    // Parts that keep their own width beside others; the rest share what is left of a row.
    static bool keepsWidth(ViewType type) {
        return type==ViewType::icon||type==ViewType::badge||type==ViewType::number||type==ViewType::button||
            type==ViewType::label;
    }
    int pixels(double dip) const {return MulDiv(static_cast<int>(dip),metrics.dpi,96);}
    // Places the node and returns its height.
    int place(const ViewNode& node,int x,int y,int width,bool inRow) {
        const auto index=layout.parts.size();
        layout.parts.push_back({&node,{x,y,x+width,y}});
        int height=0;
        switch(node.type){
        case ViewType::column:
            height=stack(node,x,y,width);
            break;
        case ViewType::card: {
            const int side=std::min(metrics.cardPadding,width/2); // A very narrow card keeps its parts inside.
            height=stack(node,x+side,y+metrics.cardPadding,width-2*side)+2*metrics.cardPadding;
            break;
        }
        case ViewType::group: {
            const int title=node.text.empty()?0:metrics.caption+metrics.gap/2;
            height=title+stack(node,x,y+title,width);
            break;
        }
        case ViewType::row:
            height=across(node,x,y,width);
            break;
        case ViewType::text: case ViewType::label: case ViewType::number: case ViewType::icon:
        case ViewType::badge: case ViewType::button: case ViewType::toggle: {
            const SIZE size=natural(node,width);
            height=size.cy;
            // A badge or a button on its own line stays its own size.
            if(!inRow&&(node.type==ViewType::badge||node.type==ViewType::button))
                layout.parts[index].box.right=x+size.cx;
            break;
        }
        case ViewType::separator: height=metrics.separator; break;
        case ViewType::spacer: height=inRow?0:pixels(node.value); break;
        case ViewType::image: // A square, smaller where its place is narrower.
            height=std::min(pixels(node.value),width);
            layout.parts[index].box.right=x+height;
            break;
        case ViewType::field: height=metrics.caption+metrics.control; break;
        case ViewType::grid:
            height=static_cast<int>((node.cells.size()+node.columns-1)/node.columns)*
                (node.value>0?pixels(node.value):metrics.cell);
            break;
        case ViewType::chart: height=(node.text.empty()?0:metrics.caption)+pixels(node.value); break;
        case ViewType::progress: height=(node.text.empty()?0:metrics.caption)+metrics.progress; break;
        case ViewType::slider: height=metrics.caption+metrics.slider; break;
        case ViewType::list: {
            const int rows=std::clamp(static_cast<int>(node.entries.size()),1,std::max(1,metrics.listRows));
            height=(node.text.empty()?0:metrics.caption)+rows*metrics.listRow; // Its label, then the rows.
            if(static_cast<int>(node.entries.size())>rows)height+=metrics.listMore;
            break;
        }
        }
        layout.parts[index].box.bottom=y+height;
        return height;
    }
    int stack(const ViewNode& node,int x,int y,int width) {
        int height=0;
        for(const auto& child:node.children){
            if(height)height+=metrics.gap;
            height+=place(child,x,y+height,width,false);
        }
        return height;
    }
    int across(const ViewNode& node,int x,int y,int width) {
        const int count=static_cast<int>(node.children.size());
        if(!count)return 0;
        std::vector<int> widths(node.children.size(),-1); // -1: shares what is left.
        int taken=metrics.gap*(count-1),sharing=0;
        for(size_t i=0;i<node.children.size();++i){
            const auto& child=node.children[i];
            if(child.type==ViewType::spacer||child.type==ViewType::image)widths[i]=pixels(child.value);
            else if(child.type==ViewType::separator)widths[i]=metrics.separator;
            else if(keepsWidth(child.type))widths[i]=natural(child,width).cx;
            else{++sharing;continue;}
            taken+=widths[i];
        }
        // Too much for the row: everything gets an equal share instead, and text is cut short.
        if(taken>width||(sharing&&width-taken<sharing*metrics.control)){
            const int each=std::max(0,(width-metrics.gap*(count-1))/count);
            std::fill(widths.begin(),widths.end(),each);
        }else if(sharing){
            const int each=(width-taken)/sharing;
            for(auto& value:widths)if(value<0)value=each;
        }
        std::vector<std::pair<size_t,size_t>> spans; // The parts each child added, to center it afterwards.
        int at=x,height=0;
        for(size_t i=0;i<node.children.size();++i){
            const size_t first=layout.parts.size();
            const int limit=std::max(0,x+width-at),wide=std::min(widths[i],limit);
            height=std::max(height,place(node.children[i],std::min(at,x+width),y,wide,true));
            spans.emplace_back(first,layout.parts.size());
            at+=widths[i]+metrics.gap;
        }
        for(const auto& [first,last]:spans){
            const int down=(height-static_cast<int>(dx::height(layout.parts[first].box)))/2;
            for(size_t i=first;i<last;++i)OffsetRect(&layout.parts[i].box,0,down);
        }
        // A separator in a row stands as tall as the row.
        for(const auto& [first,last]:spans)
            if(layout.parts[first].node->type==ViewType::separator){
                layout.parts[first].box.top=y;
                layout.parts[first].box.bottom=y+height;
            }
        return height;
    }
};
}

std::optional<ViewNode> parsePluginView(const JsonObject& result,std::wstring& error) {
    try{
        if(!result.HasKey(L"view"))refuse(L"result has no view");
        Reader reader;
        return reader.node(objectValue(result.GetNamedValue(L"view")),1);
    }catch(const Refused& refused){
        error=refused.reason;
    }catch(const winrt::hresult_error&){
        error=L"the view could not be read";
    }
    return std::nullopt;
}

std::optional<ViewNode> parsePluginPreview(std::wstring_view json,std::wstring& error) {
    const auto refused=[&](const wchar_t* why){error=why;return std::nullopt;};
    if(json.size()>pluginPreviewUnits)return refused(L"the preview is longer than 4096 characters");
    JsonObject object;
    if(!JsonObject::TryParse(winrt::hstring(json),object))return refused(L"the preview is not an object");
    auto view=parsePluginView(object,error);
    if(!view)return view;
    size_t parts=0;
    bool image=false;
    const auto count=[&](const auto& self,const ViewNode& node)->void {
        ++parts;
        image|=node.type==ViewType::image;
        for(const auto& child:node.children)self(self,child);
    };
    count(count,*view);
    if(parts>pluginPreviewParts)return refused(L"the preview has more than 24 parts");
    if(image)return refused(L"a preview cannot show an image");
    return view;
}

ViewLayout layoutPluginView(const ViewNode& root,int width,const ViewMetrics& metrics) {
    Arranger arranger{metrics};
    arranger.layout.height=arranger.place(root,0,0,std::max(0,width),false);
    return std::move(arranger.layout);
}

const ViewNode* viewPart(const ViewNode& root,std::wstring_view id) {
    if(viewInteractive(root.type)&&root.id==id)return &root;
    for(const auto& child:root.children)
        if(const auto* found=viewPart(child,id))return found;
    return nullptr;
}

void typeInField(ViewNode& field,ViewDrafts& drafts,std::wstring text) {
    drafts.try_emplace(field.id,ViewDraft{{},field.typed}).first->second.text=text;
    field.typed=std::move(text);
}
void keepViewDrafts(ViewNode& root,ViewDrafts& drafts,std::wstring_view typing) {
    std::erase_if(drafts,[&](auto& entry){
        auto& [id,draft]=entry;
        auto* part=const_cast<ViewNode*>(viewPart(root,id)); // The tree is the caller's to change.
        if(!part||part->type!=ViewType::field||(part->typed!=draft.given&&id!=typing))return true;
        draft.given=std::exchange(part->typed,draft.text);
        return false;
    });
}

bool refreshView(const ViewNode& shown,ViewNode& next,ViewDrafts& drafts,std::wstring_view typing) {
    keepViewDrafts(next,drafts,typing);
    return next!=shown;
}

const ViewPlacement* viewHit(const ViewLayout& layout,POINT point) {
    for(const auto& part:layout.parts)
        if(viewInteractive(part.node->type)&&!part.node->disabled&&PtInRect(&part.box,point))return &part;
    return nullptr;
}

int viewSliderCount(const ViewNode& slider) {
    // A last, shorter step reaches the maximum when the range is not a whole number of steps.
    return static_cast<int>(std::ceil((slider.maximum-slider.minimum)/slider.step-1e-6));
}
int viewSliderPosition(const ViewNode& slider) {
    if(slider.value>=slider.maximum)return viewSliderCount(slider);
    return std::clamp(static_cast<int>(std::lround((slider.value-slider.minimum)/slider.step)),0,viewSliderCount(slider));
}
double viewSliderValue(const ViewNode& slider,int position) {
    if(position>=viewSliderCount(slider))return slider.maximum;
    const double value=slider.minimum+std::max(0,position)*slider.step;
    return std::abs(value)<slider.step*1e-9?0:value; // Binary fractions leave a trace where zero is meant.
}
}
