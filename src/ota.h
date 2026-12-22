#pragma once
#include <atomic>
#include <mutex>
#include <ArduinoJson.h>
// Arduino shadows the IDF esp_crt_bundle.h with its own API. Use the IDF bundle.
extern "C" esp_err_t esp_crt_bundle_attach(void *conf);
#include <esp_http_client.h>
#include <esp_http_server.h>
#include <esp_task_wdt.h>
#include "ota_config.h"
#include "ota_image.h"
#include "boot_diagnostics.h"
#include "ota_page.h"

#if !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE || !CONFIG_APP_ROLLBACK_ENABLE
#error "GigiRadar requires the ESP-IDF rollback bootloader and app support"
#endif
// Arduino's default initArduino() would confirm the image before setup().
extern "C" bool verifyRollbackLater(){return true;}

namespace updates {
#define GIGI_STR_IMPL(n) #n
#define GIGI_STR(n) GIGI_STR_IMPL(n)
constexpr char marker[]="GigiRadar-S3:" GIGI_STR(GIGI_BUILD);
enum class Job {Idle, Check, Install, Scheduled, Upload, Reboot};
struct State {
    Config cfg;
    char status[68]="Ready";
    uint32_t candidate=0, failed=0, pin=0, pairedAt=0, lastCheck=0;
    unsigned attempts=0, progress=0;
    bool trial=false, ready=false;
};
State state;
std::mutex mutex;
using Lock=std::lock_guard<std::mutex>;
Preferences settings;
const esp_partition_t *running;
std::atomic<Job> job{Job::Idle};
// Reserve internal RAM for update TLS handshakes by draining active feeds.
std::atomic<int> feedSockets{0};
uint32_t startup;
constexpr uint32_t pairingMs=600000;
State snapshot(){
    Lock lock(mutex);
    State copy=state;
    if(millis()-copy.pairedAt>=pairingMs)copy.pin=0;
    return copy;
}
void report(const char *text){
    Lock lock(mutex);
    strlcpy(state.status,text,sizeof state.status);
    Serial.printf("OTA %s\n",text);
}
uint32_t pair(){
    Lock lock(mutex);
    if(!state.ready||state.trial)return 0;
    state.pairedAt=millis();
    state.attempts=0;
    return state.pin=10000000+esp_random()%90000000;
}
bool request(Job next){
    Lock lock(mutex);
    if(!state.ready||state.trial||job!=Job::Idle)return false;
    if(next!=Job::Upload&&!strcmp(state.cfg.source,"manual"))return false;
    state.progress=0;
    state.candidate=0;
    state.lastCheck=millis();
    strlcpy(state.status,next==Job::Upload?"Receiving upload":"Checking source",sizeof state.status);
    job=next;
    return true;
}
bool save(const Config &cfg){
    Lock lock(mutex);
    if(!validSource(cfg)||job!=Job::Idle||state.trial||!state.ready)return false;
    if(settings.putBytes("config",&cfg,sizeof cfg)!=sizeof cfg)return false;
    state.cfg=cfg;state.lastCheck=millis();state.candidate=0;state.progress=0;
    strlcpy(state.status,"Settings saved",sizeof state.status);
    return true;
}

template<class Read> bool receive(Read read,size_t length,Job mode){
    uint32_t started=millis();
    auto exact=[&](uint8_t *dst,size_t bytes){
        while(bytes){
            if(millis()-started>300000)return false;
            int n=read(dst,bytes);
            if(n<=0||size_t(n)>bytes)return false;
            dst+=n;bytes-=n;
        }
        return true;
    };
    Header h;
    if(!exact(reinterpret_cast<uint8_t*>(&h),sizeof h)){report("Incomplete header");return false;}
    if(!authentic(h)){report("Invalid signature or target");return false;}
    auto slot=esp_ota_get_next_update_partition(nullptr);
    if(!slot||slot==running||h.size<1024||h.size>slot->size){report("Invalid image size");return false;}
    auto s=snapshot();
    if(h.build<=GIGI_BUILD){report("Already up to date");return mode!=Job::Upload;}
    if(h.build<=s.failed){report("Blocked after rollback");return false;}
    if(mode==Job::Check){
        Lock lock(mutex);
        state.candidate=h.build;
    }
    if(mode==Job::Check){report("Update available");return true;}
    if(length&&length!=sizeof h+h.size){report("Package length mismatch");return false;}
    Writer writer;
    if(!writer.start(slot)){report("Cannot open OTA slot");return false;}
    report("Writing inactive slot");
    uint8_t block[2048];
    unsigned percent=0;
    for(size_t offset=0;offset<h.size;){
        size_t n=std::min(sizeof block,size_t(h.size-offset));
        if(!exact(block,n)){report("Transfer interrupted");return false;}
        if(!writer.write(block,n)){report("Flash write failed");return false;}
        offset+=n;
        unsigned p=offset*100/h.size;
        if(p!=percent){Lock lock(mutex);state.progress=percent=p;}
        // Sector erases suspend both cores. Leave time for Wi-Fi, touch and the idle watchdog.
        if(!(offset%8192))delay(15);
    }
    if(!writer.finish(h)){report("Image verification failed");return false;}
    if(!settings.putUInt("attempt",h.build)){report("Cannot save boot record");return false;}
    if(esp_ota_set_boot_partition(slot)!=ESP_OK){
        settings.remove("attempt");report("Cannot select OTA slot");return false;
    }
    Serial.printf("OTA staged build %u in %s\n",h.build,slot->label);
    report("Rebooting for self-test");
    job=Job::Reboot;
    return true;
}

void download(const Config &cfg,Job mode){
    String url=cfg.address;
    if(!strcmp(cfg.source,"github"))
        url="https://github.com/"+url+"/releases/latest/download/gigiradar-freenove.ota";
    bool secure=url.startsWith("https://");
    if(secure&&time(nullptr)<1700000000){report("Waiting for clock sync");return;}
    esp_http_client_config_t options{};
    options.url=url.c_str();
    options.crt_bundle_attach=esp_crt_bundle_attach;
    options.timeout_ms=15000;
    options.buffer_size=4096;options.buffer_size_tx=4096;
    options.disable_auto_redirect=true;
    options.user_agent="GigiRadar/1.0";
    auto client=esp_http_client_init(&options);
    if(!client){report("Unable to start download");return;}
    for(int hop=0;hop<=5;++hop){
        if(secure&&esp_http_client_get_transport_type(client)!=HTTP_TRANSPORT_OVER_SSL){
            report("Refused insecure redirect");break;
        }
        if(mode==Job::Check)esp_http_client_set_header(client,"Range","bytes=0-127");
        if(esp_http_client_open(client,0)!=ESP_OK){report("Connection or TLS failed");break;}
        int length=esp_http_client_fetch_headers(client);
        int status=esp_http_client_get_status_code(client);
        if(status==301||status==302||status==303||status==307||status==308){
            if(!secure||hop==5||esp_http_client_set_redirection(client)!=ESP_OK){
                report("Invalid redirect");break;
            }
            esp_http_client_close(client);
            continue;
        }
        if(length<0||(status!=200&&!(mode==Job::Check&&status==206))){
            char msg[40];snprintf(msg,sizeof msg,"Source returned HTTP %d",status);
            report(msg);break;
        }
        receive([client](uint8_t *dst,size_t bytes){
            return esp_http_client_read(client,reinterpret_cast<char*>(dst),bytes);
        },length,mode);
        break;
    }
    esp_http_client_cleanup(client);
}
void worker(void*){
    for(;;){
        delay(250);
        Job active=job;
        if(active==Job::Reboot){delay(1400);ESP.restart();}
        if(active==Job::Upload)continue;
        if(active==Job::Idle){
            auto s=snapshot();
            if(s.cfg.minutes&&millis()-s.lastCheck>=s.cfg.minutes*60000UL&&WiFi.status()==WL_CONNECTED)
                request(Job::Scheduled);
            continue;
        }
        auto cfg=snapshot().cfg;
        for(int i=0;i<120&&feedSockets>0;++i)delay(100);
        if(feedSockets>0)report("Feeds busy, retry shortly");
        else if(WiFi.status()!=WL_CONNECTED)report("Wi-Fi disconnected");
        else if(active==Job::Scheduled){
            download(cfg,Job::Check);
            if(cfg.automatic&&snapshot().candidate)download(cfg,Job::Install);
        }else download(cfg,active);
        if(job!=Job::Reboot){
            Lock lock(mutex);
            state.lastCheck=millis();
            job=Job::Idle;
        }
    }
}

bool authorized(httpd_req_t *req){
    char pin[9]={};
    if(httpd_req_get_hdr_value_str(req,"X-Gigi-Code",pin,sizeof pin)!=ESP_OK)return false;
    Lock lock(mutex);
    if(!state.pin||millis()-state.pairedAt>=pairingMs)return false;
    if(strlen(pin)==8&&strspn(pin,"0123456789")==8&&strtoul(pin,nullptr,10)==state.pin)return true;
    if(++state.attempts>=5)state.pin=0;
    return false;
}
esp_err_t reply(httpd_req_t *req,const char *status,const char *msg){
    httpd_resp_set_type(req,"text/plain");
    httpd_resp_set_status(req,status);
    httpd_resp_sendstr(req,msg);
    // Discard any unread bytes of a rejected upload with the connection.
    return ESP_FAIL;
}
esp_err_t handle(httpd_req_t *req){
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_hdr(req,"X-Frame-Options","DENY");
    httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");
    if(req->method==HTTP_GET){
        httpd_resp_set_type(req,"text/html; charset=utf-8");
        httpd_resp_set_hdr(req,"Content-Security-Policy","default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'");
        return httpd_resp_sendstr(req,otaPage);
    }
    if(!authorized(req))return reply(req,"403 Forbidden","Pair again in Settings on the display.");
    if(!strcmp(req->uri,"/upload")){
        if(req->content_len<=sizeof(Header)||req->content_len>0x640000+sizeof(Header))
            return reply(req,"400 Bad Request","Choose a signed .ota package.");
        if(!request(Job::Upload))return reply(req,"409 Conflict","Device busy.");
        size_t remaining=req->content_len;
        bool success=receive([req,&remaining](uint8_t *dst,size_t bytes){
            int n=httpd_req_recv(req,reinterpret_cast<char*>(dst),bytes);
            if(n>0)remaining-=n;
            return n;
        },req->content_len,Job::Upload);
        if(!success){
            // Browsers can lose the error response if the connection closes
            // during a large upload. Drain authenticated, bounded bodies only.
            char trash[1024];
            uint32_t started=millis();
            while(remaining&&millis()-started<15000){
                int n=httpd_req_recv(req,trash,std::min(remaining,sizeof trash));
                if(n<=0)break;
                remaining-=n;
            }
            auto s=snapshot();
            job=Job::Idle;
            return reply(req,"400 Bad Request",s.status);
        }
    }else if(!strcmp(req->uri,"/settings")){
        char buf[1025];
        if(!req->content_len||req->content_len>=sizeof buf)return reply(req,"400 Bad Request","Invalid settings.");
        size_t used=0;
        while(used<req->content_len){
            int n=httpd_req_recv(req,buf+used,req->content_len-used);
            if(n<=0)return ESP_FAIL;
            used+=n;
        }
        JsonDocument doc;
        Config cfg;
        if(deserializeJson(doc,buf,used)||!doc["minutes"].is<uint32_t>()||!doc["automatic"].is<bool>()
            ||!doc["source"].is<const char*>()||!doc["address"].is<const char*>()
            ||strlcpy(cfg.source,doc["source"].as<const char*>(),sizeof cfg.source)>=sizeof cfg.source
            ||strlcpy(cfg.address,doc["address"].as<const char*>(),sizeof cfg.address)>=sizeof cfg.address)
            return reply(req,"400 Bad Request","Invalid settings.");
        cfg.minutes=doc["minutes"];cfg.automatic=doc["automatic"];
        if(!validSource(cfg))return reply(req,"400 Bad Request","Check the source and interval.");
        if(!save(cfg))return reply(req,"409 Conflict","Busy or storage unavailable.");
    }else if(!strcmp(req->uri,"/check")||!strcmp(req->uri,"/install")){
        if(!request(!strcmp(req->uri,"/install")?Job::Install:Job::Check))
            return reply(req,"409 Conflict","Busy or no source saved.");
    }
    auto s=snapshot();
    JsonDocument doc;
    doc["build"]=GIGI_BUILD;doc["slot"]=running->label;
    doc["status"]=s.status;doc["failed"]=s.failed;doc["candidate"]=s.candidate;
    doc["busy"]=job!=Job::Idle;doc["progress"]=s.progress;doc["reboot"]=job==Job::Reboot;
    doc["source"]=s.cfg.source;doc["address"]=s.cfg.address;
    doc["minutes"]=s.cfg.minutes;doc["automatic"]=bool(s.cfg.automatic);
    String out;serializeJson(doc,out);
    httpd_resp_set_type(req,"application/json");
    return httpd_resp_sendstr(req,out.c_str());
}
bool serve(){
    httpd_config_t cfg=HTTPD_DEFAULT_CONFIG();
    cfg.core_id=1;cfg.stack_size=16384;cfg.max_open_sockets=3;cfg.lru_purge_enable=true;
    cfg.recv_wait_timeout=10;
    httpd_handle_t server=nullptr;
    if(httpd_start(&server,&cfg)!=ESP_OK)return false;
    for(const char *path:{"/","/status","/settings","/upload","/check","/install"}){
        httpd_uri_t route{};
        route.uri=path;
        route.method=path[1]?HTTP_POST:HTTP_GET;
        route.handler=handle;
        if(httpd_register_uri_handler(server,&route)!=ESP_OK){httpd_stop(server);return false;}
    }
    return true;
}
void rollback(){
    bootdiag::mark(bootdiag::Rejected);
    Serial.println("OTA startup failed, rolling back");
    delay(150);
    esp_ota_mark_app_invalid_rollback_and_reboot();
    ESP.restart();
}
void beginBoot(){
    running=esp_ota_get_running_partition();
    esp_ota_img_states_t status=ESP_OTA_IMG_UNDEFINED;
    esp_ota_get_state_partition(running,&status);
    state.trial=status==ESP_OTA_IMG_PENDING_VERIFY;
    Serial.printf("OTA %s slot %s state %d trial %d\n",marker,running->label,int(status),state.trial);
    bootdiag::begin(state.trial);
    if(state.trial){
        if(esp_task_wdt_add(nullptr)!=ESP_OK)rollback();
        report("Running startup tests");
    }
    startup=millis();
}
void start(){
    if(!settings.begin("gigi-ota",false)){
        report("OTA storage unavailable");return;
    }
    Config cfg;
    if(settings.isKey("config")&&settings.getBytesLength("config")==sizeof cfg&&settings.getBytes("config",&cfg,sizeof cfg)==sizeof cfg
       &&validSource(cfg))state.cfg=cfg;
    state.failed=settings.getUInt("failed",0);
    uint32_t attempted=settings.getUInt("attempt",0);
    if(!state.trial&&attempted){
        if(attempted!=GIGI_BUILD){
            bootdiag::preserveRollback(attempted);
            state.failed=std::max(attempted,state.failed);
            if(!settings.putUInt("failed",state.failed)){report("Boot record failed");return;}
            Serial.printf("OTA rolled back from build %u to %u\n",attempted,GIGI_BUILD);
            report("Previous update rolled back");
        }
        settings.remove("attempt");
    }
    bootdiag::mark(bootdiag::Service);
    if(!serve()||xTaskCreatePinnedToCore(worker,"updates",16384,nullptr,1,nullptr,1)!=pdPASS){
        report("Update service failed");return;
    }
    Lock lock(mutex);
    state.lastCheck=millis();state.ready=true;
}
void tick(bool healthy){
    static uint32_t lastIp;
    uint32_t ip=WiFi.localIP();
    if(ip&&ip!=lastIp)Serial.printf("OTA http://%s/\n",WiFi.localIP().toString().c_str());
    lastIp=ip;
    if(!state.trial)return; // Only the main task changes trial.
    esp_task_wdt_reset();
    if(!healthy||!state.ready)rollback();
    static unsigned loops;
    ++loops;
    if(millis()-startup<15000||loops<100)return;
    if(esp_ota_mark_app_valid_cancel_rollback()!=ESP_OK)rollback();
    esp_task_wdt_delete(nullptr);
    bootdiag::mark(bootdiag::Verified);
    settings.remove("attempt");
    {
        Lock lock(mutex);
        state.trial=false;
    }
    report("Startup verified");
    Serial.printf("OTA confirmed build %u in %s\n",GIGI_BUILD,running->label);
}
}
