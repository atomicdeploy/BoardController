#include "Shell.h"
#include "Commands.cpp"
#include "AsyncOTA.h"
#include "AsyncWebServer.h"
#include <time.h>

ShellSession SerialShellSession;
size_t SerialShellWrite(void *, const U8 *data, size_t size)
{
	if (data == nullptr || size == 0)
		return 0;

	return Serial.write(data, size);
}

void SerialShell_Service(U8 budget)
{
	ShellTick(SerialShellSession);
    while (
		budget-- > 0 &&
		SerialShellSession.connected &&
		Serial.available() > 0
	) {
		const int value = Serial.read();
		if (value >= 0)
			ShellService(SerialShellSession, static_cast<U8>(value));
	}
}

U8 CompStr(const C8 *str1, const C8 *str2)
{
	const U8 length = strlen(str2);

	if (strlen(str1) != length)
		return NotOK_;

	for (U8 i = 0; i < length; ++i) {
		if (ToUpper(str1[i]) != ToUpper(str2[i]))
			return NotOK_;
	}

	return OK_;
}

void Number_ToShell(ShellSession &session, S32 number)
{
	C8 digits[12];
	U8 length = 0;
	U32 magnitude;

	if (number < 0) {
		ShellSend(session, '-');
		magnitude = static_cast<U32>(-(number + 1)) + 1;
	} else {
		magnitude = static_cast<U32>(number);
	}

	if (magnitude == 0) {
		ShellSend(session, '0');
		return;
	}

	while (magnitude > 0 && length < sizeof(digits)) {
		digits[length++] = static_cast<C8>('0' + (magnitude % 10));
		magnitude /= 10;
	}

	while (length > 0)
		ShellSend(session, digits[--length]);
}

void NewLine_ToShell(ShellSession &session, U8 count)
{
	while (count-- > 0)
		String_ToShell(session, "\r\n");
}

void String_Num_NewLine_ToShell(
	ShellSession &session,
	const C8 *str,
	S32 number
)
{
	String_ToShell(session, str);
	Number_ToShell(session, number);
	NewLine_ToShell(session, 1);
}

void NumInsertInText_ToShell(
	ShellSession &session,
	const C8 *str,
	S32 number
)
{
	if (str == nullptr)
		return;

	while (*str != Null_) {
		if (*str == '%')
			Number_ToShell(session, number);
		else
			ShellSend(session, static_cast<U8>(*str));

		++str;
	}
}

void HexNumber_ToShell(ShellSession &session, U32 number)
{
	static const C8 hex[] = "0123456789ABCDEF";
	C8 result[10] = {Null_};
	U8 length = 0;

	if (number == 0) {
		result[length++] = '0';
	} else {
		while (number != 0 && length < sizeof(result) - 1) {
			result[length++] = hex[number & 0x0F];
			number >>= 4;
		}
	}

	if ((length % 2) != 0 && length < sizeof(result) - 1)
		result[length++] = '0';

	for (U8 i = 0; i < length / 2; ++i) {
		const C8 ch = result[i];
		result[i] = result[length - i - 1];
		result[length - i - 1] = ch;
	}

	ShellSend(
		session,
		reinterpret_cast<const U8 *>(result),
		length
	);
}


bool NumberFromString(const char *text, S32 *number) {
    if (!text || !number || !*text) return false;
    bool negative = *text == '-';
    if (negative) ++text;
    uint32_t n = 0, limit = negative ? UINT32_C(2147483648) : INT32_MAX;
    bool any = false;
    while (*text) {
        const char c = *text++;
        if (c == ' ' || c == ',' || c == '\t') continue;
        if (c < '0' || c > '9' || n > (limit - (c - '0')) / 10) return false;
        any = true;
        n = n * 10 + (c - '0');
    }
    if (!any) return false;
    *number = n > INT32_MAX ? INT32_MIN : negative ? -S32(n) : S32(n);
    return true;
}

void ShellBroadcastLine(const char *line) {
    ShellWriteEventLine(SerialShellSession, line);
    TelnetBroadcastLine(line);
}

