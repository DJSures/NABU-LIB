// ****************************************************************************************
// RetroNET Plugin Demo
//
// DJ Sures (c) 2026
// https://nabu.ca
//
// Shows what an Internet Adapter plugin can do for a NABU. The plugin (id 0x0001, source in
// the plugin folder) is a C# program running inside the Internet Adapter on the PC. The
// adapter downloads it from nabu.ca the first time this program asks for it.
//
//   - FRACTAL TOUR: flies into famous places in the Mandelbrot set. The PC does millions of
//     calculations per frame, fits them to the TMS9918's 2 colours per 8 pixels, and even
//     draws the caption. The NABU just copies 512 bytes per tile row into VRAM.
//   - FRACTAL EXPLORER: steer with the arrows or joystick, zoom with Z and X
//   - TODAY IN HISTORY / RANDOM WIKIPEDIA ARTICLE: the plugin fetches Wikipedia in the
//     background while the NABU shows a spinner, then the NABU reads it line by line
//   - THE PC BEHIND YOUR NABU: facts about the PC, counters shared by every NABU on the
//     adapter, and how long a NABU would need to draw your last fractal itself
//   - HOW IT WORKS: sends the plugin's simplest commands and shows the bytes going each way
//
// Needs Internet Adapter v2026.12.07.00 or newer with plugins turned on (the default).
// Uses RetroNET-Plugin.h from NABU-LIB.
// ****************************************************************************************

#define BIN_TYPE BIN_HOMEBREW
#define FONT_STANDARD
#define DISABLE_CURSOR

#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include "../../NABULIB/patterns.h"
#include "../../NABULIB/NABU-LIB.h"
#include "../../NABULIB/RetroNET-Plugin.h"

// z88dk's +nabu start-up has its own HCCA buffers, which NABU-LIB doesn't use
#pragma output CLIB_RXBUF_SIZE=0
#pragma output CLIB_TXBUF_SIZE=0

// **************************************************************************
// The plugin and its commands (everything after pl_begin)
// **************************************************************************

#define PLUGIN_ID     0x0001

#define CMD_PING      0x00    // -> 0x55
#define CMD_TIME      0x02    // -> year u16, month, day, hour, minute, second
#define CMD_COUNTER   0x03    // -> count u16
#define CMD_VIEW      0x10    // action u8 -> zoom u8, place u8
#define CMD_ROW       0x11    // row u8 -> 256 pattern bytes, 256 colour bytes
#define CMD_WEB       0x20    // what u8 -> 1
#define CMD_STATUS    0x21    // -> 0 working, 1 ready, 2 failed
#define CMD_LINES     0x22    // -> count u16
#define CMD_LINE      0x23    // index u16 -> len u8, len bytes
#define CMD_PCINFO    0x30    // -> 1

// CMD_VIEW actions
#define VIEW_HOME     0
#define VIEW_LEFT     1
#define VIEW_RIGHT    2
#define VIEW_UP       3
#define VIEW_DOWN     4
#define VIEW_IN       5
#define VIEW_OUT      6
#define VIEW_TOUR     7
#define VIEW_TITLE    8

// CMD_WEB kinds
#define WEB_TODAY     0
#define WEB_RANDOM    1

// **************************************************************************
// Screen
// **************************************************************************

// NABU keyboard codes
#define KEY_RIGHT     0xE0
#define KEY_LEFT      0xE1
#define KEY_UP        0xE2
#define KEY_DOWN      0xE3
#define KEY_ESC       0x1B
#define KEY_SPACE     0x20

// Graphics II VRAM (the MSX .SC2 layout set by vdp_initMSXMode)
#define VRAM_PATTERNS 0x0000
#define VRAM_NAMES    0x1800
#define VRAM_SPRATTR  0x1B00
#define VRAM_COLORS   0x2000
#define VRAM_SPRPAT   0x3800

// Text viewer
#define TEXT_ROWS     22      // rows 0-21 show text, row 23 is the footer

// Sprite 0: a cross-hair in the middle of the screen for the explorer
const uint8_t CROSS_HAIR[8]      = { 0x10, 0x10, 0x00, 0xC6, 0x00, 0x10, 0x10, 0x00 };
const uint8_t CROSS_HAIR_ATTR[5] = { 91, 124, 0, VDP_WHITE, 0xD0 };

PlVersion _version;
uint8_t   _buf[48];
uint8_t   _num[8];
uint8_t   _bytes[8];      // replies read in howItWorks

// **************************************************************************
// Small helpers
// **************************************************************************

