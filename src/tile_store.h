#pragma once
// Bounded cache of previously displayed OSM PNGs. Never pre-seed surrounding
// areas. The device may have an existing data volume, so only initialize a
// completely erased partition. Unknown filesystems stay untouched.
namespace tileStore {
constexpr uint32_t ttl=7*24*60*60;
#ifdef __EMSCRIPTEN__
// The simulator transport already has a disk cache.
void mount(){}
void clear(){browserPurge();}
bool load(uint32_t){return false;}
void save(uint32_t){}
void flush(){}
#else
struct Record {uint32_t magic,key,stamp,bytes;};
constexpr unsigned slots=24;
constexpr uint32_t magic=0x47494734;
Record index[slots]{};
bool enabled=false;
String filename(unsigned i){return String("/gigi-osm-")+i+".bin";}
bool exists(const String &path){
    struct stat info{};
    return stat(("/littlefs"+path).c_str(),&info)==0;
}
bool blank(const esp_partition_t *part){
    for(size_t p=0;p<part->size;p+=4096){
        if(esp_partition_read(part,p,maps.bytes,4096)!=ESP_OK)return false;
        for(int i=0;i<4096;i++)if(maps.bytes[i]!=0xff)return false;
    }
    return true;
}
void mount(){
    auto part=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,"spiffs");
    if(!part||part->size<3*1024*1024)return;
    if(blank(part)&&esp_littlefs_format("spiffs")!=ESP_OK)return;
    if(!LittleFS.begin(false))return;
    enabled=true;
    for(unsigned i=0;i<slots;i++){
        auto path=filename(i);
        if(!exists(path))continue;
        auto f=LittleFS.open(path,"r");
        Record row{};
        if(f&&f.read(reinterpret_cast<uint8_t*>(&row),sizeof row)==sizeof row&&row.magic==magic
           &&row.bytes<=96*1024&&row.bytes+sizeof row==f.size())index[i]=row;
    }
}
bool load(uint32_t key){
    if(!enabled)return false;
    for(unsigned i=0;i<slots;i++){
        auto &r=index[i];
        if(!r.magic||key!=r.key||uint32_t(time(nullptr))-r.stamp>=ttl)continue;
        auto f=LittleFS.open(filename(i),"r");
        if(f&&f.seek(sizeof(Record))&&f.read(maps.bytes,r.bytes)==r.bytes){
            maps.size=r.bytes;return true;
        }
    }
    return false;
}
// Save flash writes for after the visible layers have been delivered.
struct Pending {uint32_t key;size_t bytes;uint8_t *png;};
Pending pending[4];
int count=0;
void clear(){
    if(!enabled)return;
    for(unsigned i=0;i<slots;i++)if(index[i].magic){
        LittleFS.remove(filename(i));
        index[i]={};
    }
}
void save(uint32_t key){
    if(!enabled||maps.size>96*1024||count>=4||time(nullptr)<1700000000)return;
    auto copy=static_cast<uint8_t*>(ps_malloc(maps.size));
    if(!copy)return;
    memcpy(copy,maps.bytes,maps.size);
    pending[count++]={key,maps.size,copy};
}
void commit(const Pending &item){
    auto key=item.key;
    unsigned slot=0;
    for(unsigned i=0;i<slots;i++){
        if(index[i].magic&&index[i].key==key){slot=i;break;}
        if(index[i].stamp<index[slot].stamp)slot=i;
    }
    auto path=filename(slot);
    if(exists(path)&&!index[slot].magic)return;
    auto f=LittleFS.open(path,"w");
    if(!f)return;
    Record r{magic,key,uint32_t(time(nullptr)),uint32_t(item.bytes)};
    index[slot]={};
    if(f.write(reinterpret_cast<const uint8_t*>(&r),sizeof r)==sizeof r&&
       f.write(item.png,item.bytes)==item.bytes)index[slot]=r;
}
void flush(){
    for(int i=0;i<count;i++){
        if(!uxQueueMessagesWaiting(mapRequests)&&updates::job==updates::Job::Idle)commit(pending[i]);
        free(pending[i].png);
    }
    count=0;
}
#endif
}
