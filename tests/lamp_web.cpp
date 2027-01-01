#include <cassert>
#include <cstdint>
#include <map>
#include <string>

#define PROGMEM
struct Response {
    std::map<std::string,std::string> headers;
    void addHeader(const char* key,const char* value) {headers[key]=value;}
};
struct AsyncWebServerRequest {
    std::string accept,encoding,agent;
    int status=0;
    Response response;
    const uint8_t* bytes=nullptr;
    size_t size=0;
    std::string header(const std::string& name) {return name=="Accept" ? accept : name=="User-Agent"?agent:encoding;}
    Response* beginResponse(int code,const char* type,const uint8_t* payload,size_t len) {
        assert(code==200 && std::string(type)=="text/html; charset=utf-8");
        bytes=payload;size=len;
        return &response;
    }
    void send(Response* value) {assert(value==&response);status=200;}
    void send(int code,const char* =nullptr,const char* =nullptr) {status=code;}
};
#include "../firmware/lampcontroller/LampWeb.h"

int main() {
    AsyncWebServerRequest request;
    assert(LampFormat::root("*/*","curl/8.0")==LampFormat::Text);
    assert(LampFormat::root("text/html","curl/8.0")==LampFormat::Html);
    assert(LampFormat::root("*/*","Mozilla/5.0")==LampFormat::Html);
    assert(LampFormat::root("text/html;q=0,*/*","Mozilla/5.0")!=LampFormat::Html);
    assert(LampFormat::root("text/plain","Mozilla/5.0")==LampFormat::Text);
    assert(LampFormat::root("application/json","Mozilla/5.0")==LampFormat::Json);
    for (const char* accept:{"","*/*","text/plain","application/json","text/html;q=0,*/*",
                            "text/html;q=0.1,text/plain;q=0.9"}) {
        request.accept=accept;
        assert(!LampWeb::serve(&request) && !request.status);
    }
    request.accept="text/html,application/xhtml+xml,*/*;q=0.8";
    for (const char* encoding:{"identity","br","gzip;q=0","*;q=1,gzip;q=0"}) {
        request.encoding=encoding;
        assert(LampWeb::serve(&request) && request.status==406 && !request.bytes);
    }
    for (const char* encoding:{"","gzip, deflate","br, GZip; q=0.7","*;q=0.9"}) {
        request.encoding=encoding;
        assert(LampWeb::serve(&request) && request.status==200);
        assert(request.bytes==LampWeb::payload && request.size==sizeof(LampWeb::payload));
        assert(request.response.headers["Content-Encoding"]=="gzip");
        assert(request.response.headers["Vary"]=="Accept, Accept-Encoding, User-Agent");
        assert(request.response.headers["Cache-Control"]=="no-store");
        assert(request.response.headers["Content-Security-Policy"].find("frame-ancestors 'none'")!=std::string::npos);
    }
}
