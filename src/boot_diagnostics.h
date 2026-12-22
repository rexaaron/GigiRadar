#pragma once
#include <esp_core_dump.h>
#include "version.h"

// Older rollback targets cannot run this decoder. Leave bounded checkpoints
// in a separate NVS namespace before risky work. Never persist request data.
namespace bootdiag {
enum Step : uint32_t {Boot=1,Panel,Wifi,Service,Workers,Traffic,Tiles,Weather,Rejected,Verified};
struct Checkpoint {
    uint32_t build,step,elapsed,freeHeap,stack;
};
struct Crash {
    uint32_t reset,cause,pc,frames[12];
    char task[16],elf[17];
};
Preferences store;
std::mutex lock;
bool opened=false,recording=false;
void mark(Step step){
    std::lock_guard<std::mutex> hold(lock);
    if(!recording)return;
    Checkpoint c{GIGI_BUILD,uint32_t(step),uint32_t(millis()),ESP.getFreeHeap(),
                 uint32_t(uxTaskGetStackHighWaterMark(nullptr))};
    const char *slot=GIGI_BUILD%2?"odd":"even";
    if(store.putBytes(slot,&c,sizeof c)!=sizeof c)Serial.println("Trial checkpoint unavailable");
    if(step==Verified||step==Rejected)recording=false;
}
void begin(bool trial){
    opened=store.begin("gigi-diag",false);
    if(!opened)return;
    recording=trial;
    mark(Boot);
    // Keep an immutable summary of the last panic seen on rollback, separate
    // from ordinary runtime panics. The raw dump can contain credentials.
    const auto reason=esp_reset_reason();
    if(reason!=ESP_RST_PANIC&&reason!=ESP_RST_TASK_WDT&&reason!=ESP_RST_INT_WDT&&reason!=ESP_RST_WDT)return;
    esp_core_dump_summary_t s{};
    if(esp_core_dump_image_check()!=ESP_OK||esp_core_dump_get_summary(&s)!=ESP_OK)return;
    Crash c{};
    c.reset=uint32_t(reason);c.cause=s.ex_info.exc_cause;c.pc=s.exc_pc;
    for(unsigned i=0;i<12&&i<s.exc_bt_info.depth;i++)c.frames[i]=s.exc_bt_info.bt[i];
    for(auto name:{"loopTask","tiles","feeds","reports","updates","IDLE0","IDLE1","wifi","httpd"})
        if(!strncmp(name,s.exc_task,sizeof s.exc_task))strlcpy(c.task,name,sizeof c.task);
    for(int i=0;i<16&&isxdigit(s.app_elf_sha256[i]);i++)c.elf[i]=s.app_elf_sha256[i];
    store.putBytes("panic",&c,sizeof c);
}
void preserveRollback(uint32_t build){
    if(!opened)return;
    Checkpoint c{};
    if(store.getBytes(build%2?"odd":"even",&c,sizeof c)==sizeof c&&c.build==build)
        store.putBytes("failedStep",&c,sizeof c);
    Crash crash{};
    esp_app_desc_t desc{};
    const auto part=esp_ota_get_last_invalid_partition();
    if(!part||esp_ota_get_partition_description(part,&desc)!=ESP_OK||
       store.getBytes("panic",&crash,sizeof crash)!=sizeof crash)return;
    char expected[17]{};
    for(int i=0;i<8;i++)snprintf(expected+2*i,3,"%02x",desc.app_elf_sha256[i]);
    if(!strncasecmp(expected,crash.elf,16))store.putBytes("failedPanic",&crash,sizeof crash);
}
void print(){
    if(!opened)return;
    std::lock_guard<std::mutex> hold(lock);
    for(auto slot:{"odd","even","failedStep"}){
        Checkpoint c{};
        if(store.getBytes(slot,&c,sizeof c)==sizeof c)
            Serial.printf("Trial %s build %u stage %u at %u ms heap %u stack %u\n",
                          slot,c.build,c.step,c.elapsed,c.freeHeap,c.stack);
    }
    for(auto slot:{"panic","failedPanic"}){
        Crash c{};
        if(store.getBytes(slot,&c,sizeof c)!=sizeof c)continue;
        Serial.printf("%s ELF %.16s task %.15s reset %u exception %u PC %08x",slot,c.elf,c.task,c.reset,c.cause,c.pc);
        for(auto pc:c.frames)if(pc)Serial.printf(" %08x",pc);
        Serial.println();
    }
}
}
