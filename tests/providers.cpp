#define GIGI_UI_TEST
#include "../simulator/hal.h"
#include "../src/providers.h"
#include "../src/feed_types.h"
#include "../src/tracks.h"
#include <cassert>

int main(){
    using namespace providers;
    assert(valid(settings));
    assert(interval(Traffic)==5000&&settings.idle==15);
    assert(interval(Metar)==180000&&interval(Taf)==900000&&interval(Radar)==600000);
    assert(interval(Routes)==86400000&&interval(Aircraft)==86400000);
    auto ids=chain(Traffic);
    assert(ids.ids[0]==Fi&&ids.ids[1]==Sky&&ids.ids[2]==Lol&&!ids.ids[3]);
    settings.rules[Traffic]={Sky,Lol,true,5};
    ids=chain(Traffic);
    assert(ids.ids[0]==Sky&&ids.ids[1]==Lol&&ids.ids[2]==Fi);
    settings.rules[Traffic].fallback=false;
    assert(!chain(Traffic).ids[1]);
    settings=Settings{};
    assert(!start(Geo)&&!start(Stadia)&&!start(Thunder)&&!usage.daily[Geo]);
    assert(start(Fi)&&!start(Fi));
    testClock+=101;finish(Fi,200);
    assert(stats[Fi].latency==101);
    testClock+=898;assert(!start(Fi));
    testClock++;assert(start(Fi));finish(Fi,429,600);
    assert(start(Sky));finish(Sky,200);
    testClock+=599999;assert(!start(Fi));
    testClock++;assert(start(Fi));finish(Fi,200);
    assert(!stats[Fi].errors);
    assert(start(Noaa));finish(Noaa,503);
    assert(stats[Noaa].remaining(testClock)==2000);
    testClock+=2000;assert(start(Noaa));finish(Noaa,500);
    assert(stats[Noaa].remaining(testClock)==4000);
    assert(dailyLimit(Sky)==400&&dailyLimit(Lol)==500);
    usage.daily[Sky]=398;
    assert(!start(Sky,3)&&start(Sky,2));finish(Sky,200);
    assert(!start(Sky));
    credentials.value[ClientId][0]='x';credentials.value[ClientSecret][0]='x';
    assert(dailyLimit(Sky)==4000);
    assert(start(Sky,3));finish(Sky,200);
    assert(usage.daily[Sky]==403);
    credentials.value[StadiaKey][0]='x';
    usage.monthly[Stadia]=monthlyLimit(Stadia);
    assert(!start(Stadia));
    auto now=time(nullptr);
    rollover(now+86400);assert(usage.daily[Sky]==0);
    rollover(now+32*86400);assert(usage.monthly[Stadia]==0);
    testClock=UINT32_MAX-900;
    assert(start(Lol));finish(Lol,429,3);
    testClock=2000;assert(!start(Lol));
    testClock=2100;assert(start(Lol));finish(Lol,200);
    Preferences p;
    testClock=940000;checkpoint(p);
    auto before=usage.daily[Lol];usage={};load(p);
    assert(usage.daily[Lol]==before&&before>0);
    auto first=new feeds::Result{},second=new feeds::Result{};
    first->live=true;first->count=1;first->requested=millis();
    auto &plane=first->planes[0];strcpy(plane.hex,"ABCDEF");plane.x=60;plane.y=110;
    plane.lat=50;plane.lon=1;
    tracks::accept(*first,nullptr,5000);
    testClock+=5000;*second=*first;
    second->planes[0].x=110;second->planes[0].lon=1.02;
    tracks::accept(*second,first,5000);
    assert(second->planes[0].x==60);
    testClock+=2500;assert(tracks::advance(*second)&&second->planes[0].x==85);
    assert(tracks::find(plane.hex)->count==2);
    testClock+=2500;assert(tracks::advance(*second)&&second->planes[0].x==110);
    tracks::clear();assert(!tracks::find(plane.hex));
    delete first;delete second;
    puts("Provider order, rate limits, UTC budgets, retry, rollover, tracks and interpolation passed");
}