// Waits about n/60 of a second. The frame interrupt is only on while waiting, so its ISR
// never reads the VDP status (which resets the VDP address latch) in the middle of a print.
void waitFrames(uint8_t n) {

  vdp_enableVDPReadyInt();

  while (n--)
    vdp_waitVDPReadyInt();

  vdp_disableVDPReadyInt();
}

// Prints text at a position
void printAt(uint8_t x, uint8_t y, uint8_t *text) {

  vdp_setCursor2(x, y);
  vdp_print(text);
}

// Prints a number at the cursor. Not z88dk's utoa(): it uses IX as a scratch register and
// doesn't put it back, and SDCC keeps the caller's stack frame in IX.
void printNum(uint16_t n) {

  uint8_t i = 6;

  _num[6] = 0x00;

  do {

    _num[--i] = '0' + (uint8_t)(n % 10);
    n /= 10;
  } while (n != 0);

  vdp_print(_num + i);
}

// Prints a byte as 2 hex digits and a space
void printHex(uint8_t b) {

  const uint8_t *hex = "0123456789ABCDEF";

  _num[0] = hex[b >> 4];
  _num[1] = hex[b & 0x0f];
  _num[2] = ' ';
  _num[3] = 0x00;

  vdp_print(_num);
}

// Text mode, white on dark blue, no scrolling
void textScreen() {

  vdp_initTextMode(VDP_WHITE, VDP_DARK_BLUE, false);
  vdp_loadASCIIFont(ASCII);
  vdp_clearScreen();
}

// The next key, or 0. Arrows also come from the joystick.
uint8_t readInput() {

  uint8_t joy = getJoyStatus(0);

  if (isKeyPressed())
    return getKey();

  if (joy & Joy_Left)
    return KEY_LEFT;

  if (joy & Joy_Right)
    return KEY_RIGHT;

  if (joy & Joy_Up)
    return KEY_UP;

  if (joy & Joy_Down)
    return KEY_DOWN;

  if (joy & Joy_Button)
    return 'z';

  return 0;
}

// **************************************************************************
// Talking to the plugin
// **************************************************************************

// Sends a command with one argument byte and reads a one-byte answer
uint8_t plCmd1(uint8_t cmd, uint8_t arg, bool hasArg) {

  uint8_t r;

  pl_focusInterrupts();

  pl_begin(PLUGIN_ID);
  hcca_writeByte(cmd);

  if (hasArg)
    hcca_writeByte(arg);

  r = hcca_readByte();

  pl_restoreInterrupts();

  return r;
}

// Asks the plugin for a new fractal frame. Returns the tour place (0xFF exploring).
uint8_t plView(uint8_t action) {

  uint8_t place;

  pl_focusInterrupts();

  pl_begin(PLUGIN_ID);
  hcca_writeByte(CMD_VIEW);
  hcca_writeByte(action);

  hcca_readByte();            // zoom
  place = hcca_readByte();

  pl_restoreInterrupts();

  return place;
}

// Copies one tile row of the frame straight from the plugin into VRAM: 256 pattern bytes,
// then 256 colour bytes. Only the HCCA receive interrupt runs meanwhile, so nothing else
// touches the VDP address.
void plDrawRow(uint8_t row) {

  uint16_t i;
  uint16_t offset = (uint16_t)row << 8;

  pl_focusInterrupts();

  pl_begin(PLUGIN_ID);
  hcca_writeByte(CMD_ROW);
  hcca_writeByte(row);

  vdp_setWriteAddress(VRAM_PATTERNS + offset);

  for (i = 0; i < 256; i++)
    IO_VDPDATA = hcca_readByte();

  vdp_setWriteAddress(VRAM_COLORS + offset);

  for (i = 0; i < 256; i++)
    IO_VDPDATA = hcca_readByte();

  pl_restoreInterrupts();
}

// How many lines of text the plugin has ready
uint16_t plLineCount() {

  uint16_t n;

  pl_focusInterrupts();

  pl_begin(PLUGIN_ID);
  hcca_writeByte(CMD_LINES);

  n = hcca_readUInt16();

  pl_restoreInterrupts();

  return n;
}

// Reads one line of text into _buf, starting at column 1, padded with spaces to 39
// columns (so it overwrites whatever was on that row) and NUL terminated.
void plReadLine(uint16_t index) {

  uint8_t len;

  pl_focusInterrupts();

  pl_begin(PLUGIN_ID);
  hcca_writeByte(CMD_LINE);
  hcca_writeUInt16(index);

  // Length and data straight after each other
  len = hcca_readByte();

  hcca_readBytes(0, len, _buf + 1);

  pl_restoreInterrupts();

  _buf[0] = ' ';

  for (len++; len < 39; len++)
    _buf[len] = ' ';

  _buf[39] = 0x00;
}

