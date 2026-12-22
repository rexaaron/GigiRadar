#pragma once
#include <string>
#include <cstring>
#include <cstdlib>

namespace radar {
struct Runway {
    char ends[2][4]{};
    int bearing=0;
};
struct Airfield {
    Runway strips[10]{};
    int count=0;
    bool loaded=false;
    void add(const char *id,int bearing){
        if(!id||count>=10||bearing<0||bearing>360)return;
        Runway strip;
        for(int i=0;i<2;i++){
            int n=0;
            while(*id>='0'&&*id<='9'&&n<2)strip.ends[i][n++]=*id++;
            int number=atoi(strip.ends[i]);
            if(number<1||number>36)return;
            if(*id=='L'||*id=='C'||*id=='R')strip.ends[i][n]=*id++;
            if(i==0){if(*id!='/')return;id++;}
            else if(*id)return;
        }
        strip.bearing=bearing%360;
        strips[count++]=strip;
    }
    // RVR, runway condition groups and the wind alone never imply active use.
    std::string inUse(const std::string &obs)const{
        std::string remark=" "+obs+" ",result;
        for(int i=0;i<count;i++)for(auto &end:strips[i].ends){
            std::string id=end;
            if(remark.find(" RWY "+id+" IN USE ")!=std::string::npos||
               remark.find(" RWY IN USE "+id+" ")!=std::string::npos){
                if(!result.empty())result+="/";
                result+=id;
            }
        }
        return result;
    }
};
}
