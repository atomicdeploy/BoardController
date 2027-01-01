#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace LampCatalog {
constexpr unsigned count = 4;
constexpr uint32_t magic = 0x4c414d50U;
struct Entry {
    char name[33];
    uint8_t pin;
    uint8_t enabled;
    uint8_t activeLow;
};
struct Record {
    uint32_t signature;
    uint32_t revision;
    Entry lamps[count];
    uint32_t checksum;
    // Keep the entire original record readable by older firmware. Only
    // use the finish when its second checksum covers this exact catalog.
    uint8_t body[count];
    uint32_t finishChecksum;
};
static_assert(offsetof(Record,body)==156 && sizeof(Record)==164, "Stable catalog prefix");
constexpr const char* finishes[]={"standard","green","red","blue","orange","yellow","magenta","cyan","white"};
constexpr size_t finishCount=sizeof(finishes)/sizeof(*finishes);
inline bool setBody(Record& r,unsigned index,const char* color) {
    if (index>=count || !color) return false;
    for (unsigned i=0;i<finishCount;++i) {
        if (strcmp(color,finishes[i])) continue;
        r.body[index]=i;
        return true;
    }
    return false;
}
inline Record defaults() {
    Record r{};
    r.signature=magic;
    const char* labels[]={"Main","Lamp 2","Lamp 3","Lamp 4"};
    for (unsigned i=0;i<count;++i) {
        strcpy(r.lamps[i].name, labels[i]);
        r.lamps[i].pin=i ? i+11 : 5;
        r.lamps[i].enabled=(i==0);
    }
    return r;
}
inline bool validName(const char* name) {
    if (!name) return false;
    size_t i=0;
    while (i<33 && name[i]) {
        const auto c=uint8_t(name[i++]);
        if (c<32 || c==127) return false;
        if (c<128) continue;
        if (c<0xc2 || c>0xf4) return false;
        unsigned rest=c<0xe0 ? 1 : c<0xf0 ? 2 : 3;
        if (i+rest>32) return false;
        const auto first=uint8_t(name[i]);
        if ((c==0xe0 && first<0xa0) || (c==0xed && first>=0xa0) ||
            (c==0xf0 && first<0x90) || (c==0xf4 && first>=0x90)) return false;
        while (rest--) if ((uint8_t(name[i++])&0xc0)!=0x80) return false;
    }
    return i>0 && i<33 && name[0]!=' ' && name[i-1]!=' ';
}
inline bool valid(const Record& r) {
    if (r.signature!=magic) return false;
    uint32_t assigned=0;
    for (unsigned i=0;i<count;++i) {
        const auto& e=r.lamps[i];
        if (r.body[i]>=finishCount || !validName(e.name) || e.enabled>1 || e.activeLow>1) return false;
        // The primary channel always owns GPIO5. Never touch the flash bus,
        // boot straps, button, UART, or uncommissioned expansion outputs.
        if (i==0 && (e.pin!=5 || !e.enabled || e.activeLow)) return false;
        if (i && (e.pin<12 || e.pin>14)) return false;
        if (!e.enabled) continue;
        if (assigned & (1UL<<e.pin)) return false;
        assigned|=1UL<<e.pin;
    }
    return true;
}
inline bool action(bool current,const char* command,bool& next) {
    if (!command) return false;
    if (!strcmp(command,"get")) next=current;
    else if (!strcmp(command,"on")) next=true;
    else if (!strcmp(command,"off")) next=false;
    else if (!strcmp(command,"toggle")) next=!current;
    else return false;
    return true;
}
inline bool mayEdit(const Record& previous,const Record& next,const bool* states) {
    if (!valid(next) || previous.revision==UINT32_MAX) return false;
    for (unsigned i=0;i<count;++i) {
        const Entry& a=previous.lamps[i];
        const Entry& b=next.lamps[i];
        if (states[i] && (a.pin!=b.pin || a.activeLow!=b.activeLow || !b.enabled)) return false;
    }
    return true;
}
}
