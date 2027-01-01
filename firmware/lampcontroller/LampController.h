#pragma once
#include <ArduinoJson.h>
#include <BuildInfo.h>
#include <PeerFence.h>
#include <time.h>
#include "LampCatalog.h"
#include "LampApi.h"
#include "LampMqtt.h"
#define LAMP_MODE "lampcontroller"

namespace Lamps {
using LampCatalog::Record;
using LampCatalog::Entry;
static Record current = LampCatalog::defaults();
static bool states[LampCatalog::count]{};
static char boardId[24]{},bootId[33]{};
static uint32_t lastWrite;
static int8_t activeSlot = -1;
static bool dirty = false;

// Only the dedicated 16 KiB reservation is addressable. This role never
// mounts or formats a filesystem and keeps the existing 0xfb000 EEPROM.
bool layoutOK() {
    return LampAccess::mounted();
}
uint32_t slotAddress(unsigned slot) { return FS_PHYS_ADDR + slot*4096; }
uint32_t checksum(const Record& r) {
    return calculateCRC32(reinterpret_cast<const uint8_t*>(&r),offsetof(Record,checksum));
}
uint32_t finishChecksum(const Record& r) {
    return calculateCRC32(reinterpret_cast<const uint8_t*>(&r),offsetof(Record,finishChecksum));
}
bool load(unsigned slot,Record& r) {
    if (slot>=2 || !layoutOK() ||
        !ESP.flashRead(slotAddress(slot),reinterpret_cast<uint32_t*>(&r),sizeof(r)) ||
        r.checksum!=checksum(r) || !r.revision) return false;
    if (r.finishChecksum!=finishChecksum(r)) memset(r.body,0,sizeof(r.body));
    return LampCatalog::valid(r);
}
void drive(const Entry& lamp,bool on) {
    digitalWrite(lamp.pin, on != bool(lamp.activeLow) ? HIGH : LOW);
}
void start(const Entry& lamp) {
    drive(lamp,false);
    pinMode(lamp.pin,OUTPUT);
}
void begin() {
    Record saved;
    for (unsigned i=0;i<2;++i) {
        if (load(i,saved) && saved.revision>current.revision) {
            activeSlot=i;
            current=saved;
        }
    }
    for (unsigned i=1;i<BOARD_OUTPUT_SLOTS;++i)
        if (current.lamps[i].enabled) start(current.lamps[i]);
}
bool save(Record next) {
    if (!layoutOK() || Update.isRunning() || AsyncOTA.rebootRequired() ||
        !LampCatalog::mayEdit(current,next,states)) return false;
    if (!memcmp(current.lamps,next.lamps,sizeof(next.lamps)) &&
        !memcmp(current.body,next.body,sizeof(next.body))) return true;
    if (lastWrite && millis()-lastWrite<1500) return false;
    const unsigned slot=activeSlot==0 ? 1 : 0;
    next.revision=current.revision+1;
    next.checksum=checksum(next);
    next.finishChecksum=finishChecksum(next);
    Record check;
    lastWrite=millis();
    if (!ESP.flashEraseSector(slotAddress(slot)/4096) ||
        !ESP.flashWrite(slotAddress(slot),reinterpret_cast<uint32_t*>(&next),sizeof(next)) ||
        !load(slot,check) || memcmp(&next,&check,sizeof(next))) return false;
    // Editing a name never pulses a relay. Rewiring requires an OFF channel.
    for (unsigned i=1;i<BOARD_OUTPUT_SLOTS;++i) {
        const auto& a=current.lamps[i];
        const auto& b=next.lamps[i];
        if (a.pin==b.pin && a.enabled==b.enabled && a.activeLow==b.activeLow) continue;
        if (a.enabled) { drive(a,false); pinMode(a.pin,INPUT); }
        if (b.enabled) start(b);
    }
    current=next;
    activeSlot=slot;
    dirty=true;
    return true;
}
bool state(unsigned index) { return index ? states[index] : relayState==HIGH; }
bool digit(const String& id) { return id.length()==1 && id[0]>='1' && id[0]<='0'+BOARD_OUTPUT_SLOTS; }
} // namespace Lamps

