#pragma once
#include "inter.h"
#include "icons.h"
#include "runways.h"
#include "airport_font.h"
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>
#include <initializer_list>
#include <cstdio>
#include <cstdint>
#include <cstring>

// All dimensions are native display pixels. The RGB565 surface provides readPixel and drawPixel.
namespace radar {
struct Plane {
    char id[12], type[10];
    int altitude, speed, heading;
    int x,y,kind;
    char hex[7],registration[12];
    double lat,lon;
};
constexpr int width=240,height=320,top=40,mapH=184,mapEnd=top+mapH,navY=272;
constexpr int centerY=top+mapH/2, mapPixels=width*mapH;
constexpr int trafficRadius=156;
struct Rect {
    int x,y,w,h;
    bool overlaps(Rect b)const{
        return w&&b.w&&x<b.x+b.w&&x+w>b.x&&y<b.y+b.h&&y+h>b.y;
    }
    bool contains(int px,int py,int margin=0)const{
        return w&&px>=x-margin&&px<x+w+margin&&py>=y-margin&&py<y+h+margin;
    }
};
struct AirportPin {
    double lat,lon;
    char code[5];
    int x,y;
    Rect label;
    Rect symbol()const{return {x-10,y-10,20,20};}
};
struct AirportPins {
    AirportPin items[5];
    int count=0;
    bool overlaps(Rect rect)const{
        for(int i=0;i<count;i++)
            if(items[i].symbol().overlaps(rect)||items[i].label.overlaps(rect))return true;
        return false;
    }
    const AirportPin *hit(int x,int y)const{
        // Prefer visible pixels to another pin's touch padding.
        for(int margin:{0,5})for(int i=0;i<count;i++)
            if(items[i].symbol().contains(x,y,margin)||items[i].label.contains(x,y,margin))return &items[i];
        return nullptr;
    }
};
static bool isLight=false,watchStyle=false;
constexpr uint16_t rgb(int r,int g,int b){return ((r&248)<<8)|((g&252)<<3)|(b>>3);}
constexpr uint16_t color(unsigned c){return rgb(c>>16,(c>>8)&255,c&255);}
inline uint16_t blend(uint16_t a,uint16_t b,int opacity){
    int inv=15-opacity;
    auto chan=[&](int shift,int mask){
        return (((a>>shift&mask)*inv+(b>>shift&mask)*opacity+7)/15)<<shift;
    };
    return chan(11,31)|chan(5,63)|chan(0,31);
}
static uint16_t bg,panel,line,ink,dim,green,tint,amber,cyan,airportInk,colors[4];
inline void theme(bool light,bool watch=false){
    isLight=light;watchStyle=watch;
    bg=light?color(watch?0xf2f2f7:0xffffff):0;
    ink=light?color(0x111115):0xffff;
    line=color(light?0xd9dadf:0x303030);
    dim=color(light?0x53545a:0xababab);
    green=color(light?0x007537:0x38ec73);
    panel=color(light?(watch?0xffffff:0xeff0f4):(watch?0x202020:0x151515));
    tint=blend(bg,green,watch?2:3);
    amber=color(light?0xad4900:0xffba57);
    cyan=color(light?0x005fbd:0x66ccff);
    airportInk=color(light?0x5315d5:0x9f70ff);
    colors[0]=amber;colors[1]=cyan;colors[2]=color(light?0x863bba:0xd9a6ff);colors[3]=dim;
}
constexpr const char *names[]={"Airliner","General","Heli","Other"};

// Recolor the basemap before compositing radar so precipitation keeps its color.
inline uint16_t chart(int r,int g,int b,bool light=false){
    bool water=b>r+22&&g>r+14&&b>=g;
    int lum=(r+2*g+b)/4;
    if(light){
        int neutral=water?200:245-(255-lum)*2/3;
        return blend(rgb((r*3+239)/4,(g*3+245)/4,(b*3+248)/4),
                     rgb(neutral,neutral,neutral),water?5:9);
    }
    int value=water?5:std::min(106,25+(255-lum)*36/100);
    if(g>r+9&&g>b+7)value-=6;
    return rgb(value,value,value);
}

template<class Surface>
struct Radar {
    Surface &s;
    void box(int x,int y,int w,int h,uint16_t color) {
        for(int j=std::max(0,y);j<std::min(height,y+h);j++) for(int i=std::max(0,x);i<std::min(width,x+w);i++) s.drawPixel(i,j,color);
    }
    static uint16_t mix(uint16_t a,uint16_t b,int opacity){return blend(a,b,opacity);}
    void shadePixel(int x,int y,uint16_t c,int a){
        if(a<=0||x<0||x>=width||y<0||y>=height)return;
        s.drawPixel(x,y,a>=15?c:mix(s.readPixel(x,y),c,a));
    }
    void pill(int x,int y,int w,int h,int radius,uint16_t color){
        radius=std::min(radius,std::min(w,h)/2);
        for(int j=0;j<h;j++){
            float d=radius-.5f-std::min(j,h-1-j);
            float inset=d<=0?0:radius-sqrtf(radius*radius-d*d);
            int pad=int(ceilf(inset));
            box(x+pad,y+j,w-2*pad,1,color);
            if(pad){
                int alpha=lroundf(15*(pad-inset));
                shadePixel(x+pad-1,y+j,color,alpha);
                shadePixel(x+w-pad,y+j,color,alpha);
            }
        }
    }
    void circle(int x,int y,int r,uint16_t color,bool fill=false){
        for(int j=-r;j<=r;j++)for(int i=-r;i<=r;i++){
            int d=i*i+j*j;
            if(d>r*r+r)continue;
            int alpha=8+(r*r-d)*15/(2*r);
            if(!fill&&r>2)alpha=std::min(alpha,8+(d-(r-2)*(r-2))*15/(2*r-4));
            shadePixel(x+i,y+j,color,alpha);
        }
    }
    static const inter::Glyph *fontFor(int scale){
        return scale==0?inter::credit:scale==4?inter::title:scale==3?inter::medium:scale==2?inter::large:inter::small;
    }
    static int widthOf(const char *str,int scale=1){
        const auto *font=fontFor(scale);
        int w=0;
        for(;*str;str++)if((unsigned char)*str>=32 && (unsigned char)*str<=127)w+=font[*str-32].advance;
        return w;
    }
    static int fontHeight(int scale){return scale==0?7:scale==4?16:scale==3?10:scale==2?13:9;}
    static int fitSize(const char *str,int scale,int available){
        while(scale>1&&widthOf(str,scale)>available)scale=scale==4?2:scale==2?3:1;
        return scale;
    }
    void centered(int x,int y,const char *str,uint16_t color,int scale=1,int span=width){
        scale=fitSize(str,scale,span);
        text(x-std::min(span,widthOf(str,scale))/2,y-fontHeight(scale)/2,str,color,scale,std::min(width,x+span/2+1));
    }
    void text(int x,int y,const char *str,uint16_t color,int scale=1,int limit=width){
        int baseline=y+fontHeight(scale);
        scale=fitSize(str,scale,limit-x);
        const auto *font=fontFor(scale);
        const auto *bits=scale==0?inter::creditBits:scale==4?inter::titleBits:scale==3?inter::mediumBits:scale==2?inter::largeBits:inter::smallBits;
        for(;*str;str++){
            if((unsigned char)*str<32 || (unsigned char)*str>127) continue;
            const auto &g=font[*str-32];
            if(x+g.advance>limit) break;
            int k=g.start;
            for(int j=0;j<g.h;j++) for(int i=0;i<g.w;i++,k++){
                int alpha=(bits[k/2]>>((k&1)?0:4))&15;
                int px=x+g.x+i,py=baseline+g.y+j;
                if(alpha && px>=0 && px<limit && px<width && py>=0 && py<height)
                    s.drawPixel(px,py,mix(s.readPixel(px,py),color,alpha));
            }
            x+=g.advance;
        }
    }
    // Test a point in aircraft coordinates. Nose points up before rotation.
    static bool silhouette(int kind,float x,float y) {
        float a=fabsf(x);
        if(kind==0) {
            bool body=a<.88f && y>=-8 && y<7 && (y>-6 || a<.55f);
            bool wings=a<7.7f && y>=.53f*a-2.7f && y<.42f*a-.54f;
            bool tail=a<3.2f && y>4+.48f*a && y<5.55f+.31f*a;
            return body || wings || tail;
        }
        if(kind==1)
            return (a<.74f && y>=-5 && y<=6) || (a<6.2f && y>=-2.35f && y<-.7f)
                || (a<2.8f && y>=3.65f && y<4.95f) || (a<2.4f && fabsf(y+5)<.44f);
        if(kind==2)
            return (a*a+y*y<5) || (a<.7f && y>0 && y<7) || (a<2.2f && y>5 && y<6.2f)
                || (fabsf(a-fabsf(y))<.64f && a<4.8f);
        return (a+fabsf(y)<4.6f && a+fabsf(y)>2.7f);
    }
    void marker(const Plane& p,bool selected){
        float rad=p.heading*.017453293f,cs=cosf(rad),sn=sinf(rad);
        // Sample the rotated outline at subpixel offsets to preserve thin wings.
        uint8_t mask[23][23]{};
        // A 4x4 sample grid covers all 16 alpha levels. Skip empty corners.
        for(int y=-8;y<=8;y++) for(int x=-8;x<=8;x++){
            if(x*x+y*y>81)continue;
            int hits=0;
            float u=(x-.375f)*cs+(y-.375f)*sn,v=(y-.375f)*cs-(x-.375f)*sn;
            for(int j=0;j<4;j++,u+=sn*.25f,v+=cs*.25f){
                float a=u,b=v;
                for(int i=0;i<4;i++,a+=cs*.25f,b-=sn*.25f)hits+=silhouette(p.kind,a,b);
            }
            mask[y+11][x+11]=(15*hits+8)/16;
        }
        for(int y=-13;y<=13;y++) for(int x=-13;x<=13;x++){
            int px=p.x+x,py=p.y+y;
            if(py<top || py>=mapEnd || px<0 || px>=width) continue;
            int r=x*x+y*y;
            bool badge=selected && r<=180;
            int fill=0,edge=0;
            if(abs(x)<=10 && abs(y)<=10){
                const auto &m=mask[y+11];
                fill=m[x+11];
                edge=std::max({int(m[x+10]),int(m[x+12]),int(mask[y+10][x+11]),int(mask[y+12][x+11])});
            }
            if(!badge && !fill && !edge) continue;
            uint16_t base=s.readPixel(px,py);
            if(badge){
                // Blend the selected aircraft's ring at both edges.
                int a=std::min(15,std::max(0,(285-abs(10*r-1290))/16));
                base=mix(base,mix(bg,green,a),std::min(15,(180-r)*3/5));
            }
            s.drawPixel(px,py,mix(mix(base,bg,edge),selected?green:colors[p.kind],fill));
        }
    }
    void icon(int x,int y,int type,uint16_t c){
        const auto *mask=icons::masks[type];
        for(int j=0;j<20;j++)for(int i=0;i<20;i++){
            int k=j*20+i;
            int a=(mask[k/2]>>((k&1)?0:4))&15;
            if(a)s.drawPixel(x+i,y+j,mix(s.readPixel(x+i,y+j),c,a));
        }
    }
    using Lines=std::vector<std::string>;
    static Lines wrap(const std::string &message){
        Lines lines;
        std::string line,word;
        auto push=[&](){if(!line.empty()) lines.push_back(line); line.clear();};
        for(char c:message+" "){
            if(c!=' '&&c!='\n'&&c!='\r'){word+=c;continue;}
            if(word.empty())continue;
            if(widthOf((line+" "+word).c_str(),3)>218 || word.rfind("FM",0)==0 ||
               word=="TEMPO" || word=="BECMG" || word.rfind("PROB",0)==0) push();
            if(!line.empty())line+=' ';
            for(char letter:word){
                if(widthOf((line+letter).c_str(),3)>218)push();
                line+=letter;
            }
            word.clear();
        }
        push();
        return lines;
    }
    // A one-pixel highlight and a translucent, tinted face over the pixels
    // already in the framebuffer. No additional framebuffer is needed.
    void glass(int x,int y,int w,int h,int radius,uint16_t base,int opacity=14){
        int r=std::min(radius,std::min(w,h)/2);
        for(int j=0;j<h;++j){
            int d=std::max(0,r-1-std::min(j,h-1-j));
            for(int i=0;i<w;++i){
                int dx=std::max(0,r-1-std::min(i,w-1-i));
                int cover=15,edge=(!j||j==h-1||!i||i==w-1)?15:0;
                if(dx&&d){
                    float distance=r-.5f-sqrtf(float(dx*dx+d*d));
                    cover=std::min(15,int((distance+.5f)*15));
                    if(cover<=0)continue;
                    edge=std::min(15,std::max(0,int((1.5f-distance)*15)));
                }
                auto under=s.readPixel(x+i,y+j);
                // Small diagonal falloff, quantized at the panel's native depth.
                int q=70*j/h+30*i/w;
                static constexpr int matrix[]={0,4,1,5,6,2,7,3};
                int noise=matrix[(j%2)*4+i%4]-3;
                int lift=(isLight?8:17)-(isLight?18:23)*q/100;
                int glow=watchStyle?0:(100-q)*(100-q)/440;
                auto clip=[](int v){return std::max(0,std::min(255,v));};
                int red=(base>>11)*255/31,g=(base>>5&63)*255/63,b=(base&31)*255/31;
                if(base==green){
                    red+=22-q/3;g+=14-28*q/100;b+=24-42*q/100;
                    lift=0;glow=0;
                    if(isLight)g-=4;
                }
                if(base!=panel&&base!=tint)glow=0;
                auto coat=rgb(clip(red+lift+noise-(isLight?glow:0)),
                         clip(g+lift+noise/2+(isLight?0:glow)),
                         clip(b+lift+noise+glow/3));
                auto c=mix(under,coat,opacity);

                int highlight=(isLight?3:2)*(h-j)/h;
                if(edge)c=mix(c,isLight?line:0xffff,(edge*highlight+7)/15);
                s.drawPixel(x+i,y+j,mix(under,c,cover));
            }
        }
    }
    void airportCode(int cx,int cy,const char *code,bool large=true){
        auto glyphs=large?airportFont::title:airportFont::tile;
        auto bits=large?airportFont::titleBits:airportFont::tileBits;
        auto index=[](char c){return c>='A'&&c<='Z'?c-'A':c>='0'&&c<='9'?26+c-'0':-1;};
        int width=0;
        for(auto p=code;*p;++p){
            int n=index(*p);
            if(n<0){centered(cx,cy,code,airportInk,large?4:2,large?58:100);return;}
            width+=glyphs[n].advance;
        }
        const int room=large?56:100;
        int x=cx-std::min(width,room)/2,baseline=cy+(large?8:6);
        for(auto p=code;*p;++p){
            auto g=glyphs[index(*p)];
            int scale=std::max(room,width);
            for(int j=0;j<g.h;j++)for(int i=0;i<g.w*room/scale;++i){
                int k=g.start+j*g.w+i*scale/room;
                int a=(bits[k/2]>>((k&1)?0:4))&15;
                int px=x+g.x+i,py=baseline+g.y+j;
                if(a&&px>=0&&px<240&&py>=0&&py<320)
                    s.drawPixel(px,py,mix(s.readPixel(px,py),airportInk,a));
            }
            x+=g.advance*room/scale;
        }
    }
    void button(int x,int y,int w,int h,const char *label,bool active=false,int size=3){
        glass(x+3,y+3,w-6,h-6,(h-6)/2,active?(watchStyle?green:tint):panel,15);
        centered(x+w/2,y+h/2,label,active?(watchStyle?bg:green):ink,size,w-13);
    }
    void caret(int x,int y,uint16_t color,bool down){
        for(int i=0;i<5;i++){
            if(down){box(x+i-4,y+i-2,2,2,color);box(x+4-i,y+i-2,2,2,color);}
            else {box(x+i-2,y+i-4,2,2,color);box(x+i-2,y+4-i,2,2,color);}
        }
    }
    void scope(int x,int y,uint16_t c){
        // Build a 25px coverage mask once. The open arcs leave a clear gap
        // around the sweep, even at the panel's native resolution.
        static uint8_t alpha[25][25]{};
        static bool ready=false;
        if(!ready){
            for(int j=0;j<25;j++)for(int i=0;i<25;i++){
                int sum=0;
                for(int v=0;v<8;v++)for(int u=0;u<8;u++){
                    float a=i-12+(u-3.5f)/8,b=j-12+(v-3.5f)/8;
                    float r=a*a+b*b,along=.8f*a-.6f*b,across=.6f*a+.8f*b;
                    bool gap=along>0&&fabsf(across)<along*.33f;
                    float dot=(a+5.25f)*(a+5.25f)+(b-3.75f)*(b-3.75f);
                    bool outer=!gap&&r>=104.04f&&r<=139.24f;
                    bool inner=!gap&&dot>9.6f&&r>=30.25f&&r<=51.84f;
                    bool ray=along>=0&&along<11.45f&&fabsf(across)<.94f;
                    if(ray||outer||inner||r<3.65f||dot<3.7f)sum+=255;
                    else if(across<0&&a>0&&along>0&&r<110)
                        sum+=int(108*along/(along-1.6f*across));
                }
                alpha[j][i]=uint8_t((sum*15+8160)/16320);
            }
            ready=true;
        }
        for(int j=0;j<25;j++)for(int i=0;i<25;i++){
            int u=x+i-12,v=y+j-12;
            if(alpha[j][i])s.drawPixel(u,v,mix(s.readPixel(u,v),c,alpha[j][i]));
        }
    }
    void nav(int tab){
        const char *titles[]={"Radar","Weather","Settings"};
        box(0,navY,width,height-navY,bg);
        box(0,navY,width,1,line);
        for(int i=0;i<3;i++){
            int x=i*80+40,y=navY+16;
            auto color=i==tab?green:dim;
            if(i==tab)glass(x-37,navY+2,74,44,19,watchStyle?panel:tint,15);
            if(i==0)scope(x,y,color);
            else icon(x-10,y-10,i==1?icons::rain:icons::settings,color);
            centered(x,navY+35,titles[i],color);
        }
    }
    void airportTitle(const char *code){
        airportCode(34,20,code);
        caret(68,20,airportInk,true);
    }
    static uint16_t flightColor(const std::string &cat){
        if(cat=="VFR")return green;
        if(cat=="MVFR")return isLight?rgb(0,81,197):rgb(64,160,255);
        if(cat=="IFR")return isLight?rgb(196,15,37):rgb(255,74,73);
        if(cat=="LIFR")return isLight?rgb(164,10,140):rgb(255,96,226);
        return dim;
    }
    void header(const char *airport,const char *wx,int zoom){
        glass(3,3,73,34,15,panel,13);
        airportTitle(airport);
        for(int i=0;i<2;i++){
            int cx=97+42*i;
            glass(cx-18,3,36,34,17,panel,15);
            uint16_t c=(i?zoom>=14:zoom<=7)?dim:green;
            box(cx-7,19,15,3,c);
            if(i)box(cx-1,13,3,15,c);
        }
        bool enabled=*wx;
        auto color=flightColor(wx);
        glass(162,3,75,34,16,enabled?mix(bg,color,3):panel,15);
        centered(199,20,enabled?wx:"WX",color,2,70);
    }
    void backdrop(){
        box(0,0,width,top,bg);
        box(0,mapEnd,width,navY-mapEnd,bg);
    }
    void grid(){
        // Subtle range rings sit underneath the aircraft.
        for(int r:{38,74,110}){
            for(int j=0;j<=r;j++){
                int k=int(sqrtf(r*r-j*j)+.5f);
                for(int side:{-1,1})for(int sign:{-1,1}){
                    int x=120+side*j,y=centerY+sign*k;
                    if(y>=top&&y<mapEnd)s.drawPixel(x,y,mix(s.readPixel(x,y),green,3));
                    x=120+side*k;y=centerY+sign*j;
                    if(y>=top&&y<mapEnd)s.drawPixel(x,y,mix(s.readPixel(x,y),green,3));
                }
            }
        }
        for(int a:{-8,3}){box(120+a,centerY,6,1,green);box(120,centerY+a,1,6,green);}
    }
    void drawAirports(AirportPins &pins,const Plane *planes,int count,Rect status){
        // Use the same rectangles for drawing, collision checks and touch.
        int kept=0;
        for(int i=0;i<pins.count;i++){
            auto &p=pins.items[i];
            if(status.overlaps(p.symbol()))continue;
            p.label={};
            pins.items[kept++]=p;
        }
        pins.count=kept;
        for(int i=0;i<pins.count;i++){
            auto &p=pins.items[i];
            int w=widthOf(p.code)+10;
            for(Rect r: {Rect{p.x+12,p.y-10,w,20},Rect{p.x-w-12,p.y-10,w,20},
                         Rect{p.x-w/2,p.y+12,w,20},Rect{p.x-w/2,p.y-32,w,20}}){
                if(r.x<2||r.x+w>width-2||r.y<top+2||r.y+20>mapEnd-11)continue;
                Rect padded{r.x-1,r.y-1,w+2,22};
                if(status.overlaps(padded)||pins.overlaps(padded))continue;
                bool occupied=false;
                for(int j=0;j<count;j++)if(padded.contains(planes[j].x,planes[j].y,10)){occupied=true;break;}
                if(occupied)continue;
                p.label=r;
                glass(r.x,r.y,w,20,8,bg,14);
                centered(r.x+w/2,r.y+10,p.code,airportInk);
                break;
            }
            glass(p.x-10,p.y-10,20,20,10,bg,15);
            icon(p.x-10,p.y-10,icons::airport,airportInk);
        }
    }
    void draw(const char *airport,const Plane *planes,int count,int selected,bool live,
              const char *weather,bool mapped,int zoom=8,bool mapping=false,bool searching=false,bool limited=false,
              const char *credit="",const char *echo="",AirportPins *pins=nullptr) {
        backdrop();grid();
        header(airport,weather,zoom);
        if(*credit){
            int w=std::min(width,widthOf(credit,0)+4);
            glass(width-w,mapEnd-10,w,10,3,bg,12);
            text(width-w+2,mapEnd-10,credit,dim,0);
        }
        char status[28];
        if(limited)snprintf(status,sizeof status,"ADS-B PAUSED");
        else if(count&&!live)snprintf(status,sizeof status,"%d AC  /  CACHED",count);
        else snprintf(status,sizeof status,"%d AC  /  Z%d",count,zoom);
        const char *wxStatus=!*echo?"":!strcmp(echo,"CLEAR")?"No echo":!strcmp(echo,"RAIN")?"Rain":
            !strcmp(echo,"N/A")?"WX N/A":!strcmp(echo,"STALE")?"WX old":"WX ...";
        int tw=widthOf(status)+22;
        const int sw=tw+(*wxStatus?widthOf(wxStatus)+9:0);
        int sx=5,sy=top+5,best=10000;
        for(int y:{top+5,mapEnd-(*credit?39:25)})for(int x:{5,width-sw-5}){
            int score=0;
            if(pins&&pins->overlaps({x,y,sw,20}))score+=100;
            for(int i=0;i<count;i++)if(planes[i].x>=x-13&&planes[i].x<x+sw+13&&planes[i].y>=y-13&&planes[i].y<y+33)
                score+=i==selected?300:1;
            if(score<best){best=score;sx=x;sy=y;}
        }
        auto badge=[&](){
            if(!mapped&&!mapping){pill(5,48,120,21,6,bg);text(12,54,"Map unavailable",amber);return;}
            glass(sx,sy,sw,20,10,bg,12);
            circle(sx+9,sy+10,3,live?green:amber,true);
            text(sx+16,sy+5,status,live?ink:amber);
            if(*wxStatus){
                box(sx+tw,sy+4,1,12,line);
                text(sx+tw+5,sy+5,wxStatus,(!strcmp(echo,"N/A")||!strcmp(echo,"STALE"))?amber:cyan);
            }
        };
        glass(3,mapEnd+1,234,navY-mapEnd-2,15,panel,15);
        nav(0);
        if(pins)drawAirports(*pins,planes,count,{sx,sy,sw,20});
        if(!count){
            badge();
            centered(120,239,limited?"Traffic rate limited":searching?"Loading aircraft":live?"No aircraft in view":"Traffic unavailable",ink,2);
            centered(120,258,limited?"Retrying automatically":searching?"Receiving ADS-B":live?"Pan or zoom out":"Retrying automatically",dim);
            return;
        }
        const Plane &p=planes[selected];
        for(int i=count-1;i>=0;i--) if(i!=selected) marker(planes[i],false);
        badge();
        marker(p,true);
        int w=10+widthOf(p.id),left=std::max(2,std::min(width-w-2,p.x-w/2));
        for(int y:{p.y-34,p.y+16}){
            if(y<top||y+18>mapEnd)continue;
            bool occupied=y<sy+20&&y+18>sy&&left+w>sx&&left<sx+sw;
            if(pins&&pins->overlaps({left,y,w,18}))occupied=true;
            for(int i=0;i<count;i++)if(i!=selected&&planes[i].x>=left-9&&planes[i].x<left+w+9&&
                planes[i].y>=y-9&&planes[i].y<y+27)occupied=true;
            if(!occupied){glass(left,y,w,18,7,green,15);text(left+5,y+5,p.id,bg);break;}
        }
        glass(7,227,99,23,10,tint,15);
        text(12,231,p.id,green,2,91);
        caret(97,238,green,false);
        text(11,252,p.type,ink,1,56);
        text(55,252,names[p.kind],colors[p.kind],1,108);
        box(109,233,1,30,line);
        text(117,232,"ALT FT",dim);text(177,232,"SPD KT",dim);
        char buf[16];
        snprintf(buf,sizeof buf,"%d",p.altitude);text(117,250,p.altitude==-1?"--":buf,ink,2,175);
        snprintf(buf,sizeof buf,"%d",p.speed);text(177,250,p.speed<0?"--":buf,ink,2,220);

    }
    void runwayPage(const Airfield &field,int index,const std::string data[17]){
        text(92,12,"Runways",green,2);
        text(92,29,data[0].c_str(),dim);
        const int cx=77,cy=131;
        circle(cx,cy,69,panel,true);
        for(int i=0;i<36;i++){
            float a=i*.174532925f;
            int r=i%3?65:64;
            circle(cx+lroundf(r*sinf(a)),cy-lroundf(r*cosf(a)),i%3?1:2,i%3?line:dim,true);
        }
        centered(cx,51,"N",ink,3);
        bool fresh=data[0].rfind("OBS ",0)==0;
        if(field.count){
            index%=field.count;
            const auto &strip=field.strips[index];
            float a=strip.bearing*.017453293f,u=sinf(a),v=-cosf(a);
            for(int y=-44;y<=44;y++)for(int x=-44;x<=44;x++){
                float along=fabsf(x*u+y*v),cross=fabsf(x*v-y*u);
                if(along>38.5f||cross>6.5f)continue;
                auto cover=[](float d){return std::max(0,std::min(15,int((d+.5f)*15)));};
                int stripe=std::max(cover(cross-5),cover(along-35));
                if(int(along)%9<5)stripe=std::max(stripe,cover(.85f-cross));
                auto color=mix(mix(panel,dim,6),ink,stripe);
                box(cx+x,cy+y,1,1,mix(panel,color,cover(std::min(38-along,6-cross))));
            }
            for(int i=0;i<2;i++){
                int r=i?51:-51,x=cx+lroundf(r*u),y=cy+lroundf(r*v);
                pill(x-15,y-9,30,18,5,bg);
                centered(x,y,strip.ends[i],green,3,30);
            }
            char buf[32];
            snprintf(buf,sizeof buf,"RWY %d/%d",index+1,field.count);
            glass(150,47,87,42,12,tint);
            centered(193,59,buf,green,1);
            snprintf(buf,sizeof buf,"%03d/%03d T",strip.bearing,(strip.bearing+180)%360);
            centered(193,76,buf,ink,3,81);
            if(field.count>1)caret(229,59,green,false);
        }else centered(193,69,field.loaded?"No RWY data":"RWY N/A",dim,1,84);
        centered(193,107,"Wind from",cyan,3);
        const auto &wind=data[6];
        auto split=wind.find(' ');
        centered(193,127,wind.substr(0,split).c_str(),fresh?cyan:dim,2,85);
        if(split!=std::string::npos)centered(193,144,wind.substr(split+1).c_str(),ink,3,84);
        if(fresh&&wind.size()>=4&&wind[3]=='\177'&&wind.find_first_not_of("0123456789")==3){
            int degrees=atoi(wind.c_str());
            if(degrees>0&&degrees<=360){
                float a=degrees*.017453293f,u=sinf(a),v=-cosf(a);
                // The shaft starts upwind. The arrowhead points downwind.
                for(int y=-38;y<=38;y++)for(int x=-38;x<=38;x++){
                    float along=x*u+y*v,cross=fabsf(x*v-y*u);
                    if(along< -10||along>35)continue;
                    float edge=along<3?(along+10)*.65f:1.6f;
                    if(cross>edge+1.5f)continue;
                    int alpha=std::max(0,std::min(15,int((edge+.5f-cross)*15)));
                    int outline=std::min(15,int((edge+1.5f-cross)*15));
                    auto base=s.readPixel(cx+x,cy+y);
                    s.drawPixel(cx+x,cy+y,mix(mix(base,bg,outline),cyan,alpha));
                }
            }
        }
        auto active=fresh?field.inUse(data[1]):"";
        if(!active.empty()){
            centered(193,172,"In use",dim,3);
            centered(193,190,active.c_str(),green,3,86);
        }
        centered(77,211,field.count>1?"Tap for next runway":"True north up",dim);
    }
    int reports(const char *station,int page,const std::string data[17],const Airfield &field={},int index=0,bool atAirport=false){
        auto obs=wrap(data[1]),taf=wrap(data[3]);
        int metarPages=(obs.size()+2)/3,tafPages=(taf.size()+4)/5;
        int pages=2+std::max({1,metarPages,tafPages});
        if(!data[12].empty())pages++;
        page=std::min(page,pages-1);
        box(0,0,width,height,bg);airportTitle(station);
        if(!page){
            centered(125,12,"METAR",green,3);
            bool fresh=data[0].rfind("OBS ",0)==0;
            centered(125,29,data[0].c_str()+(fresh?4:0),fresh?dim:amber,1,100);
            if(!data[12].empty())button(177,1,62,40,"Local",false,3);
            uint16_t cat=flightColor(data[4]);
            glass(7,46,226,32,12,panel,15);
            pill(10,49,56,26,10,mix(bg,cat,2));centered(38,62,data[4].c_str(),cat,2,53);
            centered(148,62,data[5].c_str(),ink,3,158);
            const char *labels[]={"Wind","Visibility","Temp","Dew point","Altimeter","Ceiling"};
            for(int i=0;i<6;i++){
                int x=8+119*(i%2),y=84+46*(i/2);
                icon(x,y,i,i==2?amber:i==0||i==3?cyan:green);
                text(x+24,y+6,labels[i],dim,1,x+110);
                text(x+1,y+23,data[6+i].c_str(),ink,2,x+109);
            }
        }else if(page==1){
            runwayPage(field,index,data);
        }else if(!data[12].empty()&&page==pages-1){
            text(104,16,"Open-Meteo",green,3);
            glass(6,46,228,38,12,panel);
            text(16,60,atAirport?station:"Map center",ink,3);
            text(220-widthOf(data[12].c_str()),61,data[12].c_str(),cyan);
            const char *labels[]={"Temperature","Humidity","Precipitation","Cloud cover"};
            for(int i=0;i<4;i++){
                int x=13+116*(i%2),y=100+57*(i/2);
                text(x,y,labels[i],dim,3);
                text(x,y+20,data[13+i].c_str(),ink,2,x+105);
            }
        }else{
            centered(124,19,"Reports",ink,3);
            char count[16];snprintf(count,sizeof count,"%d/%d",page-1,std::max({1,metarPages,tafPages}));
            if(metarPages>1||tafPages>1){
                glass(172,3,65,34,14,tint);
                centered(198,20,count,green,3,44);
                caret(225,20,green,false);
            }
            auto section=[&](int y,const char *label,const std::string &status,const Lines &lines,int rows,uint16_t accent){
                glass(6,y,228,21,7,panel,15);
                text(11,y+3,label,accent,2);
                bool valid=status.rfind("OBS",0)==0||status.rfind("ISSUED",0)==0;
                text(229-widthOf(status.c_str()),y+6,status.c_str(),valid?dim:amber);
                int start=std::min(page-2,std::max(0,(int(lines.size())-1)/rows))*rows;
                for(int i=0;i<rows&&i+start<int(lines.size());i++)text(10,y+24+15*i,lines[start+i].c_str(),ink,3);
            };
            section(41,"METAR",data[0],obs,3,green);
            section(115,"TAF",data[2],taf,5,cyan);
        }
        bool summary=!page||(!data[12].empty()&&page==pages-1);
        button(2,221,68,46,"WX",summary,2);
        button(70,221,68,46,"RWY",page==1,2);
        button(138,221,100,46,"MET/TAF",!summary&&page!=1,2);
        nav(1);return pages;
    }
};
}
