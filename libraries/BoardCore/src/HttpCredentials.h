#pragma once
#include <stdint.h>
#include <string.h>
#include <strings.h>

// The access scope applies only when credentials have been explicitly enabled.
// Administration, transfers and bidirectional shells normally require both.
#ifndef BOARD_AUTH_SCOPE
#define BOARD_AUTH_SCOPE 3
#endif
static_assert(BOARD_AUTH_SCOPE >= 1 && BOARD_AUTH_SCOPE <= 3,"Use read, write or both");
namespace BoardCore { namespace HttpCredentials {
enum Scope : uint8_t { Read=1, Write=2, Both=3 };
inline bool required(bool enabled,unsigned flags,unsigned operation) {
    return enabled && (flags & operation);
}

// Transport priority is independent of browser storage. Stop at the first
// valid credential, never combine permissions from different identities.
template<class ReadHeader, class Validate>
bool token(ReadHeader header,Validate accept) {
    auto auth=header("Authorization");
    if (!strncasecmp(auth.c_str(),"Bearer ",7) && accept(auth.c_str()+7)) return true;
    for(const auto name:{"X-Session-Key","X-Access-Key","X-Auth-Token"}) {
        const auto value=header(name);
        if(value.length() && accept(value.c_str())) return true;
    }
    const auto cookies=header("Cookie");
    const char* p=cookies.c_str();
    while(*p) {
        p+=strspn(p," \t;");
        const char* end=p+strcspn(p,";");
        const char* last=end;
        while(last>p && (last[-1]==' ' || last[-1]=='\t'))--last;
        if(last-p>13 && last-p<=77 && !memcmp(p,"BoardSession=",13)) {
            char value[65];
            const size_t n=size_t(last-p)-13;
            memcpy(value,p+13,n);value[n]=0;
            if(accept(value))return true;
        }
        p=end;
    }
    return false;
}
} }
