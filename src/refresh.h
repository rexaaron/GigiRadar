#pragma once
#include <cstdint>

namespace radar {
struct Refresh {
    uint32_t lastInput=0,heldAt=0,holdMs=0;
    void interact(uint32_t now){lastInput=now;}
    void backoff(uint32_t now,uint32_t seconds){
        heldAt=now;
        if(!seconds)seconds=60;
        holdMs=(seconds>86400?86400:seconds)*1000u;
    }
    bool limited(uint32_t now)const{return holdMs&&now-heldAt<holdMs;}
    bool due(uint32_t now,uint32_t received,bool visible,bool cached,uint32_t active=5000,uint32_t idle=15000)const{
        if(limited(now))return false;
        if(!visible)return false;
        if(holdMs||!cached)return true;
        return now-received>=(now-lastInput<60000u?active:idle);
    }
};
}