// **************************************************************************
// Start-up: is the adapter new enough, and is the plugin there?
// **************************************************************************

void waitKey() {

  while (!isKeyPressed());

  getKey();
}

void checkPlugin() {

  textScreen();

  printAt(1, 1, "RETRONET PLUGIN DEMO");
  printAt(1, 3, "Checking the Internet Adapter...");

  // 1. An adapter older than 2026.12.07.00 doesn't answer plugin commands
  if (!pl_isSupported()) {

    printAt(1, 5, "This demo needs Internet Adapter");
    printAt(1, 6, "v2026.12.07.00 or newer.");
    printAt(1, 8, "Get the latest from nabu.ca, then");
    printAt(1, 9, "restart the NABU.");

    while (true);
  }

  // 2. Is the plugin there? The first time, the adapter downloads it from nabu.ca.
  while (true) {

    printAt(1, 5, "Asking for the plugin. The first time,");
    printAt(1, 6, "the adapter downloads it from nabu.ca.");

    uint8_t status = pl_getStatus(PLUGIN_ID, &_version);

    if (status == PL_OK)
      return;

    vdp_clearRows(5, 23);

    printAt(1, 5, "The plugin isn't available:");

    switch (status) {

      case PL_ERR_NOT_FOUND:
        printAt(1, 7, "The adapter couldn't find it. In the");
        printAt(1, 8, "adapter, check Settings > Plugins:");
        printAt(1, 9, "downloading must be turned on.");
        break;

      case PL_ERR_LOAD_FAILED:
        printAt(1, 7, "It's installed but didn't load. The");
        printAt(1, 8, "adapter's log says why.");
        break;

      case PL_ERR_DISABLED:
        printAt(1, 7, "Plugins are turned off. In the");
        printAt(1, 8, "adapter, tick Settings > Plugins >");
        printAt(1, 9, "Enable plugins.");
        break;

      case PL_ERR_NEEDS_NEWER_IA:
        printAt(1, 7, "It needs a newer Internet Adapter.");
        printAt(1, 8, "Get the latest from nabu.ca.");
        break;

      default:
        printAt(1, 7, "It couldn't be downloaded. Is the PC");
        printAt(1, 8, "online?");
        break;
    }

    printAt(1, 12, "Press a key to try again.");

    waitKey();

    vdp_clearRows(5, 23);
  }
}

// **************************************************************************
// Fractals
// **************************************************************************

// Graphics II with every tile its own pattern (names 0-255 in each third), black, no
// sprites
void fractalScreen() {

  uint16_t i;

  vdp_initMSXMode(VDP_BLACK);

  NABU_DisableInterrupts();

  vdp_setWriteAddress(VRAM_NAMES);

  for (i = 0; i < 768; i++)
    IO_VDPDATA = (uint8_t)i;

  vdp_setWriteAddress(VRAM_PATTERNS);

  for (i = 0; i < 6144; i++)
    IO_VDPDATA = 0x00;

  vdp_setWriteAddress(VRAM_COLORS);

  for (i = 0; i < 6144; i++)
    IO_VDPDATA = 0x11;

  // Sprite 0 is the explorer's cross-hair, hidden until needed
  vdp_setWriteAddress(VRAM_SPRPAT);

  for (i = 0; i < 8; i++)
    IO_VDPDATA = CROSS_HAIR[i];

  vdp_setWriteAddress(VRAM_SPRATTR);

  IO_VDPDATA = 0xD0;

  NABU_EnableInterrupts();
}

// Shows or hides the cross-hair in the middle of the screen
void crossHair(bool show) {

  NABU_DisableInterrupts();

  vdp_setWriteAddress(VRAM_SPRATTR);

  // y (one line above where it shows), x, pattern, colour, then the end marker
  if (show) {

    for (uint8_t i = 0; i < 5; i++)
      IO_VDPDATA = CROSS_HAIR_ATTR[i];
  } else {

    IO_VDPDATA = 0xD0;
  }

  NABU_EnableInterrupts();
}

// Draws the plugin's current frame, top to bottom. Returns a key pressed meanwhile, or 0.
uint8_t drawFrame() {

  uint8_t key = 0;

  for (uint8_t row = 0; row < 24; row++) {

    plDrawRow(row);

    if (key == 0)
      key = readInput();

    // ESC stops at once; the plugin is ready for a new request after every row
    if (key == KEY_ESC)
      return key;
  }

  return key;
}

