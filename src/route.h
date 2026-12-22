#pragma once
#include "radar.h"
namespace route {
struct Point {double lat,lon;};
struct Stop {Point at;char icao[5],iata[4],name[56];char city[44]{};};
struct Journey {Stop origin,destination;bool available;char airline[48]{};};
constexpr double rad=.017453292519943295;
inline double delta(double lon){return fmod(lon+540.,360.)-180.;}
inline double distance(Point a,Point b){
    auto square=[](double x){return x*x;};
    double q=square(sin((a.lat-b.lat)*rad/2))+cos(a.lat*rad)*cos(b.lat*rad)*square(sin((a.lon-b.lon)*rad/2));
    return 2*asin(sqrt(std::min(1.,std::max(0.,q))));
}
inline Point interpolate(Point a,Point b,double arc,double t){
    double p=sin((1-t)*arc),q=sin(t*arc);
    double x=p*cos(a.lat*rad),y=q*cos(b.lat*rad);
    double u=x*cos(a.lon*rad)+y*cos(b.lon*rad),v=x*sin(a.lon*rad)+y*sin(b.lon*rad);
    return {atan2(p*sin(a.lat*rad)+q*sin(b.lat*rad),hypot(u,v))/rad,atan2(v,u)/rad};
}
// Callsigns get reassigned. Discard geographically implausible matches.
inline bool plausible(const Journey &trip,Point position){
    auto a=trip.origin.at,b=trip.destination.at;
    double arc=distance(a,b);
    if(arc<.0001||arc>3.14)return false;
    double limit=std::min(.06,std::max(.019,arc*.12));
    for(int i=0;i<=96;i++)
        if(distance(interpolate(a,b,arc,i/96.),position)<limit)return true;
    return false;
}
struct Pixel {int x,y;};
struct Overview {
    Point center;
    int zoom;
    Pixel points[33],aircraft;
    static double mercator(double lat){
        return (1-asinh(tan(std::max(-85.,std::min(85.,lat))*rad))/3.141592653589793)/2;
    }
    void fit(const Journey &trip,Point pos){
        Point a=trip.origin.at,b=trip.destination.at;
        double arc=distance(a,b);
        double x[34],y[34],west=0,east=0,north=1,south=0;
        for(int i=0;i<34;i++){
            Point p=i==33?pos:interpolate(a,b,arc,i/32.);
            x[i]=delta(p.lon-a.lon)/360.;
            y[i]=mercator(p.lat);
            west=std::min(west,x[i]);east=std::max(east,x[i]);
            north=std::min(north,y[i]);south=std::max(south,y[i]);
        }
        zoom=12;
        while(zoom>0&&((east-west)*(256<<zoom)>206||(south-north)*(256<<zoom)>150))--zoom;
        double world=256<<zoom,cx=(west+east)/2,cy=(north+south)/2;
        center={atan(sinh(3.141592653589793*(1-2*cy)))/rad,delta(a.lon+cx*360.)};
        for(int i=0;i<34;i++){
            Pixel at={120+int(round((x[i]-cx)*world)),radar::centerY+int(round((y[i]-cy)*world))};
            if(i==33)aircraft=at;else points[i]=at;
        }
    }
    // Choose a label position clear of the plane, both endpoints, the line
    // and the other label. Coordinates refer to the top left of a 48x20 box.
    Pixel label(int end,const Pixel *previous=nullptr)const{
        const auto anchor=points[end?32:0];
        const Pixel offsets[]={{-24,-29},{-24,9},{9,-10},{-57,-10},
            {-55,-27},{7,-27},{-55,7},{7,7},{-24,-44},{-24,24},
            {-68,-10},{20,-10},{-68,-36},{20,-36},{-68,16},{20,16}};
        int best=100000;
        Pixel chosen{};
        int preference=0;
        for(auto offset:offsets){
            int x=std::max(2,std::min(190,anchor.x+offset.x));
            int y=std::max(radar::top+2,std::min(radar::mapEnd-22,anchor.y+offset.y));
            auto overlaps=[&](Pixel point,int pad){
                return point.x>=x-pad&&point.x<x+48+pad&&point.y>=y-pad&&point.y<y+20+pad;
            };
            int cost=preference++;
            if(overlaps(aircraft,15))cost+=5000;
            if(previous&&abs(previous->x-x)<51&&abs(previous->y-y)<23)cost+=5000;
            if(overlaps(points[0],7)||overlaps(points[32],7))cost+=1000;
            for(auto at:points)if(overlaps(at,2))cost+=12;
            if(cost<best){best=cost;chosen={x,y};}
        }
        return chosen;
    }
};
}
