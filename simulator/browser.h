#pragma once
extern "C" {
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
    if(c>='a'&&c<='z')c=toupper(c);
    if(screen==Screen::Search)searchChar(c);
    else if(screen==Screen::Coords)coordChar(c);
    else if(screen==Screen::Station){
        if(c==13)keyTap(140,292);
        else if(c==27)location();
        else{
            if(c==8&&stationEdit.length())stationEdit.remove(stationEdit.length()-1);
            if(c>='A'&&c<='Z'&&stationEdit.length()<4)stationEdit+=char(c);
            keyboard(true);
        }
    }else if(screen==Screen::Radar){
        if(c=='+'||c=='='||c=='-')zoomMap(c=='-'?-1:1);
        else if(c==1||c==2)gesture(110,235,c==1?50:-50,0);
        else if(c=='M')tabTap(view.weather?40:120);
        else return 0;
    }else return 0;
    return 1;
}
EMSCRIPTEN_KEEPALIVE uint16_t *pixels(){return lcd.display;}
EMSCRIPTEN_KEEPALIVE unsigned version(){return lcd.serial;}
EMSCRIPTEN_KEEPALIVE const char *statusLine(){
    static char buf[128];
    snprintf(buf,sizeof buf,"%s / %.5f, %.5f / Z%d",view.station,view.lat,view.lon,view.zoom);
    return buf;
}
}
int main(){
    setup();
    emscripten_set_main_loop(loop,0,1);
    return 0;
}
