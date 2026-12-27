#pragma once
#include <stdint.h>
#if defined(ARDUINO_ARCH_ESP32) && __has_include(<build/config/esp32s3/LedBackend.h>)
#include <build/config/esp32s3/LedBackend.h>
#endif
// A single business program; effects/diagnostics remain presentation services.
#ifndef BOARD_GAME_MODE
#define BOARD_GAME_MODE 1
#endif
#if BOARD_GAME_MODE != 1 && BOARD_GAME_MODE != 2
#error "BOARD_GAME_MODE must select table-selection (1) or first-wins (2)"
#endif
#define BOARD_TABLE_SELECTION (BOARD_GAME_MODE == 1)
#define BOARD_FIRST_WINS_ENABLED (BOARD_GAME_MODE == 2)
#ifndef BOARD_BOARD_SNAKE
#define BOARD_BOARD_SNAKE 0
#endif
#if BOARD_BOARD_SNAKE && !BOARD_TABLE_SELECTION
#error "Board Snake is excluded from first-wins/keycontroller builds"
#endif
#define BOARD_SNAKE_ENABLED (BOARD_TABLE_SELECTION && BOARD_BOARD_SNAKE)
namespace BoardCore { namespace GameRole {
constexpr uint8_t mode = BOARD_GAME_MODE;
constexpr const char *name = BOARD_TABLE_SELECTION ? "table-selection" : "first-wins";
constexpr bool accepts(uint8_t value) { return value == mode; }
// Each first-wins box has illumination followed by its indicator ring.
constexpr uint8_t players = 9;
constexpr uint8_t groupsPerPlayer = 2;
constexpr uint8_t pixelsPerGroup = BOARD_TABLE_SELECTION ? 6 : 12;
constexpr uint8_t ledGroups = BOARD_TABLE_SELECTION ? 80 : players * groupsPerPlayer;
constexpr uint16_t pixels = uint16_t(ledGroups) * pixelsPerGroup;
} }
