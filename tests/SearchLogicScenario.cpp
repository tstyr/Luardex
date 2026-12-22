#include "core/common.h"
#include "services/search_logic.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {
using namespace dx;

int failures{};
void require(bool condition,const char* message) {
    if(!condition){std::fprintf(stderr,"%s\n",message);++failures;}
}

void likeIs(std::wstring_view query,const std::wstring& literal,const char* message) {
    require(fileSearchSql(query).find(L"System.FileName LIKE '%"+literal+L"%' AND ")!=std::wstring::npos,message);
}

struct Row { int kind; std::wstring target; };
}

int main() {
    require(fileSearchSql(L"a")==L"SELECT TOP 18 System.ItemNameDisplay, System.ItemUrl FROM SYSTEMINDEX "
        L"WHERE System.FileName LIKE '%a%' AND System.ItemType <> 'Directory' ORDER BY System.DateModified DESC","plain statement");
    require(fileSearchSql(L"会議_[50%]'件.txt",FileSearchMode::exact).find(
        L"System.FileName = '会議_[50%]''件.txt' AND ")!=std::wstring::npos,
        "exact matching escapes only the SQL quote and keeps punctuation literal");
    likeIs(L"O'Brien",L"O''Brien","apostrophe stays inside the literal");
    likeIs(L"my_report",L"my[_]report","underscore is literal");
    likeIs(L"50%",L"50[%]","percent is literal");
    likeIs(L"photo[1]",L"photo[[]1]","opening bracket is literal and closing bracket needs no escape");
    likeIs(L"[%_]'",L"[[][%][_]]''","adjacent metacharacters");
    likeIs(L"^a-b]",L"^a-b]","characters that are special only inside a set");
    likeIs(L"会議_メモ",L"会議[_]メモ","Japanese text passes through");

    const auto has=[](std::wstring_view query,std::wstring_view name){
        const auto terms=abbreviationTerms(query);
        return std::find(terms.begin(),terms.end(),name)!=terms.end();
    };
    require(has(L"vscode",L"Visual Studio Code"),"vscode abbreviates Visual Studio Code");
    require(has(L"VSCode",L"Visual Studio Code"),"abbreviations ignore case");
    require(has(L"vs code",L"Visual Studio Code"),"a spaced spelling reaches the same alias");
    require(has(L" v s c ",L"Visual Studio Code"),"spaces inside the query are ignored");
    require(has(L"ps",L"PowerShell")&&has(L"ps",L"Photoshop"),"an abbreviation may name several apps");
    require(has(L"taskmgr",L"タスク マネージャー"),"localized names are offered too");
    require(abbreviationTerms(L"vsco").empty(),"a partial abbreviation is only a substring search");
    require(abbreviationTerms(L"").empty()&&abbreviationTerms(L"unknown").empty(),"no alias, no extra terms");

    // Kinds and targets identify a row; names may repeat.
    const std::vector<Row> first{{0,L"app-a"},{0,L"app-b"},{1,L"ms-settings:sound"}};
    const std::vector<Row> withFiles{{0,L"app-a"},{0,L"app-b"},{1,L"ms-settings:sound"},{2,L"C:\\a.txt"}};
    require(keptRow(first,2,withFiles,true)==2,"late file rows must not move the selection");
    const std::vector<Row> moreApps{{0,L"app-new"},{0,L"app-a"},{0,L"app-b"},{1,L"ms-settings:sound"}};
    require(keptRow(first,1,moreApps,true)==2,"the selection follows its item when rows are inserted above");
    require(keptRow(first,0,moreApps,false)==0,"the default first row is not pinned");
    require(keptRow(first,0,moreApps,true)==1,"an explicitly selected first row follows its item");
    require(keptRow(first,2,std::vector<Row>{{0,L"app-a"}},true)==-1,"a vanished item must not select a replacement");
    require(keptRow(first,1,std::vector<Row>{{0,L"app-a"},{2,L"app-b"}},true)==-1,"same target of another kind is another item");
    require(keptRow(first,-1,withFiles,true)==-1,"a later refresh must not restore an unselected explicit choice");
    require(keptRow(first,3,withFiles,true)==-1,"invalid explicit selection stays unselected");
    require(keptRow(first,-1,withFiles,false)==0,"first result is selected for a new query");
    require(keptRow(first,0,std::vector<Row>{},false)==-1,"no rows means no selection");

    // Search window controls as buildTool() places them, scaled back the way child() does.
    for(const UINT dpi:{96u,120u,144u,168u,192u})for(const int percent:{80,90,100,110,120,130}){
        const UINT scaled=scaledDpi(dpi,percent);
        const auto p=[&](int value){return dip(value,scaled);};
        for(const SIZE size:{SIZE{p(668),p(488)},SIZE{p(668)-p(90),p(488)-p(70)}}){
            const int w=layoutUnits(size.cx,dpi,percent),h=layoutUnits(size.cy,dpi,percent);
            const bool edges=std::abs(p(w)-size.cx)<=2&&std::abs(p(h)-size.cy)<=2;
            const bool closeButton=p(w-50)+p(34)<=size.cx&&p(w-50)>=size.cx-p(60);
            const bool field=p(62)+p(w-126)<=size.cx-p(56);
            const bool list=p(18)+p(w-36)<=size.cx&&p(92)+p(h-144)<=size.cy-p(42);
            if(!(edges&&closeButton&&field&&list)){
                std::fprintf(stderr,"dpi %u scale %d client %ldx%ld: units %dx%d edges=%d close=%d field=%d list=%d\n",
                    dpi,percent,size.cx,size.cy,w,h,edges,closeButton,field,list);
                ++failures;
            }
        }
    }
    return failures?1:0;
}
