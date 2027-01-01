#include "Telnet.h"
#include "Shell.h"
#include <ESP8266mDNS.h>
#include <lwip/tcp.h>
#include <new>
#if defined(MMU_IRAM_HEAP)
#include <umm_malloc/umm_heap_select.h>
#endif

EscapeCodes ansi;

namespace LampTelnet {
constexpr U16 port = 23;
constexpr U8 peerCount = 2;
constexpr U8 readBudget = 64;
constexpr U16 queueLimit = 10240;
constexpr U32 heapFloor = 4096;
constexpr U32 idleLimit = 30UL * 60UL * 1000UL;
constexpr U32 stallLimit = 30000;
static WiFiServer server(port);
static bool listening;

using Parser = PortableShell::TelnetParser;

// Coalesce individual keystrokes, allocating extra blocks only during
// bursts. Keep partial writes in order and isolate slow readers.
struct Block {
    static constexpr size_t capacity = 256;
    // The alternate heap only supports aligned word loads and stores.
    // Volatile prevents the compiler from narrowing accesses to fields.
    Block *volatile next = nullptr;
    volatile uint32_t sent = 0, used = 0;
    volatile uint32_t words[capacity / sizeof(uint32_t)];

    static Block *allocate() {
#if defined(MMU_IRAM_HEAP)
        {
            HeapSelectIram iram;
            if (ESP.getFreeHeap() > sizeof(Block) + 512) {
                if (auto *block = new(std::nothrow) Block) return block;
            }
        }
#endif
        return ESP.getFreeHeap() > heapFloor + sizeof(Block)
            ? new(std::nothrow) Block : nullptr;
    }

    void append(const U8 *data, size_t count) {
        uint32_t pos = used;
        while (count) {
            const size_t index = pos / 4, offset = pos % 4;
            const size_t n = count < 4 - offset ? count : 4 - offset;
            uint32_t packed = offset ? words[index] : 0;
            memcpy(reinterpret_cast<U8 *>(&packed) + offset, data, n);
            words[index] = packed;
            pos += n;
            data += n;
            count -= n;
        }
        used = pos;
    }

    size_t transmit(WiFiClient &socket, size_t count) const {
        // A partial TCP write may resume in the middle of a word. Keep
        // all byte accesses, including those inside lwIP, in normal RAM.
        uint32_t scratch[capacity / sizeof(uint32_t)];
        const uint32_t start = sent;
        const size_t offset = start % 4;
        const size_t n = (offset + count + 3) / 4;
        for (size_t i = 0; i < n; ++i) scratch[i] = words[start / 4 + i];
        return socket.write(reinterpret_cast<const U8 *>(scratch) + offset, count);
    }
};
static_assert(alignof(Block) >= 4, "Telnet queue must be word-aligned");

struct Peer {
    WiFiClient socket;
    ShellSession shell{};
    Parser parser;
    U32 lastRead = 0, lastDrain = 0;
    U16 queued = 0;
    bool closing = false, fault = false;
    Block *head = nullptr, *tail = nullptr;

    ~Peer() {
        ShellDisconnect(shell);
        while (head) {
            Block *old = head;
            head = head->next;
            delete old;
        }
        socket.stop(1);
    }

    bool append(const U8 *data, size_t count) {
        if (fault || closing || !count) return false;
        while (count) {
            // A full renderer frame can exceed the TCP window. Hand off
            // complete blocks first so a fast terminal reuses its buffer.
            if (tail && tail->used == Block::capacity) drain();
            if (fault || queued == queueLimit) {
                fault = true;
                return false;
            }
            if (!queued) lastDrain = millis();
            if (!tail || tail->used == Block::capacity) {
                auto *block = Block::allocate();
                if (!block) {
                    fault = true;
                    return false;
                }
                if (tail) tail->next = block;
                else head = block;
                tail = block;
            }
            const size_t space = Block::capacity - tail->used;
            const size_t remaining = queueLimit - queued;
            const size_t room = space < remaining ? space : remaining;
            const size_t n = count < room ? count : room;
            tail->append(data, n);
            queued += n;
            count -= n;
            data += n;
        }
        return true;
    }

