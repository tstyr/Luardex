#include "app/app.h"

namespace dx {
namespace {
static_assert(ui::ambientTransitionMs==ui::motion::stage,"the accent changes as other things on the whole screen do");

ui::Rgb rgbOf(COLORREF color) { return {GetRValue(color),GetGValue(color),GetBValue(color)}; }
COLORREF colorOf(ui::Rgb color) { return RGB(color.r,color.g,color.b); }
// The surface of a theme from which its accent stands out least: readable there, it is readable on all of them.
ui::Rgb ambientGround(bool light) { return rgbOf((light?ui::day:ui::night).hover); }
// The colour of the art as the accent of a theme: a part of the way to the colour of the text, as the accents of
// the settings are pale in the dark theme and deep in the light one, and then 4.5:1 from the surfaces at the least.
// A filled surface in it, which needs 3:1, has that with it. What is written on such a surface is in the base or
// the card of the theme, which lie further from the accent than this surface does, and so has no less.
ui::Rgb ambientFit(ui::Rgb art,bool light) {
    return ui::ensureAmbientContrast(ui::mixRgb(art,rgbOf((light?ui::day:ui::night).text),.3),ambientGround(light),4.5);
}
// Read from the art drawn small, so that a large cover is not unpacked in full a second time.
std::optional<ui::Rgb> artworkAccent(Gdiplus::Bitmap& art) {
    constexpr int side=static_cast<int>(ui::ambientSampleSide);
    Gdiplus::Bitmap sample(side,side,PixelFormat32bppARGB);
    if(sample.GetLastStatus()!=Gdiplus::Ok)return std::nullopt;
    {
        Gdiplus::Graphics graphics(&sample);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
        graphics.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        if(graphics.DrawImage(&art,Gdiplus::Rect(0,0,side,side),0,0,static_cast<INT>(art.GetWidth()),
            static_cast<INT>(art.GetHeight()),Gdiplus::UnitPixel)!=Gdiplus::Ok)return std::nullopt;
    }
    Gdiplus::BitmapData data{};
    Gdiplus::Rect all(0,0,side,side);
    if(sample.LockBits(&all,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&data)!=Gdiplus::Ok)return std::nullopt;
    // The rows of a bitmap that is kept bottom-up go backwards from Scan0. Their order does not matter here.
    const auto stride=static_cast<std::ptrdiff_t>(data.Stride);
    const auto* first=static_cast<const std::uint8_t*>(data.Scan0);
    if(stride<0)first+=stride*(static_cast<std::ptrdiff_t>(data.Height)-1);
    const auto accent=ui::extractAmbientAccent(first,data.Width,data.Height,static_cast<size_t>(stride<0?-stride:stride));
    sample.UnlockBits(&data);
    return accent;
}
// Scaled copy of album art for the desktop media widget so redraws do not decode the cover again.
std::shared_ptr<const WidgetImage> makeWidgetArtwork(Gdiplus::Bitmap& art) {
    const UINT srcW=art.GetWidth(),srcH=art.GetHeight();
    if(!srcW||!srcH)return nullptr;
    constexpr int maxSide=256;
    const double scale=std::min(1.0,static_cast<double>(maxSide)/static_cast<double>(std::max(srcW,srcH)));
    const int dstW=std::max(1,static_cast<int>(std::lround(srcW*scale)));
    const int dstH=std::max(1,static_cast<int>(std::lround(srcH*scale)));
    Gdiplus::Bitmap scaled(dstW,dstH,PixelFormat32bppARGB);
    if(scaled.GetLastStatus()!=Gdiplus::Ok)return nullptr;
    {
        Gdiplus::Graphics graphics(&scaled);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        graphics.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        if(graphics.DrawImage(&art,Gdiplus::Rect(0,0,dstW,dstH),0,0,static_cast<INT>(srcW),static_cast<INT>(srcH),
            Gdiplus::UnitPixel)!=Gdiplus::Ok)return nullptr;
    }
    Gdiplus::BitmapData data{};
    Gdiplus::Rect all(0,0,dstW,dstH);
    if(scaled.LockBits(&all,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&data)!=Gdiplus::Ok)return nullptr;
    auto image=std::make_shared<WidgetImage>();
    image->width=dstW;
    image->height=dstH;
    image->pixels.resize(static_cast<size_t>(dstW)*static_cast<size_t>(dstH));
    const auto stride=static_cast<std::ptrdiff_t>(data.Stride);
    const auto* first=static_cast<const BYTE*>(data.Scan0);
    for(int y=0;y<dstH;++y){
        const auto* row=stride>=0?first+y*stride:first+(dstH-1-y)*(-stride);
        std::memcpy(image->pixels.data()+static_cast<size_t>(y)*static_cast<size_t>(dstW),row,static_cast<size_t>(dstW)*4);
    }
    scaled.UnlockBits(&data);
    return image;
}
}

void App::loadArtwork() {
    mediaUi.albumTint=CLR_INVALID;
    mediaUi.albumAccent.reset();
    mediaUi.art.reset();
    mediaUi.artStream.Reset();
    mediaUi.widgetArt.reset();
    mediaUi.widgetArtId=0;
    if(snapshot.media.artwork.empty())return;
    mediaUi.artStream.Attach(SHCreateMemStream(snapshot.media.artwork.data(),static_cast<UINT>(snapshot.media.artwork.size())));
    if(mediaUi.artStream){
        auto bitmap=std::make_unique<Gdiplus::Bitmap>(mediaUi.artStream.Get());
        if(bitmap->GetLastStatus()==Gdiplus::Ok){
            unsigned r=0,g=0,b=0,n=0;
            for(unsigned y=1;y<7;++y)for(unsigned x=1;x<7;++x){
                Gdiplus::Color pixel;
                if(bitmap->GetPixel(bitmap->GetWidth()*x/7,bitmap->GetHeight()*y/7,&pixel)==Gdiplus::Ok&&pixel.GetA()>160){
                    r+=pixel.GetR();g+=pixel.GetG();b+=pixel.GetB();++n;
                }
            }
            if(n)mediaUi.albumTint=RGB(r/n,g/n,b/n);
            mediaUi.albumAccent=artworkAccent(*bitmap);
            mediaUi.widgetArt=makeWidgetArtwork(*bitmap);
            static unsigned long long nextArtId=0;
            if(mediaUi.widgetArt)mediaUi.widgetArtId=++nextArtId;
            mediaUi.art=std::move(bitmap);
        }
    }
}

void App::drawArtwork(HDC dc,RECT r) {
    if(mediaUi.art)drawArtwork(dc,r,*mediaUi.art);
}
void App::drawArtwork(HDC dc,RECT r,Gdiplus::Bitmap& image) {
    if(!RectVisible(dc,&r))return;
    const auto w=image.GetWidth(),h=image.GetHeight();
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
    Gdiplus::TextureBrush texture(&image,Gdiplus::Rect(0,0,static_cast<int>(w),static_cast<int>(h)),&attributes);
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
    const auto found=mediaUi.appNames.find(appId);
    return found!=mediaUi.appNames.end()?found->second:mediaUi.appNames.emplace(appId,appName(appId)).first->second;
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
    if(timelineChanged||seconds!=mediaUi.second){
        mediaUi.second=seconds;
        const auto timeline=dropdownContent({p(ui::panelInset-2),p(mediaTimelineTop),p(395),p(mediaTimelineTop+31)});
        InvalidateRect(dropdown,&timeline,FALSE);
    }
}

// The button over the art and the names, which brings the app that plays forward. area is its own client area.
void App::drawMediaDetails(HDC dc,RECT area,bool focused) {
    const auto c=palette();
    const auto& media=snapshot.media;
    const int x=p(8),y=p(8),side=p(80);
    const auto artArea=symbolAt(x,y,side);
    if(mediaUi.art)drawArtwork(dc,artArea);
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
    if(!dropdownHover||dropdownHover==slider||GetParent(dropdownHover)!=dropdown||!IsWindowEnabled(dropdownHover))return plates;
    const int id=GetDlgCtrlID(dropdownHover)-detail;
    if(id==2)return plates; // Its own fill covers the button.
    RECT area{};
    GetWindowRect(dropdownHover,&area);
    MapWindowPoints(nullptr,dropdown,reinterpret_cast<POINT*>(&area),2);
    auto plate=controlPlate({},0,ControlVeil::hover);
    plate.area=area;
    plate.radius=id==mediaOpenSource?p(16):height(area)/2;
    plates.push_back(plate);
    return plates;
}

void App::updateSpectrumActivity() {
    updateWaveActivity();
    const auto& media=snapshot.media;
    const bool active=media.playing&&!media.title.empty()&&IsWindowVisible(barItems[2].button)&&animationsEnabled();
    if(active==mediaUi.spectrumActive)return;
    mediaUi.spectrumActive=active;
    mediaUi.spectrum.setEnabled(active);
    if(active)SetTimer(bar,spectrumTimer,33,nullptr);
    else {KillTimer(bar,spectrumTimer);refreshSpectrum();}
}

void App::refreshSpectrum() {
    const auto current=mediaUi.spectrumActive?mediaUi.spectrum.levels():SpectrumLevels{};
    if(current==mediaUi.spectrumLevels)return;
    mediaUi.spectrumLevels=current;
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
    for(size_t i=0;i<mediaUi.spectrumLevels.size();++i){
        const int column=start+p(4*static_cast<int>(i));
        const int barHeight=p(3+static_cast<int>(mediaUi.spectrumLevels[i]));
        ui::card(dc,{column,middle-barHeight/2,column+p(2),middle+(barHeight+1)/2},p(1),
            mediaUi.spectrumLevels[i]?c.accent:c.quiet);
    }
}
} // namespace dx

