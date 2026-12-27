#define PROGMEM
#ifdef BOARD_IDENTITY_CUSTOM
#define APP_NAME "Board Keys"
#define APP_TITLE "Keypad controller"
#define APP_ID "atomicdeploy.board.keys"
#endif
#include "ApplicationIdentity.h"
#include <assert.h>
#include <string.h>
int main() {
#ifdef BOARD_IDENTITY_CUSTOM
  assert(strcmp(APP_NAME,"Board Keys")==0 && strcmp(APP_TITLE,"Keypad controller")==0);
  assert(strcmp(APP_ID,"atomicdeploy.board.keys")==0);
#else
  assert(strcmp(APP_NAME,BOARD_TABLE_ENABLED ? "Board Table" : "BoardController")==0);
  assert(strcmp(APP_TITLE,APP_NAME)==0);
#endif
  assert(strncmp(APP_ICON_PNG_BASE64,"iVBOR",5)==0);
  assert(strlen(APP_ICON_PNG_BASE64)<4096);
}