uint32_t lampCatalogRevision() { return Lamps::current.revision; }

String lampList() {
    using namespace Lamps;
    JsonDocument doc;
    doc["mode"]=LAMP_MODE;
    doc["product"]=FW_PRODUCT_ID;
    doc["name"]=FW_PRODUCT_NAME;
    doc["model"]=FW_PRODUCT_MODEL_NAME;
    doc["hostname"]=flashSettings.hostname;
    doc["board_id"]=boardId;
    doc["boot_id"]=bootId;
    doc["firmware"]=BoardCore::BuildInfo::kVersion;
    doc["revision"]=current.revision;
    doc["buzzer"]=buzzerEnabled();
    doc["storage_ready"]=layoutOK();
    doc["lan_only"]=bool(BOARD_LAN_ONLY);
    doc["slots"]=BOARD_OUTPUT_SLOTS;
    doc["rssi"]=WiFi.RSSI();
    doc["wifi_mode"]=int(flashSettings.net_flags&3);
    doc["ssid"]=flashSettings.net_flags&1?flashSettings.sta_ssid:flashSettings.ap_ssid;
    doc["telnet"]=LampAccess::telnet();
#if LAMP_MQTT_ENABLED
    doc["mqtt_tls"]=!LAMP_MQTT_ENABLED ? "disabled" : BOARD_INSECURE_MQTT_NO_VERIFY ? "unverified" : "verified";
    doc["mqtt_enabled"]=bool(LampAccess::directory.cfg.mqtt);
    doc["mqtt_connected"]=lampMqttConnected();
#endif
#if !BOARD_LAN_ONLY
    doc["time_synced"]=time(nullptr)>1700000000;
#endif
    auto list=doc["lamps"].to<JsonArray>();
    for (unsigned i=0;i<BOARD_OUTPUT_SLOTS;++i) {
        const auto& lamp=current.lamps[i];
        auto item=list.add<JsonObject>();
        item["id"]=i+1;
        item["enabled"]=bool(lamp.enabled);
        item["pin"]=lamp.pin;
        item["active_low"]=bool(lamp.activeLow);
        item["name"]=lamp.name;
        item["body_color"]=LampCatalog::finishes[current.body[i]];
        item["state"]=state(i) ? "ON" : "OFF";
    }
    String out;
    if (doc.overflowed() || !out.reserve(measureJson(doc)+1)) return String();
    serializeJson(doc,out);
    return out;
}

bool dispatchLamp(uint8_t id,const char* action) {
    using namespace Lamps;
    if (!id || id>BOARD_OUTPUT_SLOTS || !current.lamps[id-1].enabled) return false;
    const unsigned i=id-1;
    bool next=false;
    if (!LampCatalog::action(state(i),action,next)) return false;
    if (state(i)==next) return true;
    if (i==0) setLampState(next);
    else {
        states[i]=next;
        drive(current.lamps[i],next);
        if (buzzerEnabled()) lampCue.queue(next ? LampCue::Kind::On : LampCue::Kind::Off,millis());
    }
    dirty=true;
    return true;
}

bool controllerSocket(AsyncWebSocketClient* client,char* command) {
    if (!strcmp(command,"lamps")) { client->text(lampList()); return true; }
    if (strncmp(command,"lamp:",5)) return false;
    const auto *session=findInputState(client->id(),false);
    if (!session || !session->authorized) {
        client->text("error:unauthorized");
        return true;
    }
    // The pinned WebSocket session already identifies this boot. Require the
    // observed catalog revision so queued commands cannot hit a rewired relay.
    char* revision=strrchr(command,':');
    char expected[11];
    snprintf(expected,sizeof(expected),"%lu",static_cast<unsigned long>(Lamps::current.revision));
    if (strlen(command)<10 || command[6]!=':' || revision<=command+7 ||
        command[5]<'1' || command[5]>'0'+BOARD_OUTPUT_SLOTS || strcmp(revision+1,expected)) {
        client->text("error:invalid-lamp");
        return true;
    }
    *revision=0;
    if (!dispatchLamp(command[5]-'0',command+7))
        client->text("error:invalid-lamp");
    else client->text(lampList());
    return true;
}

