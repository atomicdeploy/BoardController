#pragma once
#include "../ASA0002E.h"
#include "LampShell.h"
#include "Commands.h"

extern ShellSession SerialShellSession;
void SerialShell_Service(U8 budget = SERIAL_SHELL_SERVICE_BUDGET);
void ShellBroadcastLine(const C8 *str);
U8 CompStr(const C8 *str1, const C8 *str2);
void String_ToShell(ShellSession &session, const C8 *str);
void Number_ToShell(ShellSession &session, S32 number);
void NewLine_ToShell(ShellSession &session, U8 count);
void String_NewLine_ToShell(ShellSession &session, const C8 *str);
void String_Num_NewLine_ToShell(ShellSession &session, const C8 *str, S32 number);
void NumInsertInText_ToShell(ShellSession &session, const C8 *str, S32 number);
void HexNumber_ToShell(ShellSession &session, U32 number);
bool NumberFromString(const C8 *str, S32 *number);

size_t SerialShellWrite(void *context, const U8 *data, size_t size);

inline C8 ToUpper(C8 ch)
{
	return ch >= 'a' && ch <= 'z' ? ch - ('a' - 'A') : ch;
}
