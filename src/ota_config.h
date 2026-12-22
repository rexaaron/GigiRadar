#pragma once
#include <cstdint>
#include <cstring>
#include <cstdlib>

namespace updates {
struct Config {
    char source[8]="manual", address[385]="";
    uint32_t minutes=0; // zero disables scheduled checks
    uint8_t automatic=0;
};
inline bool validSource(const Config &cfg){
    if(!memchr(cfg.source,0,sizeof cfg.source)||!memchr(cfg.address,0,sizeof cfg.address)
        ||cfg.minutes>10080||cfg.automatic>1||(!cfg.minutes&&cfg.automatic))return false;
    const char *addr=cfg.address;
    if(!strcmp(cfg.source,"manual"))return !*addr&&!cfg.minutes;
    if(!strcmp(cfg.source,"github")){
        auto slash=strchr(addr,'/');
        return slash&&slash>addr&&slash-addr<=39&&slash[1]&&!strchr(slash+1,'/')
            &&strlen(slash+1)<=100&&!strstr(addr,"..")&&addr[0]!='.'&&slash[1]!='.'
            &&!addr[strspn(addr,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._/")];
    }
    if(strcmp(cfg.source,"url"))return false;
    for(auto p=addr;*p;++p)if(*p<33||*p>126||*p=='@'||*p=='#'||*p=='\\')return false;
    bool secure=!strncmp(addr,"https://",8);
    if(!secure&&strncmp(addr,"http://",7))return false;
    const char *host=addr+(secure?8:7),*end=strchr(host,'/');
    if(!end||end==host||!end[1])return false;
    auto colon=strchr(host,':');
    if(colon&&colon<end){
        char *tail=nullptr;
        long port=strtol(colon+1,&tail,10);
        if(tail!=end||port<1||port>65535)return false;
        end=colon;
    }
    if(end==host)return false;
    if(secure)return host+strspn(host,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")==end;
    // Plain HTTP only for literal private LAN addresses. Still require signatures.
    unsigned octets[4]={};
    for(int i=0;i<4;i++){
        auto start=host;
        while(host<end&&*host>='0'&&*host<='9'){
            octets[i]=octets[i]*10+(*host++-'0');
            if(octets[i]>255)return false;
        }
        if(start==host||(*start=='0'&&host-start>1))return false;
        if(i<3&&(host>=end||*host++!='.'))return false;
    }
    return host==end&&(octets[0]==10||(octets[0]==192&&octets[1]==168)
        ||(octets[0]==172&&octets[1]>=16&&octets[1]<=31));
}
}
