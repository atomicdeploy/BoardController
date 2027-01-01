#include <cassert>
#include "../firmware/lampcontroller/LampCatalog.h"

int main() {
    using namespace LampCatalog;
    auto r=defaults();
    assert(valid(r));
    assert(!setBody(r,0,"plum") && !setBody(r,count,"red"));
    assert(setBody(r,0,"red") && valid(r) && !strcmp(finishes[r.body[0]],"red"));
    assert(r.body[1]==0);
    r.body[1]=255;
    assert(!valid(r));
    r.body[1]=0;
    assert(r.lamps[0].enabled && r.lamps[0].pin==5 && r.revision==0);
    for (unsigned i=1;i<count;++i) {
        assert(!r.lamps[i].enabled);
        r.lamps[i].enabled=true;
        r.lamps[i].activeLow=i%2;
        assert(valid(r));
    }
    for (unsigned pin=0;pin<=255;pin++) {
        auto other=r;
        other.lamps[1].pin=pin;
        assert(valid(other)==(pin==12));
        other=r;
        other.lamps[0].pin=pin;
        assert(valid(other)==(pin==5));
    }
    auto next=r;
    next.lamps[0].enabled=0;
    assert(!valid(next));
    next=r;
    next.lamps[0].activeLow=1;
    assert(!valid(next));
    assert(validName(u8"چراغ اصلی"));
    assert(validName("12345678901234567890123456789012"));
    const char* invalid[]={""," lamp","lamp ","\n","123456789012345678901234567890123",
                           "\x80","\xc0\x80","\xed\xa0\x80","\xf4\x90\x80\x80",
                           "\xf0\x80\x80\x80","\xff","\xe2\x82"};
    for (auto s:invalid) assert(!validName(s));
    bool states[count]={true,true,false,false};
    next=r;
    strcpy(next.lamps[1].name,"North");
    assert(mayEdit(r,next,states));
    next.lamps[1].enabled=0;
    assert(!mayEdit(r,next,states));
    states[1]=false;
    assert(mayEdit(r,next,states));
    r.revision=UINT32_MAX;
    assert(!mayEdit(r,next,states));
    bool value=false;
    assert(action(true,"off",value) && !value);
    assert(action(false,"on",value) && value);
    assert(action(false,"toggle",value) && value);
    assert(action(true,"get",value) && value);
    assert(!action(false,nullptr,value) && !action(false,"extra",value));
}
