// ****************************************************************************************
// NABU-LIB RETRONET PLUGINS
//
// DJ Sures (c) 2026
// https://nabu.ca
//
// Last updated on v2026.12.07.00
//
// Get latest copy and examples from: https://github.com/DJSures/NABU-LIB
//
// Talk to Internet Adapter plugins. A plugin is a dll that adds new commands to the
// Internet Adapter. Each plugin has a 16-bit id; after pl_begin(id) everything you write
// and read is that plugin's own protocol, documented by the plugin's author.
//
// If the adapter doesn't have the plugin it downloads it from nabu.ca, so the FIRST
// pl_getStatus() for a plugin can take a few seconds. Plugins the adapter already has are
// answered at once.
//
// IMPORTANT
// ---------
// 1. Call pl_isSupported() BEFORE any other pl_ function. An Internet Adapter older than
//    PL_MIN_IA_VERSION does not answer the plugin command (0xF2) and the NABU would hang.
// 2. Call pl_getStatus() for your plugin and check for PL_OK before pl_begin(). If the
//    plugin isn't available the adapter ignores the request and never answers it.
//
// Typical flow
// ------------
//   if (!pl_isSupported())                              -> tell the user to update their adapter
//   if (pl_getStatus(MY_PLUGIN, &ver) != PL_OK)         -> plugin not available
//
//   pl_focusInterrupts();
//   pl_begin(MY_PLUGIN);
//   hcca_writeByte(...);  ... hcca_readByte();          -> the plugin's own protocol
//   pl_restoreInterrupts();
//
// Example: the sample "Echo" plugin, id 0x0001, ping command 0x00 answers 0x55
//
//   pl_focusInterrupts();
//   pl_begin(0x0001);
//   hcca_writeByte(0x00);
//   uint8_t pong = hcca_readByte();     // 0x55
//   pl_restoreInterrupts();
//
// Include this after NABU-LIB.h. It can be included together with the other RetroNET headers.
//
// Full wire protocol: retronetPluginsManual.md in the Internet Adapter repository.
// **********************************************************************************************

// **********************************************************************************************
// FUNCTION INDEX
// --------------
// bool     pl_isSupported()
//            True when the adapter is at least PL_MIN_IA_VERSION. Call it FIRST.
//
// uint8_t  pl_getStatus(uint16_t pluginId, PlVersion *version)                    [may download]
//            PL_OK when the plugin is ready to use, or one of PL_ERR_*. Downloads and loads
//            the plugin if the adapter doesn't have it yet. version (out, may be NULL): the
//            plugin's version, zeros unless PL_OK.
//
// void     pl_getName(uint16_t pluginId, uint8_t *name)
//            name (PL_NAME_SIZE bytes, out): the plugin's name, NUL terminated. Empty when
//            the plugin isn't available.
//
// void     pl_begin(uint16_t pluginId)
//            Starts a request to a plugin: sends 0xF2 and the id. Write the plugin's command
//            and read its answer with the hcca_ functions straight after.
//
// void     pl_focusInterrupts() / pl_restoreInterrupts()
//            Wrap each request: only the HCCA receive interrupt is enabled while talking to
//            the adapter. pl_getStatus() and pl_getName() do this themselves.
// **********************************************************************************************

#ifndef RETRONET_PLUGIN_H
#define RETRONET_PLUGIN_H

#include <stdbool.h>
#include <stdlib.h>
#include "NABU-LIB.h"

// **************************************************************************
// Configuration
// **************************************************************************

// The minimum Internet Adapter version that understands the plugin command.
// Define your own value before including this file to override it.
#ifndef PL_MIN_IA_VERSION
#define PL_MIN_IA_VERSION "2026.12.07.00"
#endif

// **************************************************************************
// Result codes (pl_getStatus)
// **************************************************************************

#define PL_OK                   0x00  // ready to use
#define PL_ERR_NOT_FOUND        0x01  // not installed, and nabu.ca doesn't have it
#define PL_ERR_LOAD_FAILED      0x02  // installed but broken (see the adapter's log)
#define PL_ERR_DISABLED         0x03  // the user turned plugins off in the adapter's settings
#define PL_ERR_NEEDS_NEWER_IA   0x04  // the plugin needs a newer Internet Adapter
#define PL_ERR_DOWNLOAD_FAILED  0x05  // couldn't download it (no internet?); try again later

// **************************************************************************
// Limits and types
// **************************************************************************

#define PL_NAME_SIZE            32    // pl_getName buffer: 31 characters + NUL

