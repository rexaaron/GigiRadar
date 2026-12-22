#pragma once
#include "radar.h"
#include "route.h"

namespace feeds {
struct View {
    double lat,lon;
    char code[5],station[5];
    int zoom,units;
    bool rain,weather,light;
    unsigned revision;
    char query[36];
    char photoHex[7],callsign[12];
    bool routeMap,follow,clearOnly;
    bool airport;
    uint32_t requested;
};
struct Place {
    double lat,lon;
    char name[45],area[54],station[5],code[4];
};
struct Matches {
    Place items[6];
    int count;
    bool ok;
};
enum class Layer {Map,Traffic,Metar,Reports,Search,Photo,Journey,RouteMap,Follow};
constexpr int photoWidth=224,photoHeight=132;
static_assert(photoWidth*photoHeight<=radar::mapPixels,"Photo must fit an available map buffer");
struct Result {
    unsigned revision;
    Layer layer;
    Matches matches;
    route::Journey trip;
    uint16_t map[radar::mapPixels];
    bool photoReady=false;
    int photoW=0,photoH=0;
    char credit[64]={};
    radar::Plane planes[256];
    int count=0;
    bool live=false,mapped=false,complete=false;
    const char *wx="...";
    std::string report[17];
    uint32_t reportWait=0;
    char model[48]{},registration[14]{};
    const char *mapCredit="",*photoSource="",*trafficSource="";
    uint32_t requested,fetched;
    bool rateLimited=false;
    uint32_t retrySeconds=0;
};
}