inline bool lampMqttConnected();
static const char *lampShellCloud() {
#if LAMP_MQTT_ENABLED
    return lampMqttConnected() ? "Connected" : "Disconnected";
#else
    return "Not provisioned";
#endif
}

static bool lampShellBusy() { return LampAccess::networkTrial || Update.isRunning() || AsyncOTA.rebootRequired(); }
static bool lampShellRoom(size_t size) {
    // Telnet's bounded output queue uses the second heap. Keep a DRAM
    // reserve for the Wi-Fi stack, request parsing and ordinary line editors.
    const size_t reserve =
#if defined(MMU_IRAM_HEAP)
        4096;
#else
        8500;
#endif
    return ESP.getFreeHeap() >= size + reserve && ESP.getMaxFreeBlockSize() >= size + 64;
}
static uint32_t lampShellEpoch() { return static_cast<uint32_t>(time(nullptr)); }
static const char *lampShellHostname() { return flashSettings.hostname; }
static const char *lampShellSSID(bool ap) { return ap ? flashSettings.ap_ssid : flashSettings.sta_ssid; }
static unsigned lampShellMode() { return unsigned(WiFi.getMode()); }
static bool lampShellApply(ShellSession &s, const char *key, const char *value) {
    if (!s.local() || lampShellBusy()) return false;
    if (!strcasecmp(key,"save")) return Settings_Write();
    if (!strcasecmp(key,"restore")) return Settings_Read();
    if (!strcasecmp(key,"connect")) { WiFi_Setup(); return true; }
    const auto id = getDeviceParameterIdByName(key);
    return id < numParameters && !(DeviceParameters[id].type & FLAG_READONLY) &&
           DeviceParameters[id].set && DeviceParameters[id].set(s, value);
}

static void lampShellArt(ShellSession &s) {
    const char *src = relayState == HIGH ? on_index_content : off_index_content;
    ShellArtwork(s,[&src]() -> uint8_t {
        const uint8_t c=pgm_read_byte(src);
        ++src;
        return c;
    });
}

static void lampShellLegacy(ShellSession &s, const char *command, char *args) {
    if (!strcasecmp(command,"info") || !strcasecmp(command,"/info")) {
        String report=lampInformation(s.local()?F("UART"):F("Telnet"));
        report.replace("\n","\r\n");
        String_NewLine_ToShell(s,report.c_str());
        return;
    }
    if (!strcasecmp(command,"get")) {
        const uint8_t id = getDeviceParameterIdByName(args);
        if (id >= numParameters || !DeviceParameters[id].get) {
            String_NewLine_ToShell(s, "Parameter not found.");
            return;
        }
        // Never allow a diagnostic build option to expose a saved password.
        if (!strcasecmp(args,"Station_Password") || !strcasecmp(args,"AP_Password")) {
            String_NewLine_ToShell(s, "(redacted)");
            return;
        }
        char value[CMD_LEN+1]{}, safe[CMD_LEN+1]{};
        if (!DeviceParameters[id].get(s, value)) { String_NewLine_ToShell(s, "Failed"); return; }
        PortableShell::terminalText(safe, sizeof(safe), value);
        String_NewLine_ToShell(s, safe);
        return;
    }
    if (!strcasecmp(command,"beep") || !strcasecmp(command,"hex")) {
        S32 n=1;
        if ((*args || !strcasecmp(command,"hex")) && !NumberFromString(args,&n)) {
            String_NewLine_ToShell(s,"Invalid number.");
            return;
        }
        if (!strcasecmp(command,"hex")) { HexNumber_ToShell(s,n); NewLine_ToShell(s,1); }
        else {
            const U8 beeps = n < 1 ? 1 : n > 10 ? 10 : U8(n);
            playBeeps(beeps);
            ws.printfAll("beep:%u",beeps);
        }
        return;
    }
    for (const auto &entry : commandMap) {
        if (!strcasecmp(command,entry.command)) {
            entry.function(s,args);
            return;
        }
    }
    String_NewLine_ToShell(s,"Unknown command. Type help.");
}

#include "LampShellRuntime.h"
