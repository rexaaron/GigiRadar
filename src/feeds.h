#pragma once
#ifndef __EMSCRIPTEN__
#include <esp_http_client.h>
#include <LittleFS.h>
#include <esp_littlefs.h>
#include <sys/stat.h>
#endif
#include <ArduinoJson.h>
#include <lodepng.h>
#include <new>
#ifdef __EMSCRIPTEN__
#include <chrono>
#endif
#include "feed_types.h"

namespace feeds {
QueueHandle_t requests,mapRequests,reportRequests,ready,available;
#include "transport.h"
#include "tile_store.h"
struct Alloc:ArduinoJson::Allocator {
    void *allocate(size_t n) override{return ps_malloc(n);}
    void deallocate(void *p) override{free(p);}
    void *reallocate(void *p,size_t n) override{return ps_realloc(p,n);}
} alloc;
#include "geocode.h"
// The UI owns each published result until it returns it to this pool. Even
// with all three layers visible, both workers can make progress independently.
Result *take(const View &v,Layer layer){
    Result *out;
    xQueueReceive(available,&out,portMAX_DELAY);
    out->layer=layer;out->revision=v.revision;out->requested=v.requested;
    out->mapCredit=out->trafficSource=out->photoSource="";out->reportWait=0;
    out->fetched=0;out->complete=true;out->rateLimited=false;out->retrySeconds=0;
    return out;
}
void publish(Result *out){xQueueSend(ready,&out,portMAX_DELAY);}
void release(Result *&out){
    if(out)xQueueSend(available,&out,0);
    out=nullptr;
}
double worldY(double lat){return (1-asinh(tan(lat*DEG_TO_RAD))/PI)/2;}
struct Tile {String url;uint8_t *pixels=nullptr;uint32_t used=0,loaded=0,ttl=0;};
Tile cache[12];
Tile *cached(const String &url){
    for(auto &t:cache)if(t.url==url&&millis()-t.loaded<t.ttl)return &t;
    return nullptr;
}
uint8_t *decode(){
    if(maps.size<33||memcmp(maps.bytes+16,"\0\0\1\0\0\0\1\0",8))return nullptr;
    unsigned w,h;
    uint8_t *rgba=nullptr;
    unsigned err=lodepng_decode32(&rgba,&w,&h,maps.bytes,maps.size);
    if(err||w!=256||h!=256){Serial.printf("PNG error %u\n",err);free(rgba);return nullptr;}
    return rgba;
}
struct Piece {
    String url;
    uint32_t key;
    int x0,y0,area;
    bool hit;
};
uint8_t *tile(const Piece &piece,Id id,bool &store){
    if(auto t=cached(piece.url)){t->used=millis();return t->pixels;}
    uint8_t *rgba=nullptr;
    uint32_t ttl=tileStore::ttl;
    if(id==Osm&&tileStore::load(piece.key)){
        rgba=decode();
        if(rgba)Serial.println("Map tile from flash");
    }
    if(!rgba){
        if(!maps.get(piece.url,id))return nullptr;
        if(id==Rain)ttl=interval(Radar)/1000;
        else if(id!=Osm)ttl=id==Stadia&&maps.maxAge==UINT32_MAX?0:interval(Maps)/1000;
        ttl=std::min(ttl,maps.maxAge);
        rgba=decode();
        if(!rgba){providers::finish(id,502);return nullptr;}
        store=id==Osm&&ttl>=tileStore::ttl;
    }
    Tile *slot=cache;
    for(auto &t:cache)if(!t.pixels||millis()-t.used>millis()-slot->used)slot=&t;
    free(slot->pixels);slot->pixels=rgba;slot->url=piece.url;slot->ttl=ttl*1000u;slot->used=slot->loaded=millis();
    return rgba;
}
String radarPath;
uint32_t radarCheck;
time_t radarTime;
bool radarSource(){
    if(!radarCheck||millis()-radarCheck>=interval(Radar)){
        JsonDocument doc(&alloc);
        if(maps.json("https://api.rainviewer.com/public/weather-maps.json",doc,Rain)){
            JsonArray past=doc["radar"]["past"];
            if(past.size()){
                JsonObject last=past[past.size()-1];
                radarCheck=millis();radarPath=last["path"]|"";
                radarTime=last["time"].as<time_t>();
            }
        }
    }
    return radarPath.startsWith("/v2/radar/")&&time(nullptr)-radarTime<=1800;
}
void preview(const View &v,const Result &work){
    if(v.routeMap)return;
    auto frame=take(v,Layer::Map);
    memcpy(frame->map,work.map,sizeof frame->map);
    frame->mapCredit=work.mapCredit;frame->mapped=work.mapped;frame->wx=work.wx;frame->complete=false;
    publish(frame);
}
const char *credit(Id id){
    switch(id){
    case Geo:return "Powered by Geoapify / (c) OSM";
    case Stadia:return "(c) Stadia Maps / OpenMapTiles / OSM";
    case Thunder:return "(c) Thunderforest / OpenStreetMap";
    default:return "(c) OpenStreetMap contributors";
    }
}
String raster(Id id,const String &path){
    const char *base=id==Geo?"https://maps.geoapify.com/v1/tile/osm-bright/":
        id==Stadia?"https://tiles.stadiamaps.com/tiles/alidade_smooth/":
        id==Thunder?"https://api.thunderforest.com/outdoors/":"https://tile.openstreetmap.org/";
    return String(base)+path+".png";
}
void layers(const View &v,Result &out,int left,int top){
    std::fill_n(out.map,radar::mapPixels,v.light?radar::rgb(217,230,236):radar::rgb(16,33,44));
    out.mapped=false;out.wx=v.rain?"...":"OFF";
    for(int pass=0;pass<=int(v.rain);pass++){
        if(uxQueueMessagesWaiting(mapRequests))return;
        if(pass&&!radarSource()){out.wx="N/A";return;}
        int z=pass?7:v.zoom,scale=1<<(v.zoom-z),cols=1<<z;
        Chain sources=pass?Chain{}:chain(Maps);
        if(pass)sources.ids[0]=Rain;
        for(auto id:sources.ids){
            if(!id)break;
            if(needsKey(id)){Lock lock(guard);if(!keyed(id))continue;}
            if(!pass){
                out.mapCredit=credit(id);
                std::fill_n(out.map,radar::mapPixels,v.light?radar::rgb(217,230,236):radar::rgb(16,33,44));
            }
            bool ok=true,echo=false;
            Piece pieces[4];
            int n=0;
            for(int ty=floor(double(top)/(256*scale));ty<=floor(double(top+radar::mapH-1)/(256*scale));ty++)
            for(int tx=floor(double(left)/(256*scale));tx<=floor(double(left+239)/(256*scale));tx++){
                if(ty<0||ty>=cols)continue;
                int wrapped=(tx+cols)%cols;
                String path=String(z)+"/"+wrapped+"/"+ty;
                Piece &p=pieces[n++];
                p.url=pass?"https://tilecache.rainviewer.com"+radarPath+"/256/"+path+"/2/1_1.png":
                           raster(id,path);
                p.key=(uint32_t(z)<<28)|(wrapped<<14)|ty;
                p.x0=tx*256*scale-left;p.y0=ty*256*scale-top;
                p.area=(std::min(240,p.x0+256*scale)-std::max(0,p.x0))*
                       (std::min(radar::mapH,p.y0+256*scale)-std::max(0,p.y0));
                p.hit=cached(p.url)!=nullptr;
            }
            // Render cached pieces immediately, then fetch the largest visible gap first.
            std::sort(pieces,pieces+n,[](const Piece &a,const Piece &b){
                return a.hit!=b.hit?a.hit:a.area>b.area;
            });
            for(int i=0;i<n;++i){
                if(uxQueueMessagesWaiting(mapRequests))return;
                auto &piece=pieces[i];
                bool store=false;
                auto p=tile(piece,id,store);
                if(!p){ok=false;break;}
                int x0=piece.x0,y0=piece.y0;
                for(int y=std::max(0,y0);y<std::min(radar::mapH,y0+256*scale);y++)
                for(int x=std::max(0,x0);x<std::min(240,x0+256*scale);x++){
                    auto c=p+4*((y-y0)/scale*256+(x-x0)/scale);
                    auto &pixel=out.map[y*240+x];
                    if(pass){
                        uint16_t color=radar::rgb(c[0],c[1],c[2]);
                        echo|=c[3]>0;pixel=radar::Radar<TFT_eSPI>::mix(pixel,color,c[3]*12/255);
                    }else pixel=radar::chart(c[0],c[1],c[2],v.light);
                }
                if(!pass&&i+1<n&&!pieces[i+1].hit)preview(v,out);
                if(store)tileStore::save(piece.key);
            }
            if(!pass){
                out.mapped=ok;
                if(ok&&v.rain)preview(v,out);
            }else out.wx=!ok?"N/A":time(nullptr)-radarTime>1800?"STALE":echo?"RAIN":"CLEAR";
            if(ok)break;
        }
    }
}
int kind(String t,String cat){
    if(cat=="A7"||t=="R44"||t=="R22"||t=="EC35"||t=="H145")return 2;
    if(t.startsWith("A3")||t.startsWith("A2")||t.startsWith("B7")||t.startsWith("B3")&&t.endsWith("M")||
       t.startsWith("E1")||t.startsWith("E2")||t.startsWith("CRJ")||t.startsWith("DH8")||
       t.startsWith("AT7")||t.startsWith("BCS")||cat=="A5"||cat=="A3")return 0;
    if(cat=="A1"||cat=="A2"||t.startsWith("C1")||t.startsWith("PA")||t.startsWith("SR2"))return 1;
    return 3;
}
// The data worker is the sole owner of both this filtered document and
// data.bytes, which backs its zero-copy strings. Invalidate before any reuse.
struct TrafficCache {
    JsonDocument doc{&alloc};
    uint32_t stamp=0;
    Id source=None;
    int radius=0;
    double lat=0,lon=0;
    void clear(){doc.clear();stamp=0;}
    bool covers(const View &v,int distance)const{
        if(!stamp||millis()-stamp>=interval(Traffic)||distance>radius)return false;
        double a=(v.lat-lat)*DEG_TO_RAD*.5,b=(v.lon-lon)*DEG_TO_RAD*.5;
        double d=sq(sin(a))+cos(v.lat*DEG_TO_RAD)*cos(lat*DEG_TO_RAD)*sq(sin(b));
        return 6880.13*asin(sqrt(std::min(1.0,d)))+distance<=radius;
    }
} trafficCache;
bool skyTraffic(const View &v,int radius,JsonDocument &doc){
    double dy=radius/60.,dx=dy/cos(v.lat*DEG_TO_RAD);
    double west=std::max(-180.,v.lon-dx),east=std::min(180.,v.lon+dx);
    double south=std::max(-90.,v.lat-dy),north=std::min(90.,v.lat+dy);
    double area=(north-south)*(east-west);
    String url="https://opensky-network.org/api/states/all?lamin="+String(south,5)+"&lomin="+String(west,5)+
        "&lamax="+String(north,5)+"&lomax="+String(east,5);
    if(!data.get(url,Sky,area<=25?1:area<=100?2:area<=400?3:4))return false;
    JsonDocument raw(&alloc);
    if(deserializeJson(raw,data.bytes,data.size)||!raw["time"].is<double>()||
       (!raw["states"].is<JsonArray>()&&!raw["states"].isNull()))return false;
    doc["now"]=raw["time"];
    auto ac=doc["ac"].to<JsonArray>();
    for(JsonArray row:raw["states"].as<JsonArray>()){
        if(row.size()<11||row[8].as<bool>()||row[3].isNull()||row[5].isNull()||row[6].isNull())continue;
        auto a=ac.add<JsonObject>();
        a["hex"]=row[0];a["flight"]=row[1];a["lon"]=row[5];a["lat"]=row[6];
        a["seen_pos"]=raw["time"].as<double>()-row[3].as<double>();
        if(!row[7].isNull())a["alt_baro"]=int(round(row[7].as<double>()*3.28084));
        if(!row[9].isNull())a["gs"]=row[9].as<double>()*1.943844;
        a["track"]=row[10];
        int c=row[17]|0;
        if(c>=2&&c<=8)a["category"]=c==8?"A7":c<4?"A1":"A3";
    }
    return !doc.overflowed();
}
bool fetchAircraft(Id id,const View &v,int radius,JsonDocument &doc){
    if(id==Sky)return skyTraffic(v,radius,doc);
    String url=String(id==Fi?"https://opendata.adsb.fi/api/v3/lat/":"https://api.adsb.lol/v2/lat/")+
        String(v.lat,5)+"/lon/"+String(v.lon,5)+"/dist/"+radius;
    if(!data.get(url,id))return false;
    JsonDocument filter;
    for(auto k:{"lat","lon","alt_baro","seen_pos","gs","track","hex","r","flight","t","category"})filter["ac"][0][k]=true;
    filter["now"]=true;
    return !deserializeJson(doc,data.bytes,data.size,DeserializationOption::Filter(filter))&&
        doc["now"].is<double>()&&doc["ac"].is<JsonArray>();
}
void traffic(View v,Result &out,int world,int left,int top){
    auto &doc=trafficCache.doc;
    int radius=std::max(1,int(ceil(radar::trafficRadius*21640*cos(v.lat*DEG_TO_RAD)/world)));
    out.count=0;out.live=false;
    if(!trafficCache.covers(v,radius)){
        trafficCache.clear();
        Id source=None;
        for(auto id:chain(Traffic).ids){
            if(!id||uxQueueMessagesWaiting(requests))break;
            doc.clear();
            if(fetchAircraft(id,v,radius,doc)){
                double stamp=doc["now"].as<double>();
                if(stamp>1e11)stamp/=1000.;
                if(fabs(time(nullptr)-stamp)<120){source=id;break;}
            }
            if(data.status==200)providers::finish(id,502);
        }
        if(!source){
            out.retrySeconds=interval(Traffic)/1000;
            auto choices=chain(Traffic);
            Lock lock(guard);
            for(auto id:choices.ids)if(id){
                auto limit=dailyLimit(id);
                if(stats[id].status==429||(limit&&usage.daily[id]>=limit))out.rateLimited=true;
            }
            return;
        }
        trafficCache.source=source;
        trafficCache.radius=radius;trafficCache.lat=v.lat;trafficCache.lon=v.lon;
        trafficCache.stamp=millis();
    }
    out.trafficSource=names[trafficCache.source];
    out.fetched=trafficCache.stamp;
    double stamp=doc["now"].as<double>();
    if(stamp>1e11)stamp/=1000;
    out.live=fabs(time(nullptr)-stamp)<120;
    for(JsonObject a:doc["ac"].as<JsonArray>()){
        if(a["alt_baro"]=="ground"||a["seen_pos"].as<float>()>60||a["lat"].isNull()||a["lon"].isNull())continue;
        if(!a["lat"].is<double>()||!a["lon"].is<double>()||fabs(a["lat"].as<double>())>85||fabs(a["lon"].as<double>())>180)continue;
        int x=(int(round((a["lon"].as<double>()+180)*world/360))-left+world)%world;
        int y=round(worldY(a["lat"].as<double>())*world)-top;
        if(x<0||x>=240||y<0||y>=radar::mapH)continue;
        auto &p=out.planes[out.count++];
        String id=a["flight"]|"";id.trim();if(!id.length())id=a["hex"]|"---";
        id.toUpperCase();id.toCharArray(p.id,sizeof(p.id));
        snprintf(p.type,sizeof(p.type),"%s",a["t"]|"---");
        String hex=a["hex"]|"";hex.toUpperCase();
        if(hex.length()==6&&strspn(hex.c_str(),"0123456789ABCDEF")==6)hex.toCharArray(p.hex,sizeof p.hex);
        else p.hex[0]=0;
        snprintf(p.registration,sizeof p.registration,"%s",a["r"]|"");
        p.kind=kind(p.type,a["category"]|"");
        p.x=x;p.y=y+radar::top;
        p.lat=a["lat"].as<double>();p.lon=a["lon"].as<double>();
        p.altitude=a["alt_baro"]|-1;p.speed=round(a["gs"]|-1.f);p.heading=round(a["track"]|0.f);
        if(out.count==256)break;
    }
    auto dist=[](const radar::Plane &p){return sq(p.x-120)+sq(p.y-radar::centerY);};
    std::sort(out.planes,out.planes+out.count,[&](const radar::Plane&a,const radar::Plane&b){return dist(a)<dist(b);});
}
std::string utc(time_t t){
    struct tm tm;
    gmtime_r(&t,&tm);
    char b[24];strftime(b,sizeof b,"%d %H:%M UTC",&tm);
    return b;
}
// Each product has an independent deadline, including valid no-report
// responses. A network failure is retried without extending the other TTLs.
struct RecentReport {
    uint32_t stamps[3]{},wait[3]{};
    int units=0;
    double lat=0,lon=0;
    char station[5]{};
    radar::Airfield field;
    uint32_t fieldChecked=0;
    std::string lines[17];
    uint32_t remaining(int i)const{
        auto age=millis()-stamps[i];
        return age<wait[i]?wait[i]-age:0;
    }
};
RecentReport recent[6];
void reports(View v,Result &out,RecentReport &entry){
    auto d=out.report;
    out.field=entry.field;
    std::copy_n(entry.lines,17,d);
    for(int k=0;k<2;k++){
        if(entry.remaining(k))continue;
        entry.stamps[k]=millis();entry.wait[k]=60000;
        if(!k){
            for(int i=4;i<12;i++)d[i]="--";
            d[5]="Observation unavailable";
        }
        if(k&&d[0]!="OFFLINE"){
            auto first=take(v,Layer::Metar);
            first->field=entry.field;std::copy_n(d,17,first->report);
            first->report[2]="SYNCING";first->report[3]="Loading forecast";
            publish(first);
        }
        if(k&&uxQueueMessagesWaiting(reportRequests))return;
        d[2*k]="OFFLINE";d[2*k+1]="Report unavailable";
        JsonDocument doc(&alloc);
        if(!weather.json(String("https://aviationweather.gov/api/data/")+(k?"taf":"metar")+"?ids="+v.station+"&format=json",doc,Noaa)){
            if(weather.status==204){d[2*k]="NO REPORT";entry.wait[k]=interval(k?Taf:Metar);}
            continue;
        }
        entry.wait[k]=interval(k?Taf:Metar);
        JsonObject a=doc[0];
        if(a.isNull()||a["icaoId"]!=v.station){d[k*2]="NO REPORT";continue;}
        if(k){
            String issue=a["issueTime"]|"";
            d[2]=a["validTimeTo"].as<time_t>()<=time(nullptr)?"EXPIRED ":"ISSUED ";
            d[2]+=(issue.substring(8,10)+" "+issue.substring(11,16)+" UTC").c_str();
            d[3]=a["rawTAF"]|"--";continue;
        }
        time_t stamp=a["obsTime"].as<time_t>();
        d[0]=(time(nullptr)-stamp>5400?"OLD ":"OBS ")+utc(stamp);
        d[1]=a["rawOb"]|"--";
        d[4]=a["fltCat"]|"--";
        String sky=a["cover"]|"",wx=a["wxString"]|"";
        bool cavok=d[1].find("CAVOK")!=std::string::npos;
        d[5]=cavok?"CAVOK":sky=="BKN"?"Broken clouds":sky=="OVC"?"Overcast":
             sky=="SCT"?"Scattered clouds":sky=="FEW"?"Few clouds":sky=="CLR"||sky=="SKC"?"Clear":
             sky=="VV"?"Sky obscured":sky.length()?sky.c_str():"Sky not reported";
        if(wx.length()){
            String code=wx.substring(0,wx.indexOf(' '));
            String intensity=code[0]=='-'?"Light ":code[0]=='+'?"Heavy ":"";
            if(intensity.length())code.remove(0,1);
            d[5]=wx.c_str();
            const char *names[][2]={{"RA","Rain"},{"SN","Snow"},{"DZ","Drizzle"},{"BR","Mist"},{"FG","Fog"},
                {"TSRA","Thunderstorm with rain"},{"TS","Thunderstorm"},{"SHRA","Rain showers"},{"FZRA","Freezing rain"},{"HZ","Haze"}};
            for(auto &pair:names)if(code==pair[0])d[5]=(intensity+pair[1]).c_str();
        }
        bool metric=v.units==1,us=v.units==2;
        char buf[64];
        if(!a["wspd"].isNull()){
            String wind=a["wdir"]|"---";
            if(a["wdir"].is<int>()){snprintf(buf,sizeof buf,"%03d\177",a["wdir"].as<int>());wind=buf;}
            auto speed=[&](float f){return String(int(round(f*(metric?1.852:1))));};
            wind+=" "+speed(a["wspd"].as<float>());
            if(!a["wgst"].isNull())wind+="G"+speed(a["wgst"].as<float>());
            wind+=metric?" km/h":" kt";
            d[6]=a["wspd"]==0?"Calm":wind.c_str();
        }
        if(cavok||d[1].find(" 9999 ")!=std::string::npos)d[7]=metric?"10+ km":"6+ SM";
        else if(!a["visib"].isNull()){
            String vis=a["visib"].as<std::string>().c_str();
            d[7]=(metric?String(vis.toFloat()*1.609344,1)+(vis.endsWith("+")?"+ km":" km"):vis+" SM").c_str();
        }
        for(int i=0;i<2;i++){
            JsonVariant val=a[i?"dewp":"temp"];
            if(val.isNull())continue;
            double temp=val.as<double>();
            snprintf(buf,sizeof buf,"%g \177%c",us?round((temp*1.8+32)*10)/10:temp,us?'F':'C');
            d[8+i]=buf;
        }
        if(!a["altim"].isNull()){
            double p=a["altim"].as<double>();
            snprintf(buf,sizeof buf,us?"%.2f inHg":"%.0f hPa",us?p/33.86389:p);
            d[10]=buf;
        }
        int base=a["vertVis"]|100000;
        for(JsonObject c:a["clouds"].as<JsonArray>())
            if(c["cover"]=="OVC"||c["cover"]=="BKN"||c["cover"]=="VV")base=std::min(base,c["base"]|100000);
        if(base<100000)d[11]=(metric?String(int(round(base*.3048)))+" m":String(base)+" ft").c_str();
        else if(cavok||sky=="CLR"||sky=="FEW"||sky=="SCT"||sky=="SKC"||sky=="NSC")d[11]="None reported";
    }
    if(uxQueueMessagesWaiting(reportRequests))return;
    if(!entry.fieldChecked||millis()-entry.fieldChecked>=(entry.field.loaded?86400000u:300000u)){
        auto first=take(v,Layer::Metar);
        first->field=entry.field;std::copy_n(d,17,first->report);publish(first);
        entry.fieldChecked=millis();
        JsonDocument doc(&alloc);
        if(weather.json(String("https://aviationweather.gov/api/data/airport?ids=")+v.station+"&format=json",doc,Noaa)){
            radar::Airfield field;
            field.loaded=true;
            for(JsonObject a:doc.as<JsonArray>())if(a["icaoId"]==v.station){
                for(JsonObject r:a["runways"].as<JsonArray>())
                    field.add(r["id"]|"",r["alignment"]|-1);
            }
            entry.field=field;
        }else if(weather.status==204){entry.field={};entry.field.loaded=true;}
        out.field=entry.field;
        if(uxQueueMessagesWaiting(reportRequests))return;
    }
    if(!entry.remaining(2)||fabs(entry.lat-v.lat)>.02||fabs(entry.lon-v.lon)>.02){
        auto first=take(v,Layer::Metar);
        first->field=entry.field;std::copy_n(d,17,first->report);publish(first);
        entry.lat=v.lat;entry.lon=v.lon;
        entry.stamps[2]=millis();entry.wait[2]=60000;
        for(int i=12;i<17;i++)d[i]="--";
        d[12]="Unavailable";
        String url="https://api.open-meteo.com/v1/forecast?latitude="+String(v.lat,5)+"&longitude="+String(v.lon,5)+
            "&current=temperature_2m,relative_humidity_2m,precipitation,cloud_cover";
        JsonDocument doc(&alloc);
        if(weather.json(url,doc,Meteo)&&doc["current"]["time"].is<const char*>()){
            auto current=doc["current"].as<JsonObject>();
            String stamp=current["time"]|"";
            d[12]=(stamp.substring(11,16)+" UTC").c_str();
            const char *fields[]={"temperature_2m","relative_humidity_2m","precipitation","cloud_cover"};
            for(int i=0;i<4;i++){
                if(!current[fields[i]].is<double>())continue;
                double n=current[fields[i]].as<double>();
                bool us=v.units==2;
                if(us&&i==0)n=1.8*n+32;
                if(us&&i==2)n/=25.4;
                d[13+i]=(String(n,i==0?1:i==2?(us?2:1):0)+(i==0?(us?" F":" C"):i==2?(us?" in":" mm"):"%")).c_str();
            }
            entry.wait[2]=interval(Conditions);
        }
    }
    out.reportWait=std::max(1000u,std::min({entry.remaining(0),entry.remaining(1),entry.remaining(2)}));
    out.fetched=millis();
    std::copy_n(d,17,entry.lines);
}

void awaitClock(bool &first,unsigned offset){
    for(int i=0;i<100&&time(nullptr)<1700000000;i++)pauseWorker(100);
    if(first&&offset)pauseWorker(offset);
    first=false;
}
void mapWorker(void*){
    bool first=true;
    tileStore::mount();
    uint32_t lastUse=0;
    for(;;){
        View v;
#ifndef __EMSCRIPTEN__
        if(maps.client){
            if(!xQueueReceive(mapRequests,&v,pdMS_TO_TICKS(100))){
                if(waiting||updates::job!=updates::Job::Idle||millis()-lastUse>=4000)maps.close();
                continue;
            }
        }else
#endif
        xQueueReceive(mapRequests,&v,portMAX_DELAY);
        awaitClock(first,400);
        static unsigned cleared=0;
        if(cleared!=purge){
            cleared=purge;
            for(auto &t:cache){free(t.pixels);t=Tile{};}
            tileStore::clear();radarCheck=0;radarPath="";
        }
        if(v.clearOnly)continue;
        int world=256<<v.zoom;
        auto out=take(v,v.routeMap?Layer::RouteMap:Layer::Map);
        layers(v,*out,round((v.lon+180)*world/360)-120,round(worldY(v.lat)*world)-radar::mapH/2);
        if(uxQueueMessagesWaiting(mapRequests))release(out);
        else publish(out);
        lastUse=millis();
#ifndef __EMSCRIPTEN__
        if(waiting)maps.close();
#endif
        tileStore::flush();
    }
}
void nearbyAirports(const View &v,Nearby &out){
    out={};
    auto b=out.area=Bounds::around(v,true);
    String url=String("https://aviationweather.gov/api/data/stationinfo?bbox=")+
        String(b.south,4)+","+String(b.west,4)+","+String(b.north,4)+","+String(b.east,4)+"&format=json";
    JsonDocument doc(&alloc);
    if(!weather.json(url,doc,Noaa)){
        out.valid=weather.status==204;
        return;
    }
    if(!doc.is<JsonArray>())return;
    out.valid=true;
    for(JsonObject a:doc.as<JsonArray>()){
        const char *code=a["icaoId"]|"";
        const char *iata=a["iataId"]|"";
        if(strlen(code)!=4||strspn(code,"ABCDEFGHIJKLMNOPQRSTUVWXYZ")!=4||strlen(iata)!=3)continue;
        bool metar=false;
        for(JsonVariant type:a["siteType"].as<JsonArray>())if(type=="METAR")metar=true;
        if(!metar||!a["lat"].is<double>()||!a["lon"].is<double>())continue;
        double lat=a["lat"].as<double>(),lon=a["lon"].as<double>();
        if(!(lat>=b.south&&lat<=b.north&&lon>=b.west&&lon<=b.east))continue;
        auto &station=out.items[out.count++];
        station.lat=lat;station.lon=lon;strcpy(station.code,code);
        if(out.count==32)break;
    }
    // At low zoom the display cannot fit every label. Prefer nearby fields.
    const double scale=cos(v.lat*route::rad);
    auto distance=[&](const Nearby::Station &a){
        return sq(a.lat-v.lat)+sq((a.lon-v.lon)*scale);
    };
    std::sort(out.items,out.items+out.count,[&](const Nearby::Station &a,const Nearby::Station &b){
        return distance(a)<distance(b);
    });
}
void reportWorker(void*){
    bool first=true;
    unsigned next=0,epoch=0;
    for(;;){
        View v;
        xQueueReceive(reportRequests,&v,portMAX_DELAY);
        awaitClock(first,v.weather?0:1000);
        if(epoch!=generation){
            epoch=generation;
            for(auto &r:recent)r=RecentReport{};
        }
        if(v.clearOnly)continue;
        if(v.nearbyOnly){
            auto out=take(v,Layer::Nearby);
            nearbyAirports(v,out->nearby);
            weather.close();publish(out);continue;
        }
        RecentReport *hit=nullptr;
        for(auto &r:recent)if(*r.station&&r.units==v.units&&!strcmp(r.station,v.station))hit=&r;
        if(!hit){
            if(!v.weather)pauseWorker(100);
            if(uxQueueMessagesWaiting(reportRequests))continue;
            hit=&recent[next++%6];*hit=RecentReport{};
            strcpy(hit->station,v.station);hit->units=v.units;
        }
        auto out=take(v,Layer::Reports);
        reports(v,*out,*hit);
        weather.close();
        if(uxQueueMessagesWaiting(reportRequests)){hit->station[0]=0;release(out);}
        else publish(out);
    }
}
}
#include "photo.h"
namespace feeds {
#include "route_lookup.h"
void worker(void*){
    bool first=true;
    View v{};
    uint32_t lastUse=0;
    for(;;){
#ifndef __EMSCRIPTEN__
        // Reuse the active ADS-B connection between refreshes, but free the
        // socket if the user leaves the radar or starts a firmware update.
        if(data.client){
            if(!xQueueReceive(requests,&v,pdMS_TO_TICKS(200))){
                if(waiting||updates::job!=updates::Job::Idle||millis()-lastUse>=20000)data.close();
                continue;
            }
        }else
#endif
        xQueueReceive(requests,&v,portMAX_DELAY);
        awaitClock(first,0);
        if(uxQueueMessagesWaiting(requests))continue;
        static unsigned epoch=0;
        if(epoch!=generation){
            epoch=generation;data.clear();trafficCache.clear();
            for(auto &entry:searches)entry=SearchCache{};
        }
        if(v.clearOnly)continue;
        if(v.photoHex[0]||v.callsign[0]){
            trafficCache.clear();
            auto lookup=take(v,Layer::Journey);
            route::Journey trip{};
            Id provider=lookupRoute(v,trip);
            lookup->trip=trip;
            publish(lookup);
            if(uxQueueMessagesWaiting(requests)){data.close();continue;}
            auto out=take(v,Layer::Photo);
            loadPhoto(v.photoHex,*out);
            // The first result already unlocked the map. Fill in missing details
            // only for this selection, using the same bounded response cache.
            if(trip.available&&(!*trip.origin.city||!*trip.destination.city))
                lookupRoute(v,trip,provider);
            out->trip=trip;
            data.close();publish(out);continue;
        }
        auto out=take(v,v.query[0]?Layer::Search:v.follow?Layer::Follow:Layer::Traffic);
        if(v.query[0]){trafficCache.clear();geocode(v.query,v.airport,out->matches);}
        else{
            int world=256<<v.zoom;
            traffic(v,*out,world,round((v.lon+180)*world/360)-120,round(worldY(v.lat)*world)-radar::mapH/2);
        }
        publish(out);
        lastUse=millis();
        if(v.query[0])data.close();
    }
}
bool begin(){
#ifndef __EMSCRIPTEN__
    bootdiag::mark(bootdiag::Workers);
#endif
    constexpr int pool=8;
    requests=xQueueCreate(1,sizeof(View));
    mapRequests=xQueueCreate(1,sizeof(View));
    reportRequests=xQueueCreate(1,sizeof(View));
    ready=xQueueCreate(pool,sizeof(Result*));
    available=xQueueCreate(pool,sizeof(Result*));
    if(!requests||!mapRequests||!reportRequests||!ready||!available||
       !maps.begin(256*1024)||!data.begin(1024*1024)||!weather.begin(128*1024))return false;
    for(int i=0;i<pool;++i){
        auto mem=ps_malloc(sizeof(Result));
        if(!mem)return false;
        Result *p=new(mem) Result{};
        release(p);
    }
    // Time-slice CPU0 with its watched idle task even during long TLS calls.
    constexpr int priority=0;
    return xTaskCreatePinnedToCore(worker,"feeds",16384,nullptr,priority,nullptr,0)==pdPASS&&
           xTaskCreatePinnedToCore(reportWorker,"reports",14336,nullptr,priority,nullptr,0)==pdPASS&&
           xTaskCreatePinnedToCore(mapWorker,"tiles",16384,nullptr,priority,nullptr,0)==pdPASS;
}
}
