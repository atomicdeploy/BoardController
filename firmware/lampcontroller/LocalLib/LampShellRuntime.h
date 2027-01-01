#pragma once
#ifndef BOARD_OUTPUT_SLOTS
#define BOARD_OUTPUT_SLOTS 4
#endif
#include "LampShell.h"

void ShellSend(ShellSession &s, const uint8_t *p, size_t n) {
    if (s.connected && s.write && p && n) s.write(s.context,p,n);
}
void ShellSend(ShellSession &s,uint8_t c) { ShellSend(s,&c,1); }
void String_ToShell(ShellSession &s,const char *text) {
    if (text) ShellSend(s,reinterpret_cast<const uint8_t *>(text),strlen(text));
}
void String_NewLine_ToShell(ShellSession &s,const char *text) {
    String_ToShell(s,text);
    String_ToShell(s,"\r\n");
}

namespace LampConsole {
using View = LampView;
struct Writer {
    ShellSession &s;
    void operator()(const uint8_t *p,size_t n) const { ShellSend(s,p,n); }
};

// The table emits many individual characters. Pass contiguous chunks to the
// transport without keeping a second screen or a complete frame in RAM.
struct ChunkWriter {
    ShellSession &s;
    uint8_t bytes[128]{};
    size_t used=0;
    uint8_t surface[48]{}, foreground[28]{};
    uint8_t surfaceBytes=0, foregroundBytes=0;
    bool repeatBase=false;
    void flush() {
        finishStyle();
        if (used) ShellSend(s,bytes,used);
        used=0;
    }
    void emit(const uint8_t *p,size_t n) {
        while (n) {
            const size_t count = n < sizeof(bytes)-used ? n : sizeof(bytes)-used;
            memcpy(bytes+used,p,count);
            used+=count;
            p+=count;
            n-=count;
            if (used==sizeof(bytes)) { ShellSend(s,bytes,used); used=0; }
        }
    }
    void finishStyle() {
        if (repeatBase && foregroundBytes) {
            emit(surface,surfaceBytes);
            foregroundBytes=0;
        }
        repeatBase=false;
    }
    // Consecutive rows often select the same background and foreground.
    // Coalesce only complete SGR tokens from the current frame. Any other
    // terminal control invalidates both caches.
    void append(const uint8_t *p,size_t n) {
        if (!n) return;
        if (n>=6 && n<=sizeof(surface) && p[0]==27 && p[1]=='[' && p[n-1]=='m' &&
            !memchr(p+1,27,n-1)) {
            if (p[2]=='0' && p[3]==';') {
                if (surfaceBytes==n && !memcmp(surface,p,n)) { repeatBase=true; return; }
                memcpy(surface,p,n);
                surfaceBytes=n;
                foregroundBytes=0;
                repeatBase=false;
                emit(p,n);
                return;
            }
            if (surfaceBytes && n<=sizeof(foreground) && p[2]=='3' && p[3]=='8' && p[4]==';') {
                repeatBase=false;
                if (foregroundBytes==n && !memcmp(foreground,p,n)) return;
                memcpy(foreground,p,n);
                foregroundBytes=n;
                emit(p,n);
                return;
            }
        }
        finishStyle();
        if (memchr(p,27,n)) surfaceBytes=foregroundBytes=0;
        emit(p,n);
    }
};

inline bool eq(const char *a,const char *b) { return !strcasecmp(a,b); }
inline const char *onOffLabel(bool v) { return v ? "on" : "off"; }
inline int parseBit(const char *value) {
    if (eq(value,"on") || eq(value,"true") || eq(value,"1")) return 1;
    if (eq(value,"off") || eq(value,"false") || eq(value,"0")) return 0;
    return -1;
}
const char *const themes[]={"default","cyan","violet","red","onedark"};
const View::Theme colors[]={View::Default, View::Cyan, View::Violet, View::Red, View::OneDark};
const char *const renderers[]={"ansi","ascii","plain"};
const char *const layouts[]={"horizontal","vertical"};
const char *const commands[]={"get","set","lamp","lamps","art","info","status","beep","buzzer","help",
    "tui","edit","controls","view","theme","layout","history","clear","cls","upper","noupper",
    "echo","hex","exit","save","restore","connect","reboot"};
const char *const fields[]={"Lamp","Hostname","WiFi_Mode","Station_SSID","AP_SSID",
    "Station_Password","AP_Password","Uptime","Firmware_Hash","Build_Date"};

inline const char *themeName(View::Theme t) {
    for (unsigned i=0;i<5;++i) if (colors[i]==t) return themes[i];
    return themes[0];
}
inline bool displayOption(ShellSession &s,const char *key,const char *value) {
    if (eq(key,"view")) {
        if (!eq(value,"plain") && !eq(value,"ascii") && !eq(value,"ansi")) return false;
        s.color=!eq(value,"plain");
        s.unicode=eq(value,"ansi");
    } else if (eq(key,"layout")) {
        if (!eq(value,"vertical") && !eq(value,"horizontal")) return false;
        s.vertical=eq(value,"vertical");
    } else if (eq(key,"theme")) {
        for (unsigned i=0;i<5;++i) if (eq(value,themes[i])) { s.theme=colors[i]; return true; }
        return false;
    } else return false;
    return true;
}
inline const char *secretField(const char *field) {
    return eq(field,fields[5]) ? fields[5] : eq(field,fields[6]) ? fields[6] : nullptr;
}
inline bool changeNetwork(ShellSession &s,const char *key,const char *value) {
    if (!s.local() || lampShellBusy()) return false;
    const size_t n=strlen(value);
    if (secretField(key)) {
        if (n<8 || n>64) return false;
        if (n==64 && strspn(value,"0123456789abcdefABCDEF")!=64) return false;
    } else if (eq(key,"WiFi_Mode")) {
        if (n!=1 || value[0]<'0' || value[0]>'3') return false;
    } else if (eq(key,"Hostname")) {
        if (!n || n>24) return false;
    } else if (eq(key,"AP_SSID") || eq(key,"Station_SSID")) {
        if (!n || n>32) return false;
    } else return false;
    return lampShellApply(s,key,value);
}
inline bool operate(ShellSession &s,uint8_t id,const char *action,uint32_t revision) {
    if (revision!=lampCatalogRevision() || lampShellBusy()) return false;
    if (!s.local() && id!=1 && !eq(action,"get")) return false;
    for (const char *cmd : {"on","off","toggle","get"})
        if (eq(action,cmd)) return dispatchLamp(id,cmd);
    return false;
}
inline bool editChannel(ShellSession &s,uint8_t id,uint32_t revision,const char *key,const char *value) {
    if (!s.local() || lampShellBusy() || !*value || revision!=lampCatalogRevision()) return false;
    for (const char *field : {"name","pin","enabled","active_low","body_color"}) {
        if (!eq(key,field)) continue;
        if (eq(key,"enabled") || eq(key,"active_low")) {
            int v=parseBit(value);
            if (v<0) return false;
            value=v ? "1" : "0";
        }
        return lampShellEdit(id,revision,field,value);
    }
    return false;
}
inline void help(ShellSession &s) {
    LAMP_SHELL_TEXT(s,"Rayan Lamp\r\n"
        "  get Lamp  |  set Lamp ON|OFF  |  status  |  art\r\n"
        "  lamps  |  lamp ID get  |  beep [1..10]  |  buzzer\r\n"
        "  tui / edit / controls    Tab pages, Enter edit, F2 dialog, Esc back\r\n"
        "  view ansi|ascii|plain    layout horizontal|vertical\r\n"
        "  theme default|cyan|violet|red|onedark\r\n"
        "  info  history  clear  echo  hex  upper  noupper  exit\r\n");
    if (s.local()) LAMP_SHELL_TEXT(s,
        "  lamp ID on|off|toggle  |  buzzer on|off\r\n"
        "  lamp ID name|pin|enabled|active_low|body_color VALUE\r\n"
        "  get/set Hostname WiFi_Mode Station_SSID AP_SSID\r\n"
        "  set Station_Password or AP_Password then type at the masked prompt\r\n"
        "  save  restore  connect  reboot\r\n");
    else LAMP_SHELL_TEXT(s,"  Settings and expansion controls require physical UART.\r\n");
}
}

