#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include "firmware/lampcontroller/LampAccounts.h"

int main(){
    using namespace LampAccounts;
    Directory d;
    assert(!d.enabled() && !*d.cfg.accounts[0].key);
    assert(d.lookup("",0)==absent);
    assert(d.password("","")==absent);
    d.cfg.enabled=1;
    assert(!valid(d.cfg));
    auto& owner=d.cfg.accounts[0];
    strcpy(owner.name,"owner");
    strcpy(owner.password,"sample-credential");
    assert(valid(d.cfg));
    assert(d.password("owner","sample-credential")==0);
    assert(d.password("owner","bad")==absent);
    assert(d.password("missing","sample-credential")==absent);
    uint32_t seq=0;
    auto random=[&](){return ++seq;};
    const uint32_t clock=UINT32_MAX-40;
    const std::string first=d.issue(0,clock,random);
    assert(first.size()==32);
    assert(d.lookup(first.c_str(),8)==0);
    assert(d.issue(0,10,random)==first);
    assert(d.lookup("wrong",11)==absent);
    assert(d.lookup(first.c_str(),10+BoardCore::Access::Sessions::kIdleMs)==absent);
    std::string next=d.issue(0,1800020,random);
    assert(next!=first);
    d.revoke(0);
    assert(d.lookup(next.c_str(),1800021)==absent);
    auto& machine=d.cfg.accounts[1];
    strcpy(machine.name,"bridge");
    strcpy(machine.password,"sample-machine");
    strcpy(machine.key,"fixture-machine-key");
    assert(valid(d.cfg));
    assert(d.lookup(machine.key,0)==1);
    assert(d.password(machine.name,machine.password)==1);
    assert(!strcmp(machine.key,d.issue(1,80,random)));
    assert(d.lookup(machine.key,UINT32_MAX)==1);
    strcpy(owner.key,machine.key);
    assert(!valid(d.cfg));
    *owner.key=0;
    strcpy(machine.name,"owner");
    assert(!valid(d.cfg));
    strcpy(machine.name,"bridge");
    strcpy(machine.key,"bad guest token ;");
    assert(!valid(d.cfg));
    machine=User{};
    assert(valid(d.cfg));
    next=d.issue(0,90,random);
    d.reset();
    assert(d.lookup(next.c_str(),100)==absent);
    d.cfg.enabled=0;
    assert(!valid(d.cfg));
    d.cfg.accounts[0]=User{};
    assert(valid(d.cfg));
    puts("PASS opt-in accounts, reusable tokens, ownership, expiry, wraparound and revocation");
}
