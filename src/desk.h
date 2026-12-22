// Display state belongs to loop(). The feed task can only write returned buffers.
struct Airport {double lat,lon;char code[5],station[5];};
template<size_t N> struct DisplayConfig {
    Airport airports[N];
    int selected,zoom,units;
    bool rain;
};
DisplayConfig<12> config={{{40.6413,-73.7781,"JFK","KJFK"},{52.31,4.7683,"AMS","EHAM"},
           {51.47,-.4543,"LHR","EGLL"},{41.4147,19.7206,"TIA","LATI"},
           {37.6213,-122.379,"SFO","KSFO"},{25.2532,55.3657,"DXB","OMDB"}},0,8,0,true};
feeds::View view{};
feeds::Nearby nearby{};
uint32_t nearbyAttempt=0,nearbyReceived=0,nearbyWait=0;
radar::AirportPins pins;
radar::AirportPin inspected{};
const char *weatherCode(){return inspected.code[0]?inspected.code:view.station;}
// These snapshots are owned by the UI. Map, traffic and reports can arrive in any order.
feeds::Result *cache[2]={},*background=nullptr;
uint32_t mapReceived=0,sceneChanged=0;
unsigned mapRevision=0,reportRevision=0;
bool mapping=false,fetchingWeather=false;
radar::Refresh refresh;
uint32_t received[2]={},lastAnimation=0;
int runwayIndex=0,selected=0,reportPage=0,pageCount=1,slot;
bool busy=false,initialized=false,dragging=false;
String stationEdit;
char locationNames[12][26]={};
// Keep storage indices stable when the locally imported group is shown first.
int presetPage=0,firstGroup=0;
int presetStart(){return (presetPage^firstGroup)*6;}
bool temporary=false;
String currentLabel;
void showResults();
void locationTap(int x,int y);
void location();
void startLocation();
void reviewSlot();
void stationDone();
feeds::Matches matches;
bool searching=false;
int resultPage=0;
uint16_t *preview=nullptr;
bool panPending=false;