struct LampShellView {
    LampView view;
    LampView::Snapshot snapshot{};
    LampView::Row rows[PS_DEVICE_VIEW_MAX_ROWS]{};
    char name[33]{}, number[16]{}, clock[16]{};
    uint32_t revision=0;

    LampView::Row &add(const char *label,const char *key,const char *value,bool editable=false,
                       LampView::Kind kind=LampView::Text,const char *category="") {
        auto &row=rows[snapshot.rowCount++];
        row=LampView::Row(label,key,value,editable,LampConsole::secretField(key)!=nullptr);
        row.kind=kind;
        row.category=category;
        return row;
    }
    template<size_t N> void choices(LampView::Row &row,const char *const (&options)[N]) {
        row.kind=LampView::Choice;
        row.choices=options;
        row.choiceCount=N;
    }
    void observe(ShellSession &s) {
        using namespace LampConsole;
        snapshot.title=s.local() ? "Rayan Lamp / UART" : "Rayan Lamp / Telnet";
        snapshot.rows=rows;
        snapshot.rowCount=0;
        snapshot.columns=s.width;
        snapshot.lines=s.height;
        snapshot.unicode=s.unicode;
        snapshot.terminalSettings=true;
#if defined(BOARD_LAMPCONTROLLER)
        snapshot.cloudSettings=bool(LAMP_MQTT_ENABLED);
        snapshot.clockSettings=!BOARD_LAN_ONLY;
#else
        snapshot.cloudSettings=snapshot.clockSettings=true;
#endif
        const bool write=s.local() && !lampShellBusy();
        if (view.page()==View::Network) {
            static const char *const modes[]={"0","1","2","3"};
            add("Hostname","Hostname",lampShellHostname(),write,View::Text,"Wi-Fi");
            choices(add("Mode","WiFi_Mode",modes[lampShellMode()&3],write),modes);
            add("Station SSID","Station_SSID",lampShellSSID(false),write);
            add("Station password","Station_Password","",write);
            add("AP SSID","AP_SSID",lampShellSSID(true),write);
            add("AP password","AP_Password","",write);
            add("Save settings","save","off",write,View::Toggle,"Persistence");
        } else if (view.page()==View::TerminalPage) {
            choices(add("Renderer","view",renderers[!s.color?2:s.unicode?0:1],true),renderers);
            choices(add("Palette","theme",themeName(s.theme),true),themes);
            choices(add("Tab layout","layout",layouts[s.vertical],true),layouts);
            add("Tabs in table","tabs",onOffLabel(view.tabsInsideTable()),true,View::Toggle);
            add("Border titles","titles",onOffLabel(view.sectionBorderTitles()),true,View::Toggle);
            add("True color","color",onOffLabel(view.trueColor()),true,View::Toggle);
            add("Category column","groups",onOffLabel(view.groupLayout()==View::CategoryColumn),true,View::Toggle);
        } else if (view.page()==View::Cloud) {
            add("Native MQTT","mqtt",lampShellCloud());
            add("Clock","sync",lampShellEpoch()>1700000000U ? "Synchronized" : "Waiting");
            add("Transport","tls","TLS 1.2 required");
        } else if (view.page()==View::Clock) {
            snprintf(number,sizeof(number),"%lu",static_cast<unsigned long>(millis()/1000U));
            snprintf(clock,sizeof(clock),"%lu",static_cast<unsigned long>(lampShellEpoch()));
            add("Uptime (seconds)","uptime",number);
            add("UTC epoch","epoch",lampShellEpoch()>1700000000U ? clock : "Waiting");
        } else {
            static const char *const ids[]={"1","2","3","4"};
            static const char *const pins[]={"12","13","14"};
            uint8_t pin=0;
            bool enabled=false, low=false, state=false;
            if (BOARD_OUTPUT_SLOTS>1) {
                auto& field=add("Channel","channel",ids[s.channel-1],true,View::Choice,"Lamp");
                choices(field,ids);
                field.choiceCount=BOARD_OUTPUT_SLOTS;
            }
            if (!lampShellRead(s.channel,name,sizeof(name),pin,enabled,low,state)) return;
            const bool expansion=write && s.channel>1 && !state;
            add("Power","power",onOffLabel(state),enabled && (write || s.channel==1) && !lampShellBusy(),View::Toggle,"Lamp");
            add("Name","name",name,write,View::Text,"Lamp");
            add("Enabled","enabled",onOffLabel(enabled),expansion,View::Toggle,"Wiring");
            auto &gpio=add("GPIO","pin",pin>=12 && pin<=14 ? pins[pin-12] : "5",expansion,View::Text,"Wiring");
            if (s.channel>1) choices(gpio,pins);
            add("Active low","active_low",onOffLabel(low),expansion,View::Toggle,"Wiring");
            add("Buzzer","buzzer",onOffLabel(buzzerEnabled()),write,View::Toggle,"Device");
            snprintf(number,sizeof(number),"%lu",static_cast<unsigned long>(lampCatalogRevision()));
            add("Revision","revision",number);
        }
    }
    void styles(ShellSession &s) {
        view.setTheme(s.theme);
        view.setTabLayout(s.vertical ? LampView::VerticalTabs : LampView::HorizontalTabs);
        view.setAnsi(s.color);
        view.setSynchronizedOutput(s.color);
    }
    void apply(ShellSession &s,const LampView::Action &a) {
        using namespace LampConsole;
        const char *key=a.key, *v=a.value;
        const int flag=parseBit(v);
        bool ok=false, staged=false;
        if (displayOption(s,key,v)) { styles(s); ok=true; }
        else if (eq(key,"channel") && v[0]>='1' && v[0]<='0'+BOARD_OUTPUT_SLOTS && !v[1]) { s.channel=v[0]-'0'; ok=true; }
        else if (eq(key,"power") && flag>=0) ok=operate(s,s.channel,onOffLabel(flag),revision);
        else if (eq(key,"tabs") && flag>=0) { view.setTabsInsideTable(flag); ok=true; }
        else if (eq(key,"titles") && flag>=0) { view.setSectionBorderTitles(flag); ok=true; }
        else if (eq(key,"color") && flag>=0) { view.setTrueColor(flag); ok=true; }
        else if (eq(key,"groups") && flag>=0) { view.setGroupLayout(flag ? View::CategoryColumn : View::SectionRows); ok=true; }
        else if (s.local() && !lampShellBusy()) {
            if (eq(key,"save")) ok=flag==1 && lampShellApply(s,"save","");
            else if (eq(key,"buzzer")) ok=flag>=0 && configureBuzzer(flag);
            else if (view.page()==View::Network) staged=ok=changeNetwork(s,key,v);
            else ok=editChannel(s,s.channel,revision,key,v);
        }
        view.feedback(staged ? "Changed. Select Save settings to persist." : ok ? "Applied" : "Rejected. Refresh and check settings.");
    }
    void paint(ShellSession &s) {
        observe(s);
        if (!view.editing()) revision=lampCatalogRevision();
        LampConsole::ChunkWriter out{s};
        view.render(snapshot,[&out](const uint8_t *p,size_t n){ out.append(p,n); });
        out.flush();
    }
};

