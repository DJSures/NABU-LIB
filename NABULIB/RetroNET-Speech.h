// ****************************************************************************************
// NABU-LIB RETRONET SPEECH RECOGNITION
//
// DJ Sures (c) 2026
// https://nabu.ca
//
// Last updated on v2026.11.29.01 (250 phrases, requires adapter 2026.11.29.01)
//
// Get latest copy and examples from: https://github.com/DJSures/NABU-LIB
//
// Voice commands for NABU programs. The Internet Adapter does the speech recognition on
// the PC (Windows speech recognizer + the PC's microphone) and the NABU just polls for
// the phrase that was heard. Every call is answered at once from the adapter's memory,
// so sr_getPhrase() is cheap enough to call every frame.
//
// IMPORTANT
// ---------
// Call sr_isSupported() BEFORE any other sr_ function. An Internet Adapter older than
// SR_MIN_IA_VERSION does not answer the speech command (0xF0) and the NABU would hang
// forever waiting for a reply. sr_isSupported() asks the adapter for its version through
// IA Control (0xBA 0x16), which every adapter since 2024 understands.
//
// The user must also tick "Enable speech recognition" on the Speech tab of the adapter's
// Settings, and the adapter must run on Windows. sr_init() tells you if either is missing
// (SR_ERR_DISABLED / SR_ERR_UNSUPPORTED) so you can show a message.
//
// Typical flow
// ------------
//   if (!sr_isSupported())               -> tell the user to update their adapter
//   if (sr_init() != SR_OK)              -> sr_getLastError() has a readable reason
//
//   uint8_t jump  = sr_addPhrase("jump");
//   uint8_t fire  = sr_addPhrase("fire|shoot|bang");   // '|' = ways to say the same thing
//   uint8_t north = sr_addPhrase("go north|north");
//
//   game loop:
//     uint8_t heard = sr_getPhrase();
//     if (heard == jump)  ...
//     if (heard == fire)  ...
//
//   sr_stop()                             // or just let the NABU reset: the adapter stops
//                                         // listening when it receives an Init
//
// Phrase indexes are handed out in order: the first phrase added after sr_init() or
// sr_clearPhrases() is 0, the next 1, and so on. Only the most recent phrase heard is
// kept; sr_getPhrase() returns it once and then SR_NO_PHRASE until something new is said.
//
// Include this after NABU-LIB.h. It can be included together with the other RetroNET
// headers.
//
// Full wire protocol: retronetSpeechManual.md in the Internet Adapter repository.
// **********************************************************************************************