void saveConfig(){if(storage)prefs.putBytes("display2",&config,sizeof config);}
void loadPresets(){
    if(!storage)return;
#ifdef __EMSCRIPTEN__
    const auto defaults=config;
#endif
    DisplayConfig<6> previous{};
    bool restored=false;
    // Leave the previous layout available for an OTA rollback.
    if(prefs.getBytesLength("display2")==sizeof config)
        restored=prefs.getBytes("display2",&config,sizeof config)==sizeof config;
    if(!restored&&prefs.getBytesLength("display")==sizeof previous&&
       prefs.getBytes("display",&previous,sizeof previous)==sizeof previous){
        std::copy_n(previous.airports,6,config.airports);
        config.selected=previous.selected;config.zoom=previous.zoom;
        config.units=previous.units;config.rain=previous.rain;
        restored=true;
    }
    if(prefs.getBytesLength("labels2")==sizeof locationNames)
        prefs.getBytes("labels2",locationNames,sizeof locationNames);
    else if(prefs.getBytesLength("labels")==sizeof locationNames/2)
        prefs.getBytes("labels",locationNames,sizeof locationNames/2);
#ifdef __EMSCRIPTEN__
    firstGroup=localAirportsFirst();
    // Refresh only unchanged local imports. Never replace a manually edited slot.
    bool added=false;
    Airport selectedBefore{};
    if(config.selected>=6&&config.selected<12)selectedBefore=config.airports[config.selected];
    for(int i=0;i<12;i++){
        auto &a=config.airports[i];
        Airport incoming{},prior=defaults.airports[i];
        char label[26]{},oldLabel[26]{};
        if(!readLocalAirport(i/6,i%6,label,incoming.station,&incoming.lat,&incoming.lon))continue;
        if(a.station[0]){
            if(i>=6){
                if(!readLocalAirport(2,i-6,oldLabel,prior.station,&prior.lat,&prior.lon))continue;
                strcpy(prior.code,prior.station);
            }
            if(strcmp(a.station,prior.station)||strcmp(a.code,prior.code)||
               strcmp(locationNames[i],oldLabel)||a.lat!=prior.lat||a.lon!=prior.lon)continue;
            if(!strcmp(label,oldLabel)&&!strcmp(a.station,incoming.station)&&
               a.lat==incoming.lat&&a.lon==incoming.lon)continue;
        }
        a=incoming;strcpy(a.code,a.station);strcpy(locationNames[i],label);added=true;
    }
    if(added){
        if(!restored&&config.airports[6].station[0])config.selected=6;
        if(selectedBefore.station[0])for(int i=6;i<12;i++)
            if(!strcmp(config.airports[i].station,selectedBefore.station))config.selected=i;
        prefs.putBytes("labels2",locationNames,sizeof locationNames);
        saveConfig();
    }
#endif
    if(config.selected<0||config.selected>=12||!config.airports[config.selected].station[0])config.selected=0;
    presetPage=firstGroup?0:config.selected/6;
}
void centerAirport(){
    const auto &a=config.airports[config.selected];
    temporary=false;currentLabel=locationNames[config.selected];
    view.lat=a.lat;view.lon=a.lon;
    strcpy(view.code,a.code);strcpy(view.station,a.station);
    view.zoom=config.zoom;
}
void releaseFrame(int tab){
    feeds::release(cache[tab]);
    if(!tab&&busy&&!searching){view.revision++;busy=false;}
    if(tab){runwayIndex=0;reportPage=0;reportRevision++;fetchingWeather=false;}
    else{
        selected=0;tracks::moving=0;pins.count=0;
        feeds::release(background);
        mapRevision++;mapping=false;sceneChanged=millis();
    }
}
void loading(){
    ui.box(0,0,240,radar::navY,navy);
    ui.airportTitle(view.weather?weatherCode():view.code);
    ui.text(150,16,"SYNCING",radar::green,3);
    for(int r:{17,32,47})ui.circle(120,116,r,radar::line);
    ui.box(68,116,104,1,radar::line);ui.box(120,64,1,104,radar::line);
    float angle=(millis()%2400)*PI/1200;
    for(int i=0;i<10;i++){
        float a=angle-i*.047f;
        for(int r=0;r<=47;r++)
            ui.box(120+roundf(r*cosf(a)),116+roundf(r*sinf(a)),2,2,ui.mix(navy,mint,15-i));
    }
    ui.circle(140,90,3,mint,true);ui.circle(94,128,2,radar::cyan,true);
    ui.centered(120,196,view.weather?"Loading weather":"Loading radar",radar::ink,2);
    ui.centered(120,222,time(nullptr)<1700000000?"Synchronizing clock":"Receiving live data",muted);
    ui.nav(view.weather?1:0);
}
const char *flightCategory(){
    if(!config.rain)return "";
    if(!cache[1])return "WX ...";
    const auto &lines=cache[1]->report;
    if(lines[0].rfind("OBS ",0)!=0)return "N/A";
    const auto &cat=lines[4];
    if(cat=="VFR"||cat=="MVFR"||cat=="IFR"||cat=="LIFR")return cat.c_str();
    return "N/A";
}
void projectAirports(){
    pins.count=0;
    if(!background||!background->mapped)return;
    int world=256<<view.zoom;
    int left=lround((view.lon+180)*world/360)-120;
    int north=lround(route::Overview::mercator(view.lat)*world)-radar::centerY;
    auto add=[&](double lat,double lon,const char *code){
        if(pins.count==5||strlen(code)!=4)return;
        int x=(lround((lon+180)*world/360)-left+world)%world;
        if(x<10||x>230)return;
        int y=lround(route::Overview::mercator(lat)*world)-north;
        if(y<radar::top+10||y>radar::mapEnd-21||pins.overlaps({x-12,y-12,24,24}))return;
        for(int i=0;i<pins.count;i++)if(!strcmp(code,pins.items[i].code))return;
        auto &pin=pins.items[pins.count++];
        pin.lat=lat;pin.lon=lon;pin.x=x;pin.y=y;pin.label={};
        strcpy(pin.code,code);
    };
    // A city or arbitrary coordinate can use a distant weather station.
    // Only plot presets that identify the airport itself.
    for(int i=0;i<12;i++){
        int index=(config.selected+i)%12;
        const auto &a=config.airports[index];
        bool factory=!locationNames[index][0]&&strlen(a.code)==3&&strcmp(a.code,"PIN");
        if(factory||!strcmp(a.code,a.station))
            add(a.lat,a.lon,a.station);
    }
    for(int i=0;i<nearby.count;i++){
        const auto &a=nearby.items[i];
        add(a.lat,a.lon,a.code);
    }
}
void displayFrame(){
    auto front=cache[view.weather];
    if(!front&&(view.weather||(!background&&!panPending))){
        loading();
        if(!view.weather){
            ui.box(0,0,240,radar::top,navy);
            ui.header(view.code,flightCategory(),view.zoom);
            ui.box(0,radar::top,240,26,navy);
        }
    }else if(view.weather){
        pageCount=ui.reports(weatherCode(),reportPage,front->report,front->field,runwayIndex,inspected.code[0]);
        reportPage=std::min(reportPage,pageCount-1);
    }else{
        if(background||panPending)memcpy(surface.pixels+radar::top*240,background?background->map:preview,radar::mapPixels*2);
        else ui.box(0,radar::top,240,radar::mapH,radar::panel);
        if(front&&front->count&&front->live)tracks::draw(ui,front->planes[selected].hex,{view.lat,view.lon},view.zoom);
        projectAirports();
        ui.draw(view.code,front?front->planes:nullptr,front?front->count:0,selected,front&&front->live,
            flightCategory(),background&&background->mapped,
            view.zoom,mapping||!background,!front,refresh.limited(millis()),background?background->mapCredit:"",
            config.rain?(background?background->wx:"..."):"",&pins);
    }
    flushDisplay();
}
void requestFrame(){
#ifndef __EMSCRIPTEN__
    if(updates::job!=updates::Job::Idle)return;
#endif
    const uint32_t now=millis();
    view.rain=config.rain;view.units=config.units;view.light=light;
    // Coalesce successive zoom steps. The shifted preview stays on screen.
    if(!view.weather&&sceneChanged&&now-sceneChanged<125)return;
    uint32_t mapWait=providers::interval(config.rain?providers::Radar:providers::Maps);
    if(background&&!background->mapped)mapWait=30000;
    else if(background&&config.rain&&!strcmp(background->wx,"N/A"))mapWait=60000;
    const bool needMap=!background||now-mapReceived>=mapWait;
    if(!view.weather&&!mapping&&needMap){
        feeds::View job=view;
        job.requested=now;job.revision=++mapRevision;
        mapping=true;xQueueOverwrite(feeds::mapRequests,&job);
    }
    if(!fetchingWeather&&(!cache[1]||now-received[1]>=(cache[1]->reportWait?cache[1]->reportWait:180000u))){
        feeds::View job=view;
        if(inspected.code[0]){
            strcpy(job.station,inspected.code);job.lat=inspected.lat;job.lon=inspected.lon;
        }
        job.requested=now;job.revision=++reportRevision;
        fetchingWeather=true;xQueueOverwrite(feeds::reportRequests,&job);
    }
    // Give reports and tiles priority. A weather request can replace this job.
    if(!view.weather&&!mapping&&background&&background->mapped&&!dragging&&!fetchingWeather&&
       now-sceneChanged>=800&&now-nearbyAttempt>=nearbyWait&&
       (!nearby.valid||now-nearbyReceived>=21600000u||!nearby.area.contains(feeds::Bounds::around(view,false)))){
        feeds::View job=view;
        job.requested=nearbyAttempt=now;nearbyWait=15000;
        job.nearbyOnly=true;job.revision=providers::generation;
        xQueueOverwrite(feeds::reportRequests,&job);
    }
    if(busy||searching)return;
    if(!refresh.due(now,received[0],!view.weather,cache[0]!=nullptr,providers::interval(providers::Traffic),providers::settings.idle*1000u))return;
    refresh.holdMs=0;
    view.revision++;busy=true;
    feeds::View job=view;
    job.requested=now;
    xQueueOverwrite(feeds::requests,&job);
}
void refreshMap(bool pan=false){
    panPending=pan;
    releaseFrame(0);
    requestFrame();displayFrame();
}
void startDesk(){
    if(!initialized){
        loadPresets();
#ifndef GIGI_SIMULATOR
        if(storage&&prefs.isKey("osmhost"))feeds::searchHost=prefs.getString("osmhost","nominatim.openstreetmap.org");
#endif
        if(!feeds::begin()){ui.centered(120,179,"Memory unavailable",radar::amber,2);flushDisplay();return;}
        preview=(uint16_t*)ps_malloc(radar::mapPixels*2);
        initialized=true;centerAirport();refresh.interact(millis());
    }
    configTime(0,0,"pool.ntp.org","time.google.com","time.cloudflare.com");
    requestFrame();displayFrame();
}
#include "aircraft.h"
void updateDesk(){
    if(!initialized)return;
    feeds::Result *f;
    bool redraw=false;
    while(xQueueReceive(feeds::ready,&f,0)){
        uint32_t elapsed=millis()-f->requested;
        if(f->layer==feeds::Layer::Traffic&&f->rateLimited){
            refresh.backoff(millis(),f->retrySeconds);
            Serial.printf("Traffic paused %lu seconds\n",refresh.holdMs/1000);
        }
        if(f->layer==feeds::Layer::Nearby){
            if(f->revision==providers::generation&&f->requested==nearbyAttempt){
                if(f->nearby.valid){
                    nearby=f->nearby;nearbyReceived=millis();redraw|=!view.weather;
                }else nearbyWait=60000;
            }
            feeds::release(f);
        }else if(f->layer==feeds::Layer::RouteMap){
            if(f->revision!=mapRevision||screen()!=Screen::Route){feeds::release(f);continue;}
            feeds::release(aircraft::chart);aircraft::chart=f;aircraft::drawRoute();
        }else if(f->layer==feeds::Layer::Map){
            if(f->revision!=mapRevision){feeds::release(f);continue;}
            if(background&&background->mapped&&(!f->complete||!f->mapped)){
                if(f->complete){mapping=false;mapReceived=millis();}
                feeds::release(f);continue;
            }
            feeds::release(background);background=f;panPending=false;
            mapping=!f->complete;mapReceived=millis();
            Serial.printf("Map %s | WX %s | %lu ms | PSRAM %u\n",
                f->mapped?"OK":mapping?"drawing":"partial",f->wx,elapsed,ESP.getFreePsram());
            redraw|=!view.weather;
        }else if(f->revision!=((f->layer==feeds::Layer::Metar||f->layer==feeds::Layer::Reports)?
                reportRevision:view.revision))feeds::release(f);
        else if(f->layer==feeds::Layer::Follow)aircraft::fix(f);
        else if(f->layer==feeds::Layer::Photo||f->layer==feeds::Layer::Journey)aircraft::received(f);
        else if(f->layer==feeds::Layer::Search){
            busy=false;searching=false;matches=f->matches;
            feeds::release(f);
            if(screen()==Screen::Results)showResults();
        }else if(f->layer==feeds::Layer::Traffic){
            busy=false;received[0]=f->fetched?f->fetched:millis();
            auto old=cache[0];
            String prior;
            if(old&&old->count){
                auto &p=old->planes[selected];
                prior=*p.hex?p.hex:p.id;
            }
            selected=0;
            if(!f->live&&!f->count&&old&&old->count&&millis()-old->requested<60000){
                old->live=false;feeds::release(f);f=old;
            }else{
                tracks::accept(*f,old,providers::interval(providers::Traffic));
                feeds::release(cache[0]);cache[0]=f;
            }
            for(int i=0;i<f->count;i++)if(prior==(*f->planes[i].hex?f->planes[i].hex:f->planes[i].id))selected=i;
            Serial.printf("ADS-B %d live %d | %lu ms\n",f->count,f->live,elapsed);
            redraw|=!view.weather;
        }else{
            fetchingWeather=f->layer==feeds::Layer::Metar;
            auto old=cache[1];
            if(old&&old->report[2]!="OFFLINE"&&old->report[2]!="SYNCING"&&(f->report[2]=="SYNCING"||f->report[2]=="OFFLINE")){
                f->report[2]=f->report[2]=="SYNCING"?old->report[2]:"CACHED";f->report[3]=old->report[3];
            }
            if(old&&old->report[0]!="OFFLINE"&&f->report[0]=="OFFLINE"){
                for(int i=0;i<12;i++)if(i<2||i>3)f->report[i]=old->report[i];
                f->report[0]="CACHED";
            }
            feeds::release(cache[1]);cache[1]=f;
            received[1]=f->fetched?f->fetched:millis();
            Serial.printf("Weather %s | %s | %s | %lu ms\n",weatherCode(),f->report[0].c_str(),f->report[2].c_str(),elapsed);
            redraw|=view.weather||config.rain;
        }
    }
    if(screen()==Screen::Aircraft||screen()==Screen::Route)return aircraft::follow();
    if(screen()!=Screen::Radar&&screen()!=Screen::Weather)return;
    if(cache[0]&&cache[0]->live&&millis()-received[0]>=45000){
        cache[0]->live=false;redraw|=!view.weather;
    }
    requestFrame();
    static uint32_t lastMove=0;
    if(!view.weather&&cache[0]&&cache[0]->live&&!dragging&&millis()-lastMove>=100){
        lastMove=millis();redraw|=tracks::advance(*cache[0]);
    }
    if(redraw&&!dragging)displayFrame();
    if(!cache[view.weather]&&(view.weather||!background)&&millis()-lastAnimation>=64){
        lastAnimation=millis();
        if(panPending&&!view.weather){
            ui.box(0,radar::mapEnd-2,240,2,navy);
            ui.box((millis()/6)%205,radar::mapEnd-2,35,2,mint);
            lcd.pushImage(0,radar::mapEnd-2,240,2,surface.pixels+(radar::mapEnd-2)*240);
            return;
        }
        loading();
        lcd.pushImage(0,64,240,105,surface.pixels+64*240);
    }
}
uint32_t lastUpdateDraw;
#ifndef __EMSCRIPTEN__
uint32_t shownCandidate=0;
bool shownManual=true;
#endif
void updateScreen(){
    lastUpdateDraw=millis();
    beginScreen();
    ui.text(11,14,"Updates",radar::ink,4);
    ui.button(155,0,83,44,"Back");
#ifdef __EMSCRIPTEN__
    ui.centered(120,116,"Simulator",mint,4);
    ui.centered(120,151,"On the ESP32, open",radar::ink,2);
    ui.centered(120,175,"Settings > Updates",radar::ink,2);
    ui.centered(120,199,"to pair your browser.",radar::ink,2);
    ui.button(4,262,232,54,"Configure");
#else
    auto s=updates::snapshot();
    const bool manual=!strcmp(s.cfg.source,"manual");
    if(shownCandidate!=s.candidate||shownManual!=manual)flow.invalidateTouches();
    shownCandidate=s.candidate;
    shownManual=manual;
    char line[80];
    snprintf(line,sizeof line,"Build %u    /    %s",GIGI_BUILD,updates::running->label);
    ui.centered(120,59,line,muted,3);
    ui.pill(6,76,228,112,12,radar::panel);
    ui.centered(120,95,"Open on your Wi-Fi",muted,3);
    snprintf(line,sizeof line,"http://%s",WiFi.localIP().toString().c_str());
    ui.centered(120,119,line,radar::ink,2,218);
    if(s.pin){
        unsigned left=(updates::pairingMs-uint32_t(millis()-s.pairedAt))/1000;
        snprintf(line,sizeof line,"%04u %04u",s.pin/10000,s.pin%10000);
        ui.centered(120,147,line,mint,4);
        snprintf(line,sizeof line,"Pairing code  %u:%02u",left/60,left%60);
        ui.centered(120,173,line,muted,3);
    }else ui.centered(120,156,s.trial?"Testing startup":"Tap for pairing code",mint,2);
    if(s.cfg.minutes)snprintf(line,sizeof line,"%s / every %u min",s.cfg.automatic?"Auto install":"Check",s.cfg.minutes);
    else snprintf(line,sizeof line,"Scheduled checks off");
    ui.centered(120,210,line,muted,3,226);
    if(s.progress&&updates::job!=updates::Job::Idle)snprintf(line,sizeof line,"%s %u%%",s.status,s.progress);
    else snprintf(line,sizeof line,"%s",s.status);
    ui.centered(120,237,line,mint,2,225);
    if(manual)ui.button(4,262,232,54,"Configure");
    else{
        ui.button(4,262,114,54,"Configure");
        ui.button(122,262,114,54,s.candidate?"Install":"Check",s.candidate);
    }
#endif
    flushDisplay();
}
#include "update_controls.h"
void settings(){
    beginScreen();
    ui.text(11,14,"Settings",radar::ink,4);
    ui.button(133,0,105,40,"Updates");
    ui.nav(2);
    const char *names[]={"Aviation","Metric","US"};
    auto row=[](int y,const char *label,const char *value,uint16_t color=mint){
        ui.glass(6,y+1,228,36,13,radar::panel);
        ui.text(16,y+13,label,radar::ink,3);
        ui.text(210-ui.widthOf(value,3),y+13,value,color,3);
        ui.caret(220,y+19,muted,false);
    };
    row(40,"Locations",view.station,radar::airportInk);
    row(78,"Wi-Fi",WiFi.status()==WL_CONNECTED?"Online":"Offline");
    row(116,"WX units",names[config.units]);
    row(154,"Theme",light?"Light":"Dark");
    row(192,"Display","Panel");
    row(230,"Data Providers","");
    flushDisplay();
}
#include "touch_screen.h"
void panelCheck(){
    beginScreen();
    ui.text(10,14,"Display",radar::ink,4);
    ui.button(160,0,80,45,"Done",true);
    ui.centered(120,57,light?"The background should be light":"The background should be dark",muted,3);
    const char *labels[]={"Red","Green","Blue","White"};
    uint16_t colors[]={0xf800,0x07e0,0x001f,0xffff};
    for(int i=0;i<4;i++){
        ui.pill(7+i*58,73,52,36,9,colors[i]);
        ui.centered(33+i*58,124,labels[i],radar::ink,3);
    }
    ui.button(5,138,230,46,"Invert colors");
    ui.button(5,184,230,46,"Rotate 180 degrees");
    ui.button(5,230,230,46,"Calibrate touch");
    ui.centered(120,288,background?background->mapCredit:"(c) OpenStreetMap contributors",muted);
    String sources=String("RainViewer / ")+(cache[0]?cache[0]->trafficSource:"adsb.fi")+" / NOAA";
    ui.centered(120,305,sources.c_str(),muted);
    flushDisplay();
}
void airports(){
    bool saving=screen()==Screen::Slots;
    beginScreen();
    ui.text(8,15,saving?"Save to":"Locations",radar::ink,2);
    ui.button(96,0,66,45,presetPage?"2 / 2":"1 / 2");
    ui.button(162,0,78,45,"Back");
    for(int j=0;j<6;j++){
        int i=presetStart()+j;
        auto &a=config.airports[i];
        int x=j%2*116+4,y=49+j/2*68;
        bool active=i==config.selected&&!temporary;
        ui.glass(x+3,y+3,110,62,16,active?radar::tint:radar::panel);
        if(!a.station[0]){
            ui.centered(x+58,y+34,saving?"New preset":"Empty",muted,3);continue;
        }
        ui.airportCode(x+58,y+22,a.station,false);
        if(active)ui.circle(x+16,y+17,3,mint,true);
        char coords[36];snprintf(coords,sizeof coords,"%.2f  %.2f",a.lat,a.lon);
        if(locationNames[i][0])ui.centered(x+58,y+45,fit(locationNames[i],99,3).c_str(),radar::ink,3,103);
        else ui.centered(x+58,y+45,coords,muted,1,108);
    }
    if(saving)ui.centered(120,285,"Select a preset to replace",mint,3);
    else ui.button(4,263,232,53,"Search or edit location",true);
    flushDisplay();
}
void selectSlot(){
    config.selected=slot;saveConfig();centerAirport();
    panPending=false;
    releaseFrame(0);releaseFrame(1);
    go(screen()==Screen::Confirm?Event::Replace:Event::SelectPreset);
}
void tabTap(int x){
    if(x>=160){go(Event::Settings);return;}
    bool weather=x>=80;
    if(screen()==Screen::Radar&&!weather){
        auto &a=config.airports[config.selected];
        if(temporary||a.lat!=view.lat||a.lon!=view.lon||view.zoom!=config.zoom){
            centerAirport();releaseFrame(1);refreshMap();return;
        }
    }
    if(weather)reportPage=0;
    go(weather?Event::Weather:Event::Radar);
}
void zoomMap(int step){
    if(screen()!=Screen::Radar)return;
    int z=constrain(view.zoom+step,7,14);
    if(z==view.zoom)return;
    bool pending=background&&preview;
    if(pending){
        float factor=ldexpf(1,view.zoom-z);
        for(int y=0;y<radar::mapH;y++)for(int x=0;x<240;x++){
            int u=120+int((x-120)*factor),w=radar::mapH/2+int((y-radar::mapH/2)*factor);
            preview[y*240+x]=u>=0&&u<240&&w>=0&&w<radar::mapH?background->map[w*240+u]:radar::panel;
        }
    }
    config.zoom=view.zoom=z;saveConfig();refreshMap(pending);
}
#include "location.h"
void deskTap(int x,int y){
    if(screen()==Screen::Panel){
        if(y<45&&x>=160){go(Event::Back);return;}
        if(y>=138&&y<184)inverted=!inverted;
        else if(y>=184&&y<230)rotated=!rotated;
        else if(y>=230&&y<276){go(Event::Calibrate);return;}
        else return;
        applyPanel();
        if(storage)prefs.putUChar("panel",inverted+2*rotated);
        panelCheck();return;
    }
    if(screen()==Screen::Airports||screen()==Screen::Slots){
        if(y<49){
            if(x>=162&&y<45)go(Event::Back);
            else if(x>=96&&y<45){presetPage=1-presetPage;airports();}
            return;
        }
        if(y>=253){
            if(screen()==Screen::Airports&&y>=263)go(Event::EditLocation);
            return;
        }
        slot=presetStart()+(y-49)/68*2+x/120;
        if(screen()==Screen::Slots)go(Event::PickSlot);
        else if(config.airports[slot].station[0])selectSlot();
        return;
    }
    if(y>=radar::navY){tabTap(x);return;}
    if(screen()==Screen::Settings){
        if(y<40){
            if(x>=133)go(Event::Updates);
            return;
        }
        if(y<78)go(Event::Locations);
        else if(y<116)go(Event::Wifi);
        else if(y<154){
            config.units=(config.units+1)%3;releaseFrame(1);
            if(view.weather)requestFrame();
            saveConfig();settings();
        }else if(y<192){
            light=!light;radar::theme(light);
            if(storage)prefs.putUChar("theme",light);
            releaseFrame(0);panPending=false;
            if(!view.weather)requestFrame();
            settings();
        }else if(y<230)go(Event::Display);
        else if(y<269)go(Event::Providers);
        return;
    }
    if(y<radar::top&&x<76){go(Event::Locations);return;}
    auto front=cache[view.weather];
    if(view.weather){
        if(!front)return;
        const bool local=!front->report[12].empty();
        const int reportEnd=pageCount-int(local);
        if(y>=221)reportPage=x<70?0:x<138?1:2;
        else if(!reportPage&&local&&y<42&&x>=177)reportPage=pageCount-1;
        else if(reportPage>=2&&reportPage<reportEnd&&reportEnd>3&&y<40&&x>=172)
            reportPage=reportPage+1<reportEnd?reportPage+1:2;
        else if(!reportPage&&x<120&&y>=81&&y<130)reportPage=1;
        else if(reportPage==1&&y>=42&&front->field.count>1)
            runwayIndex=(runwayIndex+1)%front->field.count;
        else return;
        displayFrame();
        return;
    }
    if(y<radar::top){
        if(x<160)zoomMap(x<118?-1:1);
        else{
            config.rain=!config.rain;saveConfig();
            // Only the map composite changes. Keep traffic, selection and tracks.
            mapRevision++;mapping=false;
            feeds::release(background);panPending=false;
            requestFrame();displayFrame();
        }
        return;
    }
    if(y>=radar::mapEnd){
        if(front&&front->count)go(Event::Aircraft);
        return;
    }
    int near=18*18,index=-1;
    if(front)for(int i=0;i<front->count;i++){
        auto &p=front->planes[i];
        int dist=sq(x-p.x)+sq(y-p.y);
        if(dist<near){near=dist;index=i;}
    }
    const auto *pin=pins.hit(x,y);
    if(pin&&near>10*10){
        reportPage=runwayIndex=0;
        if(strcmp(pin->code,view.station)||fabs(pin->lat-view.lat)>.02||fabs(pin->lon-view.lon)>.02){
            inspected=*pin;releaseFrame(1);
        }
        go(Event::Weather);return;
    }
    if(index>=0){selected=index;displayFrame();}
}
void previewPan(int dx,int dy){
    if(!preview||!background)return;
    dragging=true;
    std::fill_n(preview,radar::mapPixels,navy);
    int w=240-abs(dx);
    for(int row=std::max(0,dy);row<std::min(radar::mapH,radar::mapH+dy);row++){
        memcpy(preview+240*row+std::max(0,dx),surface.pixels+(radar::top+row-dy)*240+std::max(0,-dx),2*w);
    }
    lcd.pushImage(0,radar::top,240,radar::mapH,preview);
}
void gesture(int x,int y,int dx,int dy){
    if(abs(dx)<10&&abs(dy)<10){deskTap(x,y);return;}
    if(!view.weather&&y>=radar::top&&y<radar::mapEnd){
        double w=256<<view.zoom;
        view.lon=fmod(view.lon+540-dx*360/w,360)-180;
        view.lat=constrain(atan(sinh(asinh(tan(view.lat*DEG_TO_RAD))+dy*2*PI/w))*RAD_TO_DEG,-85.,85.);
        bool pan=preview&&background&&abs(dx)<210&&abs(dy)<140;
        if(pan){
            // Preview the shifted geography alone until traffic for the new center arrives.
            std::fill_n(preview,radar::mapPixels,navy);
            for(int j=std::max(0,dy);j<std::min(radar::mapH,radar::mapH+dy);j++)
                memcpy(preview+j*240+std::max(0,dx),background->map+(j-dy)*240+std::max(0,-dx),2*(240-abs(dx)));
        }
        refreshMap(pan);return;
    }
    if(abs(dy)>abs(dx)){
        if((view.weather&&dy>24)||(!view.weather&&dy< -24))go(view.weather?Event::Radar:Event::Weather);
    }else if(cache[view.weather]&&abs(dx)>18){
        int step=dx<0?1:-1,n=cache[view.weather]->count;
        if(view.weather)reportPage=std::max(0,std::min(pageCount-1,reportPage+step));
        else if(n)selected=(selected+step+n)%n;
        displayFrame();
    }
}