ShellSession::~ShellSession() {
    delete panel;
}

void ShellDisconnect(ShellSession &s) {
    s.connected=false;
    delete s.panel;
    s.panel=nullptr;
    s.secret=nullptr;
    s.editor.reset();
    s.command=nullptr;
}
void ShellInitialize(ShellSession &s,ShellTransport transport,ShellWriteFunction write,
                     ShellCloseFunction close,void *context) {
    s.~ShellSession();
    new (&s) ShellSession;
    s.transport=transport;
    s.context=context;
    s.write=write;
    s.close=close;
    s.connected=true;
    s.lastInput=millis();
    s.editor.setEcho(true);
    s.editor.setPrompt(lampShellHostname());
}
void ShellExit(ShellSession &s) {
    if (s.close) s.close(s.context);
}
void ShellClearScreen(ShellSession &s) { PortableShell::Terminal::clear(LampConsole::Writer{s},s.color); }
void ShellNewPrompt(ShellSession &s,bool clear) {
    if (!s.connected || s.panel || s.secret) return;
    if (clear) ShellClearScreen(s);
    s.editor.clear();
    s.editor.setEcho(true);
    s.editor.setUpper(s.uppercase);
    s.editor.setTheme(s.theme);
    s.editor.setPrompt(lampShellHostname(),s.color);
    s.editor.prompt(LampConsole::Writer{s});
    s.observedRevision=lampCatalogRevision();
}
void ShellRedrawPrompt(ShellSession &s) {
    if (s.connected && !s.panel && !s.secret) s.editor.redraw(LampConsole::Writer{s});
}
void ShellResize(ShellSession &s,uint16_t width,uint16_t height) {
    if (!width || !height) return;
    s.width=width>108?108:width;
    s.height=height>26?26:height;
    if (s.panel) s.pending=true;
}
void ShellWriteEventLine(ShellSession &s,const char *line) {
    if (!s.connected || !line || s.secret) return;
    if (s.panel) {
        if (!s.panel->view.editing()) { s.panel->view.invalidate(); s.pending=true; }
    } else s.editor.redrawEvent(line,LampConsole::Writer{s});
}

