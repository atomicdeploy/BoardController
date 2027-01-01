#pragma once
namespace LampAccess {
inline void json(Request* r, const JsonDocument& doc) {
    String out;
    if(doc.overflowed() || !out.reserve(measureJson(doc)+1)){r->send(503);return;}
    serializeJson(doc,out);
    LampApi::reply(r,200,out,LampFormat::Json);
}
inline bool postFields(Request *r,std::initializer_list<const char*> names) {
    if(r->contentLength()>512 || r->contentType()!="application/x-www-form-urlencoded" ||
       r->params()!=names.size()) return false;
    for (const char* n:names)
        if(!r->hasParam(n,true) || r->arg(n).length()!=strlen(r->arg(n).c_str())) return false;
    return true;
}
inline void cookie(Request* r,const char* token) {
    String body=F("{\"authenticated\":");
    body+=*token ? "true":"false";
    if (*token && (BOARD_TOKEN_STORAGE || r->header("X-Board-Client")=="machine")) {
        body+=F(",\"token\":\""); body+=token; body+='"';
    }
    body+='}';
    auto* response=r->beginResponse(200,"application/json",body);
    if (!response){r->send(503);return;}
    String value=F("BoardSession=");
    value+=token;
    value+=F("; Path=/; HttpOnly; SameSite=Strict; Max-Age=");
    value+=*token ? "1800":"0";
    response->addHeader("Set-Cookie",value);
    response->addHeader("Cache-Control","no-store");
    r->send(response);
}
inline void routes() {
    static const LampRoutes::Entry entries[] = {
        {"/api/auth/info", HTTP_GET,[](Request *r){
            JsonDocument doc;
            doc["ready"]=true;
            doc["available"]=bool(BOARD_AUTH_MODE);
            doc["enabled"]=directory.enabled();
            doc["gate"]=scope();
            if(directory.enabled()) {
                int who=principal(r);
                doc["authenticated"]=who>=0;
                doc["storage"]=storage();
                doc["login"]="/login";
                if(who>=0) doc["username"]=directory.cfg.accounts[who].name;
            }
            json(r,doc);
        }},
#if BOARD_AUTH_MODE
        {"/login", HTTP_POST,[](Request* r){
            if(!directory.enabled()){r->send(404);return;}
            int who=absent;
            if(postFields(r,{"username","password"}))
                who=directory.password(r->arg("username").c_str(),r->arg("password").c_str());
            else if(postFields(r,{"token"})) who=directory.lookup(r->arg("token").c_str(),millis());
            else if(!r->contentLength() && !r->params()) who=principal(r);
            else {LampApi::error(r,400,"invalid login fields");return;}
            if(who<0)who=principal(r);
            if(who<0){LampApi::error(r,401,"check your sign-in details");return;}
            cookie(r,directory.issue(who,millis(),[](){return os_random();}));
        }},
        {"/logout", HTTP_POST,[](Request* r){
            const int who=principal(r);
            if(who>=0) {directory.revoke(who); disconnectPeers=true;}
            cookie(r,"");
        }},
        {"/api/auth", HTTP_GET,[](Request* r){
            JsonDocument doc;
            doc["enabled"]=directory.enabled();
            doc["gate"]=scope();
            doc["owner"]=!directory.enabled() || principal(r)==0;
            auto list=doc["users"].to<JsonArray>();
            if(directory.enabled()) for(unsigned i=0;i<users;++i) {
                const auto& a=directory.cfg.accounts[i];
                if(!*a.name) continue;
                auto user=list.add<JsonObject>();
                user["id"]=i; user["username"]=a.name;
                user["active"]=directory.sessions[i].active(millis());
                user["static"]=bool(*a.key);
            }
            json(r,doc);
        }},
        {"/api/auth", HTTP_POST,[](Request* r){
            if(directory.enabled() && principal(r)!=0){LampApi::error(r,403,"owner required");return;}
            if(!postFields(r,{"action","id","username","password","key"})){
                LampApi::error(r,400,"invalid account fields");return;
            }
            const String action=r->arg("action"), id=r->arg("id");
            if(id.length()!=1 || id[0]<'0' || id[0]>='0'+users){LampApi::error(r,400,"invalid user");return;}
            const unsigned i=id[0]-'0';
            if(action=="revoke" && directory.enabled() && !*directory.cfg.accounts[i].key) {
                directory.revoke(i);disconnectPeers=true;
                r->send(200,"application/json",F("{\"updated\":true}"));return;
            }
            Config next=directory.cfg;
            auto& user=next.accounts[i];
            if(action=="scope" && directory.enabled() && r->arg("key").length()==1 &&
               r->arg("key")[0]>='1' && r->arg("key")[0]<='3') {
                next.reserved=r->arg("key")[0]-'0';
            } else if(action=="disable" && directory.enabled()) {
                next.reserved=0;
                next.enabled=0; memset(next.accounts,0,sizeof(next.accounts));
            } else if(action=="remove" && i && directory.enabled()) user=User{};
            else if(action=="save" && (directory.enabled() || !i)) {
                const String name=r->arg("username"),pass=r->arg("password"),key=r->arg("key");
                if(!BoardCore::Access::usernameValid(name.c_str()) || !BoardCore::Access::passwordValid(pass.c_str()) ||
                    (key.length() && !validKey(key.c_str()))) {
                    LampApi::error(r,400,"check the name, password or optional key");return;
                }
                user=User{};
                name.toCharArray(user.name,sizeof(user.name));pass.toCharArray(user.password,sizeof(user.password));
                key.toCharArray(user.key,sizeof(user.key));next.enabled=1;
            } else {LampApi::error(r,400,"invalid account action");return;}
            if(!valid(next)){LampApi::error(r,409,"account already exists");return;}
            if(!save(next)){LampApi::error(r,503,"could not save preferences");return;}
            dropConnections();
            cookie(r,"");
        }},
#endif
    };
    server->addHandler(new LampRoutes(entries));
}
}