typedef struct {

  uint16_t major;
  uint16_t minor;
  uint16_t build;
  uint16_t revision;
} PlVersion;

// **************************************************************************
// Internal helpers
// **************************************************************************

#define _PL_CMD          0xf2
#define _PL_MANAGER_ID   0x0000
#define _PL_MGR_STATUS   0x00
#define _PL_MGR_NAME     0x01

uint8_t _pl_TmpOriginalInterrupt = 0;

// Temporarily allow only the HCCA receive interrupt while we talk to the adapter.
// hcca_writeByte sets the transmit interrupt itself.
void pl_focusInterrupts() {

  NABU_DisableInterrupts();

  _pl_TmpOriginalInterrupt = ayRead(IOPORTA);

  ayWrite(IOPORTA, INT_MASK_HCCARX);
}

// Put back whatever interrupts were enabled before pl_focusInterrupts().
void pl_restoreInterrupts() {

  ayWrite(IOPORTA, _pl_TmpOriginalInterrupt);

  NABU_EnableInterrupts();
}

// Starts a request to a plugin: 0xF2, then the id (little-endian).
void pl_begin(uint16_t pluginId) {

  hcca_writeByte(_PL_CMD);

  hcca_writeUInt16(pluginId);
}

// **************************************************************************
// Functions
// **************************************************************************

// -----------------------------------------------------------
// True when the Internet Adapter understands plugins. Asks the
// adapter for its version through IA Control (0xBA 0x16), which
// every adapter since 2024 answers.
// -----------------------------------------------------------
bool pl_isSupported() {

  uint8_t version[14];
  const char *minVersion = PL_MIN_IA_VERSION;

  memset(version, 0x00, sizeof(version));

  pl_focusInterrupts();

  // IA Control: get adapter version
  hcca_writeByte(0xba);

  hcca_writeByte(0x16);

  uint8_t len = hcca_readByte();

  // The adapter clips the version to 13 characters; read anything extra and drop it
  for (uint8_t i = 0; i < len; i++) {

    uint8_t c = hcca_readByte();

    if (i < 13)
      version[i] = c;
  }

  pl_restoreInterrupts();

  // Plain string compare of up to 13 characters. Versions are zero-padded dates
  // (yyyy.mm.dd.bb) so a string compare is also a version compare.
  for (uint8_t i = 0; i < 13; i++) {

    if (minVersion[i] == 0x00)
      return true;

    if (version[i] > (uint8_t)minVersion[i])
      return true;

    if (version[i] < (uint8_t)minVersion[i])
      return false;
  }

  return true;
}

// -----------------------------------------------------------
// Asks the adapter for a plugin, downloading and loading it if
// needed. Returns PL_OK or one of PL_ERR_*. version may be NULL.
// The first call for a plugin the adapter doesn't have can take
// a few seconds while it downloads.
// -----------------------------------------------------------
uint8_t pl_getStatus(uint16_t pluginId, PlVersion *version) {

  pl_focusInterrupts();

  pl_begin(_PL_MANAGER_ID);

  hcca_writeByte(_PL_MGR_STATUS);

  hcca_writeUInt16(pluginId);

  // Always 9 bytes: status, then major / minor / build / revision
  uint8_t  status   = hcca_readByte();
  uint16_t major    = hcca_readUInt16();
  uint16_t minor    = hcca_readUInt16();
  uint16_t build    = hcca_readUInt16();
  uint16_t revision = hcca_readUInt16();

  pl_restoreInterrupts();

  if (version != NULL) {

    version->major    = major;
    version->minor    = minor;
    version->build    = build;
    version->revision = revision;
  }

  return status;
}

// -----------------------------------------------------------
// Gets a plugin's name. name must be PL_NAME_SIZE bytes. Empty
// when the plugin isn't available.
// -----------------------------------------------------------
void pl_getName(uint16_t pluginId, uint8_t *name) {

  pl_focusInterrupts();

  pl_begin(_PL_MANAGER_ID);

  hcca_writeByte(_PL_MGR_NAME);

  hcca_writeUInt16(pluginId);

  uint8_t len = hcca_readByte();

  // The adapter sends at most 31 characters; clip anyway so a buffer overrun is impossible
  for (uint8_t i = 0; i < len; i++) {

    uint8_t c = hcca_readByte();

    if (i < PL_NAME_SIZE - 1)
      name[i] = c;
  }

  name[len < PL_NAME_SIZE - 1 ? len : PL_NAME_SIZE - 1] = 0x00;

  pl_restoreInterrupts();
}

#endif
