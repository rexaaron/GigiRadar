#pragma once
namespace aircraft {
radar::Plane plane{};
feeds::Result *photo=nullptr;
bool pending=false,lookingUp=false;
uint32_t loaded=0,followed=0,lastFix=0;
bool following=false;
bool stale(){return millis()-lastFix>=45000;}
route::Journey trip{};
route::Overview overview;
feeds::Result *chart=nullptr;
const char *code(const route::Stop &stop){return *stop.iata?stop.iata:stop.icao;}
void routeRow(int y){
    ui.glass(5,y,230,54,15,radar::panel);
    if(!trip.available){
        ui.centered(120,y+26,lookingUp?"Finding route...":"Route unavailable",muted,3);
        return;
    }
    const auto &a=trip.origin,&b=trip.destination;
    ui.centered(43,y+19,code(a),radar::cyan,2,70);
    ui.centered(185,y+19,code(b),mint,2,64);
    ui.centered(43,y+39,a.icao,muted);
    ui.centered(185,y+39,b.icao,muted);
    ui.box(82,y+27,62,1,radar::line);
    ui.circle(82,y+27,3,radar::cyan,true);ui.circle(144,y+27,3,mint,true);
    for(int i=0;i<5;i++)ui.box(108+i,y+22+i,2,2,mint);
    for(int i=0;i<5;i++)ui.box(112-i,y+26+i,2,2,mint);
    ui.caret(225,y+26,mint,false);
}
void drawRoute(){
    beginScreen();
    ui.text(10,13,plane.id,stale()?radar::amber:mint,2,156);
    ui.button(163,0,74,40,"Back");
    if(chart)memcpy(surface.pixels+radar::top*240,chart->map,sizeof chart->map);
    else ui.box(0,radar::top,240,radar::mapH,radar::panel);
    int dash=0;
    for(int j=1;j<=32;j++){
        auto a=overview.points[j-1],b=overview.points[j];
        int n=std::max(1,std::max(abs(b.x-a.x),abs(b.y-a.y)));
        for(int i=0;i<n;++i){
            int x=a.x+(b.x-a.x)*i/n,y=a.y+(b.y-a.y)*i/n;
            if(dash++%8<5&&y>=radar::top&&y<radar::mapEnd-1)ui.box(x,y,2,2,mint);
        }
    }
    bool actual=tracks::draw(ui,plane.hex,overview.center,overview.zoom);
    auto first=overview.label(0);
    for(int i:{0,32}){
        auto at=overview.points[i];const auto &stop=i?trip.destination:trip.origin;
        auto label=i?overview.label(1,&first):first;
        ui.glass(label.x,label.y,48,20,9,navy);
        ui.centered(label.x+24,label.y+10,code(stop),i?mint:radar::cyan,3,45);
        ui.circle(at.x,at.y,6,navy,true);ui.circle(at.x,at.y,4,i?mint:radar::cyan,true);
    }
    radar::Plane marker=plane;
    marker.x=overview.aircraft.x;marker.y=overview.aircraft.y;
    ui.marker(marker,true);
    for(int i=0;i<2;i++){
        auto &stop=i?trip.destination:trip.origin;
        int y=radar::mapEnd+12+25*i;
        ui.text(10,y,stop.icao,i?mint:radar::cyan,3);
        ui.text(62,y,fit(stop.name,171,3).c_str(),radar::ink,3,234);
    }
    ui.centered(56,294,"- - Estimated",mint,1);
    ui.centered(174,294,stale()?"Last known fix":actual?"ADS-B track":"ADS-B fix",stale()?radar::amber:radar::cyan,1);
    ui.centered(120,310,chart?chart->mapCredit:"Loading map...",muted,1);
    flushDisplay();
}
void openRoute(){
    overview.fit(trip,{plane.lat,plane.lon});
    auto job=view;
    job.lat=overview.center.lat;job.lon=overview.center.lon;job.zoom=overview.zoom;
    job.rain=false;job.routeMap=true;job.requested=millis();job.revision=++mapRevision;
    mapping=false;
    xQueueOverwrite(feeds::mapRequests,&job);
    drawRoute();
}
void closeRoute(){
    ++mapRevision;
    feeds::release(chart);
}

// A class-specific illustration gives immediate feedback while the actual
// airframe photo loads. Never present a different aircraft as a match.
void illustration(){
    auto wing=radar::cyan,body=radar::ink,window=radar::bg;
    auto stroke=[](int x,int y,int u,int v,int thick,uint16_t c){
        int n=std::max(1,std::max(abs(x-u),abs(y-v)));
        for(int i=0;i<=n;++i)ui.box(x+(u-x)*i/n,y+(v-y)*i/n,thick,thick,c);
    };
    for(int y=54;y<174;++y)
        ui.box(17,y,206,1,ui.mix(radar::panel,radar::tint,15*(y-54)/120));
    for(int r:{29,48})ui.circle(120,113,r,ui.mix(radar::panel,wing,3));
    if(plane.kind==2){
        stroke(50,96,132,113,6,body);stroke(46,86,56,108,3,wing);
        stroke(45,109,57,86,3,wing);
        ui.pill(105,98,72,37,18,body);ui.pill(148,103,23,20,9,window);
        ui.pill(126,103,17,15,4,window);
        stroke(132,85,132,99,4,body);stroke(65,84,199,84,2,wing);
        stroke(122,131,117,143,3,body);stroke(153,131,158,143,3,body);
        stroke(103,143,176,143,2,wing);
    }else if(plane.kind==1){
        stroke(50,108,128,118,7,body);stroke(47,91,57,112,5,wing);
        stroke(41,104,75,104,3,body);ui.pill(109,101,56,26,9,body);
        ui.pill(121,104,16,12,3,window);ui.pill(141,104,15,12,3,window);
        ui.pill(158,115,23,12,4,body);stroke(93,98,168,98,4,wing);
        stroke(184,97,184,143,2,wing);stroke(111,101,140,123,2,wing);
        for(int x:{126,164}){stroke(x,125,x+3,136,2,body);ui.circle(x+4,138,4,wing,true);}
    }else{
        stroke(51,85,68,108,7,wing);stroke(52,85,60,85,3,wing);
        for(int i=0;i<32;i++)stroke(78+i,81,120+i/2,112,2,wing);
        ui.pill(58,103,135,22,10,body);
        stroke(42,104,79,104,3,body);stroke(44,106,65,112,3,body);
        ui.pill(175,110,24,13,6,body);ui.pill(177,108,12,4,2,window);
        for(int x=78;x<169;x+=6)ui.pill(x,110,3,4,1,window);
        for(int i=0;i<25;i++)stroke(108+i,119,70+i/2,144,2,wing);
        ui.pill(123,124,27,11,5,body);ui.pill(144,125,5,9,2,window);
        stroke(70,144,65,139,2,wing);
    }
}
void draw(){
    beginScreen();
    ui.text(11,5,plane.id,stale()?radar::amber:mint,2,159);
    String registration=photo&&*photo->registration?photo->registration:*plane.registration?plane.registration:plane.hex;
    String model=photo&&*photo->model?photo->model:plane.type;
    ui.text(11,27,fit(registration+"   "+model,146,1).c_str(),radar::cyan,1,159);
    ui.button(161,0,77,45,"Back");
    ui.glass(4,47,232,140,18,radar::panel);
    if(photo&&photo->photoReady){
        int w=photo->photoW,h=photo->photoH;
        for(int y=0;y<h;y++){
            int d=std::max(0,12-std::min(y,h-1-y));
            int pad=std::min(w/2,12-int(sqrtf(144-d*d)+.5f));
            memcpy(surface.pixels+(117-h/2+y)*240+120-w/2+pad,
                   photo->map+y*w+pad,(w-2*pad)*sizeof(uint16_t));
        }
    }else illustration();
    String caption=pending?"Fetching aircraft photo":photo&&photo->photoReady?photo->photoSource:"Aircraft illustration";
    if(photo&&photo->photoReady&&*photo->credit){
        int w=std::min(208,ui.widthOf(photo->credit));
        int x=(240-w-16)/2;
        ui.circle(x+6,197,6,muted);
        ui.centered(x+6,197,"c",muted);
        ui.text(x+16,192,photo->credit,muted,1,237);
    }else ui.centered(120,197,caption.c_str(),muted,1);
    routeRow(207);
    ui.glass(5,264,230,53,15,radar::panel);
    const char *labels[]={"ALT FT","SPD KT","TRACK"};
    int values[]={plane.altitude,plane.speed,plane.heading};
    for(int i=0;i<3;i++){
        int x=44+i*76;
        ui.centered(x,279,labels[i],muted);
        String value=values[i]<0?"--":String(values[i]);
        if(i==2&&values[i]>=0)value+=char(127);
        ui.centered(x,301,value.c_str(),radar::ink,2,72);
        if(i)ui.box(x-38,275,1,30,radar::line);
    }
    flushDisplay();
}
void open(){
    const auto &next=cache[0]->planes[selected];
    bool reuse=loaded&&trip.available&&route::plausible(trip,{next.lat,next.lon})&&millis()-loaded<180000&&!strcmp(next.hex,plane.hex)&&!strcmp(next.id,plane.id);
    plane=next;
    followed=lastFix=received[0];
    if(!cache[0]->live)lastFix=millis()-45000;
    if(!reuse){
        feeds::release(photo);
        loaded=0;trip={};
        feeds::View job=view;
        strcpy(job.photoHex,plane.hex);
        if(*plane.id&&strcmp(plane.id,plane.hex)&&strcmp(plane.id,"---"))strcpy(job.callsign,plane.id);
        if(*job.photoHex||*job.callsign){
            job.lat=plane.lat;job.lon=plane.lon;
            job.revision=++view.revision;
            job.requested=millis();
            busy=pending=true;lookingUp=*job.callsign;
            xQueueOverwrite(feeds::requests,&job);
        }
    }
    draw();
}
void close(){
    if(pending||following){++view.revision;busy=pending=lookingUp=following=false;}
}
void follow(){
    if(!*plane.hex||pending||busy||following||!refresh.due(millis(),followed,true,true,
       providers::interval(providers::Traffic),providers::settings.idle*1000u))return;
    feeds::View job=view;
    job.follow=true;job.lat=plane.lat;job.lon=plane.lon;
    job.zoom=9;job.requested=millis();job.revision=++view.revision;
    following=busy=true;refresh.holdMs=0;
    xQueueOverwrite(feeds::requests,&job);
}
void fix(feeds::Result *f){
    following=busy=false;followed=millis();
    if(f->live)for(int i=0;i<f->count;i++){
        auto &p=f->planes[i];
        if(strcmp(plane.hex,p.hex)||strcmp(plane.id,p.id))continue;
        if(trip.available&&!route::plausible(trip,{p.lat,p.lon}))continue;
        plane=p;lastFix=followed;tracks::append(p,lastFix);
        if(screen()==Screen::Route){
            auto world=256<<overview.zoom;
            overview.aircraft={120+int(round(route::delta(p.lon-overview.center.lon)*world/360)),
                radar::centerY+int(round((route::Overview::mercator(p.lat)-route::Overview::mercator(overview.center.lat))*world))};
            if(overview.aircraft.x<14||overview.aircraft.x>225||
               overview.aircraft.y<radar::top+14||overview.aircraft.y>radar::mapEnd-14){
                feeds::release(chart);openRoute();
            }
        }
        break;
    }
    feeds::release(f);
    if(screen()==Screen::Route)drawRoute();
    else if(screen()==Screen::Aircraft)draw();
}
void received(feeds::Result *f){
    if((screen()!=Screen::Aircraft&&screen()!=Screen::Route)||!pending){feeds::release(f);return;}
    if(f->layer==feeds::Layer::Journey){
        lookingUp=false;
        trip=f->trip;feeds::release(f);
        if(trip.available)flow.invalidateTouches();
    }else{
        pending=busy=false;
        loaded=millis();
        if(f->photoReady||*f->registration||*f->model)photo=f;
        else feeds::release(f);
    }
    if(screen()==Screen::Aircraft)draw();
}
}
