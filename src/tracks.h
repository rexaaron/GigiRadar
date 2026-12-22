#pragma once
// Keep radio fixes separate from the display tween. Reprojection after a pan
// uses the geographic samples, never a pixel generated during animation.
namespace tracks {
struct Fix {float lat,lon;};
struct Trail {
    char hex[7];
    uint32_t last;
    int count,head;
    Fix fixes[48];
    Fix at(int back)const{return fixes[(head+47-back)%48];}
};
Trail *pool=nullptr;
constexpr int capacity=128;
struct Tween {int x0,y0,x1,y1;};
Tween tween[256];
uint32_t start=0,duration=0;
int moving=0;
void clear(){
    moving=0;duration=0;
    if(pool)memset(pool,0,sizeof(Trail)*capacity);
}
Trail *find(const char *hex,bool create=false){
    if(!pool||!*hex)return nullptr;
    auto oldest=pool;
    for(int i=0;i<capacity;i++){
        auto &t=pool[i];
        if(!strcmp(t.hex,hex))return &t;
        if(!*t.hex||millis()-t.last>millis()-oldest->last)oldest=&t;
    }
    if(!create)return nullptr;
    *oldest=Trail{};strcpy(oldest->hex,hex);return oldest;
}
void append(const radar::Plane &p,uint32_t now){
    if(auto t=find(p.hex,true)){
        if(now-t->last>90000)t->count=0;
        if(t->count){
            auto prev=t->at(0);
            if(prev.lat==float(p.lat)&&prev.lon==float(p.lon))return;
            if(route::distance({prev.lat,prev.lon},{p.lat,p.lon})>.01)t->count=0;
        }
        t->fixes[t->head]={float(p.lat),float(p.lon)};
        t->head=(t->head+1)%48;t->count=std::min(48,t->count+1);t->last=now;
    }
}
void accept(feeds::Result &frame,const feeds::Result *old,uint32_t cadence){
    if(!pool){pool=(Trail*)ps_malloc(sizeof(Trail)*capacity);clear();}
    start=millis();duration=std::min(cadence,15000u);moving=0;
    if(!frame.live)return;
    for(int i=0;i<frame.count;i++){
        auto &p=frame.planes[i];
        tween[i]={p.x,p.y,p.x,p.y};
        if(!*p.hex)continue;
        if(old&&old->live&&start-old->requested<30000){
            for(int j=0;j<old->count;j++){
                auto &q=old->planes[j];
                if(strcmp(p.hex,q.hex)||strcmp(p.id,q.id))continue;
                if((q.x!=p.x||q.y!=p.y)&&abs(q.x-p.x)<100&&abs(q.y-p.y)<100){
                    tween[i]={q.x,q.y,p.x,p.y};p.x=q.x;p.y=q.y;moving=frame.count;
                }
                break;
            }
        }
        if(i>=capacity)continue;
        append(p,start);
    }
}
bool advance(feeds::Result &frame){
    if(!moving||moving!=frame.count||!duration)return false;
    auto elapsed=std::min(duration,uint32_t(millis()-start));
    bool changed=false;
    for(int i=0;i<moving;i++){
        auto &p=frame.planes[i];const auto &t=tween[i];
        int x=t.x0+int(round((t.x1-t.x0)*double(elapsed)/duration));
        int y=t.y0+int(round((t.y1-t.y0)*double(elapsed)/duration));
        changed|=x!=p.x||y!=p.y;p.x=x;p.y=y;
    }
    if(elapsed==duration)moving=0;
    return changed;
}
template<class Display> bool draw(Display &display,const char *hex,route::Point center,int zoom){
    auto t=find(hex);
    if(!t||t->count<2||millis()-t->last>90000)return false;
    double world=256<<zoom;
    auto pixel=[&](Fix f){
        return route::Pixel{120+int(round(route::delta(f.lon-center.lon)*world/360)),
            radar::centerY+int(round((route::Overview::mercator(f.lat)-route::Overview::mercator(center.lat))*world))};
    };
    for(int j=1;j<t->count;j++){
        auto a=pixel(t->at(j)),b=pixel(t->at(j-1));
        int n=std::max(1,std::max(abs(b.x-a.x),abs(b.y-a.y)));
        if(n>500)continue;
        for(int i=0;i<=n;i++){
            int x=a.x+(b.x-a.x)*i/n,y=a.y+(b.y-a.y)*i/n;
            if(x>=0&&x<239&&y>=radar::top&&y<radar::mapEnd-1)display.box(x,y,2,2,radar::cyan);
        }
    }
    return true;
}
}
