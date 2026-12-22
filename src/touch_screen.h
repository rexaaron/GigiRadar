#pragma once
void panelCheck();
namespace calibration {
touchmap::Transform active,proposed;
touchmap::Sample sample;
touchmap::Point taps[4];
enum Phase {Targets,Review,Retry,Reset,StorageError};
Phase phase;
int step,misses;
void load(){
    touchmap::Transform stored;
    if(storage&&prefs.isKey("touch")&&prefs.getBytesLength("touch")==sizeof stored&&
       prefs.getBytes("touch",&stored,sizeof stored)==sizeof stored&&stored.valid()){
        active=stored;
        Serial.println("Touch calibration loaded");
    }
}
void draw(){
    beginScreen(Screen::Calibration);
    ui.centered(120,76,"Touch calibration",radar::ink,4);
    if(phase==Targets){
        auto t=step<4?touchmap::corners[step]:touchmap::center;
        char line[48];
        snprintf(line,sizeof line,"%d of 5   /   %s",step+1,step==4?(misses?"Tap center again":"Verify center"):"Tap the target");
        ui.centered(120,103,line,muted,2);
        ui.circle(t.x,t.y,19,mint);
        ui.circle(t.x,t.y,11,mint);
        ui.circle(t.x,t.y,3,radar::ink,true);
        ui.button(10,203,106,48,"Cancel");
        ui.button(124,203,106,48,"Reset");
    }else{
        bool ok=phase==Review||phase==Reset;
        const char *label=phase==Reset?"Restore default touch?":phase==Review?"Center verified":
            phase==Retry?"Taps did not line up":"Could not save";
        ui.centered(120,128,label,ok?mint:radar::amber,2);
        ui.centered(120,156,ok?"Save to apply the change":"Original settings kept",muted,3);
        ui.button(5,190,110,52,"Cancel");
        ui.button(122,190,113,52,ok?"Save":"Retry",true);
        if(phase==Review)ui.button(5,246,230,51,"Try again");
    }
    flushDisplay();
}
void start(){
    phase=Targets;step=misses=0;sample={};proposed={};draw();
    Serial.println("Touch calibration started");
}
void accept(touchmap::Point raw){
    auto p=touchmap::orient(raw,rotated);
    if(phase!=Targets){
        if(phase==Review&&p.y>=246){start();return;}
        if(p.y<182||p.y>=246)return;
        if(p.x<120){panelCheck();return;}
        if(phase==Retry||phase==StorageError){start();return;}
        if(phase==Reset)proposed={};
        if(!storage||prefs.putBytes("touch",&proposed,sizeof proposed)!=sizeof proposed){
            phase=StorageError;draw();return;
        }
        active=proposed;
        Serial.println(phase==Reset?"Touch calibration reset":"Touch calibration saved");
        panelCheck();return;
    }
    if(p.y>=203&&p.y<251){
        if(p.x<120)panelCheck();
        else {phase=Reset;draw();}
        return;
    }
    if(step<4){
        if(touchmap::error(p,touchmap::corners[step])>36*36)return;
        taps[(step+(rotated?2:0))%4]=raw;
        if(++step==4&&!proposed.fit(taps))phase=Retry;
    }else{
        auto hit=touchmap::orient(proposed.apply(raw),rotated);
        if(touchmap::error(hit,touchmap::center)<=12*12)phase=Review;
        else if(++misses>=3)phase=Retry;
        Serial.printf("Touch center check %s\n",phase==Review?"OK":"retry");
    }
    draw();
}
void poll(int count,touchmap::Point raw){
    if(count==1&&raw.x<240&&raw.y<320)sample.add(raw);
    else if(count)sample.invalid=true;
    else{
        if(sample.count&&!sample.invalid)accept(sample.mean());
        sample={};
    }
}
}
