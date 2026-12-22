#pragma once
extern "C" {
EMSCRIPTEN_KEEPALIVE void cancelTouch(){
    Wire.data[0]=0;
    pollTouch(true);
}
EMSCRIPTEN_KEEPALIVE void touch(int count,int x,int y,int u,int v){
    if(count<0||count>2)return;
    Wire.data[0]=count;
    auto encode=[](int start,int a,int b){
        if(rotated){a=239-a;b=319-b;}
        Wire.data[start]=a>>8;Wire.data[start+1]=a;
        Wire.data[start+2]=b>>8;Wire.data[start+3]=b;
    };
    encode(1,x,y);encode(7,u,v);
    pollTouch();
}
EMSCRIPTEN_KEEPALIVE void zoomStep(int step){zoomMap(step);}
EMSCRIPTEN_KEEPALIVE int keyInput(int c){
    if(screen()==Screen::ProviderKey){sources::character(c);return 1;}
    if(c==27&&(screen()==Screen::Providers||screen()==Screen::ProviderEdit||screen()==Screen::ProviderStatus)){
        go(Event::Back);return 1;
    }
    if(c>='a'&&c<='z')c=toupper(c);
    if((screen()==Screen::Aircraft||screen()==Screen::Route)&&c==27)go(Event::Back);
    else if(screen()==Screen::Search)searchChar(c);
    else if(screen()==Screen::Coords)coordChar(c);
    else if(screen()==Screen::Station){
        if(c==13)keyTap(140,292);
        else if(c==27)go(Event::Back);
        else{
            if(c==8&&stationEdit.length())stationEdit.remove(stationEdit.length()-1);
            if(c>='A'&&c<='Z'&&stationEdit.length()<4)stationEdit+=char(c);
            keyboard(true);
        }
    }else if(screen()==Screen::Radar||screen()==Screen::Weather){
        if(c==27&&screen()==Screen::Weather)go(Event::Radar);
        else if(c=='+'||c=='='||c=='-')zoomMap(c=='-'?-1:1);
        else if(c==1||c==2)gesture(110,235,c==1?50:-50,0);
        else if(c=='M')tabTap(view.weather?40:120);
        else return 0;
    }else return 0;
    return 1;
}
EMSCRIPTEN_KEEPALIVE uint16_t *pixels(){return lcd.display;}
EMSCRIPTEN_KEEPALIVE unsigned version(){return lcd.serial;}
EMSCRIPTEN_KEEPALIVE const char *screenName(){
    switch(screen()){
    case Screen::Boot: return "Starting";
    case Screen::Scan: return "Scanning";
    case Screen::List: return "Wi-Fi networks";
    case Screen::Keys: return "Wi-Fi keyboard";
    case Screen::Open: return "Open network";
    case Screen::Joining: return "Connecting";
    case Screen::Failed: return "Connection failed";
    case Screen::Online: return "Wi-Fi";
    case Screen::Forget: return "Forget network";
    case Screen::Radar: return "Radar";
    case Screen::Aircraft: return "Aircraft";
    case Screen::Route: return "Route";
    case Screen::Weather: return "Weather";
    case Screen::Settings: return "Settings";
    case Screen::Providers: return "Data Providers";
    case Screen::ProviderEdit: return "Configure service";
    case Screen::ProviderStatus: return "Provider status";
    case Screen::ProviderKey: return "Provider credential";
    case Screen::Panel: return "Display";
    case Screen::Calibration: return "Touch calibration";
    case Screen::Updates: return "Updates";
    case Screen::UpdateSettings: return "Update settings";
    case Screen::UpdateEntry: return "Edit update setting";
    case Screen::Airports: return "Locations";
    case Screen::Location: return "Map center";
    case Screen::Search: return searchingAirport?"Find airport":"Find city";
    case Screen::Results: return searching?"Searching":"Results";
    case Screen::Coords: return "Coordinates";
    case Screen::Station: return "Weather station";
    case Screen::Slots: return "Choose slot";
    case Screen::Confirm: return "Replace preset";
    case Screen::Count: break;
    }
    return "";
}
EMSCRIPTEN_KEEPALIVE const char *statusLine(){
    static char buf[128];
    if(screen()==Screen::Weather&&inspected.code[0])
        snprintf(buf,sizeof buf,"%s / %.5f, %.5f",weatherCode(),inspected.lat,inspected.lon);
    else snprintf(buf,sizeof buf,"%s / %.5f, %.5f / Z%d",view.station,view.lat,view.lon,view.zoom);
    return buf;
}
}
int main(){
    setup();
    emscripten_set_main_loop(loop,0,1);
    return 0;
}
