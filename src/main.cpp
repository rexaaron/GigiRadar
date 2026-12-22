#ifdef __EMSCRIPTEN__
#include "../simulator/hal.h"
#else
#include <Arduino.h>
#endif

#ifndef GIGI_QEMU
#ifndef __EMSCRIPTEN__
#include <TFT_eSPI.h>
#include <Wire.h>
#include <WiFi.h>
#include <Preferences.h>
#include "ota.h"
#endif
#include <vector>
#include <algorithm>
#include "feeds.h"
#include "ota_config.h"
#include "calibration.h"
#include "refresh.h"

namespace {
TFT_eSPI lcd;
Preferences prefs;
constexpr int backlight = 45, touchReset = 18, touchAddr = 0x38;
const uint16_t &navy=radar::bg,&mint=radar::green,&muted=radar::dim;
bool light=false;
enum class Screen {Scan,List,Keys,Joining,Failed,Online,Forget,Open,Radar,Settings,Airports,Station,Panel,Calibration,Updates,UpdateSettings,UpdateEntry,Location,Search,Results,Coords,Confirm};
Screen screen;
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
void beginScreen(Screen next){
    screen=next;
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

bool savedLogin(){
    return storage&&prefs.isKey("profile")&&prefs.getBytesLength("profile")==sizeof current
        &&prefs.getBytes("profile",&current,sizeof current)==sizeof current
        &&current.name[0]&&!current.name[32]&&!current.password[63];
}
void message(Screen next,const char *title,const char *detail){
    beginScreen(next);
    ui.scope(21,23,mint);
    ui.text(41,17,"GigiRadar",mint,2);
    ui.centered(120,98,title,radar::ink,4,226);
    ui.centered(120,137,fit(current.name,224,2).c_str(),mint,2);
    ui.centered(120,171,detail,muted,3,226);
}
void showList(){
    beginScreen(Screen::List);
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
    message(Screen::Scan,"Scanning...","Finding 2.4 GHz networks");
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
    showList();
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
    beginScreen(station?Screen::Station:Screen::Keys);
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
    message(Screen::Joining,"Connecting...","Waiting for network address");
    ui.button(5,258,230,56,"Cancel");flushDisplay();
    retriedJoin=false;started=millis();WiFi.begin(current.name,current.password);
    Serial.println("Wi-Fi connecting");
}
void online(){
    if(!saved&&storage)saved=prefs.putBytes("profile",&current,sizeof current)==sizeof current;
    if(screen==Screen::Joining){
        Serial.println("Wi-Fi connected, IP acquired");
        startDesk();return;
    }
    message(Screen::Online,"Connected",WiFi.localIP().toString().c_str());
    ui.button(150,0,87,46,"Done",true);
    ui.centered(120,199,saved?"Saved on this device":"Login not saved",muted);
    ui.button(5,214,230,49,"Choose network");
    ui.button(5,264,230,51,"Forget network");
    flushDisplay();
}
void keyTap(int x,int y){
    bool station=screen==Screen::Station;
    if(y<43){
        if(x<63){
            if(station)location();
            else {current={};showList();}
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
        }else if(n>=8)join();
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
    switch(screen){
    case Screen::List:
        if(y<50){if(x>=144)scan();return;}
        if(y>=262){
            if(x<78&&page)--page;
            else if(x<78&&!page&&savedLogin()){saved=true;join();return;}
            else if(x>=162&&(page+1)*pageSize<int(networks.size()))++page;
            else return;
            showList();return;
        }
        {
            size_t i=page*pageSize+(y-50)/53;
            if(i>=networks.size())return;
            current={};networks[i].name.toCharArray(current.name,sizeof current.name);
            saved=revealed=upper=false;bank=0;
            if(networks[i].auth==WIFI_AUTH_OPEN){
                message(Screen::Open,"Open network","No password required");
                ui.button(2,255,118,60,"Back");ui.button(120,255,118,60,"Connect",true);flushDisplay();
            }else{Serial.println("Password keyboard opened");keyboard();}
        }
        break;
    case Screen::Station:case Screen::Keys:keyTap(x,y);break;
    case Screen::Open:if(y>=255){if(x<120)showList();else join();}break;
    case Screen::Joining:if(y>=258)scan();break;
    case Screen::Failed:
        if(y<255)return;
        if(x<120)scan();
        else if(*current.password){
            if(saved)memset(current.password,0,sizeof current.password);
            saved=false;keyboard();
        }else join();
        break;
    case Screen::Online:
        if(y<46&&x>=150)settings();
        else if(y>=264){
            message(Screen::Forget,"Forget network?","Delete login and disconnect");
            ui.button(2,255,118,60,"Cancel");ui.button(120,255,118,60,"Forget",true);flushDisplay();
        }else if(y>=214)scan();
        break;
    case Screen::Forget:
        if(y<255)return;
        if(x<120)online();
        else if(storage&&prefs.isKey("profile")&&!prefs.remove("profile")){
            ui.centered(120,199,"Could not remove login",radar::amber);flushDisplay();
        }else scan();
        break;
    case Screen::Location:case Screen::Search:case Screen::Results:case Screen::Coords:case Screen::Confirm:
    case Screen::UpdateSettings:case Screen::UpdateEntry:updateControls::tap(x,y);break;
    case Screen::Updates:case Screen::Settings:case Screen::Panel:case Screen::Airports:case Screen::Radar:deskTap(x,y);break;
    case Screen::Calibration:case Screen::Scan:break;
    }
}
void pollTouch(){
    static bool held=false,pinch=false;
    static int x0,y0,x,y,initial,span,pressed=-1,lastX,lastY;
    static Screen origin;
    Wire.beginTransmission(touchAddr);
    Wire.write(0x02);
    uint8_t data[11];
    if(Wire.endTransmission(false)||Wire.requestFrom(touchAddr,11)!=11)return;
    for(auto &v:data)v=Wire.read();
    int count=data[0]&15;
    int u=((data[1]&15)<<8)|data[2],v=((data[3]&15)<<8)|data[4];
    if(screen==Screen::Calibration){
        calibration::poll(count,{u,v});return;
    }
    if(!count){
        if(!held)return;
        if(origin==screen){
            if(pressed>=0){
                int line=70+pressed/6*40;
                lcd.pushImage(0,line,240,40,surface.pixels+line*240);
            }
            if(pinch){
                if(screen==Screen::Radar&&!view.weather&&abs(span-initial)>16){
                    int z=constrain(view.zoom+(span>initial?1:-1),7,14);
                    if(z!=view.zoom)zoomMap(z-view.zoom);
                    else if(dragging)displayFrame();
                }else if(dragging)displayFrame();
            }else if(screen==Screen::Radar){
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
        held=true;lastX=x0=x;lastY=y0=y;origin=screen;
        if((origin==Screen::Keys||origin==Screen::Station)&&y>=70&&y<270){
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
    }else if(!pinch&&screen==origin&&screen==Screen::Radar&&!view.weather&&y0>=44&&y0<208&&
             (abs(x-lastX)>=4||abs(y-lastY)>=4)&&(dragging||abs(x-x0)>=10||abs(y-y0)>=10)){
        previewPan(x-x0,y-y0);
        lastX=x;lastY=y;
    }
}
void updateNetwork(){
    if(screen==Screen::Scan){
        int count=WiFi.scanComplete();
        if(count!=WIFI_SCAN_RUNNING)finishScan(count);
    }else if(screen==Screen::Joining){
        if(WiFi.status()==WL_CONNECTED&&uint32_t(WiFi.localIP()))online();
#ifndef __EMSCRIPTEN__
        else if(saved&&!retriedJoin&&millis()-started>6500&&WiFi.status()!=WL_CONNECTED){
            retriedJoin=true;
            Serial.println("Retrying saved Wi-Fi");
            WiFi.reconnect();
        }
#endif
        else if(millis()-started>18000){
            WiFi.disconnect(false,true);
            Serial.println("Wi-Fi connection timed out");
            message(Screen::Failed,"Could not connect","Check signal and password");
            ui.button(2,255,118,60,"Networks");
            ui.button(120,255,118,60,*current.password?"Edit login":"Retry",true);flushDisplay();
        }
    }else if((screen==Screen::Online||screen>=Screen::Radar)&&WiFi.status()!=WL_CONNECTED)join();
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
#ifndef __EMSCRIPTEN__
    updates::beginBoot();
#endif
    pinMode(backlight,OUTPUT);
    storage=prefs.begin("gigiradar",false);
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
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    WiFi.setSleep(false);
#ifndef __EMSCRIPTEN__
    updates::start();
#endif
    saved=savedLogin();
    if(saved)join();else scan();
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
#ifndef __EMSCRIPTEN__
    // Optional USB provisioning of a compatible HTTPS search host. Effective after reboot.
    static char command[100];static unsigned length;
    while(Serial.available()){
        int c=Serial.read();
        if(c=='\n'){
            command[length]=0;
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
#ifndef __EMSCRIPTEN__
    updates::tick(storage&&touchReady&&surface.pixels&&WiFi.getMode()==WIFI_STA&&
        (screen==Screen::Joining||WiFi.status()!=WL_CONNECTED||initialized));
    if(screen==Screen::Updates&&millis()-lastUpdateDraw>=1000)updateScreen();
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