// Flies through the plugin's famous places until ESC
void fractalTour() {

  fractalScreen();

  plView(VIEW_HOME);

  while (true) {

    plView(VIEW_TOUR);

    if (drawFrame() == KEY_ESC)
      return;
  }
}

// Steer and zoom. T switches to the tour.
void fractalExplorer() {

  uint8_t key;
  uint8_t action = VIEW_HOME;

  fractalScreen();
  crossHair(true);

  while (true) {

    plView(action);

    key = drawFrame();

    // Wait for the next move (a key pressed while drawing counts)
    while (key == 0)
      key = readInput();

    switch (key) {

      case KEY_ESC:
        return;

      case KEY_LEFT:
        action = VIEW_LEFT;
        break;

      case KEY_RIGHT:
        action = VIEW_RIGHT;
        break;

      case KEY_UP:
        action = VIEW_UP;
        break;

      case KEY_DOWN:
        action = VIEW_DOWN;
        break;

      case 'z':
      case 'Z':
      case '+':
      case '=':
        action = VIEW_IN;
        break;

      case 'x':
      case 'X':
      case '-':
        action = VIEW_OUT;
        break;

      case 't':
      case 'T':
        crossHair(false);
        fractalTour();
        return;

      default:
        action = VIEW_HOME;
        break;
    }

    // Let go of the joystick before the next frame is asked for
    while (getJoyStatus(0) != 0);
  }
}

// **************************************************************************
// Text: Wikipedia and PC info
// **************************************************************************

// Waits for the plugin's background fetch. Returns false if ESC was pressed or it took
// too long.
bool waitForText() {

  uint16_t ticks = 0;

  printAt(1, 10, "The plugin is asking Wikipedia");

  while (true) {

    if (plCmd1(CMD_STATUS, 0, false) != 0)
      return true;

    // Dots that grow while it waits
    printAt(31, 10, (ticks & 8) ? "...   " : (ticks & 4) ? "..    " : ".     ");

    waitFrames(4);

    // 20 seconds
    if (++ticks > 300) {

      printAt(1, 12, "No answer yet. Press a key.");
      waitKey();

      return false;
    }

    if (isKeyPressed() && getKey() == KEY_ESC)
      return false;
  }
}

// Shows the plugin's text with scrolling. kind is WEB_RANDOM to allow N for another one,
// otherwise 0xFF.
void textViewer(uint8_t kind) {

  uint16_t top   = 0;
  uint16_t count = plLineCount();
  bool     redraw = true;

  while (true) {

    if (redraw) {

      for (uint8_t r = 0; r < TEXT_ROWS; r++) {

        plReadLine(top + r);
        printAt(0, r, _buf);
      }

      vdp_setCursor2(1, 23);

      if (kind == WEB_RANDOM)
        vdp_print("UP/DOWN  N NEW  ESC MENU   ");
      else
        vdp_print("UP/DOWN  ESC MENU          ");

      printNum(top + TEXT_ROWS > count ? count : top + TEXT_ROWS);
      vdp_print("/");
      printNum(count);
      vdp_print("   ");

      redraw = false;
    }

    uint8_t key = readInput();

    if (key == KEY_ESC)
      return;

    if ((key == KEY_DOWN || key == KEY_SPACE) && top + TEXT_ROWS < count) {

      top += TEXT_ROWS / 2;
      redraw = true;
    }

    if (key == KEY_UP && top > 0) {

      top = top > TEXT_ROWS / 2 ? top - TEXT_ROWS / 2 : 0;
      redraw = true;
    }

    if ((key == 'n' || key == 'N') && kind == WEB_RANDOM) {

      vdp_clearScreen();

      plCmd1(CMD_WEB, WEB_RANDOM, true);

      if (!waitForText())
        return;

      vdp_clearScreen();

      top    = 0;
      count  = plLineCount();
      redraw = true;
    }

    // One step per joystick push
    if (key == KEY_UP || key == KEY_DOWN)
      while (getJoyStatus(0) != 0);
  }
}

// Starts a Wikipedia fetch, waits for it and shows it
void wikipedia(uint8_t what) {

  textScreen();

  plCmd1(CMD_WEB, what, true);

  if (!waitForText())
    return;

  vdp_clearScreen();

  textViewer(what);
}

void pcInfo() {

  textScreen();

  plCmd1(CMD_PCINFO, 0, false);

  textViewer(0xFF);
}

// **************************************************************************
// How it works: the simplest commands, with the bytes on the wire
// **************************************************************************

