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

    {
        IdProbe probe(41);
        check(probe.more()&&probe.next()==42,"the read starts just past the newest known ID");
        probe.missed();
        check(probe.more()&&probe.next()==43,"one missing ID is skipped");
        probe.missed();
        check(!probe.more()&&probe.newest()==41&&probe.reads()==2,"two missing IDs end the read and keep the start");
    }
    {
        IdProbe probe(41);
        probe.missed();probe.found();
        check(probe.newest()==43&&probe.next()==44,"a find after a gap moves the start past it");
        probe.found();probe.found();probe.found();probe.found();
        check(!probe.more()&&probe.reads()==IdProbe::readLimit,"a burst stops at the read limit for this poll");
        check(probe.newest()==47,"the next poll continues after the burst");
    }
    check(probeStartAfterList(90,70,0)==90,"dismissing the newest notification does not move the start back");
    check(probeStartAfterList(90,0,0)==90,"an empty list keeps the start");
    check(probeStartAfterList(90,120,0)==120,"older notifications past the start move it forward");
    check(probeStartAfterList(90,95,72)==72,"a new notification the ID read missed sets the start, also when lower");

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
