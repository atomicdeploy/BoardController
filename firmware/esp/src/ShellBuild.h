#pragma once
#if defined(ARDUINO_ARCH_ESP32) && __has_include(<build/config/esp32s3/LedBackend.h>)
#include <build/config/esp32s3/LedBackend.h>
#endif
#ifndef BOARD_TELNET_SESSIONS
#define BOARD_TELNET_SESSIONS 2
#endif
#ifndef BOARD_SERIAL_SHELL_ENABLED
#define BOARD_SERIAL_SHELL_ENABLED 1
#endif
#ifndef BOARD_TELNET_ENABLED
#define BOARD_TELNET_ENABLED 1
#endif
#ifndef BOARD_SSH_ENABLED
#define BOARD_SSH_ENABLED 0
#endif
#ifndef BOARD_SCP_ENABLED
#define BOARD_SCP_ENABLED 0
#endif
#ifndef BOARD_SFTP_ENABLED
#define BOARD_SFTP_ENABLED 0
#endif
#ifndef BOARD_FTP_ENABLED
#define BOARD_FTP_ENABLED 0
#endif
#if BOARD_SFTP_ENABLED && !BOARD_SSH_ENABLED
#error Native SFTP requires native SSH
#endif
#if BOARD_FTP_ENABLED && !defined(ARDUINO_ARCH_ESP32)
#error Native FTP requires ESP32-S3
#endif
#if BOARD_SCP_ENABLED && !BOARD_SSH_ENABLED
#error Native SCP requires native SSH
#endif
#if BOARD_SSH_ENABLED
#if !defined(ARDUINO_ARCH_ESP32)
#error Native SSH requires ESP32-S3
#endif
#include "../../esp32s3/src/SshTransport.h"
#endif
#if BOARD_SFTP_ENABLED
#include "../../esp32s3/src/SftpSession.h"
#endif
#if BOARD_FTP_ENABLED
#include <Preferences.h>
#include <sys/socket.h>
#include <errno.h>
#include "../../esp32s3/src/FtpSession.h"
#endif
