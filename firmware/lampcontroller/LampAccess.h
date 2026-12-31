#pragma once
#include "LampAccounts.h"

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
inline bool save(Config& c) {
    if (networkTrial || !mounted() || Update.isRunning() || AsyncOTA.rebootRequired() || !valid(c)) return false;
    const unsigned slot=activeBank==0 ? 1:0;
    c.magic=signature;
    c.revision=directory.cfg.revision+1;
    c.checksum=crc(c);
    Config check;
    if (!c.revision || !ESP.flashEraseSector(address(slot)/4096) ||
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
inline String sessionCookie(Request* r) {
    String value=r->header("Cookie");
    for (int p=0;p<int(value.length());) {
        int end=value.indexOf(';',p);
        if(end<0) end=value.length();
        String pair=value.substring(p,end);pair.trim();
        if(pair.startsWith("BoardSession=")) return pair.substring(13);
        p=end+1;
    }
    return String();
}
inline int principal(Request* r) {
    if(!directory.enabled()) return guest;
    if(!r || !sameOrigin(r)) return absent;
    const String& header=r->header("Authorization");
    if (header.length()) {
        if(header.startsWith("Basic ")) {
            for(unsigned i=0;i<users;++i) {
                const auto& a=directory.cfg.accounts[i];
                if (*a.name && r->authenticate(a.name,a.password)) return i;
            }
        } else if (header.startsWith("Bearer ")) return directory.lookup(header.c_str()+7,millis());
        return absent;
    }
    for (auto key:{"X-Access-Key","X-Session-Key","X-Auth-Token"})
        if (r->hasHeader(key)) return directory.lookup(r->header(key).c_str(),millis());
    return directory.lookup(sessionCookie(r).c_str(),millis());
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
           p=="/icon-192.png" || p=="/icon-512.png" || p=="/sw.js" || p=="/offline";
}
inline void install() {
    begin();
    server->addMiddleware([](Request* r,ArMiddlewareNext next){
        if (r->method()==HTTP_OPTIONS || (r->method()==HTTP_GET && appPath(r->url()))) {next();return;}
        if (!sameOrigin(r)) { r->send(403,"application/json",F("{\"error\":\"origin\"}"));return; }
        if (r->url()=="/login" || !directory.enabled() || principal(r)!=absent) {next();return;}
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
    if (who<0 || unsigned(who)>=users) return false;
    if (*directory.cfg.accounts[who].key) return true;
    auto& login=directory.sessions[who];
    if (!login.active(millis())) return false;
    if (touch) login.touched=millis();
    return true;
}
inline int authorizeSocket(Request* r) {
    int who=principal(r);
    if(who>=0) directory.issue(who,millis(),[](){return os_random();});
    return who;
}
inline bool telnet() { return directory.cfg.telnet; }
}