// **********************************************************************************************
// FUNCTION INDEX
// --------------
// A quick reference for every function in this file. Scroll down to a function for its
// full description.
//
// uint8_t  functions return a result code, SR_OK (0) or one of SR_ERR_*, unless noted.
//
// SETUP
//   bool     sr_isSupported()
//              True when the adapter is at least SR_MIN_IA_VERSION. Call it FIRST: an older
//              adapter never answers the other sr_ functions and the NABU would hang.
//
//   uint8_t  sr_init()
//              Starts the adapter's speech recognizer with no phrases, dictation off
//              and listening on. Calling it again starts over (every phrase is
//              forgotten). The minimum confidence is the user's adapter setting.
//
//   uint8_t  sr_stop()
//              Stops listening, releases the PC's microphone and forgets every phrase.
//
//   void     sr_getLastError(uint8_t *text)
//              text (SR_TEXT_SIZE = 64 bytes, out): readable reason for the last error,
//              e.g. "No microphone found".
//
// PHRASES
//   uint8_t  sr_addPhrase(const char *phrase)
//              Adds a phrase to listen for and returns its index (0..SR_MAX_PHRASES-1), or
//              SR_NO_PHRASE when it couldn't be added. Separate alternates with '|':
//              "fire|shoot|bang" returns one index for all three. Up to 255 characters.
//
//   uint8_t  sr_addPhrases(const char * const *phrases, uint8_t count)
//              Adds count phrases from an array. The first gets the next free index, the
//              rest follow in order. Returns how many were added.
//
//   uint8_t  sr_clearPhrases()
//              Forgets every phrase. The next sr_addPhrase() returns index 0 again.
//
//   void     sr_getPhraseText(uint8_t index, uint8_t *text)
//              text (64 bytes, out): the phrase stored at index, alternates joined with
//              '|'. Empty when index is out of range.
//
// LISTENING
//   uint8_t  sr_getPhrase()
//              Index of the most recent phrase heard, or SR_NO_PHRASE when nothing new was
//              heard. Each detection is returned once. SR_DICTATION when dictation is on
//              and something else was said (read it with sr_getLastResult()).
//
//   void     sr_getLastResult(SrResult *result)
//              result (out): index, confidence (0-100) and the exact words heard for the
//              most recent detection. Still works after sr_getPhrase() took the index.
//              result->index is SR_NO_PHRASE until something has been heard.
//
//   uint8_t  sr_setListening(bool listening)
//              false pauses listening (phrases are kept), true resumes. Pause while the
//              NABU talks (speech synthesis) or plays loud sound so it doesn't hear itself.
//
//   uint8_t  sr_setMinConfidence(uint8_t percent)
//              DEPRECATED, don't call it. The minimum confidence is a user setting in
//              the adapter (Settings > Speech, tuned with its Test), the same for every
//              program. The adapter ignores this and returns SR_OK. sr_getStatus()
//              reports the user's value in minConfidence.
//
//   uint8_t  sr_setDictation(bool on)
//              true also listens for free-form speech. Anything said that isn't one of the
//              phrases is reported as SR_DICTATION with the words in sr_getLastResult().
//              Great for text adventures, chat or naming a high score.
//
//   void     sr_getStatus(SrStatus *status)
//              status (out): state, flags (someone talking right now, phrase waiting...),
//              phrase count, confidence, microphone level (0-100) and a detection counter.
//              Cheap: poll it every frame for a "listening" meter.
//
// CONVENIENCE
//   const char *sr_resultName(uint8_t result)
//              Short name for a result code ("DISABLED", "NO MICROPHONE"...), never NULL.
//
// LOW LEVEL (every sr_ function already does this; you rarely need them)
//   void     sr_focusInterrupts()
//   void     sr_restoreInterrupts()
//              Mask every interrupt except HCCA receive around an adapter exchange, then
//              put the previous mask back. Functions starting with _sr_ are internal.
// **********************************************************************************************

#ifndef RETRONET_SPEECH_H
#define RETRONET_SPEECH_H

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "NABU-LIB.h"

// **************************************************************************
// Configuration
// **************************************************************************

// The minimum Internet Adapter version that understands the speech command.
// Define your own value before including this file to override it.
#ifndef SR_MIN_IA_VERSION
#define SR_MIN_IA_VERSION "2026.11.29.01"
#endif

// The version of this library, sent to the adapter by sr_init()
#define SR_LIB_VERSION 1

// **************************************************************************
// Limits
// **************************************************************************

#define SR_MAX_PHRASES          250   // phrases per sr_init() / sr_clearPhrases()
#define SR_MAX_PHRASE_LEN       255   // characters per phrase, including alternates
#define SR_TEXT_SIZE            64    // SrResult.text, sr_getLastError, sr_getPhraseText
#define SR_DEFAULT_CONFIDENCE   50    // the adapter setting's default (the user can change it)

// **************************************************************************
// Phrase indexes with a special meaning
// **************************************************************************

#define SR_NO_PHRASE            0xff  // nothing heard / phrase could not be added
#define SR_DICTATION            0xfe  // free-form speech heard (dictation on)

// **************************************************************************
// Result codes (returned by most functions)
// **************************************************************************

#define SR_OK                   0x00
#define SR_ERR_DISABLED         0x01  // turned off in the adapter's settings (Speech tab)
#define SR_ERR_UNSUPPORTED      0x02  // the adapter isn't running on Windows
#define SR_ERR_NO_RECOGNIZER    0x03  // no Windows speech recognizer installed
#define SR_ERR_NO_MICROPHONE    0x04  // the PC has no microphone / audio input
#define SR_ERR_NOT_INIT         0x05  // sr_init() not called, or it failed
#define SR_ERR_BAD_ARG          0x06  // empty phrase or value out of range

// **************************************************************************
// SrStatus.state
// **************************************************************************

