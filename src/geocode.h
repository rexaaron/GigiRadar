// Called only by the feed worker after a user submits a search.
struct Place {
    double lat,lon;
    char name[45],area[54],station[5],code[4];
};
struct Matches {
    Place items[6];
    int count;
    bool ok;
};
struct SearchCache {String key;Matches matches;};
SearchCache searches[8];
uint32_t lastSearch=0;
int nextSearch=0;
String searchHost="nominatim.openstreetmap.org";
String fold(const char *text){
    // Inter on the panel covers printable ASCII. Use Latin transliterations where possible.
    String s;
    const unsigned char *p=(const unsigned char*)text;
    while(*p){
        unsigned c=*p++;
        if(c>=32&&c<=126)s+=char(c);
        else if(c==195&&*p>=128&&*p<=191){
            const char *table="AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
            s+=table[*p++-128];
        }else if(c>=192)s+='?';
    }
    return s;
}
void geocode(const char *query,bool airport,Matches &dest){
    dest={};
    String q=query;
    if(airport)q+=" airport";
    for(auto &entry:searches)if(entry.key==q){dest=entry.matches;return;}
    String encoded;
    for(unsigned i=0;i<q.length();i++){
        const char c=q[i];
        if(isalnum((unsigned char)c))encoded+=c;
        else if(c==' ')encoded+="%20";
    }
    if(!encoded.length())return;
    uint32_t elapsed=millis()-lastSearch;
    if(lastSearch&&elapsed<1200)delay(1200-elapsed);
    lastSearch=millis();
    String url="https://"+searchHost+"/search?format=jsonv2&addressdetails=1&namedetails=1&accept-language=en&limit=6&q="+encoded;
    JsonDocument doc(&alloc);
    if(!data.json(url,doc)||!doc.is<JsonArray>())return;
    dest.ok=true;
    for(JsonObject row:doc.as<JsonArray>()){
        if(dest.count==6)break;
        if(airport&&row["type"]!="aerodrome"&&row["type"]!="airport")continue;
        if(row["lat"].isNull()||row["lon"].isNull())continue;
        double lat=row["lat"].as<double>(),lon=row["lon"].as<double>();
        if(!std::isfinite(lat)||!std::isfinite(lon)||fabs(lat)>85||fabs(lon)>180)continue;
        Place &p=dest.items[dest.count++];
        p.lat=lat;p.lon=lon;
        fold(row["name"]|(row["display_name"]|"Place")).toCharArray(p.name,sizeof p.name);
        JsonObject a=row["address"];
        String area=fold(a["state"]|"");
        if(area.length())area+=", ";
        area+=fold(a["country"]|"");
        area.toCharArray(p.area,sizeof p.area);
        JsonObject tags=row["namedetails"];
        String station=tags["icao"]|"",code=tags["iata"]|"";
        station.toUpperCase();code.toUpperCase();
        if(station.length()==4&&strspn(station.c_str(),"ABCDEFGHIJKLMNOPQRSTUVWXYZ")==4)station.toCharArray(p.station,5);
        if(code.length()==3&&strspn(code.c_str(),"ABCDEFGHIJKLMNOPQRSTUVWXYZ")==3)code.toCharArray(p.code,4);
    }
    auto &entry=searches[nextSearch++%8];
    entry.key=q;entry.matches=dest;
}
