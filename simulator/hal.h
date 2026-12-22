#pragma once
// Browser peripherals for the same setup(), loop(), touchscreen and feed worker.
#ifndef GIGI_UI_TEST
#include <emscripten.h>
#endif
#include <atomic>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <ctime>
#include <cctype>
#include <string>
#include <vector>
#include <thread>
#include <mutex>
#include <deque>
#include <condition_variable>
constexpr double PI=M_PI,DEG_TO_RAD=PI/180,RAD_TO_DEG=180/PI;
constexpr int OUTPUT=1,LOW=0,HIGH=1,WL_CONNECTED=3,WIFI_STA=1,WIFI_SCAN_RUNNING=-1;
enum wifi_auth_mode_t {WIFI_AUTH_OPEN,WIFI_AUTH_SECURED};
inline void pinMode(int,int){}
inline void digitalWrite(int,int){}
inline void delay(int){}
inline void configTime(int,int,const char*,const char*,const char*){}
#ifdef GIGI_UI_TEST
uint32_t testClock=100;
inline uint32_t millis(){return testClock;}
#else
inline uint32_t millis(){static const double start=emscripten_get_now();return uint32_t(emscripten_get_now()-start)+1;}
#endif
inline void* ps_malloc(size_t n){return malloc(n);}
inline void* ps_realloc(void *p,size_t n){return realloc(p,n);}
template<class T>T sq(T x){return x*x;}
template<class T>T constrain(T x,T a,T b){return std::max(a,std::min(b,x));}

struct String:std::string{
    using std::string::string;
    String()=default;
    String(const std::string &s):std::string(s){}
    explicit String(int n):std::string(std::to_string(n)){}
    String(double v,int digits){char b[64];snprintf(b,sizeof b,"%.*f",digits,v);assign(b);}
    void trim(){while(!empty()&&back()==' ')pop_back();erase(0,find_first_not_of(' '));}
    void toUpperCase(){for(char &c:*this)c=toupper((unsigned char)c);}
    void toCharArray(char *p,size_t n)const{snprintf(p,n,"%s",c_str());}
    bool startsWith(const char *p)const{return !compare(0,strlen(p),p);}
    bool endsWith(const char *p)const{return size()>=strlen(p)&&!compare(size()-strlen(p),strlen(p),p);}
    void remove(size_t i,size_t n=npos){if(i<size())erase(i,n);}
    String substring(size_t a,size_t b=npos)const{return a<size()?substr(a,b-a):"";}
    int indexOf(char c,size_t a=0)const{return int(find(c,a));}
    float toFloat()const{return atof(c_str());}
};
inline String operator+(const std::string& s,int n){return s+std::to_string(n);}
struct Stream{virtual int peek()=0;virtual int read()=0;virtual int available()=0;virtual void flush()=0;
    virtual size_t write(uint8_t)=0;virtual size_t write(const uint8_t*,size_t)=0;};
struct {
    void begin(int){}
    void println(const char *str){puts(str);}
    template<typename...Args>void printf(const char *fmt,Args...args){::printf(fmt,args...);}
} Serial;
struct {unsigned getFreeHeap(){return 0;}unsigned getFreePsram(){return 0;}} ESP;

