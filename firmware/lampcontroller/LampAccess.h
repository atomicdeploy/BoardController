#pragma once
#include "LampAccounts.h"
#include <libraries/BoardCore/src/HttpCredentials.h>

namespace LampAccess {
using namespace LampAccounts;
using Request=AsyncWebServerRequest;
static Directory directory;
static int activeBank=-1;
static bool disconnectPeers=false;
static bool networkTrial=false;
constexpr uint32_t signature=0x524c4143;
inline uint32_t address(unsigned slot) { return FS_PHYS_ADDR+(slot+2)*4096; }
inline bool mounted() {
    return FS_PHYS_ADDR==0xf7000 && FS_PHYS_SIZE==0x4000 && uint32_t(EEPROM_start)==0x402fb000;
}
inline uint32_t crc(const Config& c) {
    return calculateCRC32(reinterpret_cast<const uint8_t*>(&c),offsetof(Config,checksum));
}
inline bool load(unsigned slot,Config& c) {
    return mounted() && ESP.flashRead(address(slot),reinterpret_cast<uint32_t*>(&c),sizeof(c))
        && c.magic==signature && c.revision && c.checksum==crc(c) && valid(c);
}
// A versioned tail keeps the existing 508-byte account layout readable.
struct IPv4 {
    uint32_t address=0,gateway=0,mask=0,dns=0,revision=0,check=0;
};
static IPv4 ipv4;
inline uint32_t ipv4CRC(const IPv4& ip){
    return calculateCRC32(reinterpret_cast<const uint8_t*>(&ip),offsetof(IPv4,check));
}
inline bool readIPv4(unsigned slot,IPv4& ip,uint32_t revision){
    return ESP.flashRead(address(slot)+sizeof(Config),reinterpret_cast<uint32_t*>(&ip),sizeof(ip)) &&
        ip.revision==revision && ip.check==ipv4CRC(ip);
}
inline bool save(Config& c) {
    if (networkTrial || !mounted() || Update.isRunning() || AsyncOTA.rebootRequired() || !valid(c)) return false;
    const unsigned slot=activeBank==0 ? 1:0;
    c.magic=signature;
    c.revision=directory.cfg.revision+1;
    c.checksum=crc(c);
    Config check;
    IPv4 network=ipv4,verified;
    network.revision=c.revision;
    network.check=ipv4CRC(network);
    if (!c.revision || !ESP.flashEraseSector(address(slot)/4096) ||
        !ESP.flashWrite(address(slot)+sizeof(Config),reinterpret_cast<uint32_t*>(&network),sizeof(network)) ||
        !readIPv4(slot,verified,c.revision) || memcmp(&verified,&network,sizeof(network)) ||
        !ESP.flashWrite(address(slot),reinterpret_cast<uint32_t*>(&c),sizeof(c)) ||
        !load(slot,check) || memcmp(&check,&c,sizeof(c))) return false;
    activeBank=slot;
    directory.cfg=c;
    return true;
}
inline void begin() {
    auto& c=directory.cfg;
    c.telnet=c.mqtt=1;
    Config saved;
    for (unsigned i=0;i<2;++i) if(load(i,saved) && saved.revision>c.revision) {
        c=saved; activeBank=i;
        if(!readIPv4(i,ipv4,c.revision))ipv4=IPv4{};
    }
#if BOARD_AUTH_MODE == 2
#if !defined(BOARD_AUTH_USERNAME) || !defined(BOARD_AUTH_PASSWORD)
#error "Provision the initial account for --auth-mode on in the ignored local header"
#endif
    if (!c.revision) {
        c.enabled=1;
        strlcpy(c.accounts[0].name,BOARD_AUTH_USERNAME,sizeof(c.accounts[0].name));
        strlcpy(c.accounts[0].password,BOARD_AUTH_PASSWORD,sizeof(c.accounts[0].password));
#ifdef BOARD_AUTH_STATIC_KEY
        strlcpy(c.accounts[0].key,BOARD_AUTH_STATIC_KEY,sizeof(c.accounts[0].key));
#endif
        if (!valid(c)) c.accounts[0]=User{};
    }
#endif
}
inline bool sameOrigin(Request* r) {
    return !r->hasHeader("Origin") || r->header("Origin")==String(F("http://"))+r->host() ||
           r->header("Origin")==String(F("https://"))+r->host();
}
inline int principal(Request* r) {
    if(!directory.enabled())return guest;
    if(!r || !sameOrigin(r))return absent;
    if(r->header("Authorization").startsWith("Basic ")) {
        for(unsigned i=0;i<users;++i) {
            const auto& a=directory.cfg.accounts[i];
            if(*a.name && r->authenticate(a.name,a.password))return i;
        }
    }
    int who=absent;
    BoardCore::HttpCredentials::token([&](const char* h){return r->header(h);},
        [&](const char* t){who=directory.lookup(t,millis());return who>=0;});
    return who;
}
inline unsigned scope(){
    return !directory.enabled()?0u:(directory.cfg.reserved?directory.cfg.reserved:BOARD_AUTH_SCOPE);
}
inline bool guestRoute(Request* r) {
    using namespace BoardCore::HttpCredentials;
    const auto& p=r->url();
    const bool relay=p=="/lamp/on"||p=="/lamp/off"||p=="/lamp/toggle";
    if(relay)return !(scope()&Write);
    if(scope()&Read)return false;
    return r->method()==HTTP_GET && (p=="/ws" || p=="/lamp/get" || p=="/api/status" ||
        p=="/api/lamps" || p=="/wifi/signal" || p=="/api/buzzer" || p=="/info");
}
inline bool allowed(Request* r) {
    return r && sameOrigin(r) && principal(r)!=absent;
}
inline const char* storage() {
    static const char* names[]={"cookie","memory","session","local"};
    return names[BOARD_TOKEN_STORAGE];
}
inline bool appPath(const String& p) {
    return p=="/" || p=="/api/auth/info" || p=="/manifest.webmanifest" || p=="/favicon.svg" ||
           p=="/icon-192.png" || p=="/icon-512.png" || p=="/robots.txt" || p=="/sw.js" || p=="/offline";
}
inline void install() {
    if(activeBank<0)begin();
    server->addMiddleware([](Request* r,ArMiddlewareNext next){
        if (r->method()==HTTP_OPTIONS || (r->method()==HTTP_GET && appPath(r->url()) && r->url()!="/")) {next();return;}
        if (!sameOrigin(r)) { r->send(403,"application/json",F("{\"error\":\"origin\"}"));return; }
        if (r->url()=="/" || r->url()=="/login" || !directory.enabled() || guestRoute(r) || principal(r)!=absent) {next();return;}
        if (!r->getAttribute("lamp.denied",false))
            r->send(401,"application/json",F("{\"error\":\"login_required\"}"));
    });
}
inline void dropConnections() {
    directory.reset();
    disconnectPeers=true;
}
inline bool validSocket(int who,uint16_t generation,bool touch=false) {
    if (generation!=directory.generation) return false;
    if (!directory.enabled()) return who==guest;
    if(who==guest)return !(scope()&BoardCore::HttpCredentials::Read);
    if (who<0 || unsigned(who)>=users) return false;
    if (*directory.cfg.accounts[who].key) return true;
    auto& login=directory.sessions[who];
    if (!login.active(millis())) return false;
    if (touch) login.touched=millis();
    return true;
}
inline int authorizeSocket(Request* r) {
    int who=principal(r);
    if(who==absent && guestRoute(r))return guest;
    if(who>=0) directory.issue(who,millis(),[](){return os_random();});
    return who;
}
inline bool telnet() { return directory.cfg.telnet; }
}