namespace LampConsole {
void leave(ShellSession &s) {
    s.panel->view.end(Writer{s});
    if (s.alternate) String_ToShell(s,"\033[?1049l");
    delete s.panel;
    s.panel=nullptr;
    s.pending=s.alternate=false;
    ShellNewPrompt(s,false);
}
void panelInput(ShellSession &s,uint8_t ch,bool flush=false) {
    auto &panel=*s.panel;
    LampView::Action a;
    panel.observe(s);
    if (flush) panel.view.flushEscape(a);
    else panel.view.feed(ch,panel.snapshot,a);
    if (a.type==LampView::Action::Exit) { leave(s); return; }
    if (a.type==LampView::Action::Set) panel.apply(s,a);
    if (a.type==LampView::Action::Refresh) panel.view.invalidate();
    s.pending=true;
}
void beginSecret(ShellSession &s,const char *field) {
    s.editor.clear();
    s.editor.setEcho(false);
    s.editor.setUpper(false);
    s.secret=field;
    s.deniedSecret=!s.local();
    String_ToShell(s,s.local() ? "Password (Ctrl+C cancels) > " : "Physical UART required. Enter to dismiss > ");
}
void endSecret(ShellSession &s) {
    s.secret=nullptr;
    s.deniedSecret=false;
    s.editor.clear();
    ShellNewPrompt(s,false);
}
void completion(ShellSession &s,bool tab) {
    const char *line=s.editor.line();
    const bool set=!strncasecmp(line,"set ",4), get=!strncasecmp(line,"get ",4);
    if (strchr(line,' ') && ((!get && !set) || strchr(line+4,' '))) return;
    const size_t start=get||set ? 4 : 0;
    const auto *options=start ? fields : commands;
    const size_t count=start ? (set ? (s.local()?7:1) : 10) :
        (sizeof(commands)/sizeof(*commands) - (s.local()?0:4));
    auto option=[options](size_t i){return options[i];};
    if (tab) s.editor.complete(start,count,option,Writer{s});
    else s.editor.suggest(start,count,option,Writer{s});
}
void channelLine(ShellSession &s,uint8_t id) {
    char name[33]{}, safe[33]{}, line[92]{};
    bool enabled=false, low=false, state=false;
    uint8_t pin=0;
    if (!lampShellRead(id,name,sizeof(name),pin,enabled,low,state)) return;
    PortableShell::terminalText(safe,sizeof(safe),name);
    snprintf(line,sizeof(line),"%u  %s  GPIO%u  %s  %s",unsigned(id),safe,unsigned(pin),
             low ? "active low" : "active high",enabled ? state ? "ON":"OFF" : "disabled");
    String_NewLine_ToShell(s,line);
}
char *split(char *text) {
    while (*text && *text!=' ') ++text;
    if (*text) *text++=0;
    return text;
}
}

