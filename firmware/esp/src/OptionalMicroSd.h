#pragma once
// Opt-in only. No pin is assigned or probed in normal production images.
#ifndef BOARD_MICROSD_ENABLED
#define BOARD_MICROSD_ENABLED 0
#endif
#if BOARD_MICROSD_ENABLED
#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Optional SD_MMC storage requires ESP32-S3"
#endif
#if !defined(BOARD_SD_CLK) || !defined(BOARD_SD_CMD) || !defined(BOARD_SD_D0)
#error "Provide reviewed BOARD_SD_CLK, BOARD_SD_CMD and BOARD_SD_D0 pins"
#endif
#include <SD_MMC.h>
namespace BoardStorage {
constexpr bool spare(int pin){return pin==1||pin==2||(pin>=39&&pin<=42);}
static_assert(spare(BOARD_SD_CLK)&&spare(BOARD_SD_CMD)&&spare(BOARD_SD_D0)&&
    BOARD_SD_CLK!=BOARD_SD_CMD&&BOARD_SD_CLK!=BOARD_SD_D0&&BOARD_SD_CMD!=BOARD_SD_D0,
    "SD pins must be distinct and outside current UART/ISP/LED/LCD/Ethernet/USB/memory assignments");
inline bool mount(){return SD_MMC.setPins(BOARD_SD_CLK,BOARD_SD_CMD,BOARD_SD_D0)&&SD_MMC.begin("/sdcard",true,false,10000,3);}
}
#endif
