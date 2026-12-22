#pragma once
#include <atomic>
#include <mutex>
#include <ctime>
#include <cstring>
#include <cstdint>
#include <algorithm>

// Preferences are written by the UI. Workers take small snapshots and never
// hold the configuration lock during I/O or PNG/JPEG decoding.
namespace providers {
enum Id : uint8_t {None,Fi,Sky,Lol,Noaa,Meteo,Rain,Geo,Stadia,Thunder,Osm,Hex,Db,Vrs,Count};
enum Service : uint8_t {Traffic,Metar,Taf,Conditions,Radar,Maps,Routes,Aircraft,Services};
constexpr const char *names[]={"Off","adsb.fi","OpenSky","ADSB.lol","NOAA AWC","Open-Meteo","RainViewer",
    "Geoapify","Stadia Maps","Thunderforest","OSM","HexDB","ADSBdb","VRS / ADSB.lol"};
constexpr const char *titles[]={"Traffic","METAR","TAF","Local weather","Rain radar","Map tiles","Routes","Photo & model"};
struct Options {Id ids[4];uint32_t seconds;};
constexpr Options options[]={
    {{Fi,Sky,Lol},5},{{Noaa},180},{{Noaa},900},{{Meteo},900},{{Rain},600},
    {{Geo,Stadia,Thunder,Osm},604800},{{Hex,Db,Vrs},86400},{{Hex,Db},86400}
};
struct Rule {Id first,second;bool fallback;uint32_t seconds;};
struct Settings {
    Rule rules[Services];
    uint32_t idle=15;
    uint16_t lolDaily=500;
    Settings(){
        for(int i=0;i<Services;i++)rules[i]={options[i].ids[0],options[i].ids[1],options[i].ids[1]!=None,options[i].seconds};
    }
};
struct Credentials {char value[6][129]{};};
enum Field {ClientId,ClientSecret,LolKey,GeoKey,StadiaKey,ThunderKey};
int field(Id id){return id==Sky?ClientId:id==Lol?LolKey:id==Geo?GeoKey:id==Stadia?StadiaKey:id==Thunder?ThunderKey:-1;}
struct Usage {uint32_t day=0,month=0,daily[Count]{},monthly[Count]{};};
struct Monitor {
    uint32_t started=0,latency=0,delayMs=0,ended=0;
    int status=0,errors=0;
    bool running=false;
    uint32_t remaining(uint32_t now)const{
        uint32_t elapsed=now-ended;
        return elapsed<delayMs?delayMs-elapsed:0;
    }
};
std::mutex guard;
using Lock=std::lock_guard<std::mutex>;
Settings settings;
Credentials credentials;
Usage usage;
Monitor stats[Count];
std::atomic<unsigned> generation{1},purge{0};
std::atomic<bool> dirty{false};
Rule rule(Service s){Lock lock(guard);return settings.rules[s];}
uint32_t interval(Service s){return rule(s).seconds*1000u;}
struct Chain {Id ids[4]{};};
Chain chain(Service s){
    auto r=rule(s);
    Chain c{};c.ids[0]=r.first;
    if(!r.fallback||!r.second)return c;
    int n=1;
    c.ids[n++]=r.second;
    for(auto id:options[s].ids)if(id&&id!=r.first&&id!=r.second&&n<4)c.ids[n++]=id;
    return c;
}
bool allowed(int s,Id id){
    for(auto opt:options[s].ids)if(opt==id&&id)return true;
    return false;
}
bool valid(const Settings &cfg){
    if(cfg.idle<5||cfg.idle>300||(cfg.lolDaily!=500&&cfg.lolDaily!=1000&&cfg.lolDaily!=7200))return false;
    for(int s=0;s<Services;s++){
        auto r=cfg.rules[s];
        if(!allowed(s,r.first)||r.first==r.second||(r.second&&!allowed(s,r.second))||
           r.seconds<(s==Maps?86400u:s==Routes||s==Aircraft?21600u:options[s].seconds)||r.seconds>604800)return false;
    }
    return true;
}
bool keyed(Id id){
    int f=field(id);
    return f>=0&&credentials.value[f][0]&&(id!=Sky||credentials.value[ClientSecret][0]);
}
bool needsKey(Id id){return id==Geo||id==Stadia||id==Thunder;}
uint32_t dailyLimit(Id id){
    return id==Sky?(keyed(Sky)?4000:400):id==Lol?(keyed(Lol)?settings.lolDaily:500):
        id==Geo?12000:id==Meteo?10000:0;
}
uint32_t monthlyLimit(Id id){return id==Stadia?200000:id==Thunder?150000:0;}
void rollover(time_t now){
    if(now<1700000000)return;
    tm utc{};gmtime_r(&now,&utc);
    uint32_t day=now/86400,month=utc.tm_year*12+utc.tm_mon;
    if(usage.day!=day){usage.day=day;std::fill_n(usage.daily,Count,0);}
    if(usage.month!=month){usage.month=month;std::fill_n(usage.monthly,Count,0);}
}
bool start(Id id,uint32_t cost=1){
    if(!id)return true;
    Lock lock(guard);
    rollover(time(nullptr));
    auto &m=stats[id];
    uint32_t now=millis(),daily=dailyLimit(id),monthly=monthlyLimit(id);
    if((needsKey(id)&&!keyed(id))||m.running||m.remaining(now)||
       (daily&&usage.daily[id]+cost>daily)||(monthly&&usage.monthly[id]+cost>monthly))return false;
    m.started=now;m.running=true;
    usage.daily[id]+=cost;usage.monthly[id]+=cost;dirty=true;
    return true;
}
void finish(Id id,int status,uint32_t retry=0){
    if(!id)return;
    Lock lock(guard);
    auto &m=stats[id];
    m.running=false;m.ended=millis();m.latency=m.ended-m.started;m.status=status;
    m.delayMs=id==Fi&&m.latency<1000?1000-m.latency:0;
    if((status>=200&&status<300)||status==404){m.errors=0;return;}
    m.errors=std::min(9,m.errors+1);
    uint32_t pause=1u<<m.errors;
    if(status==429)pause=std::max(pause,retry?retry:60u);
    if(status==401||status==403)pause=std::max(pause,300u);
    m.delayMs=std::min(2592000u,std::max(pause,retry))*1000u;
}
void load(Preferences &p){
    Settings cfg;
    if(p.getBytes("sources",&cfg,sizeof cfg)==sizeof cfg&&valid(cfg))settings=cfg;
    if(p.getBytes("sourceKeys",&credentials,sizeof credentials)!=sizeof credentials)credentials={};
    for(auto &k:credentials.value)k[128]=0;
    if(p.getBytes("sourceUse",&usage,sizeof usage)!=sizeof usage)usage={};
}
void checkpoint(Preferences &p){
    static uint32_t last=0;
    if(!dirty||millis()-last<900000)return;
    Usage copy;
    {Lock lock(guard);copy=usage;dirty=false;}
    last=millis();
    if(p.putBytes("sourceUse",&copy,sizeof copy)!=sizeof copy)dirty=true;
}
}
