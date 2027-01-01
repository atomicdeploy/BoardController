#pragma once
#include <libraries/BoardCore/src/AccessPolicy.h>

#ifndef BOARD_AUTH_MODE
#define BOARD_AUTH_MODE 1
#endif
#ifndef BOARD_TOKEN_STORAGE
#define BOARD_TOKEN_STORAGE 3
#endif
#ifndef BOARD_OUTPUT_SLOTS
#define BOARD_OUTPUT_SLOTS 4
#endif
static_assert(BOARD_OUTPUT_SLOTS>=1 && BOARD_OUTPUT_SLOTS<=4,"Expected one to four outputs");
static_assert(BOARD_AUTH_MODE>=0 && BOARD_AUTH_MODE<=2,"Invalid access profile");
static_assert(BOARD_TOKEN_STORAGE>=0 && BOARD_TOKEN_STORAGE<=3,"Invalid browser storage policy");

namespace LampAccounts {
using BoardCore::Access::equal;
constexpr uint8_t users=3;
constexpr int absent=-1, guest=-2;
struct User {
    char name[33], password[65], key[65];
};
struct Config {
    uint32_t magic, revision;
    uint8_t telnet, reserved, mqtt, enabled;
    User accounts[users];
    uint8_t padding;
    uint32_t checksum;
};
static_assert(sizeof(Config)==508,"Keep the preferences layout stable");
inline bool validKey(const char* key) {
    const auto n=strlen(key);
    return n>=16 && n<=64 && strspn(key,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.~+/=")==n;
}
inline bool validUser(const User& a) {
    return a.name[32]==0 && a.password[64]==0 && a.key[64]==0 &&
        BoardCore::Access::usernameValid(a.name) && BoardCore::Access::passwordValid(a.password) &&
        (!*a.key || validKey(a.key));
}
inline bool valid(const Config& cfg) {
    if (cfg.reserved>3 || cfg.enabled>1 || cfg.telnet>1 || cfg.mqtt>1 || (cfg.enabled && !cfg.accounts[0].name[0])) return false;
    for (unsigned i=0;i<users;++i) {
        const auto& a=cfg.accounts[i];
        if (!*a.name) continue;
        if (!cfg.enabled || !validUser(a)) return false;
        for (unsigned j=0;j<i;++j) {
            const auto& b=cfg.accounts[j];
            if (equal(a.name,b.name) || (*a.key && equal(a.key,b.key))) return false;
        }
    }
    return true;
}
struct Login {
    char token[33]{};
    uint32_t touched=0;
    bool active(uint32_t now) const {
        return *token && uint32_t(now-touched)<BoardCore::Access::Sessions::kIdleMs;
    }
};
class Directory {
public:
    Config cfg{};
    Login sessions[users]{};
    uint16_t generation=1;
    bool enabled() const { return BOARD_AUTH_MODE && cfg.enabled; }
    int password(const char *user,const char *pass) const {
        for (unsigned i=0;i<users;++i) {
            const auto &a=cfg.accounts[i];
            if (*a.name && equal(a.name,user) && equal(a.password,pass)) return i;
        }
        return absent;
    }
    int lookup(const char* token,uint32_t now,bool touch=true) {
        if (!token || !*token) return absent;
        for (unsigned i=0;i<users;++i) {
            const auto& a=cfg.accounts[i];
            if (!*a.name) continue;
            if (*a.key && equal(a.key,token)) return i;
            auto& login=sessions[i];
            if (!login.active(now)) { login=Login{}; continue; }
            if (equal(login.token,token)) {
                if (touch) login.touched=now;
                return i;
            }
        }
        return absent;
    }
    template<typename Random>
    const char* issue(unsigned i,uint32_t now,Random random) {
        if (i>=users || !*cfg.accounts[i].name) return nullptr;
        if (*cfg.accounts[i].key) return cfg.accounts[i].key;
        auto& login=sessions[i];
        if (!login.active(now)) {
            for (int j=0;j<4;++j)
                snprintf(login.token+8*j,9,"%08lx",static_cast<unsigned long>(random()));
        }
        login.touched=now;
        return login.token;
    }
    void revoke(unsigned i) {
        if (i<users) sessions[i]=Login{};
        ++generation;
    }
    void reset() {
        for (auto& s:sessions) s=Login{};
        ++generation;
    }
};
}
