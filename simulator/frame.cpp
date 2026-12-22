#include "../src/radar.h"

struct Display {
    uint16_t pixels[320][240]{};
    uint16_t readPixel(int x,int y) const { return pixels[y][x]; }
    void drawPixel(int x,int y,uint16_t color) {
        if(x>=0 && x<240 && y>=0 && y<320) pixels[y][x]=color;
    }
};

int main(){
    Display display;
    radar::Plane planes[256]{};
    radar::Radar<Display> ui{display};
    char airport[10],weather[16];
    if(scanf("%9s",airport)!=1) return 1;
    radar::theme(false,std::string(airport)=="WXREPORT");
    if(std::string(airport)=="WXREPORT"){
        char station[5],line[4098];
        int page;
        if(scanf("%4s%d",station,&page)!=2 || page<0 || getchar()!='\n') return 5;
        std::string data[17];
        for(int i=0;i<12;i++){
            auto &row=data[i];
            if(!fgets(line,sizeof(line),stdin))return 6;
            row=line;
            if(!row.empty() && row.back()=='\n')row.pop_back();
        }
        uint32_t pages=ui.reports(station,page,data);
        fwrite(&pages,4,1,stdout);
        fwrite(display.pixels,1,sizeof(display.pixels),stdout);
        return 0;
    }
    int n,selected,live,mapped,zoom;
    if(scanf("%d%d%d%15s%d%d",&n,&selected,&live,weather,&mapped,&zoom)!=6 ||
       n<0 || n>256 || selected<0 || selected>=(n?n:1)) return 1;
    for(int i=0;i<n;i++){
        auto &p=planes[i];
        if(scanf("%11s%9s%d%d%d%d%d%d",p.id,p.type,&p.altitude,&p.speed,&p.heading,
                 &p.x,&p.y,&p.kind)!=8 || p.kind<0 || p.kind>3) return 2;
    }
    if(getchar()!='\n')return 3;
    unsigned char row[240*3];
    for(int y=radar::top;y<radar::mapEnd;y++){
        if(fread(row,1,sizeof(row),stdin)!=sizeof(row)) return 4;
        for(int x=0;x<240;x++){
            auto c=row+3*x;
            display.drawPixel(x,y,((c[0]&248)<<8)|((c[1]&252)<<3)|(c[2]>>3));
        }
    }
    ui.draw(airport,planes,n,selected,live,weather,mapped);

    fwrite(display.pixels,1,sizeof(display.pixels),stdout);
}