#ifdef GIGI_UI_TEST
#include <map>
std::map<std::string,std::vector<uint8_t>> memorySettings;
bool storageFailure=false;
int readSetting(const char *key,void *dst,int n){
    auto &data=memorySettings[key];
    if(dst&&n==int(data.size()))memcpy(dst,data.data(),n);
    return int(data.size());
}
int writeSetting(const char *key,const void *src,int n){
    if(storageFailure)return 0;
    const auto *bytes=static_cast<const uint8_t*>(src);
    memorySettings[key]={bytes,bytes+n};
    return n;
}
#else
EM_JS(int,localAirportsFirst,(),{
    return (Module["localAirports"]||{}).showFirst===true?1:0;
});
EM_JS(int,readLocalAirport,(int group,int index,char *label,char *station,double *lat,double *lon),{
    const local=Module["localAirports"]||[];
    const rows=group===0?(local.other||[]):group===1?(local.presets||local):(local.previous||[]);
    const row=rows[index];
    if(!Array.isArray(row)||row.length!==4)return 0;
    const [name,icao,y,x]=row;
    if(typeof name!=="string"||!name||typeof icao!=="string"||!/^[A-Z]{4}$/.test(icao)
       ||!Number.isFinite(y)||!Number.isFinite(x)||Math.abs(y)>85||Math.abs(x)>180)return 0;
    stringToUTF8(name,label,26);
    stringToUTF8(icao,station,5);
    HEAPF64[lat>>3]=y;HEAPF64[lon>>3]=x;
    return 1;
});
EM_JS(void,browserPurge,(),{
    const req=new XMLHttpRequest();
    req.open('POST','/purge',false);
    try{req.send();}catch{}
});
EM_JS(int,browserGet,(const char *url,uint8_t *dest,int limit,const char *auth,const char *body,uint32_t *retry,uint32_t *age),{
    try{
        const xhr=new XMLHttpRequest();
        const key=UTF8ToString(auth),form=UTF8ToString(body);
        xhr.open(key||form?'POST':'GET','/feed?url='+encodeURIComponent(UTF8ToString(url)),false);
        xhr.responseType='arraybuffer';
        xhr.send(key||form?JSON.stringify({key,form}):null);
        const pause=xhr.getResponseHeader('Retry-After');
        HEAPU32[retry>>2]=Math.min(2592000,Math.max(0,Number(pause)||Math.ceil((Date.parse(pause)-Date.now())/1000)||0));
        const ttl=xhr.getResponseHeader('X-Cache-TTL');
        if(ttl!==null)HEAPU32[age>>2]=Number(ttl);
        if(xhr.status!==200)return -xhr.status;
        if(!xhr.response||xhr.response.byteLength>limit)return 0;
        HEAPU8.set(new Uint8Array(xhr.response),dest);
        return xhr.response.byteLength;
    }catch(e){return 0;}
});
EM_JS(int,readSetting,(const char *key,void *dst,int n),{
    try{
        const value=atob(localStorage.getItem('gigi.board.'+UTF8ToString(key))||"");
        if(dst&&value.length===n)for(let i=0;i<n;i++)HEAPU8[dst+i]=value.charCodeAt(i);
        return value.length;
    }catch{return 0;}
});
EM_JS(int,writeSetting,(const char *key,const void *src,int n),{
    try{
        localStorage.setItem('gigi.board.'+UTF8ToString(key),btoa(String.fromCharCode(...HEAPU8.subarray(src,src+n))));
        return n;
    }catch{return 0;}
});
#endif
struct Preferences {
    // The browser uses its host connection. Never store real Wi-Fi credentials.
    bool demo=true;
    bool begin(const char*,bool){return true;}
    bool isKey(const char *k){return getBytesLength(k)>0;}
    size_t getBytesLength(const char *k){return !strcmp(k,"profile")?(demo?97:0):readSetting(k,nullptr,0);}
    size_t getBytes(const char *k,void *p,size_t n){
        if(!strcmp(k,"profile")){memset(p,0,n);snprintf((char*)p,n,"Browser network");return n;}
        return readSetting(k,p,n);
    }
    size_t putBytes(const char *k,const void *p,size_t n){
        if(!strcmp(k,"profile")){demo=true;return n;}
        return writeSetting(k,p,n);
    }
    uint8_t getUChar(const char *k,uint8_t fallback){uint8_t v=fallback;readSetting(k,&v,1);return v;}
    void putUChar(const char *k,uint8_t v){writeSetting(k,&v,1);}
    bool remove(const char *){
#ifdef GIGI_UI_TEST
        if(storageFailure)return false;
#endif
        demo=false;return true;
    }
};
struct IP {
    operator uint32_t(){return 1;}
    String toString(){return "Browser connection";}
};
struct {
    std::atomic<bool> connected{false};
    int status(){return connected?WL_CONNECTED:0;}
    void begin(const char*,const char*){connected=true;}
    void disconnect(bool,bool){connected=false;}
    void persistent(bool){} void mode(int){} void setSleep(bool){} void setAutoReconnect(bool){}
    IP localIP(){return {};}
    void scanDelete(){} void scanNetworks(bool){} int scanComplete(){return 1;}
    int RSSI(int){return -40;}
    String SSID(int){return "Browser network";}
    wifi_auth_mode_t encryptionType(int){return WIFI_AUTH_OPEN;}
} WiFi;
struct {
    uint8_t data[11]{};int next=0;
    void begin(int,int){} void beginTransmission(int){}void write(int){}
    int endTransmission(bool=true){return 0;}
    int requestFrom(int,int n){next=0;return n;}
    uint8_t read(){return data[next++];}
} Wire;
struct TFT_eSPI {
    uint16_t display[240*320]={};
    unsigned serial=0;
    int width(){return 240;}int height(){return 320;}
    void init(){}void setRotation(int){} void invertDisplay(bool){}void setSwapBytes(bool){}
    void drawString(const char*,int,int,int){}
    void fillScreen(uint16_t c){std::fill_n(display,240*320,c);serial++;}
    void drawRoundRect(int x,int y,int w,int h,int,uint16_t c){
        for(int i=1;i<w-1;i++)display[y*240+x+i]=display[(y+h-1)*240+x+i]=c;
        for(int i=1;i<h-1;i++)display[(y+i)*240+x]=display[(y+i)*240+x+w-1]=c;
        serial++;
    }
    void pushImage(int x,int y,int w,int h,const uint16_t *pixels){
        for(int j=0;j<h;j++)memcpy(display+240*(y+j)+x,pixels+w*j,2*w);
        serial++;
    }
};
struct Queue {
    size_t size;
    std::deque<std::vector<uint8_t>> items;
    std::mutex guard;std::condition_variable cv;
    explicit Queue(size_t n):size(n){}
};
using QueueHandle_t=Queue*;
constexpr int pdPASS=1,portMAX_DELAY=-1;
inline Queue* xQueueCreate(int,size_t n){return new Queue(n);}
inline int uxQueueMessagesWaiting(Queue *q){
    std::lock_guard<std::mutex> l(q->guard);return q->items.size();
}
inline void send(Queue *q,const void *p,bool replace){
    std::lock_guard<std::mutex> l(q->guard);
    if(replace)q->items.clear();
    auto b=(const uint8_t*)p;
    q->items.emplace_back(b,b+q->size);q->cv.notify_one();
}
inline void xQueueSend(Queue *q,const void *p,int){send(q,p,false);}
inline void xQueueOverwrite(Queue *q,const void *p){send(q,p,true);}
inline bool xQueueReceive(Queue *q,void *p,int wait){
    std::unique_lock<std::mutex> l(q->guard);
    if(wait)q->cv.wait(l,[&]{return !q->items.empty();});
    if(q->items.empty())return false;
    memcpy(p,q->items.front().data(),q->size);
    q->items.pop_front();return true;
}
inline int xTaskCreatePinnedToCore(void(*f)(void*),const char*,int,void *ctx,int,void*,int){
    std::thread(f,ctx).detach();return pdPASS;
}
