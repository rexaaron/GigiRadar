#pragma once
#include "inter.h"
#include "airport_font.h"
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>
#include <initializer_list>
#include <cstdio>
#include <cstdint>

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
static bool isLight=false;
constexpr uint16_t rgb(int r,int g,int b){return ((r&248)<<8)|((g&252)<<3)|(b>>3);}
static uint16_t bg=rgb(5,14,22), panel=rgb(16,33,44), line=rgb(32,55,66),
    ink=rgb(238,248,255),dim=rgb(154,180,195),green=rgb(64,255,158),
    tint=rgb(9,53,45),amber=rgb(255,195,74),cyan=rgb(78,212,255);
static uint16_t colors[]={amber,cyan,0xf4ff,0xdedc};
inline void theme(bool light){
    isLight=light;
    bg=light?rgb(239,245,248):rgb(5,14,22);
    panel=light?rgb(217,230,236):rgb(16,33,44);
    line=light?rgb(185,204,212):rgb(32,55,66);
    ink=light?rgb(10,31,45):rgb(238,248,255);
    dim=light?rgb(61,84,100):rgb(154,180,195);
    green=light?rgb(0,100,66):rgb(64,255,158);
    tint=light?rgb(186,239,214):rgb(9,53,45);
    amber=light?rgb(163,68,0):rgb(255,195,74);
    cyan=light?rgb(0,85,155):rgb(78,212,255);
    colors[0]=amber;colors[1]=cyan;colors[2]=light?0x9092:0xf4ff;colors[3]=light?0x31a7:0xdedc;
}
constexpr const char *names[]={"Airliner","General","Heli","Other"};

// Recolor the basemap before compositing radar so precipitation keeps its color.
inline uint16_t chart(int r,int g,int b,bool light=false){
    if(light)return rgb((r*3+239)/4,(g*3+245)/4,(b*3+248)/4);
    int shade=(255-((r+2*g+b)>>2))*59/255;
    if(b>r+22 && g>r+14 && b>=g)return rgb(6,23,37);
    if(g>r+10 && g>b+7){
        int leaf=std::min(12,(g-r)/3);
        return rgb(17+shade/2,53+shade/2+leaf,52+shade/2+leaf/2);
    }
    return rgb(22+shade,44+shade,56+shade);
}