#define SR_STATE_OFF            0     // not initialized (or stopped)
#define SR_STATE_IDLE           1     // initialized, but no phrases to listen for yet
#define SR_STATE_LISTENING      2     // listening to the microphone
#define SR_STATE_PAUSED         3     // paused with sr_setListening(false)

// **************************************************************************
// SrStatus.flags
// **************************************************************************

#define SR_STATUS_HEARING_SPEECH 0x01 // someone is talking right now
#define SR_STATUS_DICTATION      0x02 // dictation is on
#define SR_STATUS_PHRASE_WAITING 0x04 // sr_getPhrase() would return a phrase

// **************************************************************************
// Structures. Exactly the bytes the adapter sends, in order
// (z88dk does not pad structs).
// **************************************************************************

// sr_getStatus(). 8 bytes.
typedef struct {
  uint8_t  state;           // SR_STATE_*
  uint8_t  flags;           // SR_STATUS_*
  uint8_t  phraseCount;     // phrases added since sr_init() / sr_clearPhrases()
  uint8_t  minConfidence;   // 0-100
  uint8_t  audioLevel;      // microphone level 0-100
  uint8_t  lastIndex;       // most recent phrase heard (does not clear it), SR_NO_PHRASE if none
  uint16_t detectionCount;  // phrases heard since sr_init(), wraps at 65535
} SrStatus;

// sr_getLastResult(). 66 bytes.
typedef struct {
  uint8_t  index;               // phrase index, SR_DICTATION, or SR_NO_PHRASE
  uint8_t  confidence;          // 0-100
  uint8_t  text[SR_TEXT_SIZE];  // the words heard, NUL terminated
} SrResult;

// **************************************************************************
// Internal helpers
// **************************************************************************

uint8_t _sr_TmpOriginalInterrupt = 0;

// Temporarily allow only the HCCA receive interrupt while we talk to the adapter.
// hcca_writeByte sets the transmit interrupt itself.
void sr_focusInterrupts() {

  NABU_DisableInterrupts();

  _sr_TmpOriginalInterrupt = ayRead(IOPORTA);

  ayWrite(IOPORTA, INT_MASK_HCCARX);
}

// Put back whatever interrupts were enabled before sr_focusInterrupts().
void sr_restoreInterrupts() {

  ayWrite(IOPORTA, _sr_TmpOriginalInterrupt);

  NABU_EnableInterrupts();
}

// Sends the speech opcode and sub-command.
void _sr_cmd(uint8_t subCmd) {

  hcca_writeByte(0xf0);

  hcca_writeByte(subCmd);
}

// Sends a sub-command and returns the one-byte reply. Most commands are just this.
uint8_t _sr_cmdReply(uint8_t subCmd) {

  sr_focusInterrupts();

  _sr_cmd(subCmd);

  uint8_t result = hcca_readByte();

  sr_restoreInterrupts();

  return result;
}

// Sends a sub-command with a one-byte argument and returns the one-byte reply.
uint8_t _sr_cmdArgReply(uint8_t subCmd, uint8_t arg) {

  sr_focusInterrupts();

  _sr_cmd(subCmd);

  hcca_writeByte(arg);

  uint8_t result = hcca_readByte();

  sr_restoreInterrupts();

  return result;
}

// Reads a fixed SR_TEXT_SIZE text reply into text and makes sure it ends in a NUL.
void _sr_readText(uint8_t *text) {

  hcca_readBytes(0, SR_TEXT_SIZE, text);

  text[SR_TEXT_SIZE - 1] = 0x00;
}

// **************************************************************************
// Setup
// **************************************************************************

