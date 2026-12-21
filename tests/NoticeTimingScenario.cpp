#include "services/notice_timing.h"
#include <cstdio>

namespace {
int failures{};
void check(bool ok,const char* what) {
    if(ok)return;
    ++failures;std::printf("FAILED: %s\n",what);
}
}

int main() {
    using namespace dx;
    check(noticePollInterval(0,false,false)==noticePollMs,"a user at the PC polls at the short interval");
    check(noticePollMs<=2000,"foreground polling requests a read within two seconds");
    check(noticePollInterval(noticeQuietAfterIdleMs,false,false)==noticeQuietPollMs,"an idle PC polls less often");
    check(noticePollInterval(0,true,false)==noticeQuietPollMs,"a locked or full screen PC polls less often");
    check(noticePollInterval(0,false,true)==noticeRetryPollMs,"a failed read backs off");

    NoticePollSchedule poll;
    poll.started(1000);
    check(!poll.due(1100,noticePollMs,true)&&!poll.finish(true),"an early poll does not queue a read");
    check(!poll.due(2500,noticePollMs,true)&&!poll.due(4000,noticePollMs,true),
          "busy polls do not start overlapping reads");
    check(poll.finish(true)&&!poll.finish(true),"foreground polls queue only one read");
    check(poll.due(6500,noticePollMs,false),"a slow foreground read can be followed immediately");
    poll.started(6500);
    check(!poll.due(8000,noticePollMs,true)&&!poll.due(8500,noticeQuietPollMs,true)&&!poll.finish(true),
          "going idle drops a queued foreground poll");
    check(!poll.due(20000,noticeQuietPollMs,true)&&!poll.finish(true),"idle polling waits for the next tick");
    check(!poll.due(20000,noticePollMs,true)&&!poll.finish(false),"failure or a retired listener drops the queued poll");
    poll.started(20000);
    check(!poll.due(21000,noticeRetryPollMs,false)&&poll.due(32000,noticeRetryPollMs,false),
          "the retry waits for the cooldown after a slow failure");

    LatencyWindow window;
    check(window.summary().count==0&&window.summary().max==0,"an empty window has no statistics");
    window.add(-5);
    check(window.summary().max==0,"a clock step cannot make a negative latency");
    window=LatencyWindow{};
    for(int i=1;i<=20;++i)window.add(i*100);
    const auto s=window.summary();
    check(s.count==20&&s.median==1000&&s.p95==1900&&s.max==2000,"nearest-rank median, p95 and max");
    for(int i=0;i<200;++i)window.add(7);
    check(window.summary().count==LatencyWindow::capacity&&window.summary().max==7,"old samples leave the window");
    return failures?1:0;
}
