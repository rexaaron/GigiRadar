#pragma once
// Changes stay in a draft until Preview or a confirmed preset replacement.
Airport draft;
String draftName,queryText,fields[2];
bool searchingAirport=false,replaceField=true,badNumber=false;
int fieldIndex=0;
void location(){
    beginScreen();
    ui.text(10,14,"Map center",radar::ink,4);
    ui.button(163,0,74,45,"Back");
    ui.centered(120,63,fit(draftName,224,2).c_str(),mint,2);
    char coords[48];snprintf(coords,sizeof coords,"%.5f, %.5f",draft.lat,draft.lon);
    ui.centered(120,87,coords,muted,3);
    ui.button(3,104,117,51,"Find city");
    ui.button(120,104,117,51,"Find airport");
    ui.button(3,155,234,50,"Edit coordinates");
    ui.button(3,205,234,50,(String("Weather station   ")+draft.station).c_str());
    ui.button(3,262,109,55,"Preview");
    ui.button(112,262,125,55,"Save preset",true);
    flushDisplay();
}
void startLocation(){
    draft.lat=view.lat;draft.lon=view.lon;
    strcpy(draft.station,view.station);strcpy(draft.code,view.code);
    auto &a=config.airports[config.selected];
    bool moved=!temporary&&(fabs(a.lat-view.lat)>.00001||fabs(a.lon-view.lon)>.00001);
    draftName=moved?"Map center":currentLabel.length()?currentLabel:String(view.station);
    if(moved)strcpy(draft.code,"PIN");
    location();
}
void stationDone(){stationEdit.toCharArray(draft.station,5);go(Event::Apply);}
void reviewSlot(){
    beginScreen();
    ui.centered(120,37,config.airports[slot].station[0]?"Replace preset?":"Save preset?",radar::ink,4);
    const auto &before=config.airports[slot];
    ui.centered(120,83,locationNames[slot][0]?locationNames[slot]:before.station[0]?before.station:"Empty slot",muted,2,220);
    ui.caret(120,114,mint,true);
    ui.centered(120,149,fit(draftName,215,2).c_str(),mint,2);
    char coords[46];snprintf(coords,sizeof coords,"%.5f, %.5f",draft.lat,draft.lon);
    ui.centered(120,182,coords,radar::ink,3);
    ui.centered(120,214,("Weather   "+String(draft.station)).c_str(),muted,3);
    ui.button(3,252,116,60,"Cancel");ui.button(120,252,117,60,before.station[0]?"Replace":"Save",true);
    flushDisplay();
}
void findPlace(){
    beginScreen();
    ui.button(1,0,65,43,"Back");
    ui.text(74,14,searchingAirport?"Find airport":"Find city",radar::ink,2);
    String q=queryText;
    while(ui.widthOf(q.c_str(),3)>218)q.remove(0,1);
    ui.text(9,50,q.length()?q.c_str():(searchingAirport?"Name or airport code":"Enter city name"),q.length()?mint:muted,3);
    for(int i=0;i<26;i++){
        char c[]={char('A'+i),0};
        ui.button(i%6*40,70+i/6*40,40,40,c,false,2);
    }
    ui.button(80,230,80,40,"Space");
    ui.button(160,230,80,40,"Delete");
    ui.text(8,280,"(c) OpenStreetMap",muted);
    ui.text(8,296,"contributors",muted);
    ui.button(130,270,110,50,"Search",queryText.length()>=2);
    flushDisplay();
}
void showResults(){
    beginScreen();
    ui.text(10,15,"Results",radar::ink,4);
    ui.button(152,0,85,46,"Back");
    if(searching){
        ui.centered(120,119,"Searching...",mint,2);
        ui.centered(120,153,fit(queryText,218).c_str(),muted,3);
    }else if(!matches.count){
        ui.centered(120,116,matches.ok?"No matching places":"Search unavailable",radar::amber,2);
        ui.centered(120,148,matches.ok?"Try a longer name":"Check Wi-Fi or try again",muted,3);
        ui.button(12,186,216,54,"Edit coordinates");
    }else{
        for(int i=0;i<3;i++){
            int index=3*resultPage+i;
            if(index>=matches.count)break;
            auto &p=matches.items[index];
            int y=50+64*i;
            ui.pill(6,y+2,228,60,10,radar::panel);
            ui.text(14,y+11,fit(p.name,205).c_str(),radar::ink,3);
            String area=p.station[0]?String(p.station)+"  "+p.area:String(p.area);
            if(!area.length())area=String(p.lat,3)+", "+String(p.lon,3);
            ui.text(14,y+36,fit(area,205,1).c_str(),muted);
        }
        if(matches.count>3)ui.button(3,242,234,44,resultPage?"First results":"More results");
    }
    ui.centered(120,302,"(c) OpenStreetMap contributors",muted);
    flushDisplay();
}
void searchChar(int c){
    if(c==27){go(Event::Back);return;}
    if(c==13){
        queryText.trim();
        if(queryText.length()>=2){
            resultPage=0;searching=busy=true;
            view.revision++;
            feeds::View job=view;
            job.airport=searchingAirport;
            queryText.toCharArray(job.query,sizeof job.query);
            xQueueOverwrite(feeds::requests,&job);go(Event::Submit);return;
        }
    }else if(c==8){if(queryText.length())queryText.remove(queryText.length()-1);}
    else if(queryText.length()<32&&((c>='A'&&c<='Z')||c==' '))queryText+=char(c);
    findPlace();
}
void pickPlace(const feeds::Place &p){
    draft.lat=p.lat;draft.lon=p.lon;draftName=p.name;
    if(*p.station)strcpy(draft.station,p.station);

    if(*p.code)strcpy(draft.code,p.code);
    else if(*p.station)strcpy(draft.code,p.station);
    else{
        String tag;
        for(unsigned i=0;i<draftName.length()&&tag.length()<4;i++)
            if(isalpha((unsigned char)draftName[i]))tag+=char(toupper(draftName[i]));
        if(!tag.length())tag="PIN";
        tag.toCharArray(draft.code,5);
    }
    go(Event::Apply);
}
const char pad[]="123456789-0.";
void coordinatePad(){
    beginScreen();
    ui.button(0,0,64,43,"Back");
    ui.centered(151,21,badNumber?(fieldIndex?"Use -180 to 180":"Use -85 to 85"):"Decimal degrees",badNumber?radar::amber:muted,3);
    for(int i=0;i<2;i++){
        int y=45+i*42;
        ui.pill(6,y,228,39,9,i==fieldIndex?radar::tint:radar::panel);
        ui.text(16,y+14,i?"Lon":"Lat",muted,3);
        ui.text(66,y+12,fields[i].c_str(),i==fieldIndex?mint:radar::ink,2);
    }
    for(int i=0;i<12;i++){
        char c[]={pad[i],0};
        ui.button(i%3*60,132+i/3*47,60,47,c,false,2);
    }
    ui.button(180,132,60,47,"Del");
    ui.button(180,179,60,47,"Clear");
    ui.button(180,226,60,47,"Next");
    ui.button(180,273,60,47,"Set",true);
    flushDisplay();
}
void startCoords(){
    fields[0]=String(draft.lat,5);fields[1]=String(draft.lon,5);
    fieldIndex=0;replaceField=true;badNumber=false;coordinatePad();
}
void coordChar(int c){
    if(c==27){go(Event::Back);return;}
    badNumber=false;
    String &s=fields[fieldIndex];
    if(c==13){
        double values[2];
        for(int i=0;i<2;i++){
            char *end=nullptr;
            values[i]=strtod(fields[i].c_str(),&end);
            if(!fields[i].length()||*end||!std::isfinite(values[i])||fabs(values[i])>(i?180:85)){
                fieldIndex=i;badNumber=replaceField=true;coordinatePad();return;
            }
        }
        draft.lat=values[0];draft.lon=values[1];
        draftName="Custom center";strcpy(draft.code,"PIN");go(Event::Apply);return;
    }else if(c==9){fieldIndex=1-fieldIndex;replaceField=true;}
    else if(c==8||c==127){
        if(c==127)s="";else if(s.length())s.remove(s.length()-1);
        replaceField=false;
    }else if(c=='-'||c=='.'||(c>='0'&&c<='9')){
        if(replaceField)s="";
        replaceField=false;
        if(c=='-'){
            if(s.startsWith("-"))s.remove(0,1);else s="-"+s;
        }else if(s.length()<10&&(c!='.'||s.indexOf('.')==-1))s+=char(c);
    }
    coordinatePad();
}
void locationTap(int x,int y){
    if(screen()==Screen::Location){
        if(y<45&&x>=163)go(Event::Back);
        else if(y>=104&&y<155){searchingAirport=x>=120;queryText="";go(Event::Find);}
        else if(y>=155&&y<205)go(Event::Coordinates);
        else if(y>=205&&y<255)go(Event::Station);
        else if(y>=262){
            if(x>=112){go(Event::SavePreset);return;}
            view.lat=draft.lat;view.lon=draft.lon;strcpy(view.code,draft.code);strcpy(view.station,draft.station);
            currentLabel=draftName;temporary=true;panPending=false;
            releaseFrame(0);releaseFrame(1);go(Event::Preview);
        }
    }else if(screen()==Screen::Confirm&&y>=252){
        if(x<120){go(Event::Back);return;}
        config.airports[slot]=draft;draftName.toCharArray(locationNames[slot],26);
        if(storage)prefs.putBytes("labels2",locationNames,sizeof locationNames);
        selectSlot();
    }else if(screen()==Screen::Coords){
        if(y<43&&x<64)go(Event::Back);
        else if(y>=45&&y<129){fieldIndex=(y-45)/42;replaceField=true;badNumber=false;coordinatePad();}
        else if(y>=132){
            int r=(y-132)/47;
            const int actions[]={8,127,9,13};
            coordChar(x<180?pad[r*3+x/60]:actions[r]);
        }
    }else if(screen()==Screen::Search){
        if(y<43&&x<66)go(Event::Back);
        else if(y>=70&&y<270){
            int i=(y-70)/40*6+x/40;
            searchChar(i<26?'A'+i:i<28?' ':8);
        }else if(y>=270&&x>=130)searchChar(13);
    }else if(screen()==Screen::Results){
        if(y<46&&x>=152){
            go(Event::Back);return;
        }
        if(searching)return;
        if(!matches.count&&y>=186&&y<240)go(Event::Coordinates);
        else if(y>=50&&y<242){
            int n=(y-50)/64+resultPage*3;
            if(n<matches.count)pickPlace(matches.items[n]);
        }else if(y>=242&&y<286&&matches.count>3){resultPage=1-resultPage;showResults();}
    }
}
