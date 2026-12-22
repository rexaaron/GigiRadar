#pragma once
// Shared touch controls. The simulator stores only its own draft preferences.
namespace updateControls {
updates::Config draft;
String entry;
bool interval=false;
void draw(const char *error=nullptr){
    beginScreen();
    ui.text(10,14,"Update settings",radar::ink,2);
    ui.button(165,0,73,43,"Back");
    bool manual=!strcmp(draft.source,"manual"),gh=!strcmp(draft.source,"github");
    ui.button(3,50,78,48,"Upload",manual);
    ui.button(81,50,70,48,"URL",!manual&&!gh);
    ui.button(151,50,86,48,"GitHub",gh);
    if(manual){
        ui.centered(120,146,"Uploads only",radar::ink,2);
        ui.centered(120,175,"Pair through your browser",muted,3);
        ui.centered(120,193,"to install a signed file.",muted,3);
    }else{
        ui.button(3,103,234,50,*draft.address?fit(draft.address,198).c_str():gh?"Enter owner/repository":"Enter package URL");
        char period[48]="Scheduled checks off";
        if(draft.minutes)snprintf(period,sizeof period,"Check every %u min",draft.minutes);
        ui.button(3,154,234,47,period);
        ui.button(3,202,234,47,draft.automatic?"Auto install on":"Auto install off",draft.automatic);
    }
    if(error)ui.centered(120,260,error,radar::amber,3,226);
    ui.button(3,271,234,47,"Save",true);
    flushDisplay();
}
void open(){
#ifdef __EMSCRIPTEN__
    draft=updates::Config{};
    if(prefs.getBytesLength("simota")==sizeof draft)prefs.getBytes("simota",&draft,sizeof draft);
    if(!updates::validSource(draft))draft=updates::Config{};
#else
    draft=updates::snapshot().cfg;
#endif
    draw();
}
void edit(){
    beginScreen();
    ui.button(1,0,62,43,"Back");
    ui.centered(120,21,interval?"Minutes":!strcmp(draft.source,"github")?"Owner/repo":"URL",mint,3);
    ui.button(174,0,66,43,"Clear");
    String visible=entry;
    while(ui.widthOf(visible.c_str(),3)>222)visible.remove(0,1);
    ui.text(9,51,entry.length()?visible.c_str():interval?"0 (off) to 10080":"Enter source",entry.length()?radar::ink:muted,3);
    if(interval){
        for(int i=0;i<10;i++)ui.button(i%3*80,70+i/3*48,80,48,String((i+1)%10).c_str(),false,2);
        ui.button(80,214,160,48,"Delete");
    }else{
        for(int i=0;i<26;i++){
            char key[]={keyAt(i,false),0};
            ui.button(i%6*40,70+i/6*40,40,40,key,false,2);
        }
        ui.button(80,230,40,40,".");
        ui.button(120,230,40,40,"/");
        ui.button(160,230,80,40,"Delete");
        ui.button(0,270,64,50,bank?"ABC":"123");
        ui.button(64,270,68,50,bank==1?"#+=":bank?"123":"Shift",upper&&!bank);
    }
    ui.button(interval?0:132,270,interval?240:108,50,"Done",true);
    flushDisplay();
}
void entryTap(int x,int y){
    if(y<43){
        if(x<63){go(Event::Back);return;}
        if(x>=174)entry="";
    }else if(y<70)return;
    else if(y>=270){
        if(interval||x>=132){
            if(interval){
                auto n=strtoul(entry.c_str(),nullptr,10);
                if(n>10080){ui.box(0,43,240,26,navy);ui.text(9,51,"Maximum 10080 minutes",radar::amber,3);flushDisplay();return;}
                draft.minutes=n;
                if(!n)draft.automatic=false;
            }else entry.toCharArray(draft.address,sizeof draft.address);
            go(Event::Apply);return;
        }
        if(x<64)bank=bank?0:1;
        else if(bank)bank=3-bank;
        else upper=!upper;
    }else if(interval){
        int i=(y-70)/48*3+x/80;
        if(i>=10){if(entry.length())entry.remove(entry.length()-1);}
        else if(entry.length()<5)entry+=char('0'+(i+1)%10);
    }else{
        int i=(y-70)/40*6+x/40;
        if(i>=28){if(entry.length())entry.remove(entry.length()-1);}
        else if(entry.length()<sizeof draft.address-1)entry+=i==26?'.':i==27?'/':keyAt(i,false);
    }
    edit();
}
void tap(int x,int y){
    if(screen()==Screen::Updates){
        if(y<44&&x>=155){go(Event::Back);return;}
        if(y>=262&&x<120){go(Event::Configure);return;}
#ifndef __EMSCRIPTEN__
        auto s=updates::snapshot();
        // A scheduled check may change the right button underneath a finger.
        // Redraw and require a fresh tap whenever its meaning has changed.
        if(y>=262&&(shownCandidate!=s.candidate||shownManual!=(!strcmp(s.cfg.source,"manual")))){
            updateScreen();return;
        }
        if(y>=262&&shownManual){go(Event::Configure);return;}
        if(y>=262)updates::request(shownCandidate?updates::Job::Install:updates::Job::Check);
        else if(y>=76&&y<=188)updates::pair();
        else return;
        updateScreen();
#else
        if(y>=262)go(Event::Configure);
#endif
        return;
    }
    if(screen()==Screen::UpdateEntry){entryTap(x,y);return;}
    if(screen()!=Screen::UpdateSettings)return;
    if(y<43){if(x>=165)go(Event::Back);return;}
    if(y<50)return;
    if(y<100){
        const char *selected=x<81?"manual":x<151?"url":"github";
        if(strcmp(draft.source,selected)){
            strcpy(draft.source,selected);
            memset(draft.address,0,sizeof draft.address);
            if(!strcmp(selected,"manual"))draft=updates::Config{};
            if(!strcmp(selected,"url"))strcpy(draft.address,"https://");
        }
    }else if(y>=270){
        if(!updates::validSource(draft)){draw("Check the source address");return;}
#ifdef __EMSCRIPTEN__
        bool ok=prefs.putBytes("simota",&draft,sizeof draft)==sizeof draft;
#else
        bool ok=updates::save(draft);
#endif
        if(!ok){draw("Busy or storage unavailable");return;}
        go(Event::SaveUpdate);return;
    }else if(!strcmp(draft.source,"manual"))return;
    else if(y<202){
        interval=y>=154;
        entry=interval?String(int(draft.minutes)):String(draft.address);
        if(interval&&!draft.minutes)entry="";
        bank=0;upper=false;go(Event::EditUpdate);return;
    }else if(y<250){
        if(!draft.minutes){draw("Set a check interval first");return;}
        draft.automatic=!draft.automatic;
    }
    draw();
}
}