    void drain() {
        for (U8 budget = 3; budget && queued && !fault; --budget) {
            const int room = socket.availableForWrite();
            if (room <= 0) break;
            const int left = head->used - head->sent;
            const size_t count = left < room ? left : room;
            const size_t sent = head->transmit(socket, count);
            if (!sent) break;
            if (sent > count) { fault = true; break; }
            lastDrain = millis();
            head->sent = head->sent + sent;
            queued -= sent;
            if (head->sent == head->used) {
                if (head == tail) {
                    head->used = 0;
                    head->sent = 0;
                }
                else {
                    Block *old = head;
                    head = head->next;
                    delete old;
                }
            }
            if (sent != count) break;
        }
    }

    static size_t writeShell(void *context, const U8 *data, size_t size) {
        Peer &peer = *static_cast<Peer *>(context);
        if (!data || !size) return 0;
        // User output must quote IAC. Telnet negotiations bypass this path.
        const U8 escaped[] = {255,255};
        size_t start = 0;
        for (size_t i=0; i<size; ++i) {
            if (data[i] != 255) continue;
            if (i != start && !peer.append(data + start, i - start)) return 0;
            if (!peer.append(escaped, sizeof(escaped))) return 0;
            start = i + 1;
        }
        if (start != size && !peer.append(data + start, size - start)) return 0;
        return size;
    }

    static void closeShell(void *context) {
        // Wait until the dispatcher returns before releasing its session.
        static_cast<Peer *>(context)->closing = true;
    }

#if defined(BOARD_LAMPCONTROLLER) && BOARD_AUTH_MODE
    int8_t account=LampAccounts::guest;
    uint16_t generation=0;
    char loginName[33]{}, entry[65]{};
    uint8_t used=0;
    bool enteringPassword=false,skipLF=false;
    void readLogin(uint8_t c) {
        if(skipLF && (c=='\n' || c==0)){skipLF=false;return;}
        skipLF=c=='\r';
        if(c==8 || c==127) {
            if(used){entry[--used]=0;String_ToShell(shell,"\b \b");}
        } else if(c=='\r' || c=='\n') {
            if(!enteringPassword) {
                if(used>32){closing=true;return;}
                strcpy(loginName,entry);enteringPassword=true;
                String_ToShell(shell,"\r\nPassword: ");
            } else {
                auto& directory=LampAccess::directory;
                account=*loginName ? directory.password(loginName,entry):directory.lookup(entry,millis());
                if(account<0) {String_ToShell(shell,"\r\nSign-in failed\r\n");closing=true;}
                else {directory.issue(account,millis(),[](){return os_random();});welcome();}
            }
            memset(entry,0,sizeof(entry));used=0;
        } else if(c>=32 && c<127 && used<64) {
            entry[used++]=c;
            const uint8_t echo=enteringPassword ? '*':c;
            append(&echo,1);
        }
    }
#endif
    void input(U8 ch) {
#if defined(BOARD_LAMPCONTROLLER) && BOARD_AUTH_MODE
        if (account==LampAccounts::absent) {readLogin(ch);return;}
        if (!LampAccess::validSocket(account,generation,true)){closing=true;return;}
#endif
        ShellService(shell,ch);
    }
    void begin(WiFiClient &client) {
        socket = client;
        socket.setNoDelay(true);
        socket.setTimeout(2);
        lastRead = millis();
        ShellInitialize(shell, ShellTransport_Telnet, writeShell, closeShell, this);
        parser.greet([this](const U8 *p, size_t n){ append(p,n); });
#if defined(BOARD_LAMPCONTROLLER) && BOARD_AUTH_MODE
        generation=LampAccess::directory.generation;
        if(LampAccess::directory.enabled()) {
            account=LampAccounts::absent;
            String_ToShell(shell,"Username: ");
            return;
        }
#endif
        welcome();
    }
    void welcome() {
        ShellClearScreen(shell);
        String_ToShell(shell, ansi.setFG(ANSI_BRIGHT_GREEN).c_str());
        const String welcome = "Welcome " + socket.remoteIP().toString() + " to " + WiFi.hostname() + "!";
        String_NewLine_ToShell(shell, welcome.c_str());
        String_ToShell(shell, ansi.reset().c_str());
        ShellNewPrompt(shell, false);
    }