namespace dx {
double App::ambientClock() const {
    LARGE_INTEGER now{};
    return motionFrequency&&QueryPerformanceCounter(&now)?1000.0*static_cast<double>(now.QuadPart)/static_cast<double>(motionFrequency):
        static_cast<double>(ticks());
}

// Where the accent is to go as things are now. False while it is, and stays, the accent of the settings.
bool App::aimAmbientAccent(bool animate) {
    const bool follow=ambientWanted(),light=lightTheme();
    if(!follow&&!mediaUi.ambientShown)return false;
    const auto resting=rgbOf(restingAccent(light));
    const double now=ambientClock();
    if(!mediaUi.ambientShown)mediaUi.ambient.retarget(resting,now,false); // From the accent that is on screen.
    mediaUi.ambientShown=true;
    mediaUi.ambientFollows=follow;
    // An accent of the settings may be less than 4.5:1 from the surfaces. The way to and from it keeps what it has;
    // asking for more would make the colour jump where the change ends.
    mediaUi.ambientFloor=std::min(4.5,ui::contrastRatio(resting,ambientGround(light)));
    // An open launcher or settings window draws a great deal in the accent, the launcher into pictures that it keeps:
    // there the colour changes once and not twenty times. Nor is there a change to watch behind a full-screen window.
    mediaUi.ambient.retarget(follow?ambientFit(*mediaUi.albumAccent,light):resting,now,animate&&animationsEnabled()&&!tool&&!full);
    showAmbientAccent();
    return true;
}

// The colour of this moment for both themes. The one in use changes over time; the other is where it would be.
void App::showAmbientAccent() {
    const bool light=lightTheme(),follow=mediaUi.ambientFollows&&mediaUi.albumAccent;
    if(!mediaUi.ambient.active()&&!follow){
        mediaUi.ambientShown=false;
        mediaUi.ambientAccent={CLR_INVALID,CLR_INVALID};
        return;
    }
    // Two readable colours can have one between them that is not, so every step is brought back.
    const auto now=ui::ensureAmbientContrast(mediaUi.ambient.current(),ambientGround(light),mediaUi.ambient.active()?mediaUi.ambientFloor:4.5);
    mediaUi.ambientAccent[light?1:0]=colorOf(now);
    mediaUi.ambientAccent[light?0:1]=follow?colorOf(ambientFit(*mediaUi.albumAccent,!light)):CLR_INVALID;
}

void App::updateAmbientAccent(bool animate) {
    const auto before=mediaUi.ambientAccent;
    const bool moving=mediaUi.ambient.active();
    if(!aimAmbientAccent(animate))return;
    if(mediaUi.ambient.active()){
        scheduleFrame();
        if(frameArmed)return;
        mediaUi.ambient.finish();
        showAmbientAccent();
    }
    if(moving||before!=mediaUi.ambientAccent)ambientSettled();
}

void App::animateAmbient() {
    if(!mediaUi.ambient.active())return;
    if(animationsEnabled()&&!tool&&!full)mediaUi.ambient.advance(ambientClock());
    else mediaUi.ambient.finish();
    showAmbientAccent();
    if(!mediaUi.ambient.active()){ambientSettled();return;}
    // Only what is on screen and cheap to draw again follows every step; the rest takes the colour it ends on.
    for(const HWND surface:{bar,dropdown,dock})
        if(surface&&IsWindowVisible(surface))RedrawWindow(surface,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
    if(waveShown()&&!mediaUi.waveMoving)dropdownSurface.refreshOverlay();
}

// Once for each change, and not for the colours on the way: plugins are told, and what was drawn ahead in the
// accent until now is drawn again. No frame is asked for after this.
void App::ambientSettled() {
    if(!bar||exiting)return;
    if(plugins)plugins->setTheme({lightTheme(),contrast,settledAccent()});
    launcherUi.gridPictures.clear();
    updateWidgets();
    for(const auto& widget:widgetUi.deskWidgets)if(widget->window)InvalidateRect(widget->window,nullptr,FALSE);
    for(const HWND surface:{bar,dropdown,dock,tool,storeWindow,preview})
        if(surface&&IsWindowVisible(surface))RedrawWindow(surface,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    if(waveShown())dropdownSurface.refreshOverlay();
}

COLORREF App::settledAccent() const {
    const bool light=lightTheme();
    // A high-contrast scheme and the appearance editor have accents of their own.
    if(contrast||!mediaUi.ambient.active()||appearanceEdit.palette[light?1:0])return palette().accent;
    return mediaUi.ambientFollows&&mediaUi.albumAccent?colorOf(ambientFit(*mediaUi.albumAccent,light)):restingAccent(light);
}
} // namespace dx
