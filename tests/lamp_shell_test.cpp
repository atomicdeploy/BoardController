#include <cassert>
#include <cstring>
#include <string>
#include <fstream>
#include <iostream>
#include "firmware/lampcontroller/LocalLib/LampShell.h"

static uint32_t now=1000, revision=0;
static bool busy=false, spaceAvailable=true, lamp=false, buzzer=true;
static std::string label="Main", change;
static unsigned writes=0, changes=0, legacyWrites=0;
static uint32_t millis(){return now;}
static bool lampShellBusy(){return busy;}
static bool lampShellRoom(size_t){return spaceAvailable;}
static uint32_t lampShellEpoch(){return 1800000000U;}
static const char *lampShellCloud(){return "Not provisioned";}
static const char *lampShellHostname(){return "rayanlamp";}
static const char *lampShellSSID(bool ap){return ap?"Setup":"Demo Wi-Fi";}
static unsigned lampShellMode(){return 1;}
uint32_t lampCatalogRevision(){return revision;}
bool lampShellRead(uint8_t id,char *name,size_t n,uint8_t &pin,bool &enabled,bool &low,bool &state){
    if (!id || id>4) return false;
    snprintf(name,n,"%s",id==1?label.c_str():"Expansion");
    pin=id==1?5:id+10; enabled=id==1; low=false; state=enabled&&lamp;
    return true;
}
bool lampShellEdit(uint8_t id,uint32_t expected,const char *field,const char *value){
    if (expected!=revision || !id || id>4) return false;
    if (!strcmp(field,"name")) label=value;
    ++revision; ++changes; return true;
}
bool dispatchLamp(uint8_t id,const char *action){
    if (id!=1) return false;
    if (!strcmp(action,"get")) return true;
    lamp=!strcmp(action,"toggle")?!lamp:!strcmp(action,"on");
    ++writes; return true;
}
bool configureBuzzer(bool enabled){buzzer=enabled; ++writes; return true;}
bool buzzerEnabled(){return buzzer;}
static bool lampShellApply(ShellSession &s,const char *field,const char *value){
    assert(s.local() && !busy);
    change=std::string(field)+"="+value;
    ++writes; return true;
}
static void lampShellLegacy(ShellSession &s,const char *cmd,char *args){
    if (!strcasecmp(cmd,"get") && !strcasecmp(args,"Lamp")) String_NewLine_ToShell(s,lamp?"ON":"OFF");
    if (!strcasecmp(cmd,"save") || !strcasecmp(cmd,"connect") || !strcasecmp(cmd,"restore") ||
        !strcasecmp(cmd,"reboot")) {assert(s.local());++legacyWrites;}
}
static void lampShellArt(ShellSession &s){
    std::ifstream file("firmware/lampcontroller/LocalLib/AsyncWebServer.h");
    const std::string source((std::istreambuf_iterator<char>(file)),{});
    const std::string marker=std::string("const char ")+(lamp?"on":"off")+
        "_index_content[] PROGMEM = R\"rawliteral(";
    auto start=source.find(marker); assert(start!=std::string::npos);
    start+=marker.size();
    const auto end=source.find(")rawliteral\"",start); assert(end!=std::string::npos);
    auto picture=source.substr(start,end-start)+"\n";
    const char *p=picture.c_str();
    ShellArtwork(s,[&p](){return uint8_t(*p++);});
}
#include "firmware/lampcontroller/LocalLib/LampShellRuntime.h"