template<class Surface>
struct Radar {
    Surface &s;
    void box(int x,int y,int w,int h,uint16_t color) {
        for(int j=std::max(0,y);j<std::min(height,y+h);j++) for(int i=std::max(0,x);i<std::min(width,x+w);i++) s.drawPixel(i,j,color);
    }
    static uint16_t mix(uint16_t a,uint16_t b,int opacity){
        int inv=15-opacity;
        auto chan=[&](int shift,int mask){
            return (((a>>shift&mask)*inv+(b>>shift&mask)*opacity+7)/15)<<shift;
        };
        return chan(11,31)|chan(5,63)|chan(0,31);
    }
    void pill(int x,int y,int w,int h,int radius,uint16_t color){
        for(int j=0;j<h;j++){
            int d=radius-1-std::min(j,h-1-j);
            int pad=d<=0?0:radius-int(sqrtf(radius*radius-d*d)+.5f);
            box(x+pad,y+j,w-2*pad,1,color);
        }
    }
    void circle(int x,int y,int r,uint16_t color,bool fill=false){
        for(int j=-r;j<=r;j++)for(int i=-r;i<=r;i++){
            int d=i*i+j*j;
            if(d<=r*r && (fill||d>(r-2)*(r-2)))box(x+i,y+j,1,1,color);
        }
    }
    static const inter::Glyph *fontFor(int scale){
        return scale==4?inter::title:scale==3?inter::medium:scale==2?inter::large:inter::small;
    }
    static int widthOf(const char *str,int scale=1){
        const auto *font=fontFor(scale);
        int w=0;
        for(;*str;str++)if((unsigned char)*str>=32 && (unsigned char)*str<=127)w+=font[*str-32].advance;
        return w;
    }
    static int fontHeight(int scale){return scale==4?16:scale==3?10:scale==2?13:9;}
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
        const auto *bits=scale==4?inter::titleBits:scale==3?inter::mediumBits:scale==2?inter::largeBits:inter::smallBits;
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
        for(int y=-9;y<=9;y++) for(int x=-9;x<=9;x++){
            int hits=0;
            for(int j=-1;j<=1;j++) for(int i=-1;i<=1;i++){
                float u=x+i/3.f,v=y+j/3.f;
                hits+=silhouette(p.kind,u*cs+v*sn,v*cs-u*sn);
            }
            mask[y+11][x+11]=(15*hits+4)/9;
        }
        for(int y=-13;y<=13;y++) for(int x=-13;x<=13;x++){
            int px=p.x+x,py=p.y+y;
            if(py<top || py>=mapEnd || px<0 || px>=width) continue;
            int r=x*x+y*y;
            bool badge=selected && r<=165;
            int fill=0,edge=0;
            if(abs(x)<=10 && abs(y)<=10){
                const auto &m=mask[y+11];
                fill=m[x+11];
                edge=std::max({int(m[x+10]),int(m[x+12]),int(mask[y+10][x+11]),int(mask[y+12][x+11])});
            }
            if(!badge && !fill && !edge) continue;
            uint16_t base=badge?(r>=115 && r<=145?green:bg):s.readPixel(px,py);
            s.drawPixel(px,py,mix(mix(base,bg,edge),selected?green:colors[p.kind],fill));
        }
    }
    // Small single-colour weather pictograms in a 20px square.
    void icon(int x,int y,int type,uint16_t c){
        auto stroke=[&](int a,int b,int u,int v){
            int n=std::max(abs(u-a),abs(v-b));
            for(int i=0;i<=n;i++)box(x+a+(u-a)*i/n,y+b+(v-b)*i/n,2,2,c);
        };
        auto ring=[&](int cx,int cy,int r,uint16_t col){
            for(int j=-r;j<=r;j++)for(int i=-r;i<=r;i++){
                int d=i*i+j*j;
                if(d<=r*r && d>=(r-2)*(r-2))s.drawPixel(x+cx+i,y+cy+j,col);
            }
        };
        switch(type){
        case 0:
            stroke(0,6,9,6);stroke(9,6,11,4);stroke(11,4,9,2);stroke(9,2,7,2);
            stroke(2,10,16,10);stroke(16,10,18,8);stroke(18,8,16,6);
            stroke(0,14,10,14);stroke(10,14,12,16);stroke(12,16,10,18);break;
        case 1:
            for(int i=0;i<19;i++){
                int h=roundf(6*sinf(i*.174533f));
                box(x+i,y+9-h,2,2,c);box(x+i,y+9+h,2,2,c);
            }
            ring(10,10,3,c);break;
        case 2:
            ring(9,14,4,c);stroke(6,11,6,2);stroke(11,11,11,2);stroke(7,1,10,1);
            stroke(14,4,17,4);stroke(14,8,16,8);break;
        case 3:
            stroke(9,1,3,11);stroke(9,1,15,11);stroke(3,11,4,15);stroke(4,15,8,18);
            stroke(8,18,11,18);stroke(11,18,15,15);stroke(15,15,15,11);stroke(7,12,8,14);break;
        case 4:
            ring(10,10,9,c);stroke(9,10,14,5);stroke(4,10,5,10);stroke(9,4,9,5);
            stroke(14,10,15,10);stroke(7,14,12,14);break;
        case 5:
            ring(5,11,4,c);ring(10,8,6,c);ring(15,11,4,c);
            box(x+5,y+9,11,5,bg);box(x+7,y+6,6,5,bg);stroke(5,14,15,14);break;
        }
    }
    using Lines=std::vector<std::string>;
    static Lines wrap(const std::string &message){
        Lines lines;
        std::string line,word;
        auto push=[&](){if(!line.empty()) lines.push_back(line); line.clear();};
        for(char c:message+" "){
            if(c!=' '){word+=c;continue;}
            if(word.empty())continue;
            if(widthOf((line+" "+word).c_str())>218 || word.rfind("FM",0)==0 ||
               word=="TEMPO" || word=="BECMG" || word.rfind("PROB",0)==0) push();
            if(!line.empty())line+=' ';
            for(char letter:word){
                if(widthOf((line+letter).c_str())>218)push();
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
            // Vary the tint per channel to retain a smooth gradient in RGB565.
            int gloss=16*(h-j)*(h-j)/(h*h);
            if(isLight)gloss/=2;
            uint16_t face=rgb(std::min(255,int((base>>11)*8)+gloss),
                std::min(255,int((base>>5&63)*4)+gloss),std::min(255,int((base&31)*8)+gloss+gloss/4));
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
                auto c=mix(under,face,opacity);
                int highlight=(isLight?4:2)+3*(h-j)/h;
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
            if(n<0){centered(cx,cy,code,cyan,large?4:2,large?58:100);return;}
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
                    s.drawPixel(px,py,mix(s.readPixel(px,py),cyan,a));
            }
            x+=g.advance*room/scale;
        }
    }
    void button(int x,int y,int w,int h,const char *label,bool active=false,int size=3){
        glass(x+3,y+3,w-6,h-6,std::min(16,(h-6)/2),active?green:panel);
        centered(x+w/2,y+h/2,label,active?bg:ink,size,w-13);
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
            if(i==tab){
                glass(x-37,navY+2,74,44,17,tint);
                pill(x-14,navY,28,2,1,green);
            }
            if(i==0)scope(x,y,color);
            else if(i==1){
                icon(x-10,y-11,5,color);
                for(int k=-5;k<=5;k+=5)box(x+k,y+7,2,3,color);
            }else for(int k=-1;k<=1;k++){
                box(x-10,y+6*k,20,2,color);
                pill(x+(k? -7:2),y+6*k-2,6,6,2,color);
            }
            centered(x,navY+35,titles[i],color);
        }
    }
    void airportTitle(const char *code){
        airportCode(34,20,code);
        caret(68,20,cyan,true);
    }
    static uint16_t flightColor(const std::string &cat){
        if(cat=="VFR")return green;
        if(cat=="MVFR")return isLight?rgb(17,83,183):rgb(82,176,255);
        if(cat=="IFR")return isLight?rgb(183,23,43):rgb(255,97,103);
        if(cat=="LIFR")return isLight?rgb(147,19,143):rgb(255,125,236);
        return dim;
    }
    void header(const char *airport,const char *wx,int zoom){
        glass(3,3,73,34,15,panel,12);
        airportTitle(airport);
        for(int i=0;i<2;i++){
            int cx=97+42*i;
            glass(cx-18,3,36,34,16,panel,12);
            uint16_t c=(i?zoom>=14:zoom<=7)?dim:green;
            box(cx-7,19,15,3,c);
            if(i)box(cx-1,13,3,15,c);
        }
        bool enabled=*wx;
        auto color=flightColor(wx);
        glass(162,3,75,34,16,enabled?mix(panel,color,3):panel,13);
        centered(199,20,enabled?wx:"WX",color,2,70);
    }
    // Diffuse the nearest map edge behind the floating controls.
    void backdrop(){
        for(int x=0;x<240;x+=4){
            uint16_t north=bg,south=bg;
            for(int i=0;i<6;i++){
                int u=std::max(0,std::min(239,x+3*i-7));
                north=mix(north,s.readPixel(u,top+2*i),5);
                south=mix(south,s.readPixel(u,mapEnd-1-2*i),5);
            }
            box(x,0,4,top,mix(bg,north,10));
            box(x,mapEnd,4,navY-mapEnd,mix(bg,south,10));
        }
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
    void draw(const char *airport,const Plane *planes,int count,int selected,bool live,
              const char *weather,bool mapped,int zoom=8,bool mapping=false,bool searching=false,bool limited=false,const char *credit="") {
        backdrop();grid();
        header(airport,weather,zoom);
        if(*credit){
            int w=std::min(width,widthOf(credit)+10);
            glass(width-w,mapEnd-14,w,14,4,bg,12);
            text(width-w+5,mapEnd-12,credit,dim);
        }
        char status[28];
        if(limited)snprintf(status,sizeof status,"ADS-B PAUSED");
        else if(count&&!live)snprintf(status,sizeof status,"%d AC  /  CACHED",count);
        else snprintf(status,sizeof status,"%d AC  /  Z%d",count,zoom);
        const int sw=widthOf(status)+22;
        int sx=5,sy=top+5,best=10000;
        for(int y:{top+5,mapEnd-(*credit?39:25)})for(int x:{5,width-sw-5}){
            int score=0;
            for(int i=0;i<count;i++)if(planes[i].x>=x-13&&planes[i].x<x+sw+13&&planes[i].y>=y-13&&planes[i].y<y+33)
                score+=i==selected?300:1;
            if(score<best){best=score;sx=x;sy=y;}
        }
        auto badge=[&](){
            if(!mapped&&!mapping){pill(5,48,120,21,6,bg);text(12,54,"Map unavailable",amber);return;}
            glass(sx,sy,sw,20,10,bg,12);
            circle(sx+9,sy+10,3,live?green:amber,true);
            text(sx+16,sy+5,status,live?ink:amber);
        };
        glass(3,mapEnd+1,234,navY-mapEnd-2,15,panel,13);
        nav(0);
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
            for(int i=0;i<count;i++)if(i!=selected&&planes[i].x>=left-9&&planes[i].x<left+w+9&&
                planes[i].y>=y-9&&planes[i].y<y+27)occupied=true;
            if(!occupied){pill(left,y,w,18,5,green);text(left+5,y+5,p.id,bg);break;}
        }
        text(11,231,p.id,green,2,106);
        text(11,252,p.type,ink,1,56);
        text(55,252,names[p.kind],colors[p.kind],1,108);
        box(109,233,1,30,line);
        text(117,232,"ALT FT",dim);text(177,232,"SPD KT",dim);
        char buf[16];
        snprintf(buf,sizeof buf,"%d",p.altitude);text(117,250,p.altitude==-1?"--":buf,ink,2,175);
        snprintf(buf,sizeof buf,"%d",p.speed);text(177,250,p.speed<0?"--":buf,ink,2,220);
        caret(225,247,green,false);
    }
    int reports(const char *station,int page,const std::string data[17]){
        auto obs=wrap(data[1]),taf=wrap(data[3]);
        int pages=1+std::max({1,int((obs.size()+2)/3),int((taf.size()+4)/5)});
        if(!data[12].empty())pages++;
        page=std::min(page,pages-1);
        box(0,0,width,height,bg);airportTitle(station);
        if(!page){
            text(92,11,"METAR",green,3);
            text(92,27,data[0].c_str(),data[0].rfind("OBS",0)==0?dim:amber);
            uint16_t cat=flightColor(data[4]);
            pill(7,46,226,32,8,panel);
            text(14,56,data[4].c_str(),cat,2,69);
            centered(148,62,data[5].c_str(),ink,3,158);
            const char *labels[]={"Wind","Visibility","Temperature","Dew point","Altimeter","Ceiling"};
            box(119,87,1,128,line);
            for(int i=0;i<6;i++){
                int x=8+119*(i%2),y=84+46*(i/2);
                if(i>1)box(x,y-2,105,1,line);
                icon(x,y,i,i==2?amber:i==3?cyan:green);
                text(x+24,y+6,labels[i],dim,1,x+110);
                text(x+1,y+23,data[6+i].c_str(),ink,2,x+109);
            }
        }else if(!data[12].empty()&&page==pages-1){
            text(104,16,"Open-Meteo",green,3);
            glass(6,46,228,38,12,panel);
            text(16,60,"Map center",ink,3);
            text(220-widthOf(data[12].c_str()),61,data[12].c_str(),cyan);
            const char *labels[]={"Temperature","Humidity","Precipitation","Cloud cover"};
            for(int i=0;i<4;i++){
                int x=13+116*(i%2),y=100+57*(i/2);
                text(x,y,labels[i],dim,3);
                text(x,y+20,data[13+i].c_str(),ink,2,x+105);
            }
        }else{
            text(100,16,"METAR / TAF",green,3);
            auto section=[&](int y,const char *label,const std::string &status,const Lines &lines,int rows){
                pill(6,y,228,21,5,panel);
                text(11,y+6,label,green);
                bool valid=status.rfind("OBS",0)==0||status.rfind("ISSUED",0)==0;
                text(229-widthOf(status.c_str()),y+6,status.c_str(),valid?dim:amber);
                int start=std::min(page-1,std::max(0,(int(lines.size())-1)/rows))*rows;
                for(int i=0;i<rows&&i+start<int(lines.size());i++)text(10,y+26+15*i,lines[start+i].c_str(),ink);
            };
            section(43,"METAR",data[0],obs,3);
            section(116,"TAF",data[2],taf,5);
        }
        button(4,221,232,44,!page?"View METAR & TAF":!data[12].empty()&&page+2==pages?"Local weather":page+1<pages?"Next report page":"Back to overview",false,3);
        char count[16];snprintf(count,sizeof count,"%d/%d",page+1,pages);
        text(195,238,count,green,1,232);
        nav(1);return pages;
    }
};
}
