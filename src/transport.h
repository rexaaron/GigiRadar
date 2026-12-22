#pragma once
// Each worker has its own response buffer and TLS connection. Keep a session
// only for the same origin. A closed keep-alive gets one fresh connection.
#ifndef __EMSCRIPTEN__
std::atomic<int> waiting{0};
#endif
using namespace providers;
String encodeField(const char *text){
    String out;
    while(*text){
        unsigned char c=*text++;
        if(isalnum(c)||strchr("-_.~",c))out+=char(c);
        else{char code[4];snprintf(code,sizeof code,"%%%02X",c);out+=code;}
    }
    return out;
}
// Keep two reusable sockets, but let only one worker do TLS work at a
// time. Acquire after reserving a socket to avoid blocking its current owner.
std::mutex exchangeLock;
void pauseWorker(unsigned ms){
#ifdef __EMSCRIPTEN__
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
#else
    delay(ms);
#endif
}
struct Transport {
    bool firstRequest=true;
    uint8_t *bytes=nullptr;
    size_t size=0,capacity=0;
    int status=0;
    uint32_t retrySeconds=0,maxAge=UINT32_MAX;
    String token;
    uint32_t tokenSince=0,tokenMs=0;
    unsigned tokenGeneration=0;
    // The data worker owns this bounded, on-demand response cache.
    struct Entry {String url;uint8_t *body=nullptr;size_t bytes=0;uint32_t stamp=0,ttl=0;};
    Entry entries[16];
    unsigned next=0;
    void clear(){
        for(auto &e:entries){free(e.body);e=Entry{};}
    }
    void remember(const String &url,uint32_t ttl){
        if(!ttl||!maxAge||size>98304)return;
        size_t used=0;
        for(auto &e:entries)used+=e.bytes;
        while(used+size>393216){
            auto &e=entries[next++%16];used-=e.bytes;free(e.body);e=Entry{};
        }
        auto &e=entries[next++%16];
        free(e.body);e=Entry{};
        e.body=(uint8_t*)ps_malloc(size);
        if(!e.body)return;
        memcpy(e.body,bytes,size);e.bytes=size;e.url=url;e.stamp=millis();
        e.ttl=std::min(ttl,std::min(604800u,maxAge)*1000u);
    }
    bool begin(size_t n){
        capacity=n;
        bytes=static_cast<uint8_t*>(ps_malloc(n));
        return bytes!=nullptr;
    }
#ifndef __EMSCRIPTEN__
    esp_http_client_handle_t client=nullptr;
    String host;
    bool overflow=false;
    static esp_err_t event(esp_http_client_event_t *e){
        auto &body=*static_cast<Transport*>(e->user_data);
        if(e->event_id==HTTP_EVENT_ON_HEADER&&e->header_key&&e->header_value){
            const auto v=e->header_value;
            if(!strcasecmp(e->header_key,"Retry-After")||!strcasecmp(e->header_key,"X-Rate-Limit-Retry-After-Seconds")){
                char *end=nullptr;
                unsigned long seconds=strtoul(v,&end,10);
                if(end&&*end){
                    struct tm gmt{};
                    seconds=strptime(v,"%a, %d %b %Y %H:%M:%S GMT",&gmt)?
                        (unsigned long)std::max(0.,difftime(mktime(&gmt),time(nullptr))):0;
                }
                body.retrySeconds=std::max(body.retrySeconds,uint32_t(std::min(seconds,2592000UL)));
            }
            if(!strcasecmp(e->header_key,"Cache-Control")){
                if(strcasestr(v,"no-store")||strcasestr(v,"no-cache"))body.maxAge=0;
                else if(const char *p=strcasestr(v,"max-age="))body.maxAge=std::min(body.maxAge,uint32_t(strtoul(p+8,nullptr,10)));
            }
        }
        if(e->event_id==HTTP_EVENT_ON_DATA&&e->data_len>0){
            if(size_t(e->data_len)>body.capacity-body.size)body.overflow=true;
            else{
                memcpy(body.bytes+body.size,e->data,e->data_len);
                body.size+=e->data_len;
            }
        }
        return ESP_OK;
    }
    void close(){
        if(client){esp_http_client_cleanup(client);--updates::feedSockets;}
        client=nullptr;
        host="";
    }
    bool reserve(){
        // Two concurrent TLS connections fit even while the web server runs.
        ++waiting;
        for(int i=0;i<600&&updates::job==updates::Job::Idle;i++){
            int n=updates::feedSockets.load();
            if(n<2&&updates::feedSockets.compare_exchange_strong(n,n+1)){
                --waiting;return true;
            }
            delay(20);
        }
        --waiting;return false;
    }
    bool exchange(String url,Id id,const String &key,const String &form){
        if(id==Geo||id==Thunder||id==Stadia)
            url+=String(id==Geo?"?apiKey":id==Stadia?"?api_key":"?apikey")+"="+encodeField(key.c_str());
        status=0;
        if(!url.startsWith("https://")||WiFi.status()!=WL_CONNECTED||updates::job!=updates::Job::Idle){
            close();return false;
        }
        uint32_t started=millis();
        String domain=url.substring(8,url.indexOf('/',8));
        if(host!=domain)close();
        bool reuse=client;
        for(int attempt=0;attempt<(reuse&&!id?2:1);++attempt){
            size=0;overflow=false;retrySeconds=0;
            if(client&&esp_http_client_set_url(client,url.c_str())!=ESP_OK)close();
            if(!client){
                esp_http_client_config_t options{};
                options.url=url.c_str();
                options.crt_bundle_attach=esp_crt_bundle_attach;
                options.keep_alive_enable=true;
                options.user_agent="GigiRadar/1.0 (ESP32-S3 desk display)";
                options.event_handler=event;options.user_data=this;
                options.timeout_ms=domain=="aviationweather.gov"?9000:5500;options.disable_auto_redirect=true;
                options.buffer_size=4096;
                if(!reserve())return false;
                client=esp_http_client_init(&options);
                if(!client){--updates::feedSockets;return false;}
                host=domain;
            }
            if(form.length()){
                esp_http_client_set_method(client,HTTP_METHOD_POST);
                esp_http_client_set_header(client,"Content-Type","application/x-www-form-urlencoded");
                esp_http_client_set_post_field(client,form.c_str(),form.length());
            }else if(id==Sky||id==Lol){
                const char *name=id==Sky?"Authorization":"x-api-key";
                esp_http_client_delete_header(client,name);
                if(key.length()&&esp_http_client_set_header(client,name,key.c_str())!=ESP_OK){close();return false;}
            }
            esp_err_t err;
            {
                Lock turn(exchangeLock);
                if(updates::job!=updates::Job::Idle){close();return false;}
                if(firstRequest){
                    firstRequest=false;
                    bootdiag::mark(id==Noaa||id==Meteo?bootdiag::Weather:
                        id==Rain||id==Osm||needsKey(id)?bootdiag::Tiles:bootdiag::Traffic);
                }
                err=esp_http_client_perform(client);
            }
            pauseWorker(30);
            status=esp_http_client_get_status_code(client);
            bool complete=err==ESP_OK&&esp_http_client_is_complete_data_received(client);
            Serial.printf("GET %s %d %u B %lu ms%s\n",host.c_str(),status,unsigned(size),millis()-started,
                          reuse&&!attempt?" reuse":"");
            if(complete&&status==200&&size&&!overflow)return true;
            if(status==204)return false;
            close();
            if(status>=300||complete||overflow||millis()-started>4500)break;
        }
        return false;
    }
#else
    void close(){}
    bool exchange(const String &url,Id,const String &key,const String &form){
        int n;
        {
            Lock turn(exchangeLock);
            n=browserGet(url.c_str(),bytes,capacity,key.c_str(),form.c_str(),&retrySeconds,&maxAge);
        }
        pauseWorker(30);
        status=n<0?-n:n?200:0;
        size=n>0?n:0;
        return size>0;
    }
#endif
    bool authenticate(const String &form,unsigned version){
        if(token.length()&&tokenGeneration==version&&millis()-tokenSince<tokenMs)return true;
        token="";
        bool ok=exchange("https://auth.opensky-network.org/auth/realms/opensky-network/protocol/openid-connect/token",Sky,"",form);
        close();
        if(!ok)return false;
        JsonDocument doc;
        if(deserializeJson(doc,bytes,size)||!doc["access_token"].is<const char*>()){status=502;return false;}
        token=String("Bearer ")+doc["access_token"].as<const char*>();
        tokenSince=millis();tokenMs=std::max(1,std::min(3600,doc["expires_in"]|1800)-60)*1000u;
        tokenGeneration=version;return true;
    }
    bool get(const String &url,Id id=None,uint32_t cost=1,uint32_t ttl=0){
        status=0;retrySeconds=0;size=0;maxAge=UINT32_MAX;
        if(ttl)for(auto &e:entries)if(e.body&&url==e.url&&millis()-e.stamp<std::min(e.ttl,ttl)){
            memcpy(bytes,e.body,e.bytes);size=e.bytes;status=200;return true;
        }
        if(!providers::start(id,cost))return false;
        String key,form;
        unsigned version;
        {
            Lock lock(guard);version=generation;
            if(keyed(id)){
                if(id==Sky)form="grant_type=client_credentials&client_id="+encodeField(credentials.value[ClientId])+
                    "&client_secret="+encodeField(credentials.value[ClientSecret]);
                else key=credentials.value[field(id)];
            }
        }
        bool ok=false;
        for(int i=0;i<2;++i){
            if(form.length()){
                if(!authenticate(form,version))break;
                key=token;
            }
            ok=exchange(url,id,key,"");
            if(status!=401||!form.length())break;
            token="";
            if(!i){
                // A failed states query may also count towards the daily budget.
                Lock lock(guard);
                if(usage.daily[id]+cost>dailyLimit(id))break;
                usage.daily[id]+=cost;usage.monthly[id]+=cost;dirty=true;
            }
        }
        providers::finish(id,ok?200:status==200?502:status,retrySeconds);
        if(ok&&ttl)remember(url,ttl);
        return ok;
    }
    bool json(const String &url,JsonDocument &doc,Id id=None,uint32_t ttl=0){
        if(!get(url,id,1,ttl))return false;
        auto err=deserializeJson(doc,bytes,size);
        if(err)Serial.printf("JSON %s\n",err.c_str());
        return !err;
    }
};
Transport maps,data,weather;