bool lampShellRead(uint8_t id,char* name,size_t capacity,uint8_t& pin,bool& enabled,bool& activeLow,bool& on) {
    if (!id || id>BOARD_OUTPUT_SLOTS || !name || !capacity) return false;
    const auto& e=Lamps::current.lamps[id-1];
    if (strlen(e.name)>=capacity) return false;
    strcpy(name,e.name);
    pin=e.pin;
    enabled=e.enabled;
    activeLow=e.activeLow;
    on=Lamps::state(id-1);
    return true;
}
bool lampShellEdit(uint8_t id,uint32_t expectedRevision,const char* field,const char* value) {
    if (!field || !value || !id || id>BOARD_OUTPUT_SLOTS || expectedRevision!=Lamps::current.revision) return false;
    auto next=Lamps::current;
    auto& e=next.lamps[id-1];
    if (!strcmp(field,"body_color")) {
        return LampCatalog::setBody(next,id-1,value) && Lamps::save(next);
    }
    if (!strcmp(field,"name") && LampCatalog::validName(value)) {
        memset(e.name,0,sizeof(e.name));
        strcpy(e.name,value);
    } else if (!strcmp(field,"pin") && (!strcmp(value,"5") || !strcmp(value,"12") ||
               !strcmp(value,"13") || !strcmp(value,"14"))) e.pin=atoi(value);
    else if (!strcmp(value,"1") || !strcmp(value,"0")) {
        if (!strcmp(field,"enabled")) e.enabled=value[0]=='1';
        else if (!strcmp(field,"active_low")) e.activeLow=value[0]=='1';
        else return false;
    } else return false;
    return Lamps::save(next);
}

void sendLampList(AsyncWebServerRequest* request) {
    using namespace Lamps;
    if (!LampApi::supported(request)) return;
    if (LampApi::format(request)==LampFormat::Json) {
        const String body=lampList();
        if (!body.length()) {request->send(503);return;}
        LampApi::reply(request,200,body,LampFormat::Json);
        return;
    }
    String out;
    if (!out.reserve(640)) {request->send(503);return;}
    out=FW_PRODUCT_NAME " / " LAMP_MODE "\nhostname: ";
    out+=flashSettings.hostname;
    out+="\nboard_id: "; out+=boardId; out+="\nboot_id: "; out+=bootId;
    out+="\nrevision: "; out+=current.revision;
    out+="\nbuzzer: "; out+=buzzerEnabled() ? "on" : "off";
#if LAMP_MQTT_ENABLED
    out+="\nmqtt: "; out+=lampMqttConnected() ? "connected" : LampAccess::directory.cfg.mqtt ? "offline":"disabled";
#endif
    out+="\n";
    for (unsigned i=0;i<BOARD_OUTPUT_SLOTS;i++) {
        const auto& e=current.lamps[i];
        out+=i+1; out+="  "; out+=e.name; out+="  GPIO"; out+=String(e.pin);
        out+="  "; out+=LampCatalog::finishes[current.body[i]];
        out+=e.activeLow ? "  active-low  ":"  active-high  ";
        out+=!e.enabled ? "disabled" : state(i) ? "ON":"OFF"; out+='\n';
    }
    LampApi::reply(request,200,out,LampFormat::Text);
}

bool currentLampTarget(const LampApi::Fields& fields) {
    using namespace Lamps;
    const String board=fields.get("board_id"), boot=fields.get("boot_id");
    return board.length()==strlen(boardId) && boot.length()==strlen(bootId) &&
        fields.get("revision")==String(current.revision) &&
        BoardCore::PeerFence::accepts(boardId,bootId,board.c_str(),boot.c_str());
}

