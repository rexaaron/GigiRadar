#pragma once
// Only query a transmitted flight identifier. A transponder address alone
// cannot identify a journey.
bool readStop(JsonObject input,route::Stop &out,int source){
    bool alternate=source==2;
    const char *lat=source?"latitude":"lat",*lon=source?"longitude":"lon";
    if(!input[lat].is<double>()||!input[lon].is<double>())return false;
    double y=input[lat],x=input[lon];
    if(!std::isfinite(x)||!std::isfinite(y)||fabs(y)>85||fabs(x)>180)return false;
    out.at={y,x};
    String code=input[alternate?"icao_code":"icao"]|"";
    if(code.length()!=4||strspn(code.c_str(),"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=4)return false;
    code.toCharArray(out.icao,sizeof out.icao);
    String iata=input[alternate?"iata_code":"iata"]|"";
    if(iata.length()==3&&strspn(iata.c_str(),"ABCDEFGHIJKLMNOPQRSTUVWXYZ")==3)iata.toCharArray(out.iata,sizeof out.iata);
    auto label=fold(input["name"]|"");
    const auto city=fold(input[source==2?"municipality":"location"]|"");
    if((!label.length()||label.length()>22)&&city.length())label=city;
    if(label.length()>21&&label.endsWith(" International Airport"))label.remove(label.length()-22);
    if(!label.length())label=out.icao;
    label.toCharArray(out.name,sizeof out.name);
    return true;
}
void lookupRoute(const View &job,route::Journey &dest){
    dest={};
    const char *id=job.callsign;
    size_t n=strlen(id);
    if(n<3||n>8||strspn(id,"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=n)return;
    for(auto provider:chain(Routes).ids){
        if(!provider)break;
        int source=provider==Hex?1:provider==Db?2:0;
        if(uxQueueMessagesWaiting(requests))return;
        JsonDocument doc(&alloc);
        String url;
        if(!source)url="https://vrs-standing-data.adsb.lol/routes/"+String(id).substring(0,2)+"/"+id+".json";
        else url=String(source==1?"https://hexdb.io/api/v2/routes/":"https://api.adsbdb.com/v0/callsign/")+id;
        if(!data.json(url,doc,provider,interval(Routes)))continue;
        JsonObject row=source==2?doc["response"]["flightroute"].as<JsonObject>():doc.as<JsonObject>();
        if(strcasecmp(row["callsign"]|"",id))continue;
        route::Journey trip{};
        if(!source){
            JsonArray stops=row["_airports"];
            if(stops.size()!=2||!readStop(stops[0],trip.origin,source)||
               !readStop(stops[1],trip.destination,source))continue;
        }else if(!readStop(row["origin"],trip.origin,source)||
                 !readStop(row["destination"],trip.destination,source))continue;
        if(!route::plausible(trip,{job.lat,job.lon}))continue;
        trip.available=true;
        dest=trip;return;
    }
}
