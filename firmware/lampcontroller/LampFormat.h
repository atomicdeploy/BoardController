#pragma once
#include <stddef.h>
#include <initializer_list>
#include <string.h>
#include <strings.h>

namespace LampFormat {
enum Type { Unsupported, Text, Json, Html };
struct Preference {
    int quality=-1, specificity=-1;
    void consider(int weight,int rank) {
        if (rank>specificity || (rank==specificity && weight>quality)) {
            quality=weight;
            specificity=rank;
        }
    }
};
inline bool equal(const char* a,const char* b,const char* token) {
    return size_t(b-a)==strlen(token) && !strncasecmp(a,token,b-a);
}
inline const char* skip(const char* p,const char* end) {
    while (p<end && (*p==' ' || *p=='\t')) ++p;
    return p;
}
inline const char* trim(const char* start,const char* end) {
    while (end>start && (end[-1]==' ' || end[-1]=='\t')) --end;
    return end;
}
inline int quality(const char* p,const char* end) {
    if (p>=end || (*p!='0' && *p!='1')) return 0;
    int result=(*p++-'0')*1000;
    if (p==end) return result;
    if (*p++!='.' || end-p>3) return 0;
    for (int digit=100;p<end;++p,digit/=10) {
        if (*p<'0' || *p>'9') return 0;
        result+=digit*(*p-'0');
    }
    return result<=1000 ? result : 0;
}
// Accept explicit exclusions before falling back to less specific wildcards.
inline Type choose(const char* header,Type fallback,bool page=false) {
    if (!header || !*header) return fallback;
    if (strlen(header)>512) return Unsupported;
    Preference prefs[4];
    for (const char* start=header;*start;) {
        const char* end=start+strcspn(start,",");
        const char* item=skip(start,end);
        const char* delim=item+strcspn(item,";,");
        const char* mimeEnd=trim(item,delim);
        int q=1000;
        while (delim<end) {
            const char* p=skip(delim+1,end);
            delim=p+strcspn(p,";,");
            if (delim-p>=2 && (p[0]=='q'||p[0]=='Q') && p[1]=='=')
                q=quality(p+2,trim(p+2,delim));
        }
        if (equal(item,mimeEnd,"*/*")) {
            for (auto type:{Text,Json,Html}) prefs[type].consider(q,0);
        } else if (equal(item,mimeEnd,"text/*")) {
            prefs[Text].consider(q,1); prefs[Html].consider(q,1);
        } else if (equal(item,mimeEnd,"application/*")) prefs[Json].consider(q,1);
        else if (equal(item,mimeEnd,"application/json")) prefs[Json].consider(q,2);
        else if (equal(item,mimeEnd,"text/plain")) prefs[Text].consider(q,2);
        else if (equal(item,mimeEnd,"text/html")) prefs[Html].consider(q,2);
        start=*end ? end+1 : end;
    }
    Type winner=fallback;
    for (auto type:{Html,Json,Text}) {
        if (type==Html && !page) continue;
        const auto& a=prefs[type];
        const auto& b=prefs[winner];
        if (a.quality>b.quality || (a.quality==b.quality && a.specificity>b.specificity))
            winner=type;
    }
    return prefs[winner].quality>0 ? winner : Unsupported;
}

#ifdef _WIN32
// MinGW does not provide the libc case-insensitive substring search.
inline const char* strcasestr(const char* text,const char* term) {
    const size_t n=strlen(term);
    for (;*text;++text) if (!strncasecmp(text,term,n)) return text;
    return n ? nullptr : text;
}
#endif
inline Type root(const char* accept,const char* agent) {
    const bool browser=agent && (!strncmp(agent,"Mozilla/",8) || !strncmp(agent,"Opera/",6));
    const auto type=choose(accept,browser?Html:Text,true);
    if(type==Html && !browser && (!accept || !strcasestr(accept,"text/html")))
        return choose(accept,Text,false);
    return type;
}
}