    bool service() {
#if defined(BOARD_LAMPCONTROLLER) && BOARD_AUTH_MODE
        if(account!=LampAccounts::absent && !LampAccess::validSocket(account,generation)) return false;
#endif
        const U32 now = millis();
        if (!socket.connected() || fault || U32(now-lastRead) >= idleLimit ||
            (queued && U32(now-lastDrain) >= stallLimit)) return false;
        drain();
        if (closing || fault) return !fault && queued;
        if (queued) return true;
        // Read only what this peer can service. Never discard fast input
        // sent in the same TCP segment as the first negotiation.
        for (U8 budget = readBudget; budget && !fault && !closing &&
             queued < 512 && socket.available(); --budget) {
            const int byte = socket.read();
            if (byte < 0) break;
            lastRead = millis();
            const U16 columns = parser.columns(), rows = parser.rows();
            parser.feed(static_cast<U8>(byte),
                [this](const U8 *p,size_t n){ append(p,n); },
                [this](U8 ch){ input(ch); });
            if (columns != parser.columns() || rows != parser.rows())
                ShellResize(shell,parser.columns(),parser.rows());
        }
        if (!queued && !fault && !closing) ShellTick(shell);
        drain();
        return !fault && (!closing || queued);
    }
};

static Peer *peers[peerCount]{};

static void release(Peer *&slot) {
    Peer *old = slot;
    slot = nullptr;
    delete old;
}

static void acceptOne() {
    WiFiClient client = server.accept();
    if (!client.connected()) { client.stop(1); return; }
    for (Peer *&slot : peers) {
        if (slot) continue;
        if (ESP.getFreeHeap() <= heapFloor + sizeof(Peer) + sizeof(Block)) break;
        auto *peer = new(std::nothrow) Peer;
        if (!peer) break;
        peer->begin(client);
        slot = peer;
        return;
    }
    // A third client must never replace a connected client, even when
    // they share an address behind the same NAT.
    static const char busy[] = "Shell busy. Try again later.\r\n";
    client.setTimeout(2);
    if (client.availableForWrite() >= static_cast<int>(sizeof(busy)-1))
        client.write(reinterpret_cast<const U8 *>(busy), sizeof(busy)-1);
    client.stop(1);
}
} // namespace LampTelnet

void TelnetBroadcastLine(const char *line) {
    for (auto *peer : LampTelnet::peers) {
#if defined(BOARD_LAMPCONTROLLER) && BOARD_AUTH_MODE
        if (peer && !LampAccess::validSocket(peer->account,peer->generation)) continue;
#endif
        if (peer && !peer->closing && !peer->fault)
            ShellWriteEventLine(peer->shell,line);
    }
}

bool Telnet_Setup() {
    if (LampTelnet::listening) return true;
    LampTelnet::server.begin(LampTelnet::port, LampTelnet::peerCount);
    LampTelnet::listening = LampTelnet::server.status() == LISTEN;
    if (LampTelnet::listening) MDNS.addService("telnet", "tcp", LampTelnet::port);
    return LampTelnet::listening;
}

void Telnet_End() {
    LampTelnet::server.stop();
    while (LampTelnet::server.hasClient()) LampTelnet::server.accept().stop(1);
    for (auto *&peer : LampTelnet::peers) LampTelnet::release(peer);
    if (LampTelnet::listening) MDNS.removeService("telnet");
    LampTelnet::listening = false;
}

void Telnet_Service() {
    if (WiFi.status() != WL_CONNECTED && !WiFi.softAPIP().isSet()) {
        if (LampTelnet::listening) Telnet_End();
        return;
    }
    if (!LampTelnet::listening && !Telnet_Setup()) return;
    for (auto *&peer : LampTelnet::peers)
        if (peer && !peer->service()) LampTelnet::release(peer);
    if (LampTelnet::server.hasClient()) LampTelnet::acceptOne();
}
