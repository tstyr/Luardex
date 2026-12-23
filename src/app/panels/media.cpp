#include "app/app.h"

namespace dx {
void App::loadArtwork() {
    albumTint=CLR_INVALID;
    art.reset();
    artStream.Reset();
    if(snapshot.media.artwork.empty())return;
    artStream.Attach(SHCreateMemStream(snapshot.media.artwork.data(),static_cast<UINT>(snapshot.media.artwork.size())));
    if(artStream){
        auto bitmap=std::make_unique<Gdiplus::Bitmap>(artStream.Get());
        if(bitmap->GetLastStatus()==Gdiplus::Ok){
            unsigned r=0,g=0,b=0,n=0;
            for(unsigned y=1;y<7;++y)for(unsigned x=1;x<7;++x){
                Gdiplus::Color pixel;
                if(bitmap->GetPixel(bitmap->GetWidth()*x/7,bitmap->GetHeight()*y/7,&pixel)==Gdiplus::Ok&&pixel.GetA()>160){
                    r+=pixel.GetR();g+=pixel.GetG();b+=pixel.GetB();++n;
                }
            }
            if(n)albumTint=RGB(r/n,g/n,b/n);
            art=std::move(bitmap);
        }
    }
}

void App::drawArtwork(HDC dc,RECT r) {
    if(!art||!RectVisible(dc,&r))return;
    const auto w=art->GetWidth(),h=art->GetHeight();
    if(!w||!h)return;
    Gdiplus::Graphics graphics(dc);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::GraphicsPath mask;const auto side=static_cast<float>(std::min(width(r),height(r)));
    const auto d=std::max(2.f,side*.23f);
    const float left=static_cast<float>(r.left),top=static_cast<float>(r.top);
    mask.AddArc(left,top,d,d,180,90);mask.AddArc(r.right-d,top,d,d,270,90);
    mask.AddArc(r.right-d,r.bottom-d,d,d,0,90);mask.AddArc(left,r.bottom-d,d,d,90,90);mask.CloseFigure();
    const float scale=std::max(width(r)/static_cast<float>(w),height(r)/static_cast<float>(h));
    const float x=left+(width(r)-w*scale)*.5f,y=top+(height(r)-h*scale)*.5f;
    Gdiplus::ImageAttributes attributes;
    attributes.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    Gdiplus::TextureBrush texture(art.get(),Gdiplus::Rect(0,0,static_cast<int>(w),static_cast<int>(h)),&attributes);
    Gdiplus::Matrix transform(scale,0,0,scale,x,y);
    texture.SetTransform(&transform);
    graphics.FillPath(&texture,&mask);
}

void App::updateMediaControls() {
    const auto& media=snapshot.media;
    const auto enable=[&](int id,bool enabled){
        if(const auto control=GetDlgItem(dropdown,detail+id);control&&(IsWindowEnabled(control)!=FALSE)!=enabled)
            EnableWindow(control,enabled);
    };
    enable(1,media.previous);
    enable(2,media.toggle);
    enable(3,media.next);
    enable(mediaOpenSource,!media.app.empty());
    if(const auto source=GetDlgItem(dropdown,detail+mediaOpenSource)){
        const auto name=media.app.empty()?std::wstring(L"再生中のメディアがありません"):
            media.title+(media.artist.empty()?L"":L"、"+media.artist)+L"。"+mediaAppName(media.app)+L" を開く";
        if(windowText(source)!=name)SetWindowTextW(source,name.c_str());
    }
    const auto play=GetDlgItem(dropdown,detail+2);
    const auto caption=media.playing?L"一時停止":L"再生";
    if(play&&windowText(play)!=caption)SetWindowTextW(play,caption);
    if(const auto sessions=GetDlgItem(dropdown,detail+mediaSourceButton);sessions){
        const bool visible=(GetWindowLongPtrW(sessions,GWL_STYLE)&WS_VISIBLE)!=0;
        const bool available=snapshot.mediaSources.size()>1;
        if(visible!=available)ShowWindow(sessions,available?SW_SHOWNA:SW_HIDE);
    }
}

const std::wstring& App::mediaAppName(const std::wstring& appId) {
    const auto found=mediaAppNames.find(appId);
    return found!=mediaAppNames.end()?found->second:mediaAppNames.emplace(appId,appName(appId)).first->second;
}

long long App::mediaPosition() const {
    const auto& media=snapshot.media;
    if(media.canSeek()&&slider&&GetCapture()==slider)
        return mediaSeekTarget(static_cast<int>(SendMessageW(slider,TBM_GETPOS,0,0)));
    if(media.canSeek()&&media.pendingPosition)return std::clamp(*media.pendingPosition,media.minSeek,media.maxSeek);
    return media.positionNow(ticks());
}

long long App::mediaSeekTarget(int sliderValue) const {
    const auto& media=snapshot.media;
    const auto target=media.length/mediaSliderMax*sliderValue+(media.length%mediaSliderMax)*sliderValue/mediaSliderMax;
    return std::clamp(target,media.minSeek,media.maxSeek);
}

void App::commitMediaSeek() {
    const auto& media=snapshot.media;
    if(panel==Panel::media&&requestedPanel==Panel::media&&slider&&services&&media.canSeek())
        services->seekMedia(media.item,mediaSeekTarget(static_cast<int>(SendMessageW(slider,TBM_GETPOS,0,0))));
}

void App::updateMediaProgress(bool timelineChanged) {
    const auto& media=snapshot.media;
    const auto position=mediaPosition();
    if(slider){
        const bool seekable=media.canSeek();
        if((IsWindowEnabled(slider)!=FALSE)!=seekable)EnableWindow(slider,seekable);
        if(GetCapture()!=slider){
            const auto value=mediaSliderValue(position,media.length);
            if(SendMessageW(slider,TBM_GETPOS,0,0)!=value)SendMessageW(slider,TBM_SETPOS,TRUE,value);
        }
    }
    const auto seconds=media.length>0?position/10000000:-1;
    if(timelineChanged||seconds!=mediaSecond){
        mediaSecond=seconds;
        const auto timeline=dropdownContent({p(18),p(mediaTimelineTop),p(395),p(mediaTimelineTop+31)});
        InvalidateRect(dropdown,&timeline,FALSE);
    }
}

// The button over the art and the names, which brings the app that plays forward. area is its own client area.
void App::drawMediaDetails(HDC dc,RECT area,bool focused) {
    const auto c=palette();
    const auto& media=snapshot.media;
    const int x=p(8),y=p(8),side=p(80);
    const auto artArea=symbolAt(x,y,side);
    if(art)drawArtwork(dc,artArea);
    else{
        ui::card(dc,artArea,std::max(p(5),side/8),c.card);
        const int iconSide=side*2/5;
        ui::icon(dc,Glyph::music,symbolAt(x+(side-iconSide)/2,y+(side-iconSide)/2,iconSide),c.accent);
    }
    const int titleX=x+side+p(18),titleY=p(11);
    const auto caption=media.title.empty()?L"再生中のメディアがありません":media.title;
    surfaceText(dc,caption,{titleX,titleY,area.right-p(6),titleY+p(35)},heading,c.text);
    if(!media.title.empty()){
        const int artistY=titleY+p(34);
        surfaceText(dc,media.artist.empty()?mediaAppName(media.app):media.artist,{titleX,artistY,area.right-p(6),artistY+p(22)},
            font,c.quiet);
    }
    if(focused)ui::card(dc,area,p(16),CLR_INVALID,c.focus);
}

// Hover on the art and names, and on the round buttons, as veils in the material.
std::vector<ui::Plate> App::mediaPlates() const {
    std::vector<ui::Plate> plates;
    for(const auto& glow:controlGlows){
        if(glow.control==slider||GetParent(glow.control)!=dropdown||!IsWindowEnabled(glow.control))continue;
        const int id=GetDlgCtrlID(glow.control)-detail;
        if(id==2)continue; // Its own fill covers the button.
        RECT area{};
        GetWindowRect(glow.control,&area);
        MapWindowPoints(nullptr,dropdown,reinterpret_cast<POINT*>(&area),2);
        auto plate=controlPlate({},0,ControlVeil::hover);
        plate.area=area;
        plate.radius=id==mediaOpenSource?p(16):height(area)/2;
        if(!highContrast())plate.alpha=static_cast<BYTE>(std::lround(plate.alpha*glow.now));
        if(plate.alpha)plates.push_back(plate);
    }
    return plates;
}

void App::updateSpectrumActivity() {
    updateWaveActivity();
    const auto& media=snapshot.media;
    const bool active=media.playing&&!media.title.empty()&&IsWindowVisible(barItems[2].button)&&animationsEnabled();
    if(active==spectrumActive)return;
    spectrumActive=active;
    spectrum.setEnabled(active);
    if(active)SetTimer(bar,spectrumTimer,33,nullptr);
    else {KillTimer(bar,spectrumTimer);refreshSpectrum();}
}

void App::refreshSpectrum() {
    const auto current=spectrumActive?spectrum.levels():SpectrumLevels{};
    if(current==spectrumLevels)return;
    spectrumLevels=current;
    const auto button=barItems[2].button;
    RECT bounds{};
    if(GetClientRect(button,&bounds)){
        bounds.left=bounds.right-p(29);
        InvalidateRect(button,&bounds,FALSE);
    }
}

void App::drawSpectrum(HDC dc,RECT bounds) {
    const auto& c=palette();
    const int middle=height(bounds)/2,start=bounds.right-p(27);
    for(size_t i=0;i<spectrumLevels.size();++i){
        const int column=start+p(4*static_cast<int>(i));
        const int barHeight=p(3+static_cast<int>(spectrumLevels[i]));
        ui::card(dc,{column,middle-barHeight/2,column+p(2),middle+(barHeight+1)/2},p(1),
            spectrumLevels[i]?c.accent:c.quiet);
    }
}
} // namespace dx
