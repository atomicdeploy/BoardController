#pragma once
// Changing private flash namespaces would hide the installed device's
// host key and provisioning journal during an in-place firmware upgrade.
#ifndef BOARD_STORAGE_PREFIX
#define BOARD_STORAGE_PREFIX board
#endif
#ifndef BOARD_STORAGE_PRODUCT
#define BOARD_STORAGE_PRODUCT boardcontroller
#endif
#define BOARD_STORAGE_TEXT_IMPL(value) #value
#define BOARD_STORAGE_TEXT(value) BOARD_STORAGE_TEXT_IMPL(value)
#define BOARD_NVS(suffix) BOARD_STORAGE_TEXT(BOARD_STORAGE_PREFIX) "-" suffix