static std::string outputPath;
struct Fixture {
    std::string bytes;
    ShellSession s;
    explicit Fixture(ShellTransport transport=ShellTransport_Serial) {
        ShellInitialize(s,transport,[](void *ctx,const uint8_t *p,size_t n){
            static_cast<Fixture *>(ctx)->bytes.append(reinterpret_cast<const char *>(p),n);
            return n;
        },nullptr,this);
        ShellNewPrompt(s,false);
    }
    void input(const char *text){
        for (;*text;++text) ShellService(s,uint8_t(*text));
        ShellTick(s);
    }
    void save(const char *name) {
        if (outputPath.empty()) return;
        std::ofstream out(outputPath+"/"+name+".ansi",std::ios::binary);
        out << bytes;
        assert(out.good());
    }
};
int main(int argc,char **argv){
    if (argc>1) outputPath=argv[1];
    Fixture uart, remote(ShellTransport_Telnet), other(ShellTransport_Telnet);
    Fixture intro;
    intro.save("first-prompt");
    intro.input("help\r");
    intro.save("help");
    intro.input("art\r");
    intro.save("banner");
    intro.bytes.clear();
    intro.input("art\r");
    intro.save("art-off");
    remote.input("get Lamp\r\n");
    assert(remote.bytes.find("OFF\r\n")!=std::string::npos);
    remote.input("set Lamp ON\r\n");
    assert(lamp && writes==1);
    intro.bytes.clear();
    intro.input("art\r");
    intro.save("art-on");
    other.input("get Lamp\r\n");
    assert(other.bytes.find("ON\r\n")!=std::string::npos);
    remote.input("set Hostname changed\rsave\rrestore\rreboot\rconnect\rbuzzer off\rlamp 2 name West\rlamp 1 name Bad\r");
    assert(changes==0 && writes==1 && !legacyWrites && buzzer);
    remote.input("set AP_Password Hidden-1234\rhistory\r");
    assert(writes==1 && remote.bytes.find("Hidden-1234")==std::string::npos);
    uart.input("set Station_Password\r\nHidden-1234");
    assert(uart.s.secret);
    ShellWriteEventLine(uart.s,"pending");
    assert(uart.bytes.find("Hidden-1234")==std::string::npos && uart.bytes.find("***********")!=std::string::npos);
    uart.save("password");
    uart.input("\r\nhistory\r");
    assert(change=="Station_Password=Hidden-1234" && writes==2 && !uart.s.secret);
    assert(uart.bytes.find("Hidden-1234")==std::string::npos);
    uart.input("set AP_Password Longer-9999\r");
    assert(change=="AP_Password=Longer-9999" && writes==3);
    uart.input("set Station_Password\rNever-save\003");
    assert(!uart.s.secret && writes==3);
    uart.input("set AP_Pass\t");
    assert(uart.s.secret);
    now+=60001; ShellTick(uart.s);
    assert(!uart.s.secret && writes==3);
    uart.input("set AP_Password bad\r");
    assert(writes==3);
    busy=true;
    uart.input("save\rbuzzer off\rlamp 1 toggle\rset WiFi_Mode 3\r");
    assert(!legacyWrites && writes==3);
    busy=false;
    uart.input("lamp 1 name Desk\r");
    assert(label=="Desk" && changes==1);
    uart.input("lamp 1 name Outdated"); ++revision;
    uart.input("\r");
    assert(label=="Desk" && changes==1);
    uart.input("save\r");
    assert(legacyWrites==1);
    spaceAvailable=false;
    uart.input("edit\r");
    assert(!uart.s.panel);
    spaceAvailable=true;
    Fixture view;
    view.input("tui\r\n");
    assert(view.s.panel && view.bytes.find("Power")!=std::string::npos);
    std::cout << "session=" << sizeof(ShellSession) << " view=" << sizeof(LampShellView)
              << " initial=" << view.bytes.size() << "\n";
    view.save("device");
    view.input("\t");
    assert(view.s.panel->view.page()==LampView::Network);
    view.save("network");
    view.input("\033[B\033[B\033[B\r");
    if(!view.s.panel->view.editing()) return 6;
    view.input("Hidden-1234");
    assert(view.bytes.find("Hidden-1234")==std::string::npos);
    view.save("network-password");
    view.input("\r");
    assert(change=="Station_Password=Hidden-1234");
    view.input("\t");
    assert(view.s.panel->view.page()==LampView::TerminalPage);
    view.save("terminal");
    view.input("\t");
    assert(view.s.panel->view.page()==LampView::Cloud);
    view.save("cloud");
    view.input("\t");
    assert(view.s.panel->view.page()==LampView::Clock);
    view.save("clock");
    view.input("\033"); now+=41; ShellTick(view.s);
    assert(!view.s.panel);
    const auto previousRevision=revision;
    Fixture configure;
    configure.input("edit\r\033[B ");
    assert(!lamp);
    configure.input("\033[B\r\025Office");
    assert(configure.s.panel->view.editing() && label=="Desk");
    ++revision;
    configure.input("\r");
    assert(label=="Desk");
    configure.input("\r\025Office\r");
    assert(label=="Office");
    configure.input("\033[H+\033[B ");
    assert(configure.s.channel==2 && !lamp);
    const unsigned before=writes;
    configure.input("\t\033[B\033[B\033[B\rNotSaved");
    assert(configure.s.panel->view.editing());
    now+=60001; ShellTick(configure.s);
    assert(!configure.s.panel && before==writes && configure.bytes.find("NotSaved")==std::string::npos);
    configure.input("set Station_Password\rHidden-6543");
    ShellDisconnect(configure.s);
    assert(!configure.s.secret && !configure.s.editor.line()[0] && before==writes);
    label="Desk"; lamp=true; revision=previousRevision;
    for(const char *renderer: {"ansi","ascii","plain"}){
        Fixture f(ShellTransport_Telnet);
        f.input((std::string("view ")+renderer+"\rtheme cyan\rlayout vertical\r").c_str());
        f.bytes.clear();
        f.input("controls\r");
        assert(f.s.panel && f.bytes.find("Channel")!=std::string::npos);
        if (!strcmp(renderer,"plain")) assert(f.bytes.find('\033')==std::string::npos);
        std::cout << renderer << " frame=" << f.bytes.size() << "\n";
        f.save(renderer);
        f.input("\t");
        for(unsigned i=0;i<f.s.panel->snapshot.rowCount;++i) assert(!f.s.panel->rows[i].editable);
        f.input("\003");
        assert(!f.s.panel);
    }
    ShellDisconnect(uart.s);
    assert(!uart.s.editor.historySize() && !uart.s.editor.line()[0]);
    size_t maximum=0;
    for (const char *theme: {"default","cyan","onedark","violet","red"}) {
        for (const char *layout: {"horizontal","vertical"}) {
            Fixture frame(ShellTransport_Telnet);
            ShellResize(frame.s,108,26);
            frame.input((std::string("theme ")+theme+"\rlayout "+layout+"\r").c_str());
            for(const char *action: {"tui\r","\033OQ","\003","\t","\t","\r","\003","\t","\t"}){
                frame.bytes.clear();
                frame.input(action);
                maximum=std::max(maximum,frame.bytes.size());
            }
        }
    }
    std::cout << "max test frame=" << maximum << "\n";
    assert(maximum<=10240);
    std::cout << "Lamp shell command, isolation, credential and renderer fixtures passed\n";
}
