#pragma once
#include "LampFormat.h"
#include <ArduinoJson.h>

namespace LampApi {
using Request=AsyncWebServerRequest;
using namespace LampFormat;
inline Type format(Request* r,Type fallback=Json,bool page=false) {
    return choose(r->header("Accept").c_str(),fallback,page);
}
inline bool supported(Request* r,Type fallback=Json) {
    if (format(r,fallback)!=Unsupported) return true;
    r->send(406,"text/plain","Use application/json or text/plain");
    return false;
}
inline void reply(Request* r,int code,const String& body,Type type) {
    auto* response=r->beginResponse(code,type==Json ? "application/json" : "text/plain; charset=utf-8",body);
    if (!response) { r->send(503); return; }
    response->addHeader("Vary","Accept");
    response->addHeader("Cache-Control","no-store");
    if (code==401) response->addHeader("WWW-Authenticate","Bearer realm=\"" FW_PRODUCT_ID "\"");
    r->send(response);
}
inline void error(Request* r,int code,const char* message) {
    const Type type=format(r);
    // Messages are fixed ASCII literals. Never include request fields.
    reply(r,code,type==Text ? String(message) : String("{\"error\":\"")+message+"\"}",type);
}
inline void state(Request* r,bool read=false) {
    if (format(r,Text)==Json)
        reply(r,200,relayState==HIGH ? "{\"ok\":true,\"state\":\"ON\"}" : "{\"ok\":true,\"state\":\"OFF\"}",Json);
    else reply(r,200,read ? (relayState==HIGH ? "ON":"OFF") : "ok!",Text);
}
inline void diagnostic(Request* r,const String& report) {
    if (!supported(r,Text)) return;
    if (format(r,Text)==Text) { reply(r,200,report,Text); return; }
    JsonDocument doc;
    int pos=0;
    while (pos<int(report.length())) {
        int end=report.indexOf('\n',pos);
        if (end<0) end=report.length();
        const int colon=report.indexOf(": ",pos);
        if (colon>pos && colon<end) {
            String key=report.substring(pos,colon);
            key.replace(' ','_');
            doc[key]=report.substring(colon+2,end);
        } else if (pos<end) doc[pos ? "quality":"value"]=report.substring(pos,end);
        pos=end+1;
    }
    String out;
    if (doc.overflowed() || !out.reserve(measureJson(doc)+1)) {r->send(503);return;}
    serializeJson(doc,out);
    reply(r,200,out,Json);
}

constexpr size_t maxBody=512;
// AsyncWebServer frees _tempObject after the request, including disconnects.
inline void receive(Request* r,uint8_t* data,size_t len,size_t index,size_t total) {
    if (!total || total>maxBody || total!=r->contentLength() || index>total ||
        len>total-index || r->contentType()!="application/json" || !len) return;
    if (!index && !r->_tempObject) r->_tempObject=calloc(total+1,1);
    if (r->_tempObject) memcpy(static_cast<char*>(r->_tempObject)+index,data,len);
}
struct Fields {
    Request* r;
    JsonDocument doc;
    bool json;
    explicit Fields(Request* request):r(request),json(r->contentType()=="application/json"){}
    bool has(const char* key) const {
        return json ? !doc[key].isNull() : r->hasParam(key,true);
    }
    bool parse(std::initializer_list<const char*> keys,const char* optional=nullptr) {
        if (!supported(r)) return false;
        if (!FirmwareTransferHasAuthorization(r)) {error(r,401,"Unauthorized");return false;}
        if (r->contentLength()>maxBody) {error(r,413,"body too large");return false;}
        if (!json && r->contentType()!="application/x-www-form-urlencoded") {
            error(r,415,"use JSON or form data");return false;
        }
        if (json) {
            const char* text=static_cast<const char*>(r->_tempObject);
            if (!text || r->params() || strlen(text)!=r->contentLength() ||
                deserializeJson(doc,text,DeserializationOption::NestingLimit(1)) ||
                !doc.is<JsonObject>() || doc.size()!=keys.size()+size_t(optional && has(optional))) return invalid();
            // The schema is a flat object. Reject duplicate members and trailing data,
            // including trailing objects that a streaming JSON reader would ignore.
            bool quoted=false,escaped=false,done=false;
            size_t members=0;
            for (const char* p=text;*p;++p) {
                if (escaped) {escaped=false;continue;}
                if (quoted && *p=='\\') {escaped=true;continue;}
                if (done && !strchr(" \r\n\t",*p)) return invalid();
                if (*p=='"') quoted=!quoted;
                else if (!quoted) {
                    if (*p==':') ++members;
                    if (*p=='}') done=true;
                    if (*p=='\'' || *p=='/') return invalid();
                }
            }
            if (!done || members!=doc.size()) return invalid();
        } else if (r->params()!=keys.size()+size_t(optional && has(optional))) return invalid();
        if (optional && has(optional)) {
            if (json && !doc[optional].is<const char*>()) return invalid();
            const auto length=json ? doc[optional].as<JsonString>().size() : r->arg(optional).length();
            if (!length || length!=strlen(get(optional).c_str())) return invalid();
        }
        for (auto key:keys) {
            if (json) {
                auto value=doc[key];
                const bool flag=!strcmp(key,"enabled") || !strcmp(key,"active_low");
                const bool number=!strcmp(key,"id") || !strcmp(key,"revision") || !strcmp(key,"pin");
                if (flag ? !value.is<bool>() : number ? !value.is<uint32_t>() : !value.is<const char*>())
                    return invalid();
                if (value.is<const char*>() && value.as<JsonString>().size()!=strlen(value.as<const char*>())) return invalid();
            } else if (!r->hasParam(key,true) || r->arg(key).length()!=strlen(r->arg(key).c_str())) return invalid();
        }
        return true;
    }
    bool invalid() {error(r,400,"invalid fields");return false;}
    String get(const char* key) const {
        if (!json) return r->arg(key);
        if (doc[key].is<bool>()) return doc[key].as<bool>() ? "1" : "0";
        return doc[key].as<String>();
    }
};
}
