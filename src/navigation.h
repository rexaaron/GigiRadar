#pragma once
#include <cstdint>

// The only place that changes the active screen. Redrawing a screen cannot
// navigate. Unlisted events leave the entire state intact.
namespace navigation {
enum class Screen : uint8_t {
    Boot, Scan, List, Keys, Open, Joining, Failed, Online, Forget,
    Radar, Aircraft, Route, Weather, Settings, Providers, ProviderEdit, ProviderStatus, ProviderKey, Panel, Calibration, Updates, UpdateSettings, UpdateEntry,
    Airports, Location, Search, Results, Coords, Station, Slots, Confirm, Count
};
enum class Event : uint8_t {
    Scan, Scanned, Credentials, OpenNetwork, Connect, Connected, Timeout, Disconnect,
    Wifi, Forget, Back, Aircraft, Route, Radar, Weather, Settings, Display, Calibrate, Updates, Configure,
    Providers, EditProvider, ProviderStatus, ProviderKey, EditUpdate, SaveUpdate, Locations, SelectPreset, EditLocation, Find, Submit,
    Coordinates, Station, Apply, Preview, SavePreset, PickSlot, Replace, Count
};

struct Edge { Screen from; Event event; Screen to; };
namespace graph {
using S=Screen;
using E=Event;
// Dynamic return destinations are resolved separately in Machine::target().
constexpr Edge edges[]={
    {S::Boot,E::Scan,S::Scan}, {S::Boot,E::Connect,S::Joining},
    {S::Scan,E::Scanned,S::List}, {S::List,E::Scan,S::Scan},
    {S::List,E::Credentials,S::Keys}, {S::List,E::OpenNetwork,S::Open},
    {S::List,E::Connect,S::Joining},
    {S::Open,E::Back,S::List}, {S::Open,E::Connect,S::Joining},
    {S::Keys,E::Back,S::List}, {S::Keys,E::Connect,S::Joining},
    {S::Joining,E::Scan,S::Scan}, {S::Joining,E::Timeout,S::Failed},
    {S::Joining,E::Connected,S::Radar},
    {S::Failed,E::Scan,S::Scan}, {S::Failed,E::Credentials,S::Keys},
    {S::Failed,E::Connect,S::Joining},
    {S::Online,E::Back,S::Settings}, {S::Online,E::Scan,S::Scan},
    {S::Online,E::Forget,S::Forget}, {S::Forget,E::Back,S::Online},
    {S::Forget,E::Scan,S::Scan},

    {S::Aircraft,E::Route,S::Route}, {S::Route,E::Back,S::Aircraft},
    {S::Radar,E::Aircraft,S::Aircraft}, {S::Aircraft,E::Back,S::Radar},
    {S::Radar,E::Radar,S::Radar}, {S::Radar,E::Weather,S::Weather},
    {S::Radar,E::Settings,S::Settings}, {S::Radar,E::Locations,S::Airports},
    {S::Weather,E::Radar,S::Radar}, {S::Weather,E::Weather,S::Weather},
    {S::Weather,E::Settings,S::Settings}, {S::Weather,E::Locations,S::Airports},
    {S::Settings,E::Radar,S::Radar}, {S::Settings,E::Weather,S::Weather},
    {S::Settings,E::Settings,S::Settings}, {S::Settings,E::Locations,S::Airports},
    {S::Settings,E::Wifi,S::Online}, {S::Settings,E::Display,S::Panel},
    {S::Panel,E::Back,S::Settings}, {S::Panel,E::Calibrate,S::Calibration},
    {S::Calibration,E::Back,S::Panel},

    {S::Settings,E::Providers,S::Providers}, {S::Providers,E::Back,S::Settings},
    {S::Providers,E::EditProvider,S::ProviderEdit}, {S::ProviderEdit,E::Back,S::Providers},
    {S::ProviderEdit,E::ProviderStatus,S::ProviderStatus}, {S::ProviderStatus,E::Back,S::ProviderEdit},
    {S::ProviderStatus,E::ProviderKey,S::ProviderKey}, {S::ProviderKey,E::Back,S::ProviderStatus},
    {S::ProviderKey,E::Apply,S::ProviderStatus},
    {S::Settings,E::Updates,S::Updates}, {S::Updates,E::Back,S::Settings},
    {S::Updates,E::Configure,S::UpdateSettings},
    {S::UpdateSettings,E::Back,S::Updates}, {S::UpdateSettings,E::SaveUpdate,S::Updates},
    {S::UpdateSettings,E::EditUpdate,S::UpdateEntry},
    {S::UpdateEntry,E::Back,S::UpdateSettings}, {S::UpdateEntry,E::Apply,S::UpdateSettings},

    {S::Airports,E::EditLocation,S::Location}, {S::Location,E::Back,S::Airports},
    {S::Location,E::Find,S::Search}, {S::Search,E::Back,S::Location},
    {S::Search,E::Submit,S::Results}, {S::Results,E::Back,S::Search},
    {S::Results,E::Apply,S::Location}, {S::Results,E::Coordinates,S::Coords},
    {S::Location,E::Coordinates,S::Coords}, {S::Coords,E::Apply,S::Location},
    {S::Location,E::Station,S::Station}, {S::Station,E::Back,S::Location},
    {S::Station,E::Apply,S::Location}, {S::Location,E::Preview,S::Radar},
    {S::Location,E::SavePreset,S::Slots}, {S::Slots,E::Back,S::Location},
    {S::Slots,E::PickSlot,S::Confirm}, {S::Confirm,E::Back,S::Slots},
    {S::Confirm,E::Replace,S::Radar}
};
}

inline bool needsNetwork(Screen s){
    switch(s){
    case Screen::Online: case Screen::Forget: case Screen::Radar: case Screen::Aircraft: case Screen::Route: case Screen::Weather:
    case Screen::Providers: case Screen::ProviderEdit: case Screen::ProviderKey: case Screen::ProviderStatus:
    case Screen::Settings: case Screen::Panel: case Screen::Calibration:
    case Screen::Updates: case Screen::UpdateSettings: case Screen::UpdateEntry:
    case Screen::Airports: case Screen::Location: case Screen::Search: case Screen::Results:
    case Screen::Station: case Screen::Coords: case Screen::Slots: case Screen::Confirm:
        return true;
    case Screen::Boot: case Screen::Scan: case Screen::List: case Screen::Keys:
    case Screen::Open: case Screen::Joining: case Screen::Failed: case Screen::Count:
        return false;
    }
    return false;
}

class Machine {
    Screen current=Screen::Boot, tab=Screen::Radar;
    Screen locationsParent=Screen::Radar, coordsParent=Screen::Location;
    uint32_t generation=0;
public:
    Screen screen()const{return current;}
    uint32_t revision()const{return generation;}
    void invalidateTouches(){++generation;}
    Screen target(Event event)const{
        if(event==Event::Disconnect&&needsNetwork(current))return Screen::Joining;
        if(current==Screen::Airports){
            if(event==Event::Back)return locationsParent;
            if(event==Event::SelectPreset)return tab;
        }
        if(current==Screen::Coords&&event==Event::Back)return coordsParent;
        for(const auto &edge:graph::edges)
            if(edge.from==current&&edge.event==event)return edge.to;
        return Screen::Count;
    }
    bool dispatch(Event event){
        Screen next=target(event);
        if(next==Screen::Count)return false;
        if(event==Event::Locations)locationsParent=current;
        if(event==Event::Coordinates)coordsParent=current;
        if(next==Screen::Radar||next==Screen::Weather)tab=next;
        current=next;
        ++generation;
        return true;
    }
};
}