void ShellExecutePrompt(ShellSession &s) {
    using namespace LampConsole;
    char *command=s.command;
    char *args=split(command);
    if (!*command) return;
    auto answer=[&s](bool ok){ String_NewLine_ToShell(s,ok?"Success":"Rejected. Refresh and check settings."); };
    if (eq(command,"tui") || eq(command,"controls") || eq(command,"edit")) {
        if (!lampShellRoom(sizeof(LampShellView)) || !(s.panel=new (std::nothrow) LampShellView)) {
            String_NewLine_ToShell(s,"Low memory. Use the line editor.");
            return;
        }
        s.panel->view.begin(s.color);
        s.panel->styles(s);
        s.panel->revision=lampCatalogRevision();
        s.alternate=s.color;
        if (s.alternate) String_ToShell(s,"\033[?1049h");
        s.pending=true;
    } else if (eq(command,"help") || eq(command,"?")) help(s);
    else if (eq(command,"history")) s.editor.printHistory(Writer{s});
    else if (eq(command,"art")) lampShellArt(s);
    else if (eq(command,"lamps")) { for (uint8_t id=1;id<=BOARD_OUTPUT_SLOTS;++id) channelLine(s,id); }
    else if (eq(command,"lamp")) {
        char *op=split(args), *value=split(op);
        if (!args[0] || args[1] || args[0]<'1' || args[0]>'0'+BOARD_OUTPUT_SLOTS) { answer(false); return; }
        uint8_t id=args[0]-'0';
        if (!*op || eq(op,"get")) channelLine(s,id);
        else if (*value) answer(editChannel(s,id,s.observedRevision,op,value));
        else answer(operate(s,id,op,s.observedRevision));
    } else if (eq(command,"theme") || eq(command,"view") || eq(command,"layout")) answer(displayOption(s,command,args));
    else if (eq(command,"upper") || eq(command,"noupper")) s.uppercase=eq(command,"upper");
    else if (eq(command,"exit")) ShellExit(s);
    else if (eq(command,"clear") || eq(command,"cls")) ShellClearScreen(s);
    else if (eq(command,"set")) {
        char *value=split(args);
        if (const char *password=secretField(args)) {
            if (!*value) beginSecret(s,password);
            else answer(false);
        } else if (eq(args,"Lamp")) {
            if (!eq(value,"on") && !eq(value,"off")) { answer(false); return; }
            answer(operate(s,1,value,s.observedRevision));
        } else if (!s.local()) String_NewLine_ToShell(s,"Physical UART required.");
        else answer(changeNetwork(s,args,value));
    } else if (eq(command,"buzzer") && *args) {
        int flag=parseBit(args);
        answer(s.local() && !lampShellBusy() && flag>=0 && configureBuzzer(flag));
    } else if (eq(command,"save") || eq(command,"restore") || eq(command,"connect") || eq(command,"reboot")) {
        if (!s.local() || lampShellBusy()) String_NewLine_ToShell(s,"Physical UART required and updates must be idle.");
        else lampShellLegacy(s,command,args);
    } else lampShellLegacy(s,command,args);
}