void controllerBegin() {
    using namespace Lamps;
    begin();
    snprintf(boardId,sizeof(boardId),"lamp-%08lx",static_cast<unsigned long>(ESP.getChipId()));
    for (unsigned i=0;i<4;i++) snprintf(bootId+i*8,9,"%08lx",static_cast<unsigned long>(os_random()));
#if !BOARD_LAN_ONLY
#if BOARD_INSECURE_MQTT_NO_VERIFY
    if (const char *server = LampMqtt::isolatedTimeServer()) configTime(0,0,server);
#elif defined(BOARD_NTP_SERVER)
    configTime(0,0,BOARD_NTP_SERVER);
#else
    configTime(0,0,"pool.ntp.org","time.cloudflare.com");
#endif
#endif
    lampMqttBegin(boardId,bootId);
    server->on(AsyncURIMatcher::exact("/api/status"),HTTP_GET,sendLampList);
    server->on(AsyncURIMatcher::exact("/api/lamps"),HTTP_GET,sendLampList);
    server->on(AsyncURIMatcher::exact("/api/lamps/control"),HTTP_POST,[](AsyncWebServerRequest* request){
        LampApi::Fields fields(request);
        if (!fields.parse({"id","action","revision","boot_id","board_id"})) return;
        if (!currentLampTarget(fields)) {
            LampApi::error(request,409,"refresh the lamp list");
            return;
        }
        const String id=fields.get("id"), action=fields.get("action");
        if (!digit(id) || !dispatchLamp(id[0]-'0',action.c_str())) {
            LampApi::error(request,400,"invalid or disabled lamp");
            return;
        }
        sendLampList(request);
    },nullptr,LampApi::receive);
    server->on(AsyncURIMatcher::exact("/api/lamps/config"),HTTP_POST,[](AsyncWebServerRequest* request){
        LampApi::Fields fields(request);
        if (!fields.parse({"id","name","pin","enabled","active_low","revision","boot_id","board_id"},"body_color")) return;
        if (!currentLampTarget(fields)) {
            LampApi::error(request,409,"refresh the lamp list");
            return;
        }
        const String id=fields.get("id"), name=fields.get("name"), pin=fields.get("pin");
        const String enabled=fields.get("enabled"), low=fields.get("active_low");
        if (!digit(id) || name.length()>32 ||
            (pin!="5" && pin!="12" && pin!="13" && pin!="14") ||
            (enabled!="0" && enabled!="1") || (low!="0" && low!="1")) {
            LampApi::error(request,400,"invalid configuration");
            return;
        }
        Record next=current;
        if (fields.has("body_color") &&
            !LampCatalog::setBody(next,id[0]-'1',fields.get("body_color").c_str())) {
            LampApi::error(request,400,"invalid body color");
            return;
        }
        auto& e=next.lamps[id[0]-'1'];
        memset(&e,0,sizeof(e));
        name.toCharArray(e.name,sizeof(e.name));
        e.pin=pin.toInt(); e.enabled=enabled=="1"; e.activeLow=low=="1";
        if (!LampCatalog::valid(next)) { LampApi::error(request,400,"invalid pin, name or conflict"); return; }
        if (!save(next)) { LampApi::error(request,409,"switch off before rewiring or check storage"); return; }
        sendLampList(request);
    },nullptr,LampApi::receive);
}
void controllerService() {
    static int primary=LOW,signal=0;
    static uint32_t sampled=0;
    if(ws.count() && millis()-sampled>=5000 && ESP.getFreeHeap()>4000) {
        sampled=millis();
        int strength=WiFi.RSSI();
        if(abs(signal-strength)>=3){signal=strength;ws.printfAll("signal:%d",strength);}
    }
    if (primary!=relayState) {
        primary=relayState;
        Lamps::dirty=true;
    }
#if LAMP_MQTT_ENABLED
    if (LampAccess::directory.cfg.mqtt) lampMqttService();
    else if(lampMqttConnected()) LampMqtt::failed();
#endif
    for(auto& peer:inputStates) if(peer.used && !LampAccess::validSocket(peer.principal,peer.generation)) {
        if(auto *socket=ws.client(peer.clientId)) socket->close();
    }
    if (Lamps::dirty && (!ws.count() || ESP.getFreeHeap()>2900)) {
        Lamps::dirty=false;
        if (ws.count()) ws.textAll("lamps:"+lampList());
    }
}
