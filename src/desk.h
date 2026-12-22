// Display state belongs to loop(). The feed task can only write returned buffers.
struct Airport {double lat,lon;char code[5],station[5];};
struct Config {
    Airport airports[6];
    int selected,zoom,units;
    bool rain;
} config={{{40.6413,-73.7781,"JFK","KJFK"},{52.31,4.7683,"AMS","EHAM"},
           {51.47,-.4543,"LHR","EGLL"},{41.4147,19.7206,"TIA","LATI"},
           {37.6213,-122.379,"SFO","KSFO"},{25.2532,55.3657,"DXB","OMDB"}},0,8,0,true};
feeds::View view{};
// These snapshots are owned by the UI. Map, traffic and reports can arrive in any order.
feeds::Result *cache[2]={},*background=nullptr;
uint32_t mapReceived=0,sceneChanged=0;
unsigned mapRevision=0,reportRevision=0;
bool mapping=false,fetchingWeather=false;
radar::Refresh refresh;
uint32_t received[2]={},lastAnimation=0;
int selected=0,reportPage=0,pageCount=1,slot;
bool busy=false,initialized=false,savingAirport=false,fromSettings=false,dragging=false;
String stationEdit;
char locationNames[6][26]={};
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

void saveConfig(){if(storage)prefs.putBytes("display",&config,sizeof config);}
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
    if(tab){reportPage=0;reportRevision++;fetchingWeather=false;}
    else{
        selected=0;
        feeds::release(background);
        mapRevision++;mapping=false;sceneChanged=millis();
    }
}
void loading(){
    ui.box(0,0,240,266,navy);
    ui.airportTitle(view.weather?view.station:view.code);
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
void displayFrame(){
    screen=Screen::Radar;
    auto front=cache[view.weather];
    if(!front&&(view.weather||(!background&&!panPending))){
        loading();
        if(!view.weather){
            ui.header(view.code,config.rain?"...":"OFF",view.zoom);
            ui.box(0,44,240,26,navy);
        }
    }else if(view.weather){
        pageCount=ui.reports(view.station,reportPage,front->report);
        reportPage=std::min(reportPage,pageCount-1);
    }else{
        if(background||panPending)memcpy(surface.pixels+44*240,background?background->map:preview,240*164*2);
        else ui.box(0,44,240,164,radar::panel);
        ui.draw(view.code,front?front->planes:nullptr,front?front->count:0,selected,front&&front->live,
            background?background->wx:config.rain?"...":"OFF",background&&background->mapped,
            view.zoom,mapping||!background,!front,refresh.limited(millis()));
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
    const bool needMap=!background||now-mapReceived>=(!background->mapped?30000u:config.rain?180000u:604800000u);
    if(!view.weather&&!mapping&&needMap){
        feeds::View job=view;
        job.requested=now;job.revision=++mapRevision;
        mapping=true;xQueueOverwrite(feeds::mapRequests,&job);
    }
    if(!fetchingWeather&&(!cache[1]||now-received[1]>=(cache[1]->report[0]=="OFFLINE"?60000u:180000u))){
        feeds::View job=view;
        job.requested=now;job.revision=++reportRevision;
        fetchingWeather=true;xQueueOverwrite(feeds::reportRequests,&job);
    }
    if(busy||searching)return;
    if(!refresh.due(now,received[0],!view.weather,cache[0]!=nullptr))return;
    refresh.holdMs=0;
    view.revision++;busy=true;
    feeds::View job=view;
    job.requested=now;
    xQueueOverwrite(feeds::requests,&job);
}
void openTab(bool weather,bool changed=false,bool pan=false){
    if(changed||weather)panPending=pan;
    view.weather=weather;
    if(changed)releaseFrame(weather);
    requestFrame();displayFrame();
}
void startDesk(){
    if(!initialized){
        if(storage&&prefs.isKey("display")&&prefs.getBytesLength("display")==sizeof config)
            prefs.getBytes("display",&config,sizeof config);
        if(storage&&prefs.isKey("labels")&&prefs.getBytesLength("labels")==sizeof locationNames)
            prefs.getBytes("labels",locationNames,sizeof locationNames);
#ifndef __EMSCRIPTEN__
        if(storage&&prefs.isKey("osmhost"))feeds::searchHost=prefs.getString("osmhost","nominatim.openstreetmap.org");
#endif
        if(!feeds::begin()){ui.centered(120,179,"Memory unavailable",radar::amber,2);flushDisplay();return;}
        preview=(uint16_t*)ps_malloc(240*164*2);
        initialized=true;centerAirport();refresh.interact(millis());
    }
    configTime(0,0,"pool.ntp.org","time.google.com","time.cloudflare.com");
    requestFrame();displayFrame();
}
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
        if(f->layer==feeds::Layer::Map){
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
        else if(f->layer==feeds::Layer::Search){
            busy=false;searching=false;matches=f->matches;
            feeds::release(f);
            if(screen==Screen::Results)showResults();
        }else if(f->layer==feeds::Layer::Traffic){
            busy=false;received[0]=f->fetched?f->fetched:millis();
            auto old=cache[0];
            String prior=old&&old->count?old->planes[selected].id:"";
            selected=0;
            if(!f->live&&!f->count&&old&&old->count&&millis()-old->requested<60000){
                old->live=false;feeds::release(f);f=old;
            }else{
                feeds::release(cache[0]);cache[0]=f;
            }
            for(int i=0;i<f->count;i++)if(prior==f->planes[i].id)selected=i;
            Serial.printf("ADS-B %d live %d | %lu ms\n",f->count,f->live,elapsed);
            redraw|=!view.weather;
        }else{
            fetchingWeather=f->layer==feeds::Layer::Metar;
            auto old=cache[1];
            if(old&&old->report[2]!="OFFLINE"&&old->report[2]!="SYNCING"&&(fetchingWeather||f->report[2]=="OFFLINE")){
                f->report[2]=fetchingWeather?old->report[2]:"CACHED";f->report[3]=old->report[3];
            }
            if(old&&old->report[0]!="OFFLINE"&&f->report[0]=="OFFLINE"){
                for(int i=0;i<12;i++)if(i<2||i>3)f->report[i]=old->report[i];
                f->report[0]="CACHED";
            }
            feeds::release(cache[1]);cache[1]=f;
            received[1]=f->fetched?f->fetched:millis();
            Serial.printf("Weather %s | %s | %s | %lu ms\n",view.station,f->report[0].c_str(),f->report[2].c_str(),elapsed);
            redraw|=view.weather;
        }
    }
    if(screen!=Screen::Radar)return;
    if(cache[0]&&cache[0]->live&&millis()-received[0]>=45000){
        cache[0]->live=false;redraw|=!view.weather;
    }
    requestFrame();
    if(redraw&&!dragging)displayFrame();
    if(!cache[view.weather]&&(view.weather||!background)&&millis()-lastAnimation>=64){
        lastAnimation=millis();
        if(panPending&&!view.weather){
            ui.box(0,208,240,2,navy);
            ui.box((millis()/6)%205,208,35,2,mint);
            lcd.pushImage(0,208,240,2,surface.pixels+208*240);
            return;
        }
        loading();
        lcd.pushImage(0,64,240,105,surface.pixels+64*240);
    }
}
uint32_t lastUpdateDraw;
void updateScreen(){
    lastUpdateDraw=millis();
    beginScreen(Screen::Updates);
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
    if(!strcmp(s.cfg.source,"manual"))ui.button(4,262,232,54,"Configure");
    else{
        ui.button(4,262,114,54,"Configure");
        ui.button(122,262,114,54,s.candidate?"Install":"Check",s.candidate);
    }
#endif
    flushDisplay();
}
#include "update_controls.h"
void settings(){
    beginScreen(Screen::Settings);
    ui.text(11,14,"Settings",radar::ink,4);
    ui.button(133,0,105,40,"Updates");
    ui.nav(2);
    const char *names[]={"Aviation","Metric","US"};
    auto row=[](int y,const char *label,const char *value){
        ui.pill(6,y+2,228,41,9,radar::panel);
        ui.text(16,y+17,label,radar::ink,3);
        ui.text(210-ui.widthOf(value,3),y+17,value,mint,3);
        ui.caret(220,y+22,muted,false);
    };
    row(40,"Locations",view.station);
    row(85,"Wi-Fi",WiFi.status()==WL_CONNECTED?"Online":"Offline");
    row(130,"WX units",names[config.units]);
    row(175,"Theme",light?"Light":"Dark");
    row(220,"Display","Panel");
    flushDisplay();
}
#include "touch_screen.h"
void panelCheck(){
    beginScreen(Screen::Panel);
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
    ui.centered(120,288,"(c) OpenStreetMap contributors",muted);
    ui.centered(120,305,"RainViewer / ADSB.lol / NOAA",muted);
    flushDisplay();
}
void airports(bool saving){
    savingAirport=saving;
    beginScreen(Screen::Airports);
    ui.text(10,14,saving?"Choose slot":"Locations",radar::ink,4);
    ui.button(164,0,76,45,"Back");
    for(int i=0;i<6;i++){
        auto &a=config.airports[i];
        int x=i%2*116+4,y=49+i/2*68;
        bool active=i==config.selected&&!temporary;
        ui.pill(x+3,y+3,110,62,11,active?radar::tint:radar::panel);
        ui.centered(x+58,y+22,locationNames[i][0]?fit(locationNames[i],99,3).c_str():a.station,active?mint:radar::ink,2,100);
        char coords[36];snprintf(coords,sizeof coords,"%.2f  %.2f",a.lat,a.lon);
        ui.centered(x+58,y+45,coords,muted,1,108);
    }
    if(saving)ui.centered(120,285,"Select a preset to replace",mint,3);
    else ui.button(4,263,232,53,"Search or edit location",true);
    flushDisplay();
}
void selectSlot(){
    config.selected=slot;saveConfig();centerAirport();
    releaseFrame(0);releaseFrame(1);
    openTab(view.weather,true);
}
void tabTap(int x){
    if(x>=160){settings();return;}
    bool weather=x>=80;
    if(screen==Screen::Radar&&!weather&&!view.weather){
        auto &a=config.airports[config.selected];
        if(temporary||a.lat!=view.lat||a.lon!=view.lon||view.zoom!=config.zoom){
            centerAirport();releaseFrame(1);openTab(false,true);return;
        }
    }
    if(weather)reportPage=0;
    openTab(weather);
}
void zoomMap(int step){
    if(screen!=Screen::Radar||view.weather)return;
    int z=constrain(view.zoom+step,7,14);
    if(z==view.zoom)return;
    bool pending=background&&preview;
    if(pending){
        float factor=ldexpf(1,view.zoom-z);
        for(int y=0;y<164;y++)for(int x=0;x<240;x++){
            int u=120+int((x-120)*factor),w=82+int((y-82)*factor);
            preview[y*240+x]=u>=0&&u<240&&w>=0&&w<164?background->map[w*240+u]:radar::panel;
        }
    }
    config.zoom=view.zoom=z;saveConfig();openTab(false,true,pending);
}
#include "location.h"
void deskTap(int x,int y){
    if(screen==Screen::Updates){
        if(y<48&&x>=150){settings();return;}
        if(y>=262&&x<120){updateControls::open();return;}
#ifndef __EMSCRIPTEN__
        auto s=updates::snapshot();
        if(y>=262&&!strcmp(s.cfg.source,"manual")){updateControls::open();return;}
        if(y>=262)updates::request(s.candidate?updates::Job::Install:updates::Job::Check);
        else if(y>=76&&y<=188)updates::pair();
        else return;
        updateScreen();
#else
        if(y>=262)updateControls::open();
#endif
        return;
    }
    if(screen>=Screen::Location){locationTap(x,y);return;}
    if(screen==Screen::Panel){
        if(y<45&&x>=160){settings();return;}
        if(y>=138&&y<184)inverted=!inverted;
        else if(y>=184&&y<230)rotated=!rotated;
        else if(y>=230&&y<276){calibration::start();return;}
        else return;
        applyPanel();
        if(storage)prefs.putUChar("panel",inverted+2*rotated);
        panelCheck();return;
    }
    if(screen==Screen::Airports){
        if(y<49){if(x>=164){if(savingAirport)location();else if(fromSettings)settings();else displayFrame();}return;}
        if(y>=253){if(!savingAirport&&y>=263)startLocation();return;}
        slot=(y-49)/68*2+x/120;
        if(savingAirport){reviewSlot();return;}
        selectSlot();return;
    }
    if(y>=266){tabTap(x);return;}
    if(screen==Screen::Settings){
        if(y<40){
            if(x>=133){
#ifndef __EMSCRIPTEN__
                updates::pair();
#endif
                updateScreen();
            }
            return;
        }
        if(y<85){fromSettings=true;airports(false);}
        else if(y<130)online();
        else if(y<175){
            config.units=(config.units+1)%3;releaseFrame(1);
            if(view.weather)requestFrame();
            saveConfig();settings();
        }else if(y<220){
            light=!light;radar::theme(light);
            if(storage)prefs.putUChar("theme",light);
            releaseFrame(0);panPending=false;
            if(!view.weather)requestFrame();
            settings();
        }else panelCheck();
        return;
    }
    if(y<44&&x<76){fromSettings=false;airports(false);return;}
    auto front=cache[view.weather];
    if(view.weather){
        if(y>=221&&front){reportPage=(reportPage+1)%pageCount;displayFrame();}
        return;
    }
    if(y<44){
        if(x<160)zoomMap(x<118?-1:1);
        else{config.rain=!config.rain;saveConfig();openTab(false,true);}
        return;
    }
    if(!front||!front->count)return;
    if(y>=208)selected=(selected+1)%front->count;
    else{
        int near=20*20;
        for(int i=0;i<front->count;i++){
            auto &p=front->planes[i];
            int dist=sq(x-p.x)+sq(y-p.y);
            if(dist<near){near=dist;selected=i;}
        }
    }
    displayFrame();
}
void previewPan(int dx,int dy){
    if(!preview||!background)return;
    dragging=true;
    std::fill_n(preview,240*164,navy);
    int w=240-abs(dx);
    for(int row=std::max(0,dy);row<std::min(164,164+dy);row++){
        memcpy(preview+240*row+std::max(0,dx),surface.pixels+(44+row-dy)*240+std::max(0,-dx),2*w);
    }
    lcd.pushImage(0,44,240,164,preview);
}
void gesture(int x,int y,int dx,int dy){
    if(abs(dx)<10&&abs(dy)<10){deskTap(x,y);return;}
    if(!view.weather&&y>=44&&y<208){
        double w=256<<view.zoom;
        view.lon=fmod(view.lon+540-dx*360/w,360)-180;
        view.lat=constrain(atan(sinh(asinh(tan(view.lat*DEG_TO_RAD))+dy*2*PI/w))*RAD_TO_DEG,-85.,85.);
        bool pan=preview&&background&&abs(dx)<210&&abs(dy)<140;
        if(pan){
            // Preview the shifted geography alone until traffic for the new center arrives.
            std::fill_n(preview,240*164,navy);
            for(int j=std::max(0,dy);j<std::min(164,164+dy);j++)
                memcpy(preview+j*240+std::max(0,dx),background->map+(j-dy)*240+std::max(0,-dx),2*(240-abs(dx)));
        }
        openTab(false,true,pan);return;
    }
    if(abs(dy)>abs(dx)){
        if((view.weather&&dy>24)||(!view.weather&&dy< -24))openTab(!view.weather);
    }else if(cache[view.weather]&&abs(dx)>18){
        int step=dx<0?1:-1,n=cache[view.weather]->count;
        if(view.weather)reportPage=std::max(0,std::min(pageCount-1,reportPage+step));
        else if(n)selected=(selected+step+n)%n;
        displayFrame();
    }
}
