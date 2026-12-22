// Exercise production screen entry, rendering, touch decoding and queue handling.
#define GIGI_UI_TEST
#include "../src/main.cpp"
#include <queue>

namespace {
using S=navigation::Screen;
using E=navigation::Event;
using Machine=navigation::Machine;
std::set<Transition> expected;

// Explore the finite graph, including every distinct return context. Check
// rejected events too, and require every legal edge to have a touch/loop test.
void graphTest(){
    using Context=std::tuple<S,S,S,S>;
    std::set<Context> seen;
    std::set<S> reachable;
    std::queue<std::pair<Machine,Context>> todo;
    todo.push({Machine{},{S::Boot,S::Radar,S::Radar,S::Location}});
    unsigned cases=0;
    while(!todo.empty()){
        auto [state,context]=todo.front();todo.pop();
        if(!seen.insert(context).second)continue;
        auto [from,tab,locations,coords]=context;
        assert(state.screen()==from);
        reachable.insert(from);
        for(unsigned i=0;i<unsigned(E::Count);++i){
            auto e=E(i);
            S dest=S::Count;
            for(auto edge:navigation::graph::edges){
                if(edge.from!=from||edge.event!=e)continue;
                assert(dest==S::Count);
                dest=edge.to;
            }
            if(from==S::Airports&&e==E::Back)dest=locations;
            if(from==S::Airports&&e==E::SelectPreset)dest=tab;
            if(from==S::Coords&&e==E::Back)dest=coords;
            if(e==E::Disconnect&&navigation::needsNetwork(from))dest=S::Joining;
            auto next=state;
            ++cases;
            assert(state.target(e)==dest);
            assert(next.dispatch(e)==(dest!=S::Count));
            if(dest==S::Count){
                assert(next.screen()==from&&next.revision()==state.revision());
                continue;
            }
            assert(next.screen()==dest&&next.revision()==state.revision()+1);
            if(dest==S::Updates)assert(from==S::Settings||from==S::UpdateSettings);
            if(dest==S::UpdateSettings)assert(from==S::Updates||from==S::UpdateEntry);
            if(dest==S::UpdateEntry)assert(from==S::UpdateSettings);
            expected.emplace(from,e,dest);
            todo.push({next,{dest,(dest==S::Radar||dest==S::Weather)?dest:tab,
                e==E::Locations?from:locations,e==E::Coordinates?from:coords}});
        }
    }
    assert(reachable.size()==unsigned(S::Count));
    printf("Graph: %zu screens, %zu contexts, %u event checks\n",reachable.size(),seen.size(),cases);
}

int touches=0;
void expect(S to,int line){
    if(screen()!=to){
        fprintf(stderr,"Line %d expected screen %d, got %d\n",line,int(to),int(screen()));
        abort();
    }
    if(to==S::Weather||to==S::Radar)assert(view.weather==(to==S::Weather));
    assert(radar::watchStyle==(to==S::Weather)&&radar::isLight==light);
}
#define EXPECT(dest) expect(dest,__LINE__)
void finger(int count,int x=0,int y=0,int x2=0,int y2=0){
    auto set=[](int start,int a,int b){
        Wire.data[start]=a>>8;Wire.data[start+1]=a;
        Wire.data[start+2]=b>>8;Wire.data[start+3]=b;
    };
    Wire.data[0]=count;
    auto first=touchmap::orient({x,y},rotated),second=touchmap::orient({x2,y2},rotated);
    set(1,first.x,first.y);set(7,second.x,second.y);
    pollTouch();
}
void press(int x,int y,S to,int line){
    ++touches;
    finger(1,x,y);finger(0);
    expect(to,line);
}
#define HIT(x,y,dest) press(x,y,dest,__LINE__)
void swipe(int x,int y,int dx,int dy){
    finger(1,x,y);finger(1,x+dx,y+dy);finger(0);
}
void result(feeds::Result *r){
    xQueueSend(feeds::ready,&r,0);
    updateDesk();
}
void reply(int count,bool ok,unsigned revision){
    auto *r=new feeds::Result{};
    r->layer=feeds::Layer::Search;r->revision=revision;
    r->matches.ok=ok;r->matches.count=count;
    for(int i=0;i<count;++i){
        auto &m=r->matches.items[i];
        m.lat=40+i;m.lon=-70-i;
        strcpy(m.name,"Example");
        if(i==3){strcpy(m.code,"AMS");strcpy(m.station,"EHAM");}
    }
    result(r);
}
void edit(){
    HIT(26,22,S::Airports);HIT(110,290,S::Location);
}
void exitEditor(){
    HIT(200,20,S::Airports);HIT(200,20,S::Radar);
}
void submitted(bool airport){
    HIT(airport?180:60,125,S::Search);
    HIT(180,290,S::Search); // empty
    HIT(20,90,S::Search);HIT(180,290,S::Search); // too short
    HIT(110,252,S::Search);HIT(212,252,S::Search);
    HIT(60,90,S::Search);
    HIT(180,290,S::Results);
    feeds::View job{};
    assert(xQueueReceive(feeds::requests,&job,0));
    assert(searching&&busy&&job.airport==airport&&!strcmp(job.query,"AB")&&job.revision==view.revision);
}
void locationTest(){
    const auto cfg=updates::state.cfg;
    const auto otaDraft=updateControls::draft;
    auto pairs=updates::pairs,saves=updates::saves,requests=updates::requests;
    for(S origin:{S::Radar,S::Weather,S::Settings}){
        HIT(origin==S::Radar?40:origin==S::Weather?120:200,294,origin);
        if(origin==S::Settings)HIT(85,62,S::Airports);
        else HIT(30,18,S::Airports);
        HIT(120,288,S::Location);
        HIT(176,23,S::Airports);HIT(184,20,origin);
    }
    HIT(120,295,S::Weather);
    HIT(35,21,S::Airports);HIT(175,77,S::Weather);
    HIT(205,294,S::Settings);HIT(83,67,S::Airports);HIT(47,77,S::Weather);
    HIT(40,298,S::Radar);
    for(int i=0;i<6;++i){
        HIT(35,21,S::Airports);HIT(60+120*(i%2),80+68*(i/2),S::Radar);
        assert(config.selected==i);
    }
    HIT(29,20,S::Airports);
    HIT(127,21,S::Airports);assert(presetPage==1);
    HIT(60,79,S::Airports); // empty slot is only selectable during save
    HIT(126,21,S::Airports);HIT(186,19,S::Radar);
    edit();
    auto initial=draft;
    HIT(25,21,S::Location); // title
    HIT(175,82,S::Location); // would select GitHub in update settings
    HIT(60,123,S::Search);HIT(20,18,S::Location);
    submitted(false);
    unsigned old=view.revision;
    HIT(40,120,S::Results);HIT(185,19,S::Search);
    assert(!searching&&!busy&&queryText=="AB");
    HIT(180,290,S::Results);
    reply(2,true,old);
    assert(searching); // canceled result cannot satisfy the new search
    reply(0,false,view.revision);
    assert(!searching&&!matches.ok);
    HIT(120,210,S::Coords);HIT(20,20,S::Results); // fallback returns to its parent
    HIT(180,20,S::Search);HIT(20,20,S::Location);
    submitted(true);reply(0,true,view.revision);
    HIT(120,210,S::Coords);HIT(210,300,S::Location);
    submitted(true);
    finger(1,50,80);reply(6,true,view.revision);finger(0);
    EXPECT(S::Results); // no hidden row selection during completion
    HIT(90,265,S::Results);assert(resultPage==1);
    HIT(90,265,S::Results);assert(resultPage==0);
    HIT(90,265,S::Results);HIT(130,87,S::Location);
    assert(draft.lat==43&&!strcmp(draft.station,"EHAM")&&!strcmp(draft.code,"AMS"));
    submitted(false);reply(1,true,view.revision);
    HIT(120,178,S::Results);HIT(120,76,S::Location);
    assert(draft.lat==40&&!strcmp(draft.station,"EHAM"));
    HIT(110,181,S::Coords);HIT(24,22,S::Location);
    HIT(115,185,S::Coords);
    HIT(210,202,S::Coords);HIT(210,300,S::Coords);assert(badNumber);
    HIT(150,243,S::Coords);HIT(150,243,S::Coords); // 99
    HIT(210,300,S::Coords);assert(badNumber&&fieldIndex==0);
    HIT(30,151,S::Coords);HIT(150,300,S::Coords);HIT(90,151,S::Coords);
    HIT(210,245,S::Coords);assert(fieldIndex==1);
    HIT(150,243,S::Coords);HIT(150,243,S::Coords);HIT(150,243,S::Coords);
    HIT(210,300,S::Coords);assert(badNumber&&fieldIndex==1);
    HIT(30,300,S::Coords);HIT(90,151,S::Coords);HIT(30,151,S::Coords);
    HIT(210,155,S::Coords);HIT(210,300,S::Location);
    assert(draft.lat==1.2&&draft.lon==-2);
    HIT(120,228,S::Station);HIT(30,20,S::Location);
    assert(!strcmp(draft.station,"EHAM"));
    HIT(120,228,S::Station);HIT(115,290,S::Station);
    HIT(30,92,S::Station);HIT(170,250,S::Station);
    for(int i:{4,6,11,11})HIT(20+i%6*40,90+i/6*40,S::Station);
    HIT(120,290,S::Location);assert(!strcmp(draft.station,"EGLL"));
    HIT(55,290,S::Radar);
    assert(temporary&&view.lat==1.2&&view.lon==-2&&config.airports[config.selected].lat==initial.lat);
    HIT(40,290,S::Radar);assert(!temporary&&view.lat==initial.lat);
    edit();
    HIT(180,290,S::Slots);
    HIT(110,290,S::Slots);
    for(int i=0;i<6;++i){
        HIT(60+120*(i%2),80+68*(i/2),S::Confirm);assert(slot==i);
        HIT(55,279,S::Slots);
    }
    HIT(200,20,S::Location);
    HIT(180,290,S::Slots);HIT(60,80,S::Confirm);HIT(180,281,S::Radar);
    assert(config.selected==0&&view.lat==initial.lat&&prefs.isKey("labels2"));
    assert(pairs==updates::pairs&&saves==updates::saves&&requests==updates::requests);
    edit();HIT(178,281,S::Slots);HIT(126,20,S::Slots);
    HIT(183,218,S::Confirm);assert(slot==11);
    HIT(178,280,S::Radar);assert(config.selected==11);
    HIT(33,22,S::Airports);HIT(131,20,S::Airports);HIT(53,78,S::Radar);
    auto same=[](const updates::Config &a,const updates::Config &b){
        return !strcmp(a.source,b.source)&&!strcmp(a.address,b.address)&&
               a.minutes==b.minutes&&a.automatic==b.automatic;
    };
    assert(same(cfg,updates::state.cfg)&&same(otaDraft,updateControls::draft));
}
void tabsTest(){
    auto *map=new feeds::Result{};
    map->layer=feeds::Layer::Map;map->complete=map->mapped=true;map->revision=mapRevision;
    result(map);
    auto *traffic=new feeds::Result{};
    traffic->layer=feeds::Layer::Traffic;traffic->count=2;traffic->live=true;
    traffic->planes[1].x=110;traffic->planes[1].y=130;traffic->revision=view.revision;
    result(traffic);
    auto *weather=new feeds::Result{};
    weather->layer=feeds::Layer::Reports;weather->revision=reportRevision;
    weather->report[0]="OBS 01 12:00 UTC";
    weather->report[4]="MVFR";
    weather->field.add("04L/22R",31);
    weather->field.add("13R/31L",121);
    weather->field.add("XX/YY",0);
    assert(weather->field.count==2);
    assert(weather->field.inUse("R04L/0700 RWY 04L CLOSED").empty());
    assert(weather->field.inUse("RMK RWY 22R IN USE")=="22R");
    assert(weather->field.inUse("RMK RWY IN USE 13R")=="13R");
    result(weather);
    for(auto category:{"VFR","MVFR","IFR","LIFR"}){
        cache[1]->report[4]=category;
        assert(!strcmp(flightCategory(),category));
    }
    cache[1]->report[0]="OLD 01 12:00 UTC";
    assert(!strcmp(flightCategory(),"N/A"));
    cache[1]->report[0]="OBS 01 12:00 UTC";
    auto &plane=traffic->planes[1];
    strcpy(plane.id,"TEST1");strcpy(plane.hex,"ABCDEF");
    plane.lat=52;plane.lon=-3;
    auto answer=[](bool ok){
        auto *response=new feeds::Result{};
        response->layer=feeds::Layer::Journey;response->revision=view.revision;
        response->trip={{{53,-6},"EIDW","DUB","Dublin"},{{51,0},"EGLL","LHR","London"},ok};
        result(response);
    };
    auto picture=[](unsigned version,bool ok){
        auto *response=new feeds::Result{};
        response->layer=feeds::Layer::Photo;response->revision=version;
        response->photoReady=ok;response->photoW=200;response->photoH=122;
        result(response);
    };
    HIT(110,130,S::Radar);HIT(45,241,S::Aircraft);assert(selected==1);
    auto stale=view.revision;
    HIT(90,240,S::Aircraft);HIT(193,21,S::Radar);
    picture(stale,true);assert(!aircraft::photo&&!busy);EXPECT(S::Radar);
    HIT(90,240,S::Aircraft);
    answer(false);picture(view.revision,false);
    HIT(100,233,S::Aircraft);assert(!aircraft::photo);
    HIT(194,20,S::Radar);
    testClock+=181000;
    HIT(110,130,S::Radar);HIT(45,241,S::Aircraft);answer(true);
    assert(!strcmp(aircraft::city(aircraft::trip.origin),"Dublin"));
    strcpy(aircraft::trip.destination.name,"Heathrow");
    strcpy(aircraft::trip.destination.city,"London");
    assert(!strcmp(aircraft::city(aircraft::trip.destination),"London"));
    HIT(100,230,S::Route);
    picture(view.revision,true);EXPECT(S::Route);
    auto *tiles=new feeds::Result{};
    tiles->revision=mapRevision;tiles->layer=feeds::Layer::RouteMap;
    result(tiles);assert(aircraft::chart);
    HIT(200,20,S::Aircraft);assert(aircraft::photo&&!aircraft::chart);
    HIT(200,20,S::Radar);
    HIT(110,130,S::Radar);HIT(45,241,S::Aircraft);assert(!aircraft::pending);
    auto disconnect=[](){
        WiFi.connected=false;updateNetwork();EXPECT(S::Joining);
        updateNetwork();EXPECT(S::Radar);
    };
    disconnect();
    HIT(90,240,S::Aircraft);HIT(100,230,S::Route);
    auto revision=mapRevision;
    disconnect();
    tiles=new feeds::Result{};
    tiles->revision=revision;tiles->layer=feeds::Layer::RouteMap;
    result(tiles);assert(!aircraft::chart);
    swipe(112,232,36,0);assert(selected==0);
    swipe(112,232,-36,0);assert(selected==1);
    swipe(112,232,36,0);assert(selected==0);
    swipe(112,232,0,-55);EXPECT(S::Weather);
    HIT(27,104,S::Weather);assert(reportPage==1);
    HIT(190,67,S::Weather);assert(runwayIndex==1);
    HIT(190,67,S::Weather);assert(runwayIndex==0);
    HIT(189,245,S::Weather);assert(reportPage==2);
    HIT(104,241,S::Weather);assert(reportPage==1);
    HIT(34,241,S::Weather);assert(reportPage==0);
    cache[1]->report[12]="12:00 UTC";
    cache[1]->report[3]="TAF TEMPO TEMPO TEMPO TEMPO TEMPO TEMPO";
    displayFrame();
    HIT(201,21,S::Weather);assert(reportPage==pageCount-1);
    HIT(189,245,S::Weather);assert(reportPage==2);
    HIT(201,21,S::Weather);assert(reportPage==3);
    HIT(201,21,S::Weather);assert(reportPage==2);
    HIT(34,241,S::Weather);assert(reportPage==0);
    swipe(140,184,-60,0);assert(reportPage==1);
    swipe(140,184,60,0);assert(reportPage==0);
    HIT(115,286,S::Weather);assert(reportPage==0);
    swipe(112,100,0,45);EXPECT(S::Radar);
    double lon=view.lon;
    swipe(100,120,40,0);assert(view.lon!=lon);
    HIT(40,290,S::Radar);assert(view.lon==lon);
    int zoom=view.zoom;
    HIT(138,22,S::Radar);assert(view.zoom==zoom+1);
    HIT(90,22,S::Radar);assert(view.zoom==zoom);
    finger(2,90,120,160,120);finger(2,60,120,200,120);finger(0);
    assert(view.zoom==zoom+1);
    finger(2,60,120,200,120);finger(2,90,120,160,120);finger(0);
    assert(view.zoom==zoom);
    bool rain=config.rain;
    HIT(198,24,S::Radar);assert(config.rain!=rain&&!flightCategory()[0]);
    HIT(40,290,S::Radar);HIT(120,290,S::Weather);HIT(40,290,S::Radar);
    HIT(200,290,S::Settings);HIT(200,290,S::Settings);
    HIT(115,150,S::Settings);assert(config.units==1);
    HIT(115,174,S::Settings);assert(light);
    swipe(176,20,-72,0);EXPECT(S::Settings);
    HIT(40,290,S::Radar);
}
void airportTest(){
    EXPECT(S::Radar);
    const auto home=view;
    const int preset=config.selected;
    releaseFrame(0);releaseFrame(1);
    // A settled map and completed reports can request nearby airports, even
    // with no ADS-B results. An inspected station never becomes a new preset.
    testClock+=16000;
    auto *map=new feeds::Result{};
    map->layer=feeds::Layer::Map;map->complete=map->mapped=true;map->revision=mapRevision;
    result(map);
    assert(pins.count==1&&pins.items[0].x==120&&pins.items[0].y==132);
    auto *weather=new feeds::Result{};
    weather->layer=feeds::Layer::Reports;weather->revision=reportRevision;
    result(weather);
    feeds::View job{};
    assert(xQueueReceive(feeds::reportRequests,&job,0)&&job.nearbyOnly);
    auto *stations=new feeds::Result{};
    stations->layer=feeds::Layer::Nearby;stations->revision=job.revision;stations->requested=job.requested;
    auto &list=stations->nearby;
    list.area=feeds::Bounds::around(job,true);list.valid=true;list.count=3;
    list.items[0]={40.69,-74.1745,"KEWR"};
    list.items[1]={40.6901,-74.1745,"KEWR"}; // duplicate
    list.items[2]={52.31,4.7683,"EHAM"};     // outside this map
    result(stations);
    assert(pins.count==2);
    auto pin=pins.items[1];
    assert(!strcmp(pin.code,"KEWR")&&pin.label.w>0);
    assert(!pin.label.overlaps(pins.items[0].symbol()));
    assert(!pin.label.overlaps(pins.items[0].label));
    uint32_t previous=reportRevision;
    HIT(pin.label.x+pin.label.w/2,pin.label.y+10,S::Weather);
    assert(!strcmp(weatherCode(),"KEWR")&&!cache[1]);
    assert(xQueueReceive(feeds::reportRequests,&job,0)&&!job.nearbyOnly);
    assert(job.lat==pin.lat&&job.lon==pin.lon&&!strcmp(job.station,"KEWR"));
    auto *stale=new feeds::Result{};
    stale->layer=feeds::Layer::Reports;stale->revision=previous;
    result(stale);assert(!cache[1]);
    HIT(26,22,S::Airports);HIT(210,20,S::Weather);
    assert(!strcmp(weatherCode(),"KEWR"));
    swipe(112,100,0,45);EXPECT(S::Radar);
    assert(!strcmp(weatherCode(),home.station)&&config.selected==preset);
    assert(view.lat==home.lat&&view.lon==home.lon&&view.zoom==home.zoom&&background==map);
    HIT(pin.x,pin.y,S::Weather);HIT(200,290,S::Settings);
    assert(!inspected.code[0]);HIT(40,290,S::Radar);
    HIT(pin.x,pin.y,S::Weather);
    WiFi.connected=false;updateNetwork();EXPECT(S::Joining);
    assert(!inspected.code[0]);updateNetwork();EXPECT(S::Radar);
    auto *traffic=new feeds::Result{};
    traffic->layer=feeds::Layer::Traffic;traffic->count=2;traffic->revision=view.revision;
    traffic->planes[1].x=pin.x;traffic->planes[1].y=pin.y;
    result(traffic);
    HIT(pin.x,pin.y,S::Radar);assert(selected==1);
    assert(pins.items[1].label.w);
    auto label=pins.items[1].label;
    HIT(label.x+label.w/2,label.y+10,S::Weather);
    HIT(35,292,S::Radar);
    HIT(139,20,S::Radar);
    assert(!pins.count); // no stale touch targets while zooming
    HIT(pin.x,pin.y,S::Radar);
    HIT(91,20,S::Radar);
}
void displayTest(){
    HIT(200,290,S::Settings);
    HIT(104,249,S::Providers);
    HIT(85,65,S::ProviderEdit);
    HIT(100,67,S::ProviderEdit);assert(providers::rule(providers::Traffic).first==providers::Sky);
    HIT(110,290,S::ProviderStatus);HIT(40,190,S::ProviderKey);
    HIT(40,90,S::ProviderKey);HIT(190,20,S::ProviderStatus);assert(!sources::input[0]);
    HIT(190,190,S::ProviderKey);HIT(190,295,S::ProviderStatus);
    HIT(195,20,S::ProviderEdit);HIT(195,20,S::Providers);
    HIT(170,295,S::Providers);HIT(80,125,S::ProviderEdit);
    HIT(120,290,S::ProviderStatus);HIT(100,295,S::ProviderStatus);
    assert(sources::source==providers::Stadia);
    HIT(190,20,S::ProviderEdit);HIT(187,21,S::Providers);HIT(187,21,S::Settings);
    HIT(125,211,S::Panel);
    HIT(79,156,S::Panel);assert(!inverted);
    HIT(120,205,S::Panel);assert(rotated);
    HIT(120,251,S::Calibration);HIT(43,225,S::Panel);
    HIT(120,251,S::Calibration);HIT(168,222,S::Calibration);
    assert(calibration::phase==calibration::Reset);
    HIT(166,212,S::Panel);
    HIT(120,251,S::Calibration);
    for(auto p:touchmap::corners)HIT(p.x,p.y,S::Calibration);
    HIT(120,160,S::Calibration);assert(calibration::phase==calibration::Review);
    HIT(120,270,S::Calibration);assert(calibration::step==0);
    for(auto p:touchmap::corners)HIT(p.x,p.y,S::Calibration);
    for(int i=0;i<3;i++)HIT(65,110,S::Calibration);
    assert(calibration::phase==calibration::Retry);
    HIT(183,220,S::Calibration);
    for(auto p:touchmap::corners)HIT(p.x,p.y,S::Calibration);
    HIT(120,160,S::Calibration);
    storageFailure=true;HIT(180,214,S::Calibration);storageFailure=false;
    assert(calibration::phase==calibration::StorageError);
    HIT(183,220,S::Calibration);
    for(auto p:touchmap::corners)HIT(p.x,p.y,S::Calibration);
    HIT(120,160,S::Calibration);HIT(175,213,S::Panel);
    assert(prefs.isKey("touch"));
    HIT(120,205,S::Panel);assert(!rotated);
    HIT(187,21,S::Settings);
    HIT(40,290,S::Radar);
}
void updateTest(){
    HIT(200,290,S::Settings);HIT(182,20,S::Updates);
    auto pairs=updates::pairs;
    HIT(125,100,S::Updates);assert(updates::pairs==pairs+1);
    HIT(185,285,S::UpdateSettings);HIT(204,20,S::Updates);
    HIT(60,285,S::UpdateSettings);
    HIT(119,74,S::UpdateSettings);HIT(115,126,S::UpdateEntry);
    assert(updateControls::entry=="https://");
    HIT(205,20,S::UpdateEntry);HIT(30,20,S::UpdateSettings);
    assert(!strcmp(updateControls::draft.address,"https://"));
    HIT(188,74,S::UpdateSettings);HIT(115,295,S::UpdateSettings);
    HIT(115,126,S::UpdateEntry);
    HIT(20,88,S::UpdateEntry);HIT(140,250,S::UpdateEntry);HIT(60,88,S::UpdateEntry);
    HIT(182,289,S::UpdateSettings);
    assert(!strcmp(updateControls::draft.address,"a/b"));
    HIT(120,223,S::UpdateSettings);assert(!updateControls::draft.automatic);
    HIT(111,179,S::UpdateEntry);
    for(int i=0;i<5;i++)HIT(50,90,S::UpdateEntry);
    HIT(110,290,S::UpdateEntry); // 11111 exceeds the maximum
    HIT(205,20,S::UpdateEntry);HIT(40,93,S::UpdateEntry);HIT(110,290,S::UpdateSettings);
    HIT(120,223,S::UpdateSettings);assert(updateControls::draft.automatic);
    storageFailure=true;HIT(110,287,S::UpdateSettings);storageFailure=false;
    HIT(110,287,S::Updates);assert(updates::saves==1);
    HIT(176,285,S::Updates);assert(updates::job==updates::Job::Check);
    updates::job=updates::Job::Idle;
    finger(1,176,285);updates::state.candidate=6;updateScreen();finger(0);
    assert(updates::job==updates::Job::Idle);
    updates::state.candidate=7;
    HIT(176,285,S::Updates);assert(updates::job==updates::Job::Idle);
    HIT(176,285,S::Updates);assert(updates::job==updates::Job::Install);
    updates::job=updates::Job::Idle;
    HIT(50,290,S::UpdateSettings);HIT(42,72,S::UpdateSettings);
    HIT(200,20,S::Updates);assert(updates::state.cfg.minutes==1);
    HIT(186,19,S::Settings);HIT(42,290,S::Radar);
}

void wifiTest(){
    HIT(200,290,S::Settings);HIT(91,105,S::Online);
    HIT(195,22,S::Settings);HIT(91,105,S::Online);
    HIT(110,287,S::Forget);HIT(50,290,S::Online);
    HIT(112,230,S::Scan);updateNetwork();EXPECT(S::List);
    HIT(179,22,S::Scan);updateNetwork();EXPECT(S::List);
    HIT(34,290,S::Joining);HIT(120,278,S::Scan);updateNetwork();
    HIT(100,74,S::Open);HIT(50,290,S::List);
    HIT(100,74,S::Open);HIT(171,290,S::Joining);
    WiFi.connected=false;testClock+=18001;updateNetwork();EXPECT(S::Failed);
    HIT(171,290,S::Joining);WiFi.connected=false;testClock+=18001;updateNetwork();
    HIT(51,290,S::Scan);updateNetwork();EXPECT(S::List);
    for(int i=0;i<4;i++)networks.push_back({"Test",-50,WIFI_AUTH_SECURED});
    HIT(201,290,S::List);assert(page==1);
    HIT(42,290,S::List);assert(page==0);
    HIT(130,123,S::Keys);HIT(27,20,S::List);
    HIT(130,123,S::Keys);HIT(188,290,S::Keys);
    HIT(201,24,S::Keys);assert(revealed);
    HIT(20,290,S::Keys);HIT(90,290,S::Keys);HIT(20,290,S::Keys);
    for(int i=0;i<8;i++)HIT(20,90,S::Keys);
    HIT(180,290,S::Joining);WiFi.connected=false;testClock+=18001;updateNetwork();
    HIT(182,290,S::Keys);HIT(180,290,S::Joining);
    updateNetwork();EXPECT(S::Radar);
    HIT(200,290,S::Settings);HIT(95,105,S::Online);HIT(120,290,S::Forget);
    storageFailure=true;HIT(180,290,S::Forget);storageFailure=false;
    HIT(180,290,S::Scan);updateNetwork();EXPECT(S::List);
    HIT(37,290,S::List);assert(!prefs.demo);
    HIT(91,75,S::Open);HIT(182,290,S::Joining);updateNetwork();EXPECT(S::Radar);
}
void dropConnection(){
    // Release on the reconnected screen must not turn a held touch into a tap.
    finger(1,182,290);
    WiFi.connected=false;updateNetwork();EXPECT(S::Joining);
    updateNetwork();EXPECT(S::Radar);finger(0);EXPECT(S::Radar);
    assert(!searching&&!dragging);
}
void disconnectTest(){
    dropConnection();
    HIT(110,290,S::Weather);dropConnection();
    HIT(200,290,S::Settings);dropConnection();
    HIT(200,290,S::Settings);HIT(110,104,S::Online);dropConnection();
    HIT(200,290,S::Settings);HIT(110,104,S::Online);HIT(115,291,S::Forget);dropConnection();
    HIT(200,290,S::Settings);HIT(103,211,S::Panel);dropConnection();
    HIT(200,290,S::Settings);HIT(103,211,S::Panel);HIT(115,252,S::Calibration);dropConnection();
    for(int depth=0;depth<3;depth++){
        HIT(200,290,S::Settings);HIT(175,20,S::Updates);
        if(depth)HIT(55,280,S::UpdateSettings);
        if(depth==2)HIT(115,125,S::UpdateEntry);
        dropConnection();
    }
    for(int depth=0;depth<4;depth++){
        HIT(200,290,S::Settings);HIT(99,248,S::Providers);
        HIT(170,295,S::Providers);
        if(depth>0)HIT(70,124,S::ProviderEdit);
        if(depth>1)HIT(110,290,S::ProviderStatus);
        if(depth>2)HIT(100,193,S::ProviderKey);
        dropConnection();
    }
    HIT(27,20,S::Airports);dropConnection();
    edit();dropConnection();
    edit();HIT(63,125,S::Search);dropConnection();
    edit();submitted(false);auto canceled=view.revision;dropConnection();
    reply(2,true,canceled);EXPECT(S::Radar);
    edit();HIT(103,181,S::Coords);dropConnection();
    edit();HIT(110,229,S::Station);dropConnection();
    edit();HIT(178,281,S::Slots);dropConnection();
    edit();HIT(178,281,S::Slots);HIT(51,80,S::Confirm);dropConnection();
    edit();exitEditor();
}
}
int main(){
    graphTest();
    route::Journey pacific={{{37,179},"TEST","AAA","A"},{{37,-179},"DEMO","BBB","B"},true};
    assert(route::plausible(pacific,{37,180}));
    assert(!route::plausible(pacific,{12,5}));
    route::Overview test;test.fit(pacific,{37.1,180});
    assert(test.zoom>=6&&abs(test.aircraft.x-120)<=1);
    for(auto at:test.points)assert(at.x>=0&&at.x<240&&at.y>=radar::top&&at.y<radar::mapEnd);
    route::Journey vertical={{{50,9},"TEST","AAA","A"},{{42,12},"DEMO","BBB","B"},true};
    for(int step=0;step<=32;step++){
        test.fit(vertical,{50-step*.25,9+step*3./32});
        auto start=test.label(0),end=test.label(1,&start);
        for(auto box:{start,end}){
            assert(box.x>=0&&box.x+48<=240&&box.y>=radar::top&&box.y+20<=radar::mapEnd);
            assert(abs(test.aircraft.x-box.x-24)>=38||abs(test.aircraft.y-box.y-10)>=24);
        }
        assert(abs(start.x-end.x)>=48||abs(start.y-end.y)>=20);
    }
    setup();EXPECT(S::Joining);loop();EXPECT(S::Radar);
    flow=Machine{};go(E::Scan);updateNetwork();
    HIT(100,77,S::Open);HIT(180,276,S::Joining);updateNetwork();EXPECT(S::Radar);
    tabsTest();
    airportTest();
    displayTest();
    updateTest();
    locationTest(); // start with a non-default OTA draft left behind
    wifiTest();
    disconnectTest();
    for(auto [from,event,to]:expected)if(!visited.count({from,event,to}))
        fprintf(stderr,"Untested transition %d -> %d on %d\n",int(from),int(to),int(event));
    assert(expected==visited);
    printf("UI: %d taps, all %zu transitions exercised\n",touches,visited.size());
    releaseFrame(0);releaseFrame(1);
    feeds::release(aircraft::photo);
    free(preview);free(surface.pixels);
}
