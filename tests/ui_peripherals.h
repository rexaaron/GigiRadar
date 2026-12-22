#pragma once
// The production touch loop and screens run against in-memory queues.
// No network workers, real flash writes or update jobs run in these tests.
#include "../src/feed_types.h"
#include "../src/ota_config.h"
#include "../src/version.h"
#include <cassert>
#include <set>
#include <tuple>
using Transition=std::tuple<navigation::Screen,navigation::Event,navigation::Screen>;
std::set<Transition> visited;
void observe(navigation::Screen before,navigation::Event event,navigation::Screen after){
    assert(after!=navigation::Screen::Count);
    visited.emplace(before,event,after);
}
namespace feeds {
Queue requestsBuffer(sizeof(View)),mapBuffer(sizeof(View)),reportBuffer(sizeof(View)),readyBuffer(sizeof(Result*));
QueueHandle_t requests=&requestsBuffer,mapRequests=&mapBuffer,reportRequests=&reportBuffer,ready=&readyBuffer;
bool begin(){return true;}
void release(Result *&result){delete result;result=nullptr;}
}
namespace updates {
enum class Job {Idle,Check,Install};
Job job=Job::Idle;
struct Slot {const char *label;} slot{"app0"},*running=&slot;
struct Snapshot {
    Config cfg{};
    unsigned pin=0,pairedAt=0,progress=0;
    bool trial=false;
    uint32_t candidate=0;
    const char *status="Ready";
} state;
Snapshot snapshot(){return state;}
unsigned pairs=0,saves=0,requests=0;
constexpr unsigned pairingMs=600000;
void pair(){++pairs;}
bool save(const Config &cfg){
    if(storageFailure)return false;
    ++saves;state.cfg=cfg;return true;
}
void request(Job task){++requests;job=task;}
}
