#pragma once
#include "core/common.h"
#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

// Widgets that lie on top of each other, of which one is seen at a time. (widget_stack.h is about those that stand below
// each other in a corner.) Nothing here knows about windows or settings: a member is anything with stackId, stackOrder and
// stackActive. The one in front is told from those that can be shown now; what is saved is only where it starts from.
namespace dx {
inline constexpr int widgetStackOrderMost=99; // Of a saved order.
// Clears what a member keeps of a stack: it stands on its own again.
template<class Member>
void clearStack(Member& member) { member.stackId.clear();member.stackOrder=0;member.stackActive=true; }

// The members of a stack, by their place in the list, from the first to the last.
template<class Member>
std::vector<size_t> stackSequence(const std::vector<Member>& members,const std::wstring& stackId) {
    std::vector<size_t> found;
    if(stackId.empty())return found;
    for(size_t i=0;i<members.size();++i)if(members[i].stackId==stackId)found.push_back(i);
    std::stable_sort(found.begin(),found.end(),[&](size_t a,size_t b){return members[a].stackOrder<members[b].stackOrder;});
    return found;
}
// Every stack has exactly one member in front, and its members are counted from zero. The first that says it is in front
// is; without one, the first of all. A stack of one is none.
template<class Member>
void normalizeStacks(std::vector<Member>& members) {
    for(auto& member:members){
        if(member.stackId.empty()){clearStack(member);continue;}
        const auto sequence=stackSequence(members,member.stackId);
        if(sequence.size()<2){clearStack(member);continue;}
        auto front=std::find_if(sequence.begin(),sequence.end(),[&](size_t i){return members[i].stackActive;});
        if(front==sequence.end())front=sequence.begin();
        const size_t active=*front;
        for(size_t at=0;at<sequence.size();++at){
            members[sequence[at]].stackOrder=static_cast<int>(at);
            members[sequence[at]].stackActive=sequence[at]==active;
        }
    }
}
// Brings the member that many places after the one in front to the front, or before it when negative; past either end it
// goes on from the other. False when nothing changed.
template<class Member>
bool cycleStack(std::vector<Member>& members,const std::wstring& stackId,int delta) {
    normalizeStacks(members);
    const auto sequence=stackSequence(members,stackId);
    const int count=static_cast<int>(sequence.size());
    if(count<2||delta%count==0)return false;
    int at=0;
    while(!members[sequence[static_cast<size_t>(at)]].stackActive)++at;
    members[sequence[static_cast<size_t>(at)]].stackActive=false;
    at=((at+delta%count)%count+count)%count;
    members[sequence[static_cast<size_t>(at)]].stackActive=true;
    return true;
}
struct WidgetStackInfo { int index{},count{1}; bool operator==(const WidgetStackInfo&) const=default; };
// Which of how many a member is. One that stands on its own is the first of one.
template<class Member>
WidgetStackInfo stackInfo(const std::vector<Member>& members,const Member& member) {
    const auto sequence=stackSequence(members,member.stackId);
    for(size_t at=0;at<sequence.size();++at)
        if(members[sequence[at]]==member)return {static_cast<int>(at),static_cast<int>(sequence.size())};
    return {};
}
// Whether a member is seen. Those behind it are not shown and nothing is asked of them.
template<class Member>
bool isStackMemberVisible(const Member& member,const std::vector<Member>& members) {
    const auto sequence=stackSequence(members,member.stackId);
    if(sequence.size()<2)return true;
    const auto front=std::find_if(sequence.begin(),sequence.end(),[&](size_t i){return members[i].stackActive;});
    return members[front==sequence.end()?sequence.front():*front]==member;
}
template<class Member>
std::wstring newStackId(const std::vector<Member>& members) {
    for(size_t number=1;;++number){
        const auto id=L"stack-"+std::to_wstring(number);
        if(std::none_of(members.begin(),members.end(),[&](const Member& member){return member.stackId==id;}))return id;
    }
}
// Puts a member on top of another one, or of the stack that one is in. It leaves its own stack and comes to the front.
template<class Member>
bool joinStack(std::vector<Member>& members,size_t joining,size_t target) {
    if(joining>=members.size()||target>=members.size()||joining==target)return false;
    if(!members[joining].stackId.empty()&&members[joining].stackId==members[target].stackId)return false;
    if(members[target].stackId.empty()){
        members[target].stackId=newStackId(members);
        members[target].stackOrder=0;
    }
    const auto& id=members[target].stackId;
    int last=0;
    for(const size_t i:stackSequence(members,id)){last=std::max(last,members[i].stackOrder);members[i].stackActive=false;}
    members[joining].stackId=id;
    members[joining].stackOrder=last+1;
    members[joining].stackActive=true;
    normalizeStacks(members);
    return true;
}
// Takes a member out of its stack. The next one comes to the front in its place, and one that is left alone stands on its
// own as well.
template<class Member>
bool leaveStack(std::vector<Member>& members,size_t leaving) {
    if(leaving>=members.size()||members[leaving].stackId.empty())return false;
    const auto id=members[leaving].stackId;
    if(isStackMemberVisible(members[leaving],members))cycleStack(members,id,1);
    clearStack(members[leaving]);
    normalizeStacks(members);
    return true;
}
// Whether one box lies on another so far that they are meant to be a stack: on more than half of the smaller one.
inline long long widgetOverlap(const RECT& a,const RECT& b) {
    const long long wide=static_cast<long long>(std::min(a.right,b.right))-std::max(a.left,b.left),
        high=static_cast<long long>(std::min(a.bottom,b.bottom))-std::max(a.top,b.top);
    return wide>0&&high>0?wide*high:0;
}
inline bool shouldGroupIntoStack(const RECT& dragged,const RECT& target) {
    const auto area=[](const RECT& box){return static_cast<long long>(box.right-box.left)*(box.bottom-box.top);};
    return widgetOverlap(dragged,target)*2>std::min(area(dragged),area(target));
}
// Whole notches of the wheel. A fine wheel sends parts of one, which are kept until they make one.
inline int stackWheelSteps(int& kept,int delta) {
    constexpr int notch=120;
    if((kept<0)!=(delta<0))kept=0; // Turned back: what was left of the other way does not count.
    kept+=delta;
    const int steps=kept/notch;
    kept%=notch;
    return steps;
}

// The marks at the right edge that tell which of how many is seen: a small plate with a dot for each.
inline constexpr int stackDotSize=6,stackDotPitch=12,stackDotEdge=4; // DIP.
struct WidgetStackDots { RECT plate{};std::vector<RECT> dots; };
inline WidgetStackDots stackDots(const RECT& area,int count,unsigned dpi) {
    WidgetStackDots result;
    if(count<2)return result;
    const auto px=[&](int value){return MulDiv(value,static_cast<int>(dpi),96);};
    // Many in a low widget come closer to each other.
    const int room=static_cast<int>(area.bottom-area.top)-2*px(stackDotEdge),size=std::max(2,px(stackDotSize));
    const int pitch=std::clamp((room-size)/count,1,std::max(1,px(stackDotPitch)));
    const int dot=std::min(size,std::max(1,pitch-1)),high=pitch*count+size-dot,wide=size+px(stackDotEdge);
    const LONG right=area.right-px(stackDotEdge),top=area.top+(static_cast<int>(area.bottom-area.top)-high)/2;
    result.plate={right-wide,top,right,top+high};
    const LONG left=right-wide+(wide-dot)/2,first=top+(high-(pitch*(count-1)+dot))/2;
    for(int i=0;i<count;++i)result.dots.push_back({left,first+i*pitch,left+dot,first+i*pitch+dot});
    return result;
}
// The dot that a press at a point is for: the nearest within the plate and a little around it.
inline std::optional<int> stackDotAt(const RECT& area,int count,unsigned dpi,POINT at) {
    const auto marks=stackDots(area,count,dpi);
    const int around=MulDiv(stackDotEdge,static_cast<int>(dpi),96);
    if(marks.dots.empty()||at.x<marks.plate.left-around||at.x>=area.right||at.y<marks.plate.top||at.y>=marks.plate.bottom)
        return std::nullopt;
    int best=0;
    for(int i=1;i<count;++i){
        const auto away=[&](int which){
            const auto& box=marks.dots[static_cast<size_t>(which)];
            return std::abs((box.top+box.bottom)/2-at.y);
        };
        if(away(i)<away(best))best=i;
    }
    return best;
}
}
