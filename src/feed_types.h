#pragma once
#include "radar.h"

namespace feeds {
struct View {
    double lat,lon;
    char code[5],station[5];
    int zoom,units;
    bool rain,weather,light;
    unsigned revision;
    char query[36];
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
enum class Layer {Map,Traffic,Metar,Reports,Search};
struct Result {
    unsigned revision;
    Layer layer;
    Matches matches;
    uint16_t map[240*164];
    radar::Plane planes[256];
    int count=0;
    bool live=false,mapped=false,complete=false;
    const char *wx="...";
    std::string report[12];
    uint32_t requested,fetched;
    bool rateLimited=false;
    uint32_t retrySeconds=0;
};
}
