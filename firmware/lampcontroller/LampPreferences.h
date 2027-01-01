#pragma once
#include "LampAccountRoutes.h"

namespace LampPreferences {
using namespace LampAccess;
static uint32_t applyAt=0, trialAt=0, rebootAt=0;
static LampSettings* pending=nullptr;
static bool scanRequested=false;
static bool addressTrial=false;
static IPv4 previousIP;
static bool discoveryEvent=false,scanEvent=false;
static int scanState=-2;
static uint32_t scanAt=0;
struct Discovery {
    WiFiUDP udp;
    String names[6], ips[6];
    uint32_t started=0;
    unsigned count=0;
    bool running=false;
    void start() {
        count=0;
        if(!udp.begin(0)) return;
        if(udp.beginPacket(IPAddress(239,255,255,250),1900)) {
            udp.print(F("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: ssdp:all\r\n\r\n"));
            running=udp.endPacket();
        }
        started=millis();
    }
    void poll() {
        if (!running) return;
        if(millis()-started>3500 || count>=6) {udp.stop();running=false;return;}
        if(!udp.parsePacket()) return;
        char buf[480];
        const int n=udp.read(buf,sizeof(buf)-1);udp.flush();
        if(n<12 || memcmp(buf,"HTTP/1.1 200",12))return;
        buf[n]=0;
        const String ip=udp.remoteIP().toString();
        for(unsigned i=0;i<count;++i)if(ips[i]==ip)return;
        String label;
        char *save=nullptr;
        for(char* line=strtok_r(buf,"\r\n",&save);line;line=strtok_r(nullptr,"\r\n",&save)) {
            if(!strncasecmp(line,"server:",7)){label=String(line+7).substring(0,60);label.trim();break;}
        }
        ips[count]=ip;names[count++]=label;
    }
};
static Discovery* discovery=nullptr;
inline bool passOK(const String& p,bool ap) {
    if(!p.length())return true;
    if(p.length()==64 && !ap) return strspn(p.c_str(),"0123456789abcdefABCDEF")==64;
    return p.length()>=8 && p.length()<=63;
}
inline void tcp(Request* r){
    if(!postFields(r,{"dhcp","address","gateway","mask","dns"}) ||
       (r->arg("dhcp")!="0" && r->arg("dhcp")!="1")){
        LampApi::error(r,400,"invalid TCP/IP fields");return;
    }
    if(pending || rebootAt || Update.isRunning() || AsyncOTA.rebootRequired() ||
        !(flashSettings.net_flags&1)){LampApi::error(r,409,"client unavailable");return;}
    IPv4 next;
    if(r->arg("dhcp")=="0"){
        IPAddress ip,gw,mask,dns;
        if(!ip.fromString(r->arg("address")) || !gw.fromString(r->arg("gateway")) ||
           !mask.fromString(r->arg("mask")) || !dns.fromString(r->arg("dns")) ||
           !ip.isSet() || !gw.isSet() || !dns.isSet() || ip==gw ||
           !ip[0] || ip[0]>=224 || ip[0]==127){
            LampApi::error(r,400,"check IPv4 addresses");return;
        }
        next.address=ip;next.gateway=gw;next.mask=mask;next.dns=dns;
        uint32_t host=~ntohl(next.mask);
        if(!next.mask || host<3 || (host&(host+1)) || ((next.address^next.gateway)&next.mask) ||
           !(next.address&~next.mask) || (next.address|next.mask)==0xffffffffUL){
            LampApi::error(r,400,"check subnet and gateway");return;
        }
    }
    pending=new(std::nothrow)LampSettings(flashSettings);
    if(!pending){r->send(503);return;}
    previousIP=ipv4;ipv4=next;addressTrial=true;networkTrial=true;applyAt=millis();
    r->send(200,"application/json",F("{\"applying\":true}"));
}
inline void network(Request* r) {
    if(!postFields(r,{"hostname","mode","ssid","password","ap_ssid","ap_password","forget_sta","forget_ap"})){
        LampApi::error(r,400,"invalid network fields");return;
    }
    if(pending || rebootAt || Update.isRunning() || AsyncOTA.rebootRequired()){
        LampApi::error(r,409,"configuration busy");return;
    }
    const String name=r->arg("hostname"), mode=r->arg("mode"), sta=r->arg("ssid"), ap=r->arg("ap_ssid");
    const String pw=r->arg("password"), apw=r->arg("ap_password");
    if((r->arg("forget_sta")!="0" && r->arg("forget_sta")!="1") ||
       (r->arg("forget_ap")!="0" && r->arg("forget_ap")!="1") ||
       !isValidHostName(name.c_str()) || name.length()>=sizeof(flashSettings.hostname) ||
       (mode!="1" && mode!="2" && mode!="3") || sta.length()>32 || ap.length()>32 ||
       (mode!="2" && !sta.length()) || (mode!="1" && !ap.length()) ||
       !passOK(pw,false) || !passOK(apw,true)) {LampApi::error(r,400,"check the hostname, network and password");return;}
    pending=new(std::nothrow)LampSettings(flashSettings);
    if(!pending){r->send(503);return;}
    name.toCharArray(pending->hostname,sizeof(pending->hostname));
    sta.toCharArray(pending->sta_ssid,sizeof(pending->sta_ssid));
    ap.toCharArray(pending->ap_ssid,sizeof(pending->ap_ssid));
    if(pw.length() || r->arg("forget_sta")=="1")pw.toCharArray(pending->sta_password,sizeof(pending->sta_password));
    if(apw.length() || r->arg("forget_ap")=="1")apw.toCharArray(pending->ap_password,sizeof(pending->ap_password));
    pending->net_flags=(pending->net_flags & ~7U) | mode.toInt() | (mode=="2"?0:4);
    networkTrial=true;applyAt=millis();
    r->send(200,"application/json",F("{\"applying\":true}"));
}
inline void settings(Request* r) {
    JsonDocument d;
    d["hostname"]=flashSettings.hostname;
    d["ssid"]=flashSettings.sta_ssid;
    d["ap_ssid"]=flashSettings.ap_ssid;
    d["mode"]=int(flashSettings.net_flags&3);
    d["dhcp"]=!ipv4.address;
    d["mask"]=WiFi.subnetMask().toString();
    d["dns"]=WiFi.dnsIP().toString();
    d["address"]=WiFi.localIP().toString();
    d["gateway"]=WiFi.gatewayIP().toString();
    d["ap_address"]=WiFi.softAPIP().toString();
    d["ap_clients"]=WiFi.softAPgetStationNum();
    d["rssi"]=WiFi.RSSI();
    d["telnet"]=telnet();
    d["websockets"]=ws.count();
    d["uptime"]=millis()/1000;
    d["heap"]=ESP.getFreeHeap();
    d["staging"]=ESP.getFreeSketchSpace();
    d["hash"]=ESP.getSketchMD5();
    d["pending"]=bool(pending);
    auto sessions=d["terminals"].to<JsonArray>();
    for(unsigned i=0;i<LampTelnet::peerCount;++i) {
        auto *p=LampTelnet::peers[i];
        if(!p) continue;
        auto obj=sessions.add<JsonObject>();
        obj["id"]=i; obj["address"]=p->socket.remoteIP().toString();
        obj["idle"]=(millis()-p->lastRead)/1000;
    }
    json(r,d);
}
inline void scan(Request* r) {
    const bool lan=r->url()=="/api/network/discover";
    if(r->method()==HTTP_POST) {
        if(pending || Update.isRunning() || ESP.getFreeHeap()<3600) {LampApi::error(r,409,"try again shortly");return;}
        if(lan) {
            if(!discovery)discovery=new(std::nothrow) Discovery;
            if(!discovery){r->send(503);return;}
            if(!discovery->running)discovery->start();
            discoveryEvent=discovery->running;
        } else if(!scanRequested && scanState!=-1)scanRequested=scanEvent=true;
    }
    JsonDocument d;
    auto list=d["items"].to<JsonArray>();
    if(lan) {
        d["running"]=discovery && discovery->running;
        if(discovery)for(unsigned i=0;i<discovery->count;++i){
            auto item=list.add<JsonObject>();
            item["name"]=discovery->names[i];item["address"]=discovery->ips[i];
        }
    } else {
        d["running"]=scanRequested || scanState==-1;
        d["failed"]=scanState<-1 && !scanRequested;
        for(int i=0;!scanRequested && i<scanState && i<8;++i){
            auto item=list.add<JsonObject>();
            item["name"]=WiFi.SSID(i); item["rssi"]=WiFi.RSSI(i);item["channel"]=WiFi.channel(i);
        }
    }
    json(r,d);
    // Keep results briefly so every connected tab can read the same scan.
}
inline void action(Request* r) {
    if(!postFields(r,{"action","value"})){LampApi::error(r,400,"invalid action");return;}
    if(pending || rebootAt || Update.isRunning() || AsyncOTA.rebootRequired()) {
        LampApi::error(r,409,"configuration busy");return;
    }
    const String cmd=r->arg("action"),value=r->arg("value");
    if(cmd=="sound") {
        if(!buzzerEnabled()){LampApi::error(r,409,"enable the buzzer first");return;}
        if(value=="beep")playBeeps(1);
        else if(value=="up" || value=="down" || value=="startup")
            lampCue.queue(value=="up"?LampCue::Kind::On:value=="down"?LampCue::Kind::Off:LampCue::Kind::Startup,millis());
        else {LampApi::error(r,400,"unknown sound");return;}
    } else if(cmd=="telnet" || (LAMP_MQTT_ENABLED && cmd=="mqtt")) {
        if(value!="1" && value!="0"){LampApi::error(r,400,"invalid switch");return;}
        auto c=directory.cfg;
        uint8_t& flag=cmd=="telnet" ? c.telnet:c.mqtt;
        if(flag!=uint8_t(value=="1")) {
            flag=value=="1";
            if(!save(c)){LampApi::error(r,503,"could not save preference");return;}
        }
    } else if(cmd=="disconnect" && (value=="0" || value=="1")) {
        auto* p=LampTelnet::peers[value[0]-'0']; if(p)p->closing=true;
    } else if(cmd=="restart")rebootAt=millis();
    else if(cmd=="reconnect"){pending=new(std::nothrow) LampSettings(flashSettings);if(!pending){r->send(503);return;}networkTrial=true;applyAt=millis();}
    else if(cmd=="save"){if(!Settings_Write()){r->send(503);return;}}
    else {LampApi::error(r,400,"unknown action");return;}
    Lamps::dirty=true;
    ws.textAll("event:settings");
    r->send(200,"application/json",F("{\"ok\":true}"));
}
inline void install() {
    routes();
    static const LampRoutes::Entry entries[] = {
        {"/api/settings", HTTP_GET,settings},
        {"/api/settings", HTTP_POST,action},
        {"/api/network", HTTP_POST,network},
        {"/api/network/tcp",HTTP_POST,tcp},
        {"/api/network/scan", HTTP_GET|HTTP_POST,scan},
        {"/api/network/discover", HTTP_GET|HTTP_POST,scan},
    };
    server->addHandler(new LampRoutes(entries));
}
inline void service() {
    const auto now=millis();
    if(disconnectPeers){disconnectPeers=false;ws.closeAll();Telnet_End();}
    if(rebootAt && now-rebootAt>1000)ESP.restart();
    if(scanRequested && !pending) {
        WiFi.scanDelete();
        scanState=WiFi.scanNetworks(true,true);
        scanRequested=false;scanAt=now;
    } else if(scanState==-1) scanState=WiFi.scanComplete();
    else if(scanState>=0 && now-scanAt>20000){WiFi.scanDelete();scanState=-2;}
    if(scanEvent && !scanRequested && scanState!=-1){scanEvent=false;ws.textAll("event:scan");}
    if(discovery) {
        discovery->poll();
        if(discoveryEvent && !discovery->running){discoveryEvent=false;ws.textAll("event:discover");}
        if(now-discovery->started>20000){delete discovery;discovery=nullptr;}
    }
    if(pending && !trialAt && now-applyAt>1000) {
        LampSettings previous=flashSettings;
        flashSettings=*pending;*pending=previous;
        WiFi_Setup();trialAt=millis();
    } else if(pending && trialAt) {
        const bool station=flashSettings.net_flags&1;
        bool ready=station ? WiFi.status()==WL_CONNECTED && WiFi.SSID()==flashSettings.sta_ssid :
                            WiFi.softAPIP().isSet();
        if(now-trialAt>35000 || (ready && now-trialAt>3000)) {
            if(addressTrial) {
                networkTrial=false;
                auto cfg=directory.cfg;
                if(!ready || (ipv4.address && uint32_t(WiFi.localIP())!=ipv4.address) || !save(cfg)){
                    ipv4=previousIP;flashSettings=*pending;WiFi_Setup();
                }
                addressTrial=false;
            } else if (!ready || !Settings_Write()){flashSettings=*pending;WiFi_Setup();}
            ws.textAll("event:network");
            delete pending;pending=nullptr;trialAt=0;networkTrial=false;Lamps::dirty=true;
        }
    }
}
}
