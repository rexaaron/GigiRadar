#pragma once
namespace sources {
using namespace providers;
Service service=Traffic;
Id source=Fi;
int sheet=0,editField=0;
char input[129]{};
uint32_t drawn=0,confirmAt=0;
const char *notice="";
void heading(const char *title){
    beginScreen();
    ui.text(10,14,fit(title,154).c_str(),radar::ink,3);
    ui.button(164,0,74,43,"Back");
}
void row(int y,const char *label,const char *value,bool enabled=true){
    ui.glass(5,y+2,230,39,12,radar::panel);
    ui.text(13,y+15,label,enabled?radar::ink:muted,3);
    auto name=fit(value,203-ui.widthOf(label,3),3);
    ui.text(222-ui.widthOf(name.c_str(),3),y+15,name.c_str(),enabled?mint:muted,3);
}
String duration(uint32_t seconds){
    if(seconds%3600==0)return String(int(seconds/3600))+" h";
    if(seconds%60==0)return String(int(seconds/60))+" min";
    return String(int(seconds))+" s";
}
void list(){
    heading("Data Providers");
    for(int i=0;i<4;i++){
        int y=45+i*52;
        auto s=Service(4*sheet+i);
        auto r=rule(s);
        ui.glass(5,y,230,48,13,radar::panel);
        ui.text(15,y+8,titles[s],radar::ink,3);
        ui.text(15,y+28,names[r.first],radar::cyan);
        String rate=s==Maps?"On demand":duration(r.seconds);
        ui.text(205-ui.widthOf(rate.c_str()),y+19,rate.c_str(),muted);
        ui.caret(220,y+23,mint,false);
    }
    bool confirm=confirmAt&&millis()-confirmAt<5000;
    ui.centered(120,263,*notice?notice:confirm?"Tap again to clear cached data":"Tap a service to configure it",muted);
    ui.button(2,274,111,44,confirm?"Clear now":"Clear cache",confirm);
    ui.button(114,274,124,44,sheet?"<  1 / 2":"2 / 2  >",true);
    flushDisplay();
}
void edit(){
    heading(titles[service]);
    auto r=rule(service);
    bool multi=options[service].ids[1];
    row(46,"Primary",names[r.first],multi);
    row(90,"Secondary",multi?names[r.second]:"N/A",multi);
    row(134,"Failover",multi?r.fallback?"Auto":"Off":"N/A",multi);
    bool ttl=service==Maps||service==Routes||service==Aircraft;
    row(178,ttl?"Cache up to":"Refresh",duration(r.seconds).c_str());
    if(service==Traffic&&!*notice)row(222,"Standby",duration(providers::settings.idle).c_str());
    else ui.centered(120,243,*notice?notice:!multi?"One supported source":ttl?"Fetched on demand":"Tap a value to change it",muted);
    ui.button(3,272,234,46,"Status & API keys",true);
    flushDisplay();
}
String number(uint32_t n){return String(int(n));}
void status(){
    drawn=millis();
    heading(names[source]);
    Monitor m;bool has;
    uint32_t daily,monthly,dLimit,mLimit;
    {
        Lock lock(guard);
        rollover(time(nullptr));m=stats[source];has=keyed(source);
        daily=usage.daily[source];monthly=usage.monthly[source];
        dLimit=dailyLimit(source);mLimit=monthlyLimit(source);
    }
    bool over=(dLimit&&daily>=dLimit)||(mLimit&&monthly>=mLimit);
    String state=needsKey(source)&&!has?"Key required":over?"Quota reached":m.running?"Connecting":
        m.status?String("HTTP ")+String(m.status):m.errors?"Offline":"Waiting";
    if(m.errors&&m.remaining(drawn))state+=" / "+number((m.remaining(drawn)+999)/1000)+"s";
    ui.glass(6,47,228,48,13,radar::panel);
    ui.text(15,57,state.c_str(),m.errors||over||(!has&&needsKey(source))?radar::amber:mint,3,226);
    String latency=m.ended?number(m.latency)+" ms":"--";
    ui.text(15,78,("Last request   "+latency).c_str(),muted);
    ui.centered(120,111,source==Sky?"Estimated credits / UTC":"Estimated requests / UTC",muted);
    auto quota=[](int y,const char *label,uint32_t used,uint32_t limit){
        String value=number(used);
        if(limit)value+=" / "+number(limit);
        ui.text(14,y,label,radar::ink,3);
        ui.text(226-ui.widthOf(value.c_str(),3),y,value.c_str(),radar::cyan,3);
    };
    quota(126,"Today",daily,dLimit);quota(149,"Month",monthly,mLimit);
    if(source==Sky){
        ui.button(3,175,114,42,"Client ID",*credentials.value[ClientId]);
        ui.button(117,175,120,42,"Secret",*credentials.value[ClientSecret]);
    }else if(field(source)>=0)ui.button(3,175,234,42,has?"Change API key":"Set API key",has);
    else ui.centered(120,196,"Public access",muted,3);
    if(source==Lol&&has)row(220,"Daily limit",number(providers::settings.lolDaily).c_str());
    else ui.centered(120,241,*notice?notice:has?"Saved locally":source==Sky?"Anonymous access":"",muted);
    if(options[service].ids[1])ui.button(3,272,234,46,"Next provider",true);
    else ui.centered(120,295,"Single source",muted);
    flushDisplay();
}
void key(){
    heading(editField==ClientId?"Client ID":editField==ClientSecret?"Client secret":"API key");
    auto hint=*notice?String(notice):*input?number(strlen(input))+" characters":"Save empty to remove";
    ui.centered(120,56,hint.c_str(),muted);
    for(int i=0;i<26;i++){
        char c[]={keyAt(i,false),0};
        ui.button(i%6*40,70+i/6*40,40,40,c);
    }
    ui.button(80,230,80,40,"Clear");
    ui.button(160,230,80,40,"Delete");
    ui.button(0,272,76,46,bank==0?"123":bank==1?"#+=":"abc");
    ui.button(76,272,79,46,upper?"abc":"ABC");
    ui.button(155,272,85,46,"Save",true);
    flushDisplay();
}
void resetFrames(bool clear){
    ++generation;
    nearby={};nearbyAttempt=nearbyReceived=nearbyWait=0;
    if(clear){
        ++purge;
        feeds::View job{};
        job.clearOnly=true;
        xQueueOverwrite(feeds::mapRequests,&job);
        xQueueOverwrite(feeds::requests,&job);
        xQueueOverwrite(feeds::reportRequests,&job);
    }
    releaseFrame(0);releaseFrame(1);tracks::clear();
    feeds::release(aircraft::photo);aircraft::loaded=0;aircraft::trip={};
    refresh.holdMs=0;panPending=false;
}
bool save(const Settings &cfg){
    if(!storage||!valid(cfg)||prefs.putBytes("sources",&cfg,sizeof cfg)!=sizeof cfg){
        notice="Save failed";return false;
    }
    {Lock lock(guard);providers::settings=cfg;}
    resetFrames(false);return true;
}
void character(int c){
    notice="";
    unsigned n=strlen(input);
    if(c==27){go(Event::Back);return;}
    if(c==13){
        auto copy=credentials;
        memset(copy.value[editField],0,sizeof copy.value[editField]);
        strcpy(copy.value[editField],input);
        if(!storage||prefs.putBytes("sourceKeys",&copy,sizeof copy)!=sizeof copy){
            notice="Save failed";key();return;
        }
        {
            Lock lock(guard);credentials=copy;
            auto &m=stats[source];
            if(m.status==401||m.status==403)m.delayMs=0;
        }
        resetFrames(false);go(Event::Apply);return;
    }
    if(c==8&&n)input[n-1]=0;
    if(c>=33&&c<=126){
        if(n<128)input[n]=char(c);else notice="Limit 128 characters";
    }
    key();
}
Id next(Id value,Id skip=None){
    const auto &ids=options[service].ids;
    int i=0;
    while(i<4&&ids[i]!=value)++i;
    for(int j=1;j<=4;j++){
        auto id=ids[(i+j)%4];if(id&&id!=skip)return id;
    }
    return value;
}
void tap(int x,int y){
    notice="";
    if(y<44){if(x>=164)go(Event::Back);return;}
    if(screen()==Screen::Providers){
        if(y>=274&&x>=114){sheet^=1;confirmAt=0;list();}
        else if(y>=274){
            if(confirmAt&&millis()-confirmAt<5000){
                resetFrames(true);notice="Clearing cache";confirmAt=0;
            }else confirmAt=millis();
            list();
        }else if(y>=45&&y<253){
            confirmAt=0;service=Service(sheet*4+(y-45)/52);go(Event::EditProvider);
        }
    }else if(screen()==Screen::ProviderEdit){
        auto cfg=providers::settings;
        auto &r=cfg.rules[service];
        if(y>=272){source=r.first;go(Event::ProviderStatus);return;}
        if(y<46||y>=266)return;
        int line=(y-46)/44;
        if(line<=2&&!options[service].ids[1])return;
        if(line==0){
            auto old=r.first;r.first=next(r.first);
            if(r.first==r.second)r.second=old;
        }else if(line==1){
            auto other=next(r.second,r.first);
            if(other==r.second)std::swap(r.first,r.second);
            else r.second=other;
        }else if(line==2)r.fallback=!r.fallback;
        else if(line==3){
            uint32_t minimum=options[service].seconds;
            if(service==Maps)r.seconds=r.seconds==604800?86400:604800;
            else if(service==Routes||service==Aircraft)r.seconds=r.seconds==86400?21600:86400;
            else{
                r.seconds=r.seconds>=minimum*4?minimum:r.seconds*2;
                if(service==Traffic)cfg.idle=std::max(r.seconds,cfg.idle);
            }
        }else if(service==Traffic)cfg.idle=cfg.idle>=120?std::max(15u,r.seconds):cfg.idle*2;
        else return;
        save(cfg);edit();
    }else if(screen()==Screen::ProviderStatus){
        if(y>=272){source=next(source);status();}
        else if(y>=175&&y<217&&field(source)>=0){
            editField=source==Sky&&x>=117?ClientSecret:field(source);
            upper=false;bank=0;go(Event::ProviderKey);
        }else if(y>=220&&y<264&&source==Lol&&keyed(Lol)){
            auto cfg=providers::settings;
            cfg.lolDaily=cfg.lolDaily==500?1000:cfg.lolDaily==1000?7200:500;
            save(cfg);status();
        }
    }else if(screen()==Screen::ProviderKey){
        if(y>=272){
            if(x<76)bank=(bank+1)%3;
            else if(x<155){bank=0;upper=!upper;}
            else return character(13);
        }else if(y>=70&&y<270){
            int i=(y-70)/40*6+x/40;
            if(i<26)return character(keyAt(i,false));
            if(i>=28)return character(8);
            memset(input,0,sizeof input);
        }
        key();
    }
}
}
