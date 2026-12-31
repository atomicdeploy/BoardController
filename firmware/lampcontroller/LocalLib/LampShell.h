#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <new>
#include <initializer_list>
#define PS_EDITOR_CAPACITY 80
#define PS_EDITOR_HISTORY 2
#define PS_EDITOR_UNDO_DEPTH 1
#define PS_EDITOR_PROMPT_BYTES 26
#define PS_EDITOR_SUGGEST_BYTES 24
#define PS_DEVICE_VIEW_MAX_ROWS 10
#define PS_DEVICE_VIEW_DIAGNOSTICS 0
#define PS_DEVICE_VIEW_MATRIX 0
#define PS_DEVICE_VIEW_FRAME_BYTES 16384
#pragma push_macro("count_of")
#undef count_of
#include <firmware/esp/src/portable-shell/portable_device_view.hpp>
#pragma pop_macro("count_of")

#define CMD_LEN PS_EDITOR_CAPACITY
#define SERIAL_SHELL_SERVICE_BUDGET 64

enum ShellTransport : uint8_t { ShellTransport_Serial, ShellTransport_Telnet };
using ShellWriteFunction = size_t (*)(void *, const uint8_t *, size_t);
using ShellCloseFunction = void (*)(void *);
using LampView = PortableShell::DeviceView;

struct LampShellView;
struct ShellSession {
    PortableShell::LineEditor editor;
    LampShellView *panel = nullptr;
    ShellWriteFunction write = nullptr;
    ShellCloseFunction close = nullptr;
    void *context = nullptr;
    ShellTransport transport = ShellTransport_Telnet;
    bool connected = false, color = true, unicode = true, vertical = false;
    bool uppercase = false, alternate = false, pending = false, cr = false;
    bool deniedSecret = false;
    uint8_t width = 80, height = 24, channel = 1;
    LampView::Theme theme = LampView::Default;
    const char *secret = nullptr;
    uint32_t lastInput = 0, observedRevision = 0;
    char *command = nullptr;
    bool local() const { return transport == ShellTransport_Serial; }
    ShellSession() = default;
    ShellSession(const ShellSession &) = delete;
    ShellSession &operator=(const ShellSession &) = delete;
    ~ShellSession();
};

void ShellInitialize(ShellSession &, ShellTransport, ShellWriteFunction, ShellCloseFunction = nullptr, void * = nullptr);
void ShellDisconnect(ShellSession &);
void ShellExit(ShellSession &);
void ShellService(ShellSession &, uint8_t);
void ShellTick(ShellSession &);
void ShellResize(ShellSession &, uint16_t, uint16_t);
void ShellNewPrompt(ShellSession &, bool);
void ShellRedrawPrompt(ShellSession &);
void ShellClearScreen(ShellSession &);
void ShellWriteEventLine(ShellSession &, const char *);
void ShellExecutePrompt(ShellSession &);
void ShellSend(ShellSession &, uint8_t);
void ShellSend(ShellSession &, const uint8_t *, size_t);
void String_ToShell(ShellSession &, const char *);
void String_NewLine_ToShell(ShellSession &, const char *);
void TelnetBroadcastLine(const char *);

template<class ReadByte>
inline void ShellArtwork(ShellSession &s, ReadByte read) {
    uint8_t bytes[96];
    size_t n = 0;
    for (uint8_t c; (c = read()) != 0; ) {
        if (c == '\n') bytes[n++]='\r';
        bytes[n++]=c;
        if (n >= sizeof(bytes)-1) { ShellSend(s, bytes, n); n=0; }
    }
    if (n) ShellSend(s, bytes, n);
}

#if defined(ARDUINO_ARCH_ESP8266)
inline void ShellFlashText(ShellSession &s, const char *flash) {
    uint8_t chunk[64];
    for (size_t left=strlen_P(flash); left;) {
        const size_t n=left > sizeof(chunk) ? sizeof(chunk) : left;
        memcpy_P(chunk,flash,n);
        ShellSend(s,chunk,n);
        flash+=n;
        left-=n;
    }
}
#define LAMP_SHELL_TEXT(session,text) ShellFlashText(session,PSTR(text))
#else
#define LAMP_SHELL_TEXT(session,text) String_ToShell(session,text)
#endif

bool lampShellRead(uint8_t, char *, size_t, uint8_t &, bool &, bool &, bool &);
bool lampShellEdit(uint8_t, uint32_t, const char *, const char *);
bool dispatchLamp(uint8_t, const char *);
uint32_t lampCatalogRevision();
bool configureBuzzer(bool);
bool buzzerEnabled();