void ShellService(ShellSession &s,uint8_t ch) {
    using namespace LampConsole;
    using Editor=PortableShell::LineEditor;
    if (!s.connected) return;
    s.lastInput=millis();
    if (s.cr && (ch=='\n' || ch==0)) { s.cr=false; return; }
    s.cr=ch=='\r';
    if (s.panel) { panelInput(s,ch); return; }
    const size_t previous=strlen(s.editor.line());
    const auto event=s.editor.feed(ch,Writer{s});
    const char *line=s.editor.line();
    if (s.secret) {
        if (event==Editor::Submit) {
            if (s.deniedSecret) String_NewLine_ToShell(s,"Password unchanged.");
            else String_NewLine_ToShell(s,changeNetwork(s,s.secret,line)
                ? "Changed. Use save to persist." : "Password rejected.");
            endSecret(s);
        } else if (event==Editor::Cancel || event==Editor::Close || event==Editor::TooLong) {
            String_NewLine_ToShell(s,"Password unchanged.");
            endSecret(s);
        } else {
            const size_t current=strlen(line);
            for (size_t i=previous;i<current;++i) ShellSend(s,'*');
            for (size_t i=current;i<previous;++i) String_ToShell(s,"\b \b");
        }
        return;
    }
    if (event==Editor::Submit) {
        const size_t n=strlen(line);
        if (!strncasecmp(line,"get ",4) || eq(line,"status") || eq(line,"lamps") ||
            eq(line,"help") || eq(line,"tui")) s.editor.remember(true);
        char scratch[CMD_LEN+1];
        memcpy(scratch,line,n+1);
        s.command=scratch;
        s.editor.clear();
        ShellExecutePrompt(s);
        s.command=nullptr;
        ps_secure_clear(scratch,sizeof(scratch));
        ShellNewPrompt(s,false);
        return;
    }
    if (event==Editor::Close) { ShellExit(s); ShellNewPrompt(s,false); return; }
    if (event==Editor::Cancel || event==Editor::TooLong) {
        if (event==Editor::TooLong) String_NewLine_ToShell(s,"Command too long.");
        ShellNewPrompt(s,false);
        return;
    }
    completion(s,event==Editor::Complete);
    // Transition before receiving a single byte of a password, including when
    // completion has supplied the final property delimiter.
    if (!strncasecmp(line,"set ",4)) {
        for (const char *field:{fields[5],fields[6]}) {
            const size_t n=strlen(field);
            if (!strncasecmp(line+4,field,n) && line[4+n]==' ') {
                String_ToShell(s,"\r\n");
                beginSecret(s,field);
                break;
            }
        }
    }
}

void ShellTick(ShellSession &s) {
    using namespace LampConsole;
    if (!s.connected) return;
    const uint32_t idle=millis()-s.lastInput;
    if (s.secret && idle>=60000) {
        String_NewLine_ToShell(s,"\r\nPassword entry expired.");
        endSecret(s);
    }
    if (!s.panel) return;
    if (idle>=300000 || (s.panel->view.editing() && idle>=60000)) { leave(s); return; }
    if (s.panel->view.escapePending() && idle>=40) panelInput(s,0,true);
    if (s.panel && s.pending) {
        s.pending=false;
        s.panel->paint(s);
    }
}
