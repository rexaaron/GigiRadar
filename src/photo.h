#pragma once
// The same JPEG decoder handles baseline and progressive thumbnails on both
// targets. Only the feed worker touches it. Keep scratch storage in PSRAM.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_MAX_DIMENSIONS 640
#define STBI_MALLOC(n) ps_malloc(n)
#define STBI_REALLOC(p,n) ps_realloc(p,n)
#define STBI_FREE(p) free(p)
#include "../lib/stb/stb_image.h"

namespace feeds {
bool thumbnailUrl(const String &url){
    const char prefix[]="https://hexdb.io/static/aircraft-images/";
    const char secondary[]="https://t.plnspttrs.net/";
    if(url.startsWith(secondary)){
        const char *path=url.c_str()+sizeof(secondary)-1;
        if(strspn(path,"0123456789")!=5||path[5]!='/')return false;
        auto file=path+6;
        auto digits=strspn(file,"0123456789");
        if(!digits||digits>12||file[digits]!='_')return false;
        auto suffix=file+digits+1;
        return strspn(suffix,"0123456789abcdef")==10&&!strcmp(suffix+10,"_t.jpg");
    }
    for(const char *base:{"https://airport-data.com/images/aircraft/thumbnails/",
                         "https://www.airport-data.com/images/aircraft/thumbnails/"}){
        if(!url.startsWith(base))continue;
        auto file=url.c_str()+strlen(base);
        return strlen(file)==21&&strspn(file,"0123456789")==3&&file[3]=='/'&&
            strspn(file+4,"0123456789")==3&&file[7]=='/'&&strspn(file+8,"0123456789")==9&&!strcmp(file+17,".jpg");
    }
    if(!url.startsWith(prefix)||!url.endsWith("-thumb.jpg"))return false;
    String key=url.substring(sizeof(prefix)-1,url.length()-10);
    return key.length()>0&&key.length()<=48&&strspn(key.c_str(),
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")==key.length();
}
void fetchPhoto(const char *hex,Result &out,Id source){
    bool db=source==Db;
    JsonDocument doc(&alloc);
    String request=String(db?"https://api.adsbdb.com/v0/aircraft/":"https://hexdb.io/api/v2/aircraft/")+hex;
    if(!data.json(request,doc,source,interval(Aircraft)))return;
    JsonObject row=db?doc["response"]["aircraft"].as<JsonObject>():doc.as<JsonObject>();
    if(strcasecmp(row[db?"mode_s":"hex"]|"",hex))return;
    if(!*out.registration)fold(row["registration"]|"").toCharArray(out.registration,sizeof out.registration);
    if(!*out.model)fold(row["type"]|"").toCharArray(out.model,sizeof out.model);
    String url=db?(row["url_photo_thumbnail"]|""):(row["images"]["thumbnail"]|"");
    if(!thumbnailUrl(url))return;
    fold(db?"Airport-Data.com":(row["images"]["photographer"]|"")).toCharArray(out.credit,sizeof out.credit);
    bool secondary=url.startsWith("https://t.plnspttrs.net/");
    if(secondary&&(!*out.credit||strlen(out.credit)>30))return;
    if(uxQueueMessagesWaiting(requests)||!data.get(url,source,1,interval(Aircraft))||data.size>256*1024)return;
    int w,h,n;
    if(!stbi_info_from_memory(data.bytes,data.size,&w,&h,&n)||w<32||h<24||w>640||h>480||w*h>256000)return;
    if(secondary&&(w>200||h>200))return;
    auto image=stbi_load_from_memory(data.bytes,data.size,&w,&h,&n,3);
    if(!image)return;
    // Keep the entire photograph within the card, preserving its aspect ratio.
    int width=std::min({w,photoWidth,w*photoHeight/h}),height=std::min({h,photoHeight,h*photoWidth/w});
    out.photoW=width;out.photoH=height;
    for(int y=0;y<height;y++)for(int x=0;x<width;x++){
        int i=x*w/width,j=y*h/height;
        auto a=image+(j*w+i)*3;
        auto b=image+((h*2>height*3&&j+1<h?j+1:j)*w+i)*3;
        int right=w*2>width*3&&i+1<w?3:0;
        auto channel=[&](int k){return (a[k]+b[k]+a[k+right]+b[k+right]+2)/4;};
        out.map[y*width+x]=radar::rgb(channel(0),channel(1),channel(2));
    }
    stbi_image_free(image);
    out.photoReady=true;out.photoSource=names[source];
}
void loadPhoto(const char *hex,Result &out){
    out.photoReady=false;
    out.credit[0]=out.model[0]=out.registration[0]=0;
    if(strlen(hex)!=6||strspn(hex,"0123456789ABCDEF")!=6)return;
    for(auto id:chain(Aircraft).ids){
        if(!id||uxQueueMessagesWaiting(requests))break;
        fetchPhoto(hex,out,id);
        if(out.photoReady)break;
    }
}
}