void howItWorks() {

  uint16_t year;

  textScreen();

  printAt(1, 0, "HOW IT WORKS");
  printAt(1, 2, "A NABU program sends 0xF2, the plugin");
  printAt(1, 3, "id (01 00), then the plugin's own");
  printAt(1, 4, "bytes. The plugin answers with its");
  printAt(1, 5, "own bytes. Live, right now:");

  // PING
  printAt(1, 7, "PING     NABU: F2 01 00 00");

  _bytes[0] = plCmd1(CMD_PING, 0, false);

  printAt(1, 8, "       plugin: ");
  printHex(_bytes[0]);

  // TIME
  printAt(1, 10, "TIME     NABU: F2 01 00 02");

  pl_focusInterrupts();

  pl_begin(PLUGIN_ID);
  hcca_writeByte(CMD_TIME);

  hcca_readBytes(0, 7, _bytes);

  pl_restoreInterrupts();

  printAt(1, 11, "       plugin: ");

  for (uint8_t i = 0; i < 7; i++)
    printHex(_bytes[i]);

  year = _bytes[0] | ((uint16_t)_bytes[1] << 8);

  printAt(1, 12, "       PC clock ");
  printNum(year);
  vdp_print("-");

  if (_bytes[2] < 10)
    vdp_print("0");

  printNum(_bytes[2]);
  vdp_print("-");

  if (_bytes[3] < 10)
    vdp_print("0");

  printNum(_bytes[3]);
  vdp_print(" ");
  printNum(_bytes[4]);
  vdp_print(":");

  if (_bytes[5] < 10)
    vdp_print("0");

  printNum(_bytes[5]);

  // COUNTER: the plugin remembers it for this NABU
  printAt(1, 14, "COUNTER  NABU: F2 01 00 03");

  pl_focusInterrupts();

  pl_begin(PLUGIN_ID);
  hcca_writeByte(CMD_COUNTER);

  hcca_readBytes(0, 2, _bytes);

  pl_restoreInterrupts();

  printAt(1, 15, "       plugin: ");
  printHex(_bytes[0]);
  printHex(_bytes[1]);
  vdp_print(" = ");
  printNum(_bytes[0] | ((uint16_t)_bytes[1] << 8));

  printAt(1, 17, "The counter goes up each time you");
  printAt(1, 18, "come here, and starts again when the");
  printAt(1, 19, "NABU is reset: the plugin keeps state");
  printAt(1, 20, "for every NABU on the adapter.");

  printAt(1, 23, "nabu.ca/ia-plugins     ESC MENU");

  while (readInput() != KEY_ESC);
}

// **************************************************************************
// Menu
// **************************************************************************

void drawMenu() {

  textScreen();

  printAt(1, 0, "RETRONET PLUGIN DEMO");
  printAt(1, 1, "--------------------------------------");
  printAt(1, 2, "Your NABU is talking to a plugin: a C#");
  printAt(1, 3, "program inside the Internet Adapter");
  printAt(1, 4, "on your PC. It does the heavy work.");

  printAt(2, 6, "1  FRACTAL TOUR");
  printAt(5, 7, "Fly into the Mandelbrot set");
  printAt(2, 9, "2  FRACTAL EXPLORER");
  printAt(5, 10, "Steer and zoom with the arrows");
  printAt(2, 12, "3  TODAY IN HISTORY");
  printAt(5, 13, "Live from Wikipedia");
  printAt(2, 15, "4  RANDOM WIKIPEDIA ARTICLE");
  printAt(2, 17, "5  THE PC BEHIND YOUR NABU");
  printAt(2, 19, "6  HOW IT WORKS");

  printAt(1, 21, "--------------------------------------");

  vdp_setCursor2(1, 22);
  vdp_print("Plugin 0x0001 v");
  printNum(_version.major);
  vdp_print(".");
  printNum(_version.minor);
  vdp_print(".");
  printNum(_version.build);
  vdp_print("   nabu.ca/plugins");
}

void main() {

  initNABULib();

  checkPlugin();

  // Title: the PC draws the first picture
  fractalScreen();

  plView(VIEW_TITLE);

  if (drawFrame() == 0)
    while (readInput() == 0);

  while (true) {

    drawMenu();

    uint8_t key;

    do {

      key = readInput();
    } while (key < '1' || key > '6');

    switch (key) {

      case '1':
        fractalTour();
        break;

      case '2':
        fractalExplorer();
        break;

      case '3':
        wikipedia(WEB_TODAY);
        break;

      case '4':
        wikipedia(WEB_RANDOM);
        break;

      case '5':
        pcInfo();
        break;

      case '6':
        howItWorks();
        break;
    }
  }
}