// -----------------------------------------------------------
// Returns true when the Internet Adapter supports speech
// recognition. MUST be called before any other sr_ function: an
// older adapter does not answer 0xF0 and the NABU would hang.
//
// This only checks the adapter version. sr_init() then tells you
// whether speech recognition is enabled and working on the PC.
// -----------------------------------------------------------
bool sr_isSupported() {

  uint8_t version[14];
  const char *minVersion = SR_MIN_IA_VERSION;

  memset(version, 0x00, sizeof(version));

  sr_focusInterrupts();

  // IA Control: get adapter version
  hcca_writeByte(0xba);

  hcca_writeByte(0x16);

  uint8_t len = hcca_readByte();

  // The adapter clips the version to 13 characters; read anything extra and drop it
  if (len > 13) {

    hcca_readBytes(0, 13, version);

    for (len -= 13; len != 0; len--)
      hcca_readByte();
  } else {

    hcca_readBytes(0, len, version);
  }

  sr_restoreInterrupts();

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
// Starts the adapter's speech recognizer. Every phrase from an
// earlier sr_init() is forgotten, dictation is off and listening
// is on. How sure the recognizer must be (the minimum confidence)
// is the user's setting in the adapter, not the program's.
//
// Listening starts as soon as the first phrase is added.
//
// Returns SR_OK, or SR_ERR_DISABLED / SR_ERR_UNSUPPORTED /
// SR_ERR_NO_RECOGNIZER / SR_ERR_NO_MICROPHONE. sr_getLastError()
// has a readable reason to show the user.
// -----------------------------------------------------------
uint8_t sr_init() {

  return _sr_cmdArgReply(0x00, SR_LIB_VERSION);
}

// -----------------------------------------------------------
// Stops listening, releases the PC's microphone and forgets
// every phrase. The adapter also does this by itself when the
// NABU resets (Init), so a program that runs until reset doesn't
// have to call it.
// -----------------------------------------------------------
uint8_t sr_stop() {

  return _sr_cmdReply(0x01);
}

// -----------------------------------------------------------
// Gets readable text for the last error, such as "No microphone
// found". text must be SR_TEXT_SIZE (64) bytes.
// -----------------------------------------------------------
void sr_getLastError(uint8_t *text) {

  sr_focusInterrupts();

  _sr_cmd(0x0a);

  _sr_readText(text);

  sr_restoreInterrupts();
}

// **************************************************************************
// Phrases
// **************************************************************************

// -----------------------------------------------------------
// Adds a phrase to listen for. Returns its index, or SR_NO_PHRASE
// when it couldn't be added (not initialized, empty, or
// SR_MAX_PHRASES reached - see sr_getLastError()).
//
// Separate different ways of saying the same thing with '|':
//   sr_addPhrase("fire|shoot|bang")
// returns one index that is reported for any of the three.
//
// Short distinct phrases work best: "jump", "go north",
// "open the door". Phrases longer than SR_MAX_PHRASE_LEN are cut.
// -----------------------------------------------------------
uint8_t sr_addPhrase(const char *phrase) {

  uint8_t len = 0;

  if (phrase != NULL)
    while (len < SR_MAX_PHRASE_LEN && phrase[len] != 0x00)
      len++;

  sr_focusInterrupts();

  _sr_cmd(0x02);

  hcca_writeByte(len);

  hcca_writeBytes(0, len, (uint8_t *)phrase);

  uint8_t index = hcca_readByte();

  sr_restoreInterrupts();

  return index;
}

// -----------------------------------------------------------
// Adds count phrases from an array of strings, in order. Returns
// how many were added. The first phrase gets the next free index
// (0 straight after sr_init()) and the rest follow one by one, so
// the array position is the index you get from sr_getPhrase():
//
//   const char * const commands[] = { "up", "down", "left", "right" };
//   sr_addPhrases(commands, 4);  // up = 0, down = 1, left = 2, right = 3
// -----------------------------------------------------------
uint8_t sr_addPhrases(const char * const *phrases, uint8_t count) {

  uint8_t added = 0;

  for (uint8_t i = 0; i < count; i++) {

    if (sr_addPhrase(phrases[i]) != SR_NO_PHRASE)
      added++;
  }

  return added;
}

// -----------------------------------------------------------
// Forgets every phrase. The next sr_addPhrase() returns index 0.
// Use it to swap vocabularies, e.g. menu words vs game words.
// -----------------------------------------------------------
uint8_t sr_clearPhrases() {

  return _sr_cmdReply(0x04);
}

// -----------------------------------------------------------
// Gets the phrase stored at index, alternates joined with '|'.
// Empty when index is out of range. text must be SR_TEXT_SIZE
// (64) bytes; longer phrases are cut to 63 characters.
// -----------------------------------------------------------
void sr_getPhraseText(uint8_t index, uint8_t *text) {

  sr_focusInterrupts();

  _sr_cmd(0x0b);

  hcca_writeByte(index);

  _sr_readText(text);

  sr_restoreInterrupts();
}

// **************************************************************************
// Listening
// **************************************************************************

// -----------------------------------------------------------
// Returns the index of the most recent phrase heard, or
// SR_NO_PHRASE (0xff) when nothing new has been heard.
//
// Each detection is returned once: the next call returns
// SR_NO_PHRASE until something else is said. Only the most recent
// phrase is kept, so poll often (every frame is fine).
//
// Returns SR_DICTATION when dictation is on and something that
// isn't a phrase was said. sr_getLastResult() has the words.
// -----------------------------------------------------------
uint8_t sr_getPhrase() {

  return _sr_cmdReply(0x03);
}

// -----------------------------------------------------------
// Gets the details of the most recent detection: its index, how
// confident the recognizer was (0-100) and the exact words heard
// (which alternate, or the dictated sentence).
//
// It does not clear anything and still answers after
// sr_getPhrase() took the index. result->index is SR_NO_PHRASE
// until something has been heard.
// -----------------------------------------------------------
void sr_getLastResult(SrResult *result) {

  sr_focusInterrupts();

  _sr_cmd(0x08);

  hcca_readBytes(0, sizeof(SrResult), (uint8_t *)result);

  sr_restoreInterrupts();

  result->text[SR_TEXT_SIZE - 1] = 0x00;
}

// -----------------------------------------------------------
// false pauses listening, true resumes it. Phrases are kept.
//
// Pause while the NABU makes noise the microphone could pick up
// (speech synthesis, loud music). Anything heard but not yet read
// is thrown away when pausing.
// -----------------------------------------------------------
uint8_t sr_setListening(bool listening) {

  return _sr_cmdArgReply(0x05, listening ? 0x01 : 0x00);
}

// -----------------------------------------------------------
// DEPRECATED - don't call this in new programs.
//
// The minimum confidence is a user setting in the Internet
// Adapter (Settings > Speech, tuned with its Test button) and is
// the same for every program, because it depends on the user's
// voice, microphone and room, not on the program. The adapter
// ignores this command and returns SR_OK. It's kept so programs
// that already call it still build and run.
// -----------------------------------------------------------
uint8_t sr_setMinConfidence(uint8_t percent) {

  return _sr_cmdArgReply(0x06, percent);
}

// -----------------------------------------------------------
// true also listens for free-form speech (dictation). When
// someone says something that isn't one of the phrases,
// sr_getPhrase() returns SR_DICTATION and sr_getLastResult() has
// what they said (up to 63 characters).
//
// Phrases are still recognized as usual while dictation is on,
// and dictation works with no phrases at all.
// -----------------------------------------------------------
uint8_t sr_setDictation(bool on) {

  return _sr_cmdArgReply(0x09, on ? 0x01 : 0x00);
}

// -----------------------------------------------------------
// Gets the recognizer's status: state, flags, phrase count,
// minimum confidence, microphone level (0-100), the most recent
// phrase (without clearing it) and a count of detections.
//
// Cheap: poll it every frame to draw a "listening" indicator or a
// microphone level meter.
// -----------------------------------------------------------
void sr_getStatus(SrStatus *status) {

  sr_focusInterrupts();

  _sr_cmd(0x07);

  hcca_readBytes(0, sizeof(SrStatus), (uint8_t *)status);

  sr_restoreInterrupts();
}

// **************************************************************************
// Convenience
// **************************************************************************

// -----------------------------------------------------------
// Short readable name for a result code, never NULL.
// -----------------------------------------------------------
const char *sr_resultName(uint8_t result) {

  switch (result) {

    case SR_OK:
      return "OK";

    case SR_ERR_DISABLED:
      return "DISABLED";

    case SR_ERR_UNSUPPORTED:
      return "UNSUPPORTED";

    case SR_ERR_NO_RECOGNIZER:
      return "NO RECOGNIZER";

    case SR_ERR_NO_MICROPHONE:
      return "NO MICROPHONE";

    case SR_ERR_NOT_INIT:
      return "NOT INIT";

    case SR_ERR_BAD_ARG:
      return "BAD ARG";
  }

  return "UNKNOWN";
}

#endif
