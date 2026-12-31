#include "services/notice_timing.h"
#include <cstdio>
#include <type_traits>

// Latency statistics are written to the log, so they can hold numbers only.
static_assert(std::is_trivially_copyable_v<dx::LatencySummary>);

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
    {
        // The limit on reads ends a poll also between two missing IDs; the next one starts at the last find.
        IdProbe probe(41);
        for(int i=0;i<IdProbe::readLimit-1;++i)probe.found();
        probe.missed();
        check(!probe.more()&&probe.newest()==46&&probe.reads()==IdProbe::readLimit,"a miss can use up the last read");
        check(IdProbe(probe.newest()).next()==47,"the ID that was missing is asked for again");
    }
    {
        // Past two missing IDs only the list finds a notification, and reading goes on after it.
        IdProbe probe(41);
        probe.missed();probe.missed();
        check(!probe.more(),"an ID past a gap of two is out of reach");
        const auto start=probeStartAfterList(probe.newest(),44,44);
        check(IdProbe(start).next()==45,"the list arrival past the gap moves the start");
    }
    {
        // Windows hands out low IDs again while older notifications with higher ones stay listed.
        const auto start=probeStartAfterList(90,90,3);
        IdProbe probe(start);
        check(start==3&&probe.next()==4,"a reused ID is followed from the new position");
        probe.found();
        check(probe.newest()==4,"the reads go on in the reused range");
        check(probeStartAfterList(probe.newest(),90,0)==90,"a later list without arrivals moves the start back up");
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
