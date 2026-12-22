#pragma once
// Each worker has its own response buffer and TLS connection. Keep a session
// only for the same origin. A closed keep-alive gets one fresh connection.
#ifndef __EMSCRIPTEN__
std::atomic<int> waiting{0};
#endif
struct Transport {
    uint8_t *bytes=nullptr;
    size_t size=0,capacity=0;
    int status=0;
    uint32_t retrySeconds=0;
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
        if(e->event_id==HTTP_EVENT_ON_HEADER&&e->header_key&&e->header_value&&
           !strcasecmp(e->header_key,"Retry-After")){
            char *end=nullptr;
            unsigned long seconds=strtoul(e->header_value,&end,10);
            if(end&&!*end)body.retrySeconds=std::min(seconds,86400UL);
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
    bool get(const String &url){
        status=0;
        if(!url.startsWith("https://")||WiFi.status()!=WL_CONNECTED||updates::job!=updates::Job::Idle){
            close();return false;
        }
        uint32_t started=millis();
        String domain=url.substring(8,url.indexOf('/',8));
        if(host!=domain)close();
        bool reuse=client;
        for(int attempt=0;attempt<(reuse?2:1);++attempt){
            size=0;overflow=false;retrySeconds=0;
            if(client&&esp_http_client_set_url(client,url.c_str())!=ESP_OK)close();
            if(!client){
                esp_http_client_config_t options{};
                options.url=url.c_str();
                options.cert_pem=roots;
                options.user_agent="GigiRadar/1.0 (ESP32-S3 desk display)";
                options.event_handler=event;options.user_data=this;
                options.timeout_ms=domain=="aviationweather.gov"?9000:5500;options.disable_auto_redirect=true;
                options.buffer_size=4096;
                if(!reserve())return false;
                client=esp_http_client_init(&options);
                if(!client){--updates::feedSockets;return false;}
                host=domain;
            }
            auto err=esp_http_client_perform(client);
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
    bool get(const String &url){
        int n=browserGet(url.c_str(),bytes,capacity);
        status=n<0?-n:n?200:0;
        size=n>0?n:0;
        return size>0;
    }
#endif
    bool json(const String &url,JsonDocument &doc){
        if(!get(url))return false;
        auto err=deserializeJson(doc,bytes,size);
        if(err)Serial.printf("JSON %s\n",err.c_str());
        return !err;
    }
};
Transport maps,data,weather;
