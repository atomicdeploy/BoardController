// Exercise the real credential resolution, persistence and middleware without
// writing an account to a physical lamp. The HTTP library owns Basic decoding.
#include <cassert>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <cstdio>
#include "firmware/lampcontroller/LampAccounts.h"

#define F(s) s
struct String : std::string {
    using std::string::string;
    String(std::string s) : std::string(std::move(s)) {}
    int indexOf(char c, unsigned start) const {
        auto pos=find(c,start);
        return pos==npos?-1:int(pos);
    }
    String substring(unsigned start,unsigned end=npos32) const {return substr(start,end-start);}
    bool startsWith(const char* s) const {return rfind(s,0)==0;}
    void trim(){erase(0,find_first_not_of(" "));erase(find_last_not_of(" ")+1);}
    static constexpr unsigned npos32=UINT32_MAX;
};
enum Method { HTTP_GET, HTTP_POST, HTTP_OPTIONS };
struct AsyncWebServerRequest {
    std::map<std::string,String> headers;
    String path="/api/settings";
    Method verb=HTTP_POST;
    int response=0;
    bool hasHeader(const char* key){return headers.count(key)!=0;}
    String header(const char* key){return hasHeader(key)?headers.at(key):"";}
    bool authenticate(const char* user,const char* password){
        return header("Authorization")=="Basic test" && !strcmp(user,"owner") &&
               !strcmp(password,"sample-credential");
    }
    Method method(){return verb;}
    String url(){return path;}
    String host(){return "test.invalid";}
    bool getAttribute(const char*,bool d){return d;}
    void send(int status,const char*,const char*){response=status;}
};
using ArMiddlewareNext=std::function<void()>;
struct Server {
    std::function<void(AsyncWebServerRequest*,ArMiddlewareNext)> check;
    void addMiddleware(decltype(check) handler){check=handler;}
    int status(AsyncWebServerRequest& r){
        r.response=0; check(&r,[&](){r.response=200;});return r.response;
    }
} fixture, *server=&fixture;

constexpr uint32_t FS_PHYS_ADDR=0xf7000, FS_PHYS_SIZE=0x4000, EEPROM_start=0x402fb000;
struct Flash {
    uint8_t bytes[FS_PHYS_SIZE]{};
    bool flashRead(uint32_t addr,uint32_t* dst,size_t n){
        assert(addr>=FS_PHYS_ADDR+8192 && addr+n<=FS_PHYS_ADDR+sizeof(bytes));
        memcpy(dst,bytes+(addr-FS_PHYS_ADDR),n);return true;
    }
    bool flashWrite(uint32_t addr,uint32_t* src,size_t n){
        assert(addr>=FS_PHYS_ADDR+8192 && addr+n<=FS_PHYS_ADDR+sizeof(bytes));
        memcpy(bytes+(addr-FS_PHYS_ADDR),src,n);return true;
    }
    bool flashEraseSector(unsigned sector){
        assert(sector==0xf9 || sector==0xfa);
        memset(bytes+(sector*4096-FS_PHYS_ADDR),255,4096);return true;
    }
} ESP;
struct Updater {
    bool isRunning(){return false;}
    bool rebootRequired(){return false;}
} Update,AsyncOTA;
uint32_t calculateCRC32(const uint8_t* b,size_t n){
    uint32_t s=0;while(n--)s=31*s+*b++;return s;
}
uint32_t now=20;
uint32_t millis(){return now;}
uint32_t os_random(){static uint32_t seq=0;return ++seq;}
#include "firmware/lampcontroller/LampAccess.h"

int main(){
    using namespace LampAccess;
    AsyncWebServerRequest r;
    install();
    assert(server->status(r)==200 && principal(&r)==guest && allowed(&r));
    assert(!strcmp(storage(),"local"));
    auto c=directory.cfg;
    c.enabled=1;
    strcpy(c.accounts[0].name,"owner");
    strcpy(c.accounts[0].password,"sample-credential");
    assert(save(c));
    directory=Directory{};
    begin();
    assert(directory.enabled() && server->status(r)==401);
    r.headers["Authorization"]="Basic test";
    assert(principal(&r)==0 && allowed(&r) && authorizeSocket(&r)==0);
    const auto generation=directory.generation;
    assert(validSocket(0,generation));
    const std::string session=directory.issue(0,now,os_random);
    assert(session.size()==32);
    for(const auto& token:{session,std::string("fixture-static-session")}){
        if(token!=session){
            strcpy(c.accounts[0].key,token.c_str());
            assert(save(c));
            dropConnections();
            assert(!validSocket(0,generation));
        }
        for(const auto name:{"X-Access-Key","X-Session-Key","X-Auth-Token"}){
            r.headers={{name,token}};
            assert(server->status(r)==200 && principal(&r)==0 && allowed(&r));
        }
        r.headers={{"Cookie","locale=en; BoardSession="+token+"; a=b"}};
        assert(server->status(r)==200 && principal(&r)==0);
        r.headers["Authorization"]="Bearer wrong";
        assert(server->status(r)==200 && allowed(&r));
        r.headers["Cookie"]="BoardSession=wrong; BoardSession="+token;
        assert(principal(&r)==0);
        r.headers.erase("Cookie");
        assert(server->status(r)==401 && !allowed(&r));
        r.headers={{"Authorization","Bearer "+token}};
        assert(server->status(r)==200 && principal(&r)==0);
        r.headers["Origin"]="http://other.invalid";
        assert(server->status(r)==403 && !allowed(&r));
        r.headers["Origin"]="http://test.invalid";
        assert(server->status(r)==200);
        now+=BoardCore::Access::Sessions::kIdleMs;
        assert(server->status(r)==(token==session?401:200));
    }
    r.headers.clear();r.verb=HTTP_GET;
    directory.cfg.reserved=2;r.path="/api/status";assert(server->status(r)==200);
    r.path="/lamp/on";assert(server->status(r)==401);
    directory.cfg.reserved=1;assert(server->status(r)==200);
    r.path="/lamp/get";assert(server->status(r)==401);
    r.path="/update";assert(server->status(r)==401);
    c.enabled=0; c.accounts[0]=User{};
    assert(save(c));
    directory=Directory{};begin();
    r.headers.clear();
    assert(!directory.enabled() && !*directory.cfg.accounts[0].name && server->status(r)==200);
    puts("PASS shared Basic identity, session cookie, Bearer, aliases, WebSocket, expiry and account storage");
}
