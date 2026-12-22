#pragma once
#include <algorithm>
#include <cmath>

namespace touchmap {
struct Point {int x,y;};
constexpr Point corners[]={{26,30},{213,30},{213,289},{26,289}};
constexpr Point center{120,160};
inline Point orient(Point p,bool rotated){
    return rotated?Point{239-p.x,319-p.y}:p;
}
inline int error(Point a,Point b){
    int dx=a.x-b.x,dy=a.y-b.y;
    return dx*dx+dy*dy;
}
// Keep calibration in native sensor coordinates so panel rotation and
// two-finger gestures use the same transform as single touches.
struct Transform {
    float xx=1,xy=0,tx=0,yx=0,yy=1,ty=0;
    bool valid()const{
        return xx>=.80f&&xx<=1.25f&&yy>=.80f&&yy<=1.25f&&
            fabsf(xy)<=.12f&&fabsf(yx)<=.12f&&fabsf(tx)<=36&&fabsf(ty)<=36;
    }
    Point apply(Point p)const{
        int x=lroundf(xx*p.x+xy*p.y+tx),y=lroundf(yx*p.x+yy*p.y+ty);
        return {std::max(0,std::min(239,x)),std::max(0,std::min(319,y))};
    }
    bool fit(const Point p[4]){
        for(int i=0;i<4;i++)if(error(p[i],corners[i])>36*36)return false;
        // Average opposite edges to estimate each raw axis, then invert
        // the two axes around the measured centroid.
        float ax=(p[1].x+p[2].x-p[0].x-p[3].x)/374.f;
        float ay=(p[1].y+p[2].y-p[0].y-p[3].y)/374.f;
        float bx=(p[2].x+p[3].x-p[0].x-p[1].x)/518.f;
        float by=(p[2].y+p[3].y-p[0].y-p[1].y)/518.f;
        float det=ax*by-ay*bx;
        if(det<.55f)return false;
        float cx=(p[0].x+p[1].x+p[2].x+p[3].x)*.25f;
        float cy=(p[0].y+p[1].y+p[2].y+p[3].y)*.25f;
        Transform t;
        t.xx=by/det;t.xy=-bx/det;t.tx=119.5f-t.xx*cx-t.xy*cy;
        t.yx=-ay/det;t.yy=ax/det;t.ty=159.5f-t.yx*cx-t.yy*cy;
        if(!t.valid())return false;
        for(int i=0;i<4;i++)if(error(t.apply(p[i]),corners[i])>8*8)return false;
        *this=t;
        return true;
    }
};
// Suppress initial contact jitter. Ignore drags and multiple fingers.
struct Sample {
    Point first{},sum{};
    int count=0;
    bool invalid=false;
    void add(Point p){
        if(!count)first=p;
        if(error(first,p)>15*15)invalid=true;
        if(count<12){sum.x+=p.x;sum.y+=p.y;++count;}
    }
    Point mean()const{return {(sum.x+count/2)/count,(sum.y+count/2)/count};}
};
}
