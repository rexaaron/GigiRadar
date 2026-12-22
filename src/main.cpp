#if defined(__EMSCRIPTEN__) || defined(GIGI_UI_TEST)
#define GIGI_SIMULATOR
#include "../simulator/hal.h"
#else
#include <Arduino.h>
#endif

#ifndef GIGI_QEMU
#ifndef GIGI_SIMULATOR
#include <TFT_eSPI.h>
#include <Wire.h>
#include <WiFi.h>
#include <Preferences.h>
#include "ota.h"
#endif
#include <vector>
#include <algorithm>
#include "navigation.h"
#include "providers.h"
#ifdef GIGI_UI_TEST
#include "../tests/ui_peripherals.h"
#else
#include "feeds.h"
#endif
#include "ota_config.h"
#include "calibration.h"
#include "refresh.h"
#include "tracks.h"

namespace {
TFT_eSPI lcd;
Preferences prefs;
constexpr int backlight = 45, touchReset = 18, touchAddr = 0x38;
const uint16_t &navy=radar::bg,&mint=radar::green,&muted=radar::dim;
bool light=false;
using navigation::Screen;
using navigation::Event;
navigation::Machine flow;
Screen screen(){return flow.screen();}
void go(Event event);
struct Network {String name;int signal;wifi_auth_mode_t auth;};
std::vector<Network> networks;
struct Credentials {char name[33];char password[64];};
Credentials current{};
bool storage,saved,revealed,upper,touchReady,inverted=true,rotated=false;
int page,bank;
uint32_t started;
bool retriedJoin=false;
constexpr int pageSize=4;
struct Surface {
    uint16_t *pixels;
    uint16_t readPixel(int x,int y){return pixels[y*240+x];}
    void drawPixel(int x,int y,uint16_t c){pixels[y*240+x]=c;}
} surface;
radar::Radar<Surface> ui{surface};
void applyPanel(){
    lcd.setRotation(rotated?2:0);
    lcd.invertDisplay(inverted);
    lcd.setSwapBytes(true);
    Serial.printf("Portrait %dx%d | inversion %d | rotated %d\n",lcd.width(),lcd.height(),inverted,rotated);
}
void flushDisplay(){lcd.pushImage(0,0,240,320,surface.pixels);}
void beginScreen(){
    ui.box(0,0,240,320,navy);
}
String fit(String name,int width,int scale=3){
    for(unsigned i=0;i<name.length();i++)if(uint8_t(name[i])<32||uint8_t(name[i])>126)name[i]='?';
    if(ui.widthOf(name.c_str(),scale)<=width)return name;
    while(name.length()&&ui.widthOf((name+"...").c_str(),scale)>width)name.remove(name.length()-1);
    return name+"...";
}
void online();
void keyboard(bool station=false);
char keyAt(int i,bool station);
#include "desk.h"
#include "provider_controls.h"

bool savedLogin(){
    return storage&&prefs.isKey("profile")&&prefs.getBytesLength("profile")==sizeof current
        &&prefs.getBytes("profile",&current,sizeof current)==sizeof current
        &&current.name[0]&&!current.name[32]&&!current.password[63];
}
void message(const char *title,const char *detail){
    beginScreen();
    ui.scope(21,23,mint);
    ui.text(41,17,"GigiRadar",mint,2);
    ui.centered(120,98,title,radar::ink,4,226);
    ui.centered(120,137,fit(current.name,224,2).c_str(),mint,2);
    ui.centered(120,171,detail,muted,3,226);
}
void showList(){
    beginScreen();
    ui.text(10,15,"Wi-Fi",radar::ink,4);
    ui.button(144,0,92,48,"Rescan");
    if(networks.empty())ui.centered(120,152,"No networks found",muted,2);
    for(int row=0;row<pageSize;row++){
        size_t i=page*pageSize+row;
        if(i>=networks.size())break;
        auto &net=networks[i];
        int y=50+row*53;
        ui.pill(6,y+2,228,49,10,radar::panel);
        ui.text(16,y+10,fit(net.name,168).c_str(),radar::ink,3);
        ui.text(16,y+29,net.auth==WIFI_AUTH_OPEN?"Open":"Secured",muted);
        int bars=1+(net.signal> -80)+(net.signal> -70)+(net.signal> -60);
        for(int b=0;b<4;b++)ui.box(194+8*b,y+36-5*(b+1),5,5*(b+1),b<bars?mint:radar::line);
    }
    if(page)ui.button(3,266,72,51,"Prev");
    else if(storage&&prefs.isKey("profile"))ui.button(3,266,72,51,"Saved");
    int pages=(networks.size()+pageSize-1)/pageSize;
    if(pages)ui.centered(120,291,(String(page+1)+" / "+pages).c_str(),muted,3);
    if(page+1<pages)ui.button(165,266,72,51,"Next");
    flushDisplay();
}
void scan(){
    current={};saved=false;
    WiFi.disconnect(false,true);
    WiFi.scanDelete();
    networks.clear();page=0;
    message("Scanning...","Finding 2.4 GHz networks");
    flushDisplay();
    WiFi.scanNetworks(true);
}
void finishScan(int count) {
    for (int i=0; i<count && i<255; ++i) {
        String name = WiFi.SSID(i);
        auto auth = WiFi.encryptionType(i);
        if (!name.length()) continue;
        auto same = [&](const Network &n){ return n.name == name && n.auth == auth; };
        if (std::none_of(networks.begin(), networks.end(), same))
            networks.push_back({name, WiFi.RSSI(i), auth});
    }
    WiFi.scanDelete();
    Serial.printf("Wi-Fi scan: %u networks\n", unsigned(networks.size()));
    go(Event::Scanned);
}

const char *const keys[]={"abcdefghijklmnopqrstuvwxyz","1234567890!@#$%^&*()-_+=./","[]{}<>:;,?~|`\\\"'0123456789"};
char keyAt(int i,bool station){
    char c=keys[station?0:bank][i];
    return (station||(!bank&&upper))?toupper(c):c;
}
void passwordField(){
    ui.box(0,43,240,26,navy);
    int n=strlen(current.password);
    String value;
    for(int i=0;i<n;i++)value+=revealed?current.password[i]:'*';
    while(ui.widthOf(value.c_str(),3)>192)value.remove(0,1);
    ui.text(9,51,n?value.c_str():"Password (8-63 characters)",n?radar::ink:muted,3);
    if(n)ui.text(208,51,String(n).c_str(),mint,3);
}
void keyboard(bool station){
    beginScreen();
    ui.button(1,0,62,43,"Back");
    if(station){
        ui.text(74,15,"ICAO",muted,3);
        ui.text(125,13,stationEdit.c_str(),mint,4);
        ui.centered(120,56,"Airport for this map center",muted,3);
    }else{
        ui.centered(118,21,fit(current.name,102).c_str(),mint,3);
        ui.button(174,0,66,43,revealed?"Hide":"Show");
        passwordField();
    }
    for(int i=0;i<26;i++){
        char c[]={keyAt(i,station),0};
        ui.button(i%6*40,70+i/6*40,40,40,c,false,2);
    }
    if(!station)ui.button(80,230,80,40,"Space");
    ui.button(station?80:160,230,station?160:80,40,"Delete");
    if(station)ui.button(0,270,240,50,"Save airport",stationEdit.length()==4);
    else{
        ui.button(0,270,64,50,bank?"ABC":"123");
        ui.button(64,270,68,50,bank?(bank==1?"#+=":"123"):(upper?"abc":"Shift"),upper&&!bank);
        ui.button(132,270,108,50,"Connect",strlen(current.password)>=8);
    }
    flushDisplay();
}
void join(){
    revealed=false;
    message("Connecting...","Waiting for network address");
    ui.button(5,258,230,56,"Cancel");flushDisplay();
    retriedJoin=false;started=millis();WiFi.begin(current.name,current.password);
    Serial.println("Wi-Fi connecting");
}
void online(){
    message("Connected",WiFi.localIP().toString().c_str());
    ui.button(150,0,87,46,"Done",true);
    ui.centered(120,199,saved?"Saved on this device":"Login not saved",muted);
    ui.button(5,214,230,49,"Choose network");
    ui.button(5,264,230,51,"Forget network");
    flushDisplay();
}
void keyTap(int x,int y){
    bool station=screen()==Screen::Station;
    if(y<43){
        if(x<63){
            if(station)go(Event::Back);
            else {current={};go(Event::Back);}
        }else if(!station&&x>=174){revealed=!revealed;keyboard();}
        return;
    }
    if(y<70)return;
    int n=strlen(current.password);
    if(y>=270){
        if(station){
            if(stationEdit.length()==4){
                stationDone();
            }
        }else if(x<132){
            if(x<64)bank=bank?0:1;
            else if(bank)bank=3-bank;
            else upper=!upper;
            keyboard();
        }else if(n>=8)go(Event::Connect);
        else{
            ui.box(0,43,240,26,navy);ui.text(9,51,"Minimum 8 characters",radar::amber,3);flushDisplay();
        }
        return;
    }
    int i=(y-70)/40*6+x/40;
    if(station){
        if(i>=26){if(stationEdit.length())stationEdit.remove(stationEdit.length()-1);}
        else if(stationEdit.length()<4)stationEdit+=keyAt(i,true);
        keyboard(true);
    }else{
        if(i>=28){if(n)current.password[n-1]=0;}
        else if(n<63)current.password[n]=i>=26?' ':keyAt(i,false);
        passwordField();
        lcd.pushImage(0,43,240,26,surface.pixels+43*240);
    }
}
void tap(int x,int y){
    if(x<0||x>=240||y<0||y>=320)return;
    switch(screen()){
    case Screen::List:
        if(y<50){if(x>=144)go(Event::Scan);return;}
        if(y>=262){
            if(x<78&&page)--page;
            else if(x<78&&!page&&savedLogin()){saved=true;go(Event::Connect);return;}
            else if(x>=162&&(page+1)*pageSize<int(networks.size()))++page;
            else return;
            showList();return;
        }
        {
            size_t i=page*pageSize+(y-50)/53;
            if(i>=networks.size())return;
            current={};networks[i].name.toCharArray(current.name,sizeof current.name);
            saved=revealed=upper=false;bank=0;
            go(networks[i].auth==WIFI_AUTH_OPEN?Event::OpenNetwork:Event::Credentials);
        }
        return;
    case Screen::Route:
        if(x>=161&&y<40)go(Event::Back);
        return;
    case Screen::Aircraft:
        if(x>=161&&y<45)go(Event::Back);
        else if(y>=207&&y<261&&aircraft::trip.available)go(Event::Route);
        return;
    case Screen::Station: case Screen::Keys:
        return keyTap(x,y);
    case Screen::Open:
        if(y>=255)go(x<120?Event::Back:Event::Connect);
        return;
    case Screen::Joining:
        if(y>=258)go(Event::Scan);
        return;
    case Screen::Failed:
        if(y<255)return;
        if(x<120)go(Event::Scan);
        else if(*current.password){
            if(saved)memset(current.password,0,sizeof current.password);
            saved=false;go(Event::Credentials);
        }else go(Event::Connect);
        return;
    case Screen::Online:
        if(y<46&&x>=150)go(Event::Back);
        else if(y>=264)go(Event::Forget);
        else if(y>=214)go(Event::Scan);
        return;
    case Screen::Forget:
        if(y<255)return;
        if(x<120)go(Event::Back);
        else if(storage&&prefs.isKey("profile")&&!prefs.remove("profile")){
            ui.centered(120,199,"Could not remove login",radar::amber);flushDisplay();
        }else go(Event::Scan);
        return;
    case Screen::Location: case Screen::Search: case Screen::Results:
    case Screen::Coords: case Screen::Confirm:
        return locationTap(x,y);
    case Screen::Providers: case Screen::ProviderEdit: case Screen::ProviderKey: case Screen::ProviderStatus:
        return sources::tap(x,y);
    case Screen::Updates: case Screen::UpdateSettings: case Screen::UpdateEntry:
        return updateControls::tap(x,y);
    case Screen::Settings: case Screen::Panel: case Screen::Airports:
    case Screen::Slots: case Screen::Radar: case Screen::Weather:
        return deskTap(x,y);
    case Screen::Calibration: case Screen::Scan: case Screen::Boot: case Screen::Count:
        return;
    }
}

// Screen entry is separate from redraw. An invalid event has no side effects.
void go(Event event){
    const Screen before=screen();
#ifdef GIGI_UI_TEST
    observe(before,event,flow.target(event));
#endif
    if(!flow.dispatch(event))return;
    radar::theme(light,screen()==Screen::Weather);
    if(inspected.code[0]&&(screen()==Screen::Radar||screen()==Screen::Settings||
       screen()==Screen::Joining||event==Event::SelectPreset)){
        inspected={};releaseFrame(1);
    }
    if(before==Screen::ProviderKey)memset(sources::input,0,sizeof sources::input);
    if(before==Screen::Route)aircraft::closeRoute();
    if((before==Screen::Aircraft||before==Screen::Route)&&
       screen()!=Screen::Aircraft&&screen()!=Screen::Route)aircraft::close();
    if(before==Screen::Results&&searching){
        ++view.revision;
        busy=searching=false;
    }
    dragging=false;
    switch(screen()){
    case Screen::Scan: return scan();
    case Screen::List: return showList();
    case Screen::Keys: return keyboard();
    case Screen::Joining: return join();
    case Screen::Online: return online();
    case Screen::Open:
        message("Open network","No password required");
        ui.button(2,255,118,60,"Back");ui.button(120,255,118,60,"Connect",true);
        return flushDisplay();
    case Screen::Failed:
        message("Could not connect","Check signal and password");
        ui.button(2,255,118,60,"Networks");
        ui.button(120,255,118,60,*current.password?"Edit login":"Retry",true);
        return flushDisplay();
    case Screen::Forget:
        message("Forget network?","Delete login and disconnect");
        ui.button(2,255,118,60,"Cancel");ui.button(120,255,118,60,"Forget",true);
        return flushDisplay();
    case Screen::Route: return aircraft::openRoute();
    case Screen::Aircraft:
        if(before==Screen::ProviderKey)memset(sources::input,0,sizeof sources::input);
    if(before==Screen::Route)return aircraft::draw();
        return aircraft::open();
    case Screen::Radar: case Screen::Weather:
        view.weather=screen()==Screen::Weather;
        if(view.weather)panPending=false;
        if(event==Event::Connected)return startDesk();
        requestFrame();
        return displayFrame();
    case Screen::Providers:
        if(event==Event::Providers){sources::sheet=0;sources::notice="";sources::confirmAt=0;}
        return sources::list();
    case Screen::ProviderEdit: return sources::edit();
    case Screen::ProviderStatus: return sources::status();
    case Screen::ProviderKey: return sources::key();
    case Screen::Settings: return settings();
    case Screen::Panel: return panelCheck();
    case Screen::Calibration: return calibration::start();
    case Screen::Updates:
#ifndef __EMSCRIPTEN__
        if(event==Event::Updates)updates::pair();
#endif
        return updateScreen();
    case Screen::UpdateSettings:
        if(event==Event::Configure)return updateControls::open();
        return updateControls::draw();
    case Screen::UpdateEntry: return updateControls::edit();
    case Screen::Airports: case Screen::Slots: return airports();
    case Screen::Location:
        if(event==Event::EditLocation)return startLocation();
        return location();
    case Screen::Search: return findPlace();
    case Screen::Results: return showResults();
    case Screen::Coords: return startCoords();
    case Screen::Station: stationEdit="";return keyboard(true);
    case Screen::Confirm: return reviewSlot();
    case Screen::Boot: case Screen::Count: return;
    }
}
void pollTouch(bool canceled=false){
    static bool held=false,pinch=false;
    static bool waitingForResults=false;
    static int x0,y0,x,y,initial,span,pressed=-1,lastX,lastY;
    static uint32_t origin;
    if(canceled){
        if(dragging||pressed>=0)flushDisplay();
        held=pinch=dragging=false;pressed=-1;calibration::sample={};
        return;
    }
    Wire.beginTransmission(touchAddr);
    Wire.write(0x02);
    uint8_t data[11];
    if(Wire.endTransmission(false)||Wire.requestFrom(touchAddr,11)!=11)return;
    for(auto &v:data)v=Wire.read();
    int count=data[0]&15;
    int u=((data[1]&15)<<8)|data[2],v=((data[3]&15)<<8)|data[4];
    if(screen()==Screen::Calibration){
        calibration::poll(count,{u,v});return;
    }
    if(!count){
        if(!held)return;
        if(origin==flow.revision()&&(!waitingForResults||searching||y0<46)){
            if(pressed>=0){
                int line=70+pressed/6*40;
                lcd.pushImage(0,line,240,40,surface.pixels+line*240);
            }
            if(pinch){
                if(screen()==Screen::Radar&&abs(span-initial)>16){
                    int z=constrain(view.zoom+(span>initial?1:-1),7,14);
                    if(z!=view.zoom)zoomMap(z-view.zoom);
                    else if(dragging)displayFrame();
                }else if(dragging)displayFrame();
            }else if(screen()==Screen::Radar||screen()==Screen::Weather){
                if(dragging&&abs(x-x0)<10&&abs(y-y0)<10)displayFrame();
                gesture(x0,y0,x-x0,y-y0);
            }else if(abs(x-x0)<22&&abs(y-y0)<22)tap(x0,y0);
        }
        held=pinch=dragging=false;pressed=-1;return;
    }
    if(count>2)return;
    if(u>=240||v>=320)return;
    auto first=calibration::active.apply({u,v});
    auto logical=touchmap::orient(first,rotated);
    x=logical.x;y=logical.y;
    if(!held){
        refresh.interact(millis());
        held=true;lastX=x0=x;lastY=y0=y;origin=flow.revision();
        waitingForResults=screen()==Screen::Results&&searching;
        if((screen()==Screen::Keys||screen()==Screen::Station)&&y>=70&&y<270){
            int i=(y-70)/40*6+x/40;
            if(i<26){
                pressed=i;
                lcd.drawRoundRect(i%6*40+2,72+i/6*40,36,36,9,mint);
            }
        }
    }
    if(count==2){
        auto second=calibration::active.apply({((data[7]&15)<<8)|data[8],((data[9]&15)<<8)|data[10]});
        span=hypot(first.x-second.x,first.y-second.y);
        if(!pinch){pinch=true;initial=span;}
    }else if(!pinch&&origin==flow.revision()&&screen()==Screen::Radar&&y0>=radar::top&&y0<radar::mapEnd&&
             (abs(x-lastX)>=4||abs(y-lastY)>=4)&&(dragging||abs(x-x0)>=10||abs(y-y0)>=10)){
        previewPan(x-x0,y-y0);
        lastX=x;lastY=y;
    }
}
void updateNetwork(){
    if(screen()==Screen::Scan){
        int count=WiFi.scanComplete();
        if(count!=WIFI_SCAN_RUNNING)finishScan(count);
    }else if(screen()==Screen::Joining){
        if(WiFi.status()==WL_CONNECTED&&uint32_t(WiFi.localIP())){
            if(!saved&&storage)saved=prefs.putBytes("profile",&current,sizeof current)==sizeof current;
            Serial.println("Wi-Fi connected, IP acquired");
            go(Event::Connected);
        }
#ifndef GIGI_SIMULATOR
        else if(saved&&!retriedJoin&&millis()-started>6500&&WiFi.status()!=WL_CONNECTED){
            retriedJoin=true;
            Serial.println("Retrying saved Wi-Fi");
            WiFi.reconnect();
        }
#endif
        else if(millis()-started>18000){
            WiFi.disconnect(false,true);
            Serial.println("Wi-Fi connection timed out");
            go(Event::Timeout);
        }
    }else if(navigation::needsNetwork(screen())&&WiFi.status()!=WL_CONNECTED)go(Event::Disconnect);
}
}
#endif
void setup(){
    Serial.begin(115200);
    delay(500);
#ifdef GIGI_QEMU
    Serial.println("GigiRadar | Hello, world! | ESP32-S3");
#else
    Serial.println("GigiRadar | Portrait radar");
#ifndef GIGI_SIMULATOR
    updates::beginBoot();
    bootdiag::mark(bootdiag::Panel);
#endif
    pinMode(backlight,OUTPUT);
    storage=prefs.begin("gigiradar",false);
    if(storage)providers::load(prefs);
    calibration::load();
    uint8_t flags=storage?prefs.getUChar("panel",1):1;
    inverted=flags&1;rotated=flags&2;
    light=storage&&prefs.getUChar("theme",0);
    radar::theme(light);
    lcd.init();applyPanel();
    lcd.fillScreen(navy);
    digitalWrite(backlight,HIGH);
    surface.pixels=(uint16_t*)ps_malloc(240*320*2);
    if(!surface.pixels){lcd.drawString("PSRAM unavailable",10,100,2);return;}
    pinMode(touchReset,OUTPUT);
    digitalWrite(touchReset,LOW);delay(15);
    digitalWrite(touchReset,HIGH);delay(250);
    Wire.begin(16,15);
    Wire.beginTransmission(touchAddr);
    touchReady=Wire.endTransmission()==0;
    if(!touchReady){lcd.drawString("Touch unavailable",10,100,2);return;}
#ifndef GIGI_SIMULATOR
    bootdiag::mark(bootdiag::Wifi);
#endif
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    WiFi.setSleep(false);
#ifndef GIGI_SIMULATOR
    updates::start();
#endif
    saved=savedLogin();
    go(saved?Event::Connect:Event::Scan);
#endif
}
void loop() {
#ifdef GIGI_QEMU
    static uint32_t last = 0;
    if (millis()-last >= 1000) {
        last = millis();
        Serial.printf("GigiRadar uptime: %lu s\n", millis()/1000);
    }
#else
#ifndef GIGI_SIMULATOR
    // Optional USB provisioning of a compatible HTTPS search host. Effective after reboot.
    static char command[100];static unsigned length;
    while(Serial.available()){
        int c=Serial.read();
        if(c=='\n'){
            command[length]=0;
            if(!strcmp(command,"OTA-DIAG"))bootdiag::print();
            if(!strcmp(command,"OTA-STATUS")){
                auto s=updates::snapshot();
                esp_ota_img_states_t state=ESP_OTA_IMG_UNDEFINED;
                esp_ota_get_state_partition(updates::running,&state);
                Serial.printf("OTA build %u slot %s state %d | %s | previous failure %u | %s interval %u auto %d\n",
                    GIGI_BUILD,updates::running->label,int(state),s.status,s.failed,s.cfg.source,s.cfg.minutes,s.cfg.automatic);
            }
            if(length>8&&!strncmp(command,"OSMHOST ",8)&&strchr(command+8,'.')&&
               strspn(command+8,"abcdefghijklmnopqrstuvwxyz0123456789.-")==length-8&&storage){
                if(prefs.putString("osmhost",command+8))Serial.println("Search host saved. Restart to apply.");
            }
            length=0;
        }else if(c!='\r'&&length<sizeof(command)-1)command[length++]=c;
    }
#endif
    if (touchReady) { pollTouch(); updateNetwork(); updateDesk(); }
    if(storage)providers::checkpoint(prefs);
    if(screen()==Screen::ProviderStatus&&millis()-sources::drawn>=1000)sources::status();
#ifndef GIGI_SIMULATOR
    updates::tick(storage&&touchReady&&surface.pixels&&WiFi.getMode()==WIFI_STA&&
        (screen()==Screen::Joining||WiFi.status()!=WL_CONNECTED||initialized));
    if(screen()==Screen::Updates&&millis()-lastUpdateDraw>=1000)updateScreen();
#endif
    static uint32_t reported = 0;
    if (millis()-reported >= 10000) {
        reported = millis();
        Serial.printf("Uptime %lu s | Wi-Fi %s | free heap %u\n",
                      reported/1000, WiFi.status()==WL_CONNECTED ? "online" : "offline",
                      ESP.getFreeHeap());
    }
#endif
    delay(10);
}

#ifdef __EMSCRIPTEN__
#include "../simulator/browser.h"
#endif
