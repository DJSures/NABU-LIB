// ****************************************************************************************
// NABU-LIB RETRONET AUDIO RECORDER
//
// DJ Sures (c) 2026
// https://nabu.ca
//
// Last updated on v2026.11.30.00 (requires adapter 2026.11.30.00)
//
// Get latest copy and examples from: https://github.com/DJSures/NABU-LIB
//
// Record sound with the PC's microphone and play it out of the NABU's speaker. The
// Internet Adapter records into numbered slots (0 - 253) and keeps them in its memory.
// The NABU then plays any slot over the HCCA with effects you choose: speed (tape style),
// reverse, pitch shift, echo, robot voice and volume, all of which can be changed while
// the sound plays. The sound never plays on the PC.
//
// Recording runs in the background on the adapter. It can stop after a time, after the
// person stops talking (silence), or when the NABU says so, and it can wait for someone
// to start talking first. While it records, the NABU can ask for the microphone level,
// voice activity, the pitch of the voice and even the samples recorded so far. A slot
// that is still recording can be played: playback follows the recording, which makes
// echo and parrot effects one function call.
//
// Playback also runs in the background, on the NABU: an interrupt plays each byte as it
// arrives, so your program keeps running (draw a meter, read the keyboard, send live
// controls) until ar_isPlaying() returns false. Each byte sets the AY's three channel
// volumes. How is up to you (ArPlayParams.flags): CLASSIC (the default) is the same 16
// levels as the speech command and MP3 player, SMOOTH steps one channel at a time for 46
// levels, and HIFI mixes the channels for 224 levels. Try them on your NABU.
//
// Slots can also be loaded from WAV / MP3 files in the RetroNET Store or from a URL,
// filled with text to speech (Windows adapters), saved to the Store as WAV files, copied,
// joined, trimmed and rendered with effects into new slots.
//
// IMPORTANT
// ---------
// Call ar_isSupported() BEFORE any other ar_ function. An Internet Adapter older than
// AR_MIN_IA_VERSION does not answer the recorder command (0xF1) and the NABU would hang
// forever waiting for a reply. ar_isSupported() asks the adapter for its version through
// IA Control (0xBA 0x16), which every adapter since 2024 understands.
//
// To use the microphone, the user must tick "Enable audio recorder" on the Speech tab of
// the adapter's Settings. ar_init(true) tells you if it's off (AR_ERR_DISABLED). Playing
// files and text to speech work without it: use ar_init(false).
//
// While a sound plays the HCCA belongs to the player:
//   - Only call ar_play... functions. Any other ar_ function stops the playback first.
//     Don't call other RetroNET functions (files, speech, IA control) until it's over.
//   - The AY is the speaker: don't play notes or music (playNoteDelay, NabuTracker) and
//     don't write AY registers without interrupts off.
//   - Keep interrupts on. Long stretches with interrupts off drop samples (clicks).
//
// Typical flow
// ------------
//   if (!ar_isSupported())                  -> tell the user to update their adapter
//   if (ar_init(true) != AR_OK)             -> ar_getLastError() has a readable reason
//
//   uint8_t slot = ar_recordUntilSilence(1000, 10000);   // returns at once
//   while (ar_isRecording())                              // draw ar_getLevel() meanwhile
//     ;
//
//   ArPlayParams fx;
//   ar_defaultPlayParams(&fx);
//   fx.speedPct = 150;                       // chipmunk
//   ar_playStart(slot, &fx);
//   while (ar_isPlaying())                   // ar_playLevel() for a VU meter,
//     ;                                      // ar_playControl(AR_CTL_REVERSE)...
//
// Include this after NABU-LIB.h. It can be included together with the other RetroNET
// headers. It needs the HCCA receive interrupt (don't define DISABLE_HCCA_RX_INT).
//
// Full wire protocol: retronetAudioRecorderManual.md in the Internet Adapter repository.
// **********************************************************************************************

// **********************************************************************************************
// FUNCTION INDEX
// --------------
// A quick reference for every function in this file. Scroll down to a function for its
// full description.
//
// uint8_t functions return a result code, AR_OK (0) or one of AR_ERR_*, unless noted.
// Functions that create a slot return the slot number, or AR_NO_SLOT (0xff) on error.
// Pass AR_AUTO_SLOT (0xff) as a slot to create to use the lowest free slot.
//
// SETUP
//   bool     ar_isSupported()
//              True when the adapter is at least AR_MIN_IA_VERSION. Call it FIRST.
//
//   uint8_t  ar_init(bool useMicrophone)
//              Starts over (forgets every slot). true opens the microphone now so the level
//              and voice activity work at once. false is for playback, files and speech only
//              (the microphone still opens the first time you record).
//
//   uint8_t  ar_close()
//              Stops recording, releases the microphone and forgets every slot.
//
//   uint8_t  ar_setListening(bool on)
//              Opens (or releases) the microphone for the meter without recording.
//
//   void     ar_getLastError(uint8_t *text)
//              text (AR_TEXT_SIZE = 64 bytes, out): readable reason for the last error.
//
// RECORDING (returns at once, the adapter records in the background)
//   uint8_t  ar_record(uint8_t slot, ArRecordParams *params)
//              Records with every option (start on voice, stop on silence, time limit,
//              threshold, pre-roll, trim). Returns the slot.
//
//   uint8_t  ar_recordFor(uint16_t ms)
//              Records for ms milliseconds.
//
//   uint8_t  ar_recordUntilSilence(uint16_t silenceMs, uint16_t maxMs)
//              Records until the person has been quiet for silenceMs (after they started
//              talking), or maxMs. Trims the silence off the ends.
//
//   uint8_t  ar_recordVoice(uint16_t silenceMs, uint16_t maxMs, uint16_t waitMs)
//              Waits up to waitMs for someone to talk, records what they say until silence,
//              then trims it. The parrot. If nobody talks the slot is deleted
//              (stopReason AR_STOP_NO_VOICE).
//
//   uint8_t  ar_recordUntilStopped()
//              Records until ar_stopRecording().
//
//   uint8_t  ar_stopRecording()
//              Stops the recording. Returns its slot, or AR_NO_SLOT if nothing was recording.
//
//   bool     ar_isRecording()
//              True while recording or waiting for a voice.
//
// LISTENING (also while recording)
//   void     ar_getStatus(ArStatus *status)
//              Everything: state, flags, recording slot, why it stopped, level, peak, noise
//              floor, pitch, recorded length, free memory.
//
//   void     ar_getMeter(ArMeter *meter)
//              Just the level and flags. Cheap: poll it every frame.
//
//   uint8_t  ar_getLevel()
//              Microphone level 0-100.
//
//   bool     ar_isVoice()
//              True while someone is talking.
//
//   void     ar_readLive(uint8_t flags, uint16_t rateHz, uint16_t count, uint8_t *buf)
//              The latest count microphone samples at rateHz, unsigned 8-bit (128 = silence).
//              AR_READ_FILL scales them to fill 0-255. Draw an oscilloscope with it.
//
// SLOTS
//   void     ar_getSlotInfo(uint8_t slot, ArSlotInfo *info)
//   void     ar_listSlots(uint8_t *bitmap)            32 bytes, a bit per slot
//   bool     ar_slotUsed(const uint8_t *bitmap, uint8_t slot)
//   uint8_t  ar_deleteSlot(uint8_t slot)
//   uint8_t  ar_deleteAll()
//   uint8_t  ar_copySlot(uint8_t src, uint8_t dst)       returns the new slot
//   uint8_t  ar_appendSlot(uint8_t dst, uint8_t src)     adds src to the end of dst
//   uint8_t  ar_trimSlot(uint8_t slot, uint32_t startMs, uint32_t endMs)
//   uint8_t  ar_trimSilence(uint8_t slot)
//   void     ar_getPeaks(uint8_t slot, uint8_t count, uint8_t *buf)
//              count bytes 0-255: the outline of the sound, for drawing it.
//   void     ar_readSlot(uint8_t slot, uint8_t flags, uint16_t rateHz, uint32_t offsetMs,
//                        uint16_t count, uint8_t *buf)
//              Samples of a slot (also while it records), unsigned 8-bit.
//   uint8_t  ar_render(uint8_t src, uint8_t dst, ArPlayParams *fx)
//              Bakes effects into a new slot. Returns the new slot.
//
// FILES AND SPEECH
//   uint8_t  ar_saveSlot(uint8_t slot, const char *filename)
//              Saves a WAV in the RetroNET Store, e.g. "RECORDINGS/HELLO.WAV".
//   uint8_t  ar_loadFile(uint8_t slot, const char *filenameOrUrl)
//              Loads a WAV or MP3 from the Store or http(s). Returns the slot.
//   uint8_t  ar_speak(uint8_t slot, const char *text)
//              Text to speech into a slot (Windows adapters). Returns the slot.
//
// PLAYBACK (out of the NABU's speaker, in the background)
//   void     ar_defaultPlayParams(ArPlayParams *fx)
//              Normal speed, no effects. Change what you like after.
//   uint8_t  ar_playStart(uint8_t slot, ArPlayParams *fx)
//              Starts playing a slot (or AR_LIVE_SLOT, the live microphone) and returns.
//   bool     ar_isPlaying()
//              True while playing. Call it often; it tidies up when the sound ends.
//   void     ar_playControl(uint8_t control)
//              Changes the sound while it plays: AR_CTL_SPEED_UP, AR_CTL_REVERSE...
//   void     ar_playStop()
//              Stops playing at once.
//   uint8_t  ar_play(uint8_t slot, ArPlayParams *fx)
//              Plays and waits until it's over. fx can be NULL for normal playback.
//   uint8_t  ar_playSlot(uint8_t slot)
//              Plays a slot normally and waits.
//   uint8_t  ar_monitorStart(uint16_t delayMs, ArPlayParams *fx)
//              Plays the live microphone out of the NABU, delayed by delayMs, with effects.
//              Runs until ar_playStop(). Use headphones or keep it quiet: the microphone
//              hears the NABU and it can howl.
//
//   While playing (no adapter traffic, just reads what the stream reports):
//   uint8_t  ar_playProgress()      0-100 through the slot (0 for live)
//   uint8_t  ar_playLevel()         loudness of what's playing, 0-100
//   uint8_t  ar_playMicLevel()      microphone level, 0-100
//   uint8_t  ar_playFlags()         AR_PF_* (paused, reversed, echo, robot, voice...)
//   uint16_t ar_playSpeed()         current speed in percent
//   int8_t   ar_playPitch()         current pitch shift in semitones
//   uint8_t  ar_playVolume()        current volume in percent
//   uint8_t  ar_playSeconds()       seconds played
//   uint8_t  ar_playSample()        the last sample byte (raw, depends on the DAC mode)
//   uint8_t  ar_playSwing()         how far the last sample is from silence, 0-100
//
// CONVENIENCE
//   const char *ar_resultName(uint8_t result)
//   const char *ar_stopReasonName(uint8_t reason)
//
// LOW LEVEL (every ar_ function already does this; you rarely need them)
//   void     ar_focusInterrupts()
//   void     ar_restoreInterrupts()
//              Mask every interrupt except HCCA receive around an adapter exchange, then
//              put the previous mask back. Functions starting with _ar_ are internal.
// **********************************************************************************************

#ifndef RETRONET_AUDIORECORDER_H
#define RETRONET_AUDIORECORDER_H

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "NABU-LIB.h"

#ifdef DISABLE_HCCA_RX_INT
  #error RetroNET-AudioRecorder.h needs the HCCA receive interrupt (remove DISABLE_HCCA_RX_INT)
#endif

// **************************************************************************
// Configuration
// **************************************************************************

// The minimum Internet Adapter version that understands the recorder command.
// Define your own value before including this file to override it.
#ifndef AR_MIN_IA_VERSION
#define AR_MIN_IA_VERSION "2026.11.30.00"
#endif

// The version of this library, sent to the adapter by ar_init()
#define AR_LIB_VERSION 1

// The player needs its three 224 byte volume tables at a 256 byte aligned address. By
// default this file reserves 1023 bytes and finds the aligned spot inside them. Define
// AR_TABLE_ADDRESS (e.g. 0xF000) before including this file to put them at an address of
// your own instead (768 bytes from there are used) and save the 1023 bytes.
// #define AR_TABLE_ADDRESS 0xF000

// **************************************************************************
// Limits
// **************************************************************************

#define AR_MAX_SLOTS            254   // slots 0 - 253
#define AR_TEXT_SIZE            64    // ar_getLastError
#define AR_SAMPLE_RATE          16000 // what slots are stored at (ArSlotInfo.sampleRate)
#define AR_PLAY_RATE            10169 // samples per second the NABU plays (one per HCCA byte)
#define AR_MAX_READ             4096  // most samples ar_readLive / ar_readSlot return
#define AR_MAX_TEXT             255   // file names, URLs and text to speech

// **************************************************************************
// Slots with a special meaning
// **************************************************************************

#define AR_NO_SLOT              0xff  // returned on error
#define AR_AUTO_SLOT            0xff  // pass to create in the lowest free slot
#define AR_ALL_SLOTS            0xff  // ar_deleteSlot: every slot
#define AR_LIVE_SLOT            0xfe  // ar_playStart: the live microphone

// **************************************************************************
// Result codes
// **************************************************************************

#define AR_OK                   0x00
#define AR_ERR_DISABLED         0x01  // microphone turned off in the adapter's Settings (Speech tab)
#define AR_ERR_UNSUPPORTED      0x02  // the adapter's computer has no way to record
#define AR_ERR_NO_MICROPHONE    0x03  // no microphone found
#define AR_ERR_NOT_INIT         0x04  // ar_init() not called, or it failed
#define AR_ERR_BAD_ARG          0x05  // value out of range
#define AR_ERR_NO_SLOT          0x06  // all slots are used
#define AR_ERR_EMPTY_SLOT       0x07  // nothing in that slot
#define AR_ERR_BUSY             0x08  // the slot is recording
#define AR_ERR_FILE             0x09  // a file could not be read or written
#define AR_ERR_MEMORY           0x0a  // the adapter's recording memory (30 minutes) is full

// **************************************************************************
// ArStatus.state
// **************************************************************************

#define AR_STATE_OFF            0     // not initialized
#define AR_STATE_IDLE           1     // not recording
#define AR_STATE_WAITING        2     // waiting for someone to talk (AR_REC_START_ON_VOICE)
#define AR_STATE_RECORDING      3     // recording

// **************************************************************************
// ArStatus.flags / ArMeter.flags
// **************************************************************************

#define AR_FLAG_MIC_OPEN        0x01  // the microphone is open
#define AR_FLAG_VOICE           0x02  // someone is talking right now
#define AR_FLAG_SOUND           0x04  // louder than the background noise right now
#define AR_FLAG_CLIPPING        0x08  // too loud: the microphone is clipping
#define AR_FLAG_MEMORY_LOW      0x10  // less than 30 seconds of recording memory left
#define AR_FLAG_RECORDING       0x20  // recording right now
#define AR_FLAG_WAITING         0x40  // waiting for someone to talk

// **************************************************************************
// ArStatus.stopReason (why the last recording ended)
// **************************************************************************

#define AR_STOP_NONE            0     // still recording, or nothing recorded yet
#define AR_STOP_MAX_TIME        1     // reached maxMs
#define AR_STOP_SILENCE         2     // the person stopped talking
#define AR_STOP_NABU            3     // ar_stopRecording() (or a new recording started)
#define AR_STOP_NO_VOICE        4     // nobody talked in time (the slot was deleted if it
                                      // was waiting for a voice)
#define AR_STOP_MEMORY          5     // the adapter's recording memory is full
#define AR_STOP_DEVICE          6     // the microphone stopped working

// **************************************************************************
// ArRecordParams.flags
// **************************************************************************

#define AR_REC_START_ON_VOICE   0x01  // wait for someone to talk (keeps preRollMs from before)
#define AR_REC_STOP_ON_SILENCE  0x02  // stop silenceMs after they stop talking
#define AR_REC_TRIM             0x04  // cut the silence off both ends when done

// **************************************************************************
// ArPlayParams.flags
// **************************************************************************

#define AR_PLAY_REVERSE         0x01  // play backwards
#define AR_PLAY_NO_NORMALIZE    0x02  // play at the recorded level (normally as loud as possible)
#define AR_PLAY_NO_FOLLOW       0x04  // for a slot still recording: play only what's there now
#define AR_PLAY_NO_INFO         0x08  // don't send progress / meter info while playing

// How the NABU makes the sound (one of these in flags). The AY has no DAC, so each
// sample sets the three channel volumes:
#define AR_PLAY_DAC_CLASSIC     0x00  // 16 levels, the same volume on all three channels.
                                      // Exactly what the speech command (0xE0) and MP3
                                      // player do. The default.
#define AR_PLAY_DAC_SMOOTH      0x10  // 46 levels, one channel steps up at a time. Every
                                      // channel only ever rises with the level, so it can't
                                      // glitch between samples. About 3x finer near silence.
#define AR_PLAY_DAC_HIFI        0x20  // 224 mixes of the three channels. The finest on paper
                                      // but it depends on how the NABU sums the channels,
                                      // and can glitch between samples.
#define AR_PLAY_DAC_MASK        0x30

// **************************************************************************
// Live controls for ar_playControl()
// **************************************************************************

#define AR_CTL_SPEED_DOWN       0x01  // one semitone slower (and lower)
#define AR_CTL_SPEED_UP         0x02  // one semitone faster (and higher)
#define AR_CTL_SPEED_RESET      0x03  // back to the speed you asked for
#define AR_CTL_PITCH_DOWN       0x04  // one semitone lower, same speed
#define AR_CTL_PITCH_UP         0x05  // one semitone higher, same speed
#define AR_CTL_VOLUME_DOWN      0x06  // -10%
#define AR_CTL_VOLUME_UP        0x07  // +10%
#define AR_CTL_PAUSE            0x08  // pause / resume
#define AR_CTL_REVERSE          0x09  // change direction
#define AR_CTL_ECHO             0x0a  // echo on / off (300 ms if you didn't set one)
#define AR_CTL_ROBOT            0x0b  // robot voice on / off (60 Hz if you didn't set one)
#define AR_CTL_BACK             0x0c  // jump back 1 second
#define AR_CTL_FORWARD          0x0d  // jump ahead 1 second
#define AR_CTL_RESTART          0x0e  // back to the start
#define AR_CTL_RESET_FX         0x0f  // every effect back to what you asked for

// **************************************************************************
// ar_playFlags()
// **************************************************************************

#define AR_PF_VOICE             0x01  // someone is talking into the microphone
#define AR_PF_RECORDING         0x02  // the adapter is recording
#define AR_PF_PAUSED            0x04
#define AR_PF_REVERSED          0x08
#define AR_PF_ECHO              0x10
#define AR_PF_ROBOT             0x20
#define AR_PF_LIVE              0x40  // playing the live microphone

// **************************************************************************
// ar_readLive() / ar_readSlot() flags
// **************************************************************************

#define AR_READ_FILL            0x01  // scale to fill 0-255 (readLive: by these samples,
                                      // readSlot: by the slot's loudest sample)

// **************************************************************************
// ArSlotInfo
// **************************************************************************

#define AR_SLOT_EMPTY           0
#define AR_SLOT_RECORDING       1
#define AR_SLOT_READY           2

#define AR_SOURCE_MIC           0
#define AR_SOURCE_FILE          1
#define AR_SOURCE_SPEECH        2
#define AR_SOURCE_RENDER        3
#define AR_SOURCE_COPY          4

// **************************************************************************
// Structures. Exactly the bytes the adapter sends or expects, in order
// (z88dk does not pad structs).
// **************************************************************************

// ar_record(). 12 bytes.
typedef struct {
  uint8_t  flags;           // AR_REC_*
  uint8_t  threshold;       // 0 = automatic (voice activity), or a level 1-100 that counts as sound
  uint32_t maxMs;           // stop after this long, 0 = no limit (memory permitting)
  uint16_t silenceMs;       // AR_REC_STOP_ON_SILENCE: how long a pause ends it, 0 = 1000
  uint16_t voiceTimeoutMs;  // give up if nobody talks this long, 0 = wait forever
  uint16_t preRollMs;       // AR_REC_START_ON_VOICE: keep this much from before, 0 = 300
} ArRecordParams;

// ar_playStart(), ar_render(). 21 bytes.
typedef struct {
  uint8_t  flags;           // AR_PLAY_*
  uint16_t speedPct;        // 25 - 400, 100 = normal. Tape style: faster is also higher
  int8_t   pitch;           // -12 to +12 semitones, keeps the speed
  uint8_t  volumePct;       // 1 - 200, 100 = normal
  uint16_t echoMs;          // 0 = no echo, up to 2000
  uint8_t  echoFeedback;    // 0 - 90 %: how much each echo repeats
  uint8_t  echoMix;         // 0 - 100 %: how loud the echo is
  uint8_t  robotHz;         // 0 = off, 20 - 200 for a robot voice
  uint8_t  repeat;          // extra times to play, 0xff = forever
  uint32_t startMs;         // where to start
  uint32_t endMs;           // where to end, 0 = the end
  uint16_t liveDelayMs;     // AR_LIVE_SLOT: delay, up to 5000
} ArPlayParams;

// ar_getStatus(). 16 bytes.
typedef struct {
  uint8_t  state;           // AR_STATE_*
  uint8_t  flags;           // AR_FLAG_*
  uint8_t  recSlot;         // slot recording, or the last one recorded, AR_NO_SLOT if none
  uint8_t  stopReason;      // AR_STOP_* for the last recording
  uint8_t  level;           // microphone level 0-100 (0 = -60 dB or quieter)
  uint8_t  peak;            // recent loudest, 0-100, falls slowly
  uint8_t  noiseFloor;      // background noise level, 0-100
  uint8_t  slotsUsed;
  uint16_t pitchHz;         // pitch of the voice, 0 when not voiced
  uint32_t recordedMs;      // length of recSlot
  uint16_t freeSeconds;     // recording memory left
} ArStatus;

// ar_getMeter(). 2 bytes.
typedef struct {
  uint8_t  level;           // 0-100
  uint8_t  flags;           // AR_FLAG_*
} ArMeter;

// ar_getSlotInfo(). 12 bytes.
typedef struct {
  uint8_t  state;           // AR_SLOT_*
  uint8_t  peak;            // loudest sample, 0-100
  uint8_t  avgLevel;        // average level, 0-100
  uint8_t  voicedPct;       // how much of it was someone talking (recordings)
  uint32_t lengthMs;
  uint16_t sampleRate;      // AR_SAMPLE_RATE
  uint8_t  source;          // AR_SOURCE_*
  uint8_t  reserved;
} ArSlotInfo;

// **************************************************************************
// Player tables. Each byte the adapter streams is an index into three tables that give
// the AY volume for channels A, B and C. CLASSIC and SMOOTH tables are built when a sound
// starts. These are the HIFI ones (224 levels whose summed outputs rise evenly from
// silence). They MUST match AudioNabuDacCls.cs in the adapter.
// **************************************************************************

#define AR_DAC_LEVELS   224   // HIFI levels

// The middle level of each mode: what silence is
#define _AR_SILENCE_CLASSIC  8
#define _AR_SILENCE_SMOOTH   34
#define _AR_SILENCE_HIFI     112

const uint8_t _ar_dacA[AR_DAC_LEVELS] = {
  0x00, 0x01, 0x02, 0x01, 0x02, 0x03, 0x02, 0x04, 0x03, 0x05, 0x05, 0x06, 0x06, 0x05, 0x06, 0x06,
  0x05, 0x05, 0x06, 0x07, 0x07, 0x06, 0x08, 0x07, 0x07, 0x08, 0x08, 0x07, 0x08, 0x08, 0x08, 0x09,
  0x07, 0x08, 0x09, 0x09, 0x09, 0x08, 0x09, 0x09, 0x08, 0x08, 0x09, 0x0A, 0x0A, 0x0A, 0x09, 0x09,
  0x09, 0x0A, 0x09, 0x0A, 0x0A, 0x08, 0x0B, 0x0B, 0x0A, 0x0B, 0x0B, 0x09, 0x09, 0x0B, 0x0B, 0x0A,
  0x0A, 0x0A, 0x09, 0x0B, 0x0C, 0x0B, 0x0C, 0x0A, 0x0C, 0x0C, 0x0B, 0x0B, 0x0B, 0x0A, 0x09, 0x0D,
  0x0C, 0x0A, 0x0B, 0x0B, 0x0C, 0x0D, 0x0D, 0x0C, 0x0A, 0x0B, 0x0D, 0x0B, 0x0C, 0x0D, 0x0A, 0x0B,
  0x0E, 0x0D, 0x0C, 0x0B, 0x0C, 0x0E, 0x0B, 0x0E, 0x0E, 0x0B, 0x0D, 0x0D, 0x0A, 0x0B, 0x0E, 0x0E,
  0x0C, 0x0F, 0x0F, 0x0E, 0x0D, 0x0C, 0x0A, 0x0B, 0x0F, 0x0F, 0x0C, 0x0F, 0x0E, 0x0D, 0x0F, 0x0C,
  0x0F, 0x0C, 0x0F, 0x0E, 0x0C, 0x0F, 0x0C, 0x0F, 0x0E, 0x0E, 0x0E, 0x0E, 0x0F, 0x0F, 0x0F, 0x0E,
  0x0F, 0x0D, 0x0C, 0x0E, 0x0E, 0x0E, 0x0D, 0x0F, 0x0F, 0x0C, 0x0F, 0x0D, 0x0F, 0x0C, 0x0D, 0x0D,
  0x0E, 0x0E, 0x0F, 0x0E, 0x0F, 0x0E, 0x0F, 0x0C, 0x0E, 0x0F, 0x0D, 0x0F, 0x0D, 0x0E, 0x0E, 0x0F,
  0x0E, 0x0E, 0x0E, 0x0D, 0x0F, 0x0E, 0x0F, 0x0D, 0x0E, 0x0F, 0x0E, 0x0E, 0x0F, 0x0E, 0x0E, 0x0F,
  0x0E, 0x0F, 0x0F, 0x0F, 0x0E, 0x0E, 0x0F, 0x0E, 0x0E, 0x0F, 0x0F, 0x0D, 0x0D, 0x0F, 0x0F, 0x0F,
  0x0E, 0x0F, 0x0E, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0D, 0x0F, 0x0E, 0x0F, 0x0E, 0x0E, 0x0F, 0x0F,
};

const uint8_t _ar_dacB[AR_DAC_LEVELS] = {
  0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x02, 0x02, 0x03, 0x02, 0x01, 0x01, 0x02, 0x04, 0x02, 0x03,
  0x05, 0x05, 0x05, 0x02, 0x04, 0x05, 0x01, 0x04, 0x05, 0x04, 0x04, 0x06, 0x05, 0x05, 0x06, 0x01,
  0x07, 0x06, 0x02, 0x03, 0x03, 0x07, 0x05, 0x06, 0x08, 0x07, 0x06, 0x02, 0x04, 0x03, 0x06, 0x07,
  0x07, 0x06, 0x08, 0x06, 0x06, 0x08, 0x02, 0x03, 0x07, 0x05, 0x04, 0x09, 0x07, 0x06, 0x06, 0x08,
  0x07, 0x08, 0x09, 0x07, 0x02, 0x08, 0x03, 0x09, 0x05, 0x04, 0x08, 0x07, 0x08, 0x08, 0x09, 0x02,
  0x06, 0x0A, 0x09, 0x09, 0x08, 0x05, 0x04, 0x08, 0x0A, 0x09, 0x05, 0x0A, 0x08, 0x06, 0x0A, 0x09,
  0x01, 0x08, 0x09, 0x0A, 0x09, 0x03, 0x0B, 0x05, 0x04, 0x0B, 0x09, 0x07, 0x0A, 0x09, 0x07, 0x06,
  0x09, 0x01, 0x02, 0x08, 0x0A, 0x0B, 0x0A, 0x0A, 0x05, 0x06, 0x0A, 0x05, 0x09, 0x09, 0x06, 0x0C,
  0x06, 0x0B, 0x07, 0x09, 0x0C, 0x08, 0x0C, 0x08, 0x0A, 0x0A, 0x0A, 0x09, 0x08, 0x09, 0x07, 0x09,
  0x09, 0x0C, 0x0C, 0x0B, 0x0B, 0x0A, 0x0C, 0x0A, 0x0A, 0x0B, 0x0A, 0x0D, 0x09, 0x0C, 0x0D, 0x0C,
  0x0B, 0x0C, 0x0B, 0x0C, 0x0B, 0x0C, 0x0A, 0x0C, 0x0C, 0x0B, 0x0C, 0x0B, 0x0D, 0x0A, 0x0B, 0x0C,
  0x0D, 0x0C, 0x0D, 0x0C, 0x0C, 0x0D, 0x0C, 0x0D, 0x0B, 0x0C, 0x0D, 0x0C, 0x0D, 0x0E, 0x0D, 0x0B,
  0x0E, 0x0D, 0x0C, 0x0D, 0x0E, 0x0C, 0x0D, 0x0E, 0x0D, 0x0B, 0x0D, 0x0D, 0x0C, 0x0C, 0x0E, 0x0D,
  0x0E, 0x0E, 0x0D, 0x0E, 0x0B, 0x0E, 0x0C, 0x0E, 0x0D, 0x0D, 0x0E, 0x0E, 0x0D, 0x0C, 0x0F, 0x0F,
};

const uint8_t _ar_dacC[AR_DAC_LEVELS] = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x01, 0x02, 0x02,
  0x02, 0x03, 0x01, 0x01, 0x00, 0x04, 0x01, 0x03, 0x01, 0x01, 0x02, 0x02, 0x02, 0x03, 0x01, 0x00,
  0x01, 0x04, 0x02, 0x02, 0x03, 0x03, 0x01, 0x00, 0x02, 0x05, 0x03, 0x01, 0x00, 0x02, 0x05, 0x02,
  0x03, 0x00, 0x01, 0x02, 0x03, 0x07, 0x01, 0x01, 0x01, 0x00, 0x03, 0x00, 0x07, 0x01, 0x02, 0x04,
  0x06, 0x05, 0x05, 0x01, 0x02, 0x00, 0x03, 0x02, 0x01, 0x04, 0x04, 0x06, 0x05, 0x08, 0x08, 0x00,
  0x05, 0x02, 0x02, 0x03, 0x01, 0x01, 0x04, 0x04, 0x06, 0x06, 0x05, 0x01, 0x06, 0x05, 0x07, 0x07,
  0x00, 0x01, 0x04, 0x06, 0x05, 0x03, 0x01, 0x01, 0x04, 0x04, 0x00, 0x07, 0x09, 0x09, 0x00, 0x05,
  0x08, 0x00, 0x00, 0x01, 0x00, 0x03, 0x0A, 0x09, 0x01, 0x00, 0x08, 0x04, 0x00, 0x08, 0x04, 0x00,
  0x05, 0x07, 0x03, 0x05, 0x04, 0x02, 0x05, 0x04, 0x02, 0x03, 0x04, 0x07, 0x06, 0x00, 0x07, 0x08,
  0x03, 0x04, 0x08, 0x02, 0x03, 0x07, 0x06, 0x00, 0x01, 0x0A, 0x03, 0x01, 0x07, 0x09, 0x04, 0x08,
  0x07, 0x03, 0x00, 0x04, 0x02, 0x05, 0x07, 0x0A, 0x06, 0x05, 0x09, 0x06, 0x08, 0x0A, 0x09, 0x00,
  0x04, 0x08, 0x05, 0x0A, 0x04, 0x06, 0x05, 0x09, 0x0A, 0x06, 0x07, 0x09, 0x00, 0x00, 0x08, 0x09,
  0x03, 0x04, 0x08, 0x05, 0x05, 0x0A, 0x06, 0x06, 0x09, 0x0A, 0x07, 0x0B, 0x0C, 0x09, 0x00, 0x08,
  0x08, 0x03, 0x0A, 0x04, 0x0B, 0x05, 0x0A, 0x06, 0x0C, 0x09, 0x09, 0x07, 0x0B, 0x0C, 0x00, 0x01,
};

// **************************************************************************
// Stream bytes (see the manual)
// **************************************************************************

#define _AR_GO              0x47  // NABU: player installed, start streaming
#define _AR_CTL_STOP        0x00  // NABU: stop
#define _AR_STREAM_END      0xf0  // adapter: the sound is over (repeats until STOP)
#define _AR_STREAM_CLOSED   0xf1  // adapter: closed, nothing more follows

// **************************************************************************
// Internal state
// **************************************************************************

uint8_t _ar_TmpOriginalInterrupt = 0;

// High byte of the 256 byte aligned table page (0 until the tables are copied there)
uint8_t _ar_tblHi = 0;

// Which DAC mode the tables hold (0xff = none yet), its silence and its top level
uint8_t _ar_tblMode = 0xff;
uint8_t _ar_silence = _AR_SILENCE_CLASSIC;
uint8_t _ar_topLevel = 15;

#ifndef AR_TABLE_ADDRESS
  // Not given an initializer on purpose: it's filled at run time before it's used, and an
  // initializer would add 1 KB of zeros to the program file.
  uint8_t _ar_tblMem[256 * 3 + 255];
#endif

// Filled by the player interrupt while a sound plays
volatile uint8_t _ar_info[16] = {0};    // info values, indexed by code - 0xE0
volatile uint8_t _ar_infoIdx = 0;       // which info value the next byte is
volatile uint8_t _ar_lastSample = _AR_SILENCE_CLASSIC;
volatile uint8_t _ar_ended = 0;         // 0xF0 seen: the sound is over
volatile uint8_t _ar_closed = 0;        // 0xF1 seen: the stream is closed

bool _ar_playing = false;

// Indexes into _ar_info
#define _AR_INFO_PROGRESS   0
#define _AR_INFO_MIC_LEVEL  1
#define _AR_INFO_FLAGS      2
#define _AR_INFO_SPEED      3
#define _AR_INFO_PITCH      4
#define _AR_INFO_VOLUME     5
#define _AR_INFO_SECONDS    6
#define _AR_INFO_OUT_LEVEL  7

void _ar_finish();

// **************************************************************************
// Player interrupts
// **************************************************************************

// -----------------------------------------------------------
// HCCA receive interrupt while a sound plays. Takes the place of
// NABU-LIB's isrHCCARX (vector 0) from ar_playStart() until the
// sound is over.
//
// 0x00-0xDF  a sample: set the three AY volumes from the tables
// 0xE0-0xEF  info: the next byte is its value (_ar_isrPayload)
// 0xF0       the sound is over
// 0xF1       the stream is closed
//
// About 240 T-states per sample, of the 352 between bytes.
// -----------------------------------------------------------
void _ar_isrPlay() __naked {

  __asm

    push af
    push hl

    in a, (_IO_HCCA)

    cp 0xe0
    jr nc, ar_isrNotSample

    ld (__ar_lastSample), a

    ; hl = table page + sample
    ld l, a
    ld a, (__ar_tblHi)
    ld h, a

    ; channel A volume
    ld a, 8
    out (_IO_AYLATCH), a
    ld a, (hl)
    out (_IO_AYDATA), a

    ; channel B volume (next page)
    inc h
    ld a, 9
    out (_IO_AYLATCH), a
    ld a, (hl)
    out (_IO_AYDATA), a

    ; channel C volume (next page)
    inc h
    ld a, 10
    out (_IO_AYLATCH), a
    ld a, (hl)
    out (_IO_AYDATA), a

    pop hl
    pop af

    ei
    reti

  ar_isrNotSample:

    cp 0xf0
    jr nc, ar_isrEnd

    ; 0xE0 - 0xEF: remember which value comes next and catch it with _ar_isrPayload
    and 0x0f
    ld (__ar_infoIdx), a

    ld hl, __ar_isrPayload
    ld (INTERUPT_VECTOR_MAP_ADDRESS), hl

    pop hl
    pop af

    ei
    reti

  ar_isrEnd:

    ; 0xF1 = closed (also means over), anything else from 0xF0 up = over
    cp 0xf1
    jr nz, ar_isrOver

    ld (__ar_closed), a

  ar_isrOver:

    ld a, 1
    ld (__ar_ended), a

    pop hl
    pop af

    ei
    reti

  __endasm;
}

// -----------------------------------------------------------
// HCCA receive interrupt for the byte after an info code: stores
// it in _ar_info[_ar_infoIdx] and puts _ar_isrPlay back. An end
// or close byte (a lost byte can put one here) is still handled.
// -----------------------------------------------------------
void _ar_isrPayload() __naked {

  __asm

    push af
    push hl

    in a, (_IO_HCCA)

    cp 0xf0
    jr nc, ar_isrPayloadEnd

    push de

    ld e, a

    ; hl = &_ar_info[_ar_infoIdx]
    ld a, (__ar_infoIdx)
    ld hl, __ar_info
    add a, l
    ld l, a
    adc a, h
    sub l
    ld h, a

    ld (hl), e

    pop de

    jr ar_isrPayloadDone

  ar_isrPayloadEnd:

    cp 0xf1
    jr nz, ar_isrPayloadOver

    ld (__ar_closed), a

  ar_isrPayloadOver:

    ld a, 1
    ld (__ar_ended), a

  ar_isrPayloadDone:

    ld hl, __ar_isrPlay
    ld (INTERUPT_VECTOR_MAP_ADDRESS), hl

    pop hl
    pop af

    ei
    reti

  __endasm;
}

// -----------------------------------------------------------
// Fills the 256 byte aligned table page for a DAC mode
// (AR_PLAY_DAC_* >> 4). Only does the work when the mode changes.
// -----------------------------------------------------------
void _ar_prepareTables(uint8_t mode) {

  if (mode > 2)
    mode = 0;

  if (mode == _ar_tblMode)
    return;

#ifdef AR_TABLE_ADDRESS
  uint8_t *base = (uint8_t *)(AR_TABLE_ADDRESS & 0xff00);
#else
  uint8_t *base = (uint8_t *)(((uint16_t)_ar_tblMem + 255) & 0xff00);
#endif

  if (mode == 2) {

    // HIFI: the tables above
    memcpy(base, _ar_dacA, AR_DAC_LEVELS);

    memcpy(base + 256, _ar_dacB, AR_DAC_LEVELS);

    memcpy(base + 512, _ar_dacC, AR_DAC_LEVELS);

    _ar_silence = _AR_SILENCE_HIFI;
    _ar_topLevel = (uint8_t)(AR_DAC_LEVELS - 1);
  } else if (mode == 1) {

    // SMOOTH: (0,0,0) (1,0,0) (1,1,0) (1,1,1) (2,1,1)... one channel steps at a time
    for (uint8_t k = 0; k < 46; k++) {

      base[k] = (k + 2) / 3;
      base[256 + k] = (k + 1) / 3;
      base[512 + k] = k / 3;
    }

    _ar_silence = _AR_SILENCE_SMOOTH;
    _ar_topLevel = 45;
  } else {

    // CLASSIC: the same volume on all three channels
    for (uint8_t k = 0; k < 16; k++) {

      base[k] = k;
      base[256 + k] = k;
      base[512 + k] = k;
    }

    _ar_silence = _AR_SILENCE_CLASSIC;
    _ar_topLevel = 15;
  }

  _ar_tblHi = (uint8_t)((uint16_t)base >> 8);
  _ar_tblMode = mode;
}

// -----------------------------------------------------------
// Silences the AY and puts it in "volume DAC" mode: tone period 0
// on all three channels (a steady level), noise off.
// Call with interrupts off.
// -----------------------------------------------------------
void _ar_ayDacMode() {

  ayWrite(8, 0);
  ayWrite(9, 0);
  ayWrite(10, 0);

  for (uint8_t r = 0; r < 6; r++)
    ayWrite(r, 0);

  // Tone on A/B/C, noise off. Bits 6/7 are the NABU's IO port directions.
  ayWrite(7, 0b01111000);
}

// **************************************************************************
// Internal helpers
// **************************************************************************

// Temporarily allow only the HCCA receive interrupt while we talk to the adapter.
// hcca_writeByte sets the transmit interrupt itself. A sound that is playing is
// stopped first, because the HCCA can't carry anything else while it plays.
void ar_focusInterrupts() {

  if (_ar_playing)
    _ar_finish();

  NABU_DisableInterrupts();

  _ar_TmpOriginalInterrupt = ayRead(IOPORTA);

  ayWrite(IOPORTA, INT_MASK_HCCARX);
}

// Put back whatever interrupts were enabled before ar_focusInterrupts().
//
// Interrupts go off first: hcca_writeByte turns them on, and once a sound has started the
// player interrupt selects AY registers 8-10. If it fired between selecting IOPORTA and
// writing it, the mask would land in channel C's volume and the program's interrupts
// (VDP, keyboard) would never come back.
void ar_restoreInterrupts() {

  NABU_DisableInterrupts();

  ayWrite(IOPORTA, _ar_TmpOriginalInterrupt);

  NABU_EnableInterrupts();
}

// Sends the recorder opcode and sub-command.
void _ar_cmd(uint8_t subCmd) {

  hcca_writeByte(0xf1);

  hcca_writeByte(subCmd);
}

// Sends a sub-command and returns the one-byte reply.
uint8_t _ar_cmdReply(uint8_t subCmd) {

  ar_focusInterrupts();

  _ar_cmd(subCmd);

  uint8_t result = hcca_readByte();

  ar_restoreInterrupts();

  return result;
}

// Sends a sub-command with a one-byte argument and returns the one-byte reply.
uint8_t _ar_cmdArgReply(uint8_t subCmd, uint8_t arg) {

  ar_focusInterrupts();

  _ar_cmd(subCmd);

  hcca_writeByte(arg);

  uint8_t result = hcca_readByte();

  ar_restoreInterrupts();

  return result;
}

// Sends a sub-command with two one-byte arguments and returns the one-byte reply.
uint8_t _ar_cmdArg2Reply(uint8_t subCmd, uint8_t arg1, uint8_t arg2) {

  ar_focusInterrupts();

  _ar_cmd(subCmd);

  hcca_writeByte(arg1);

  hcca_writeByte(arg2);

  uint8_t result = hcca_readByte();

  ar_restoreInterrupts();

  return result;
}

// Sends a sub-command, a slot and a string (up to 255 characters) and returns the reply.
uint8_t _ar_cmdSlotText(uint8_t subCmd, uint8_t slot, const char *text) {

  uint8_t len = 0;

  if (text != NULL)
    while (len < AR_MAX_TEXT && text[len] != 0x00)
      len++;

  ar_focusInterrupts();

  _ar_cmd(subCmd);

  hcca_writeByte(slot);

  hcca_writeByte(len);

  hcca_writeBytes(0, len, (uint8_t *)text);

  uint8_t result = hcca_readByte();

  ar_restoreInterrupts();

  return result;
}

// **************************************************************************
// Setup
// **************************************************************************

// -----------------------------------------------------------
// Returns true when the Internet Adapter has the audio
// recorder. MUST be called before any other ar_ function: an
// older adapter does not answer 0xF1 and the NABU would hang.
//
// This only checks the adapter version. ar_init() then tells you
// whether the microphone is enabled and working on the PC.
// -----------------------------------------------------------
bool ar_isSupported() {

  uint8_t version[14];
  const char *minVersion = AR_MIN_IA_VERSION;

  memset(version, 0x00, sizeof(version));

  ar_focusInterrupts();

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

  ar_restoreInterrupts();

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
// Starts the recorder fresh: every slot from before is forgotten
// and any recording is stopped.
//
// useMicrophone true opens the microphone at once, so the level,
// voice activity and pitch work straight away, and a missing or
// disabled microphone is reported here (AR_ERR_DISABLED,
// AR_ERR_UNSUPPORTED, AR_ERR_NO_MICROPHONE; ar_getLastError() has
// the reason). When it fails the recorder isn't initialized; call
// ar_init(false) to still play files and speech.
//
// useMicrophone false is for playback, files and text to speech.
// The microphone opens the first time you record or monitor.
// -----------------------------------------------------------
uint8_t ar_init(bool useMicrophone) {

  return _ar_cmdArg2Reply(0x00, AR_LIB_VERSION, useMicrophone ? 0x01 : 0x00);
}

// -----------------------------------------------------------
// Stops recording, releases the PC's microphone and forgets
// every slot. The adapter also does this by itself when the NABU
// resets (Init), so a program that runs until reset doesn't have
// to call it.
// -----------------------------------------------------------
uint8_t ar_close() {

  return _ar_cmdReply(0x01);
}

// -----------------------------------------------------------
// true opens the microphone (for the level, voice activity and
// pitch) without recording. false releases it, which also stops a
// recording in progress.
// -----------------------------------------------------------
uint8_t ar_setListening(bool on) {

  return _ar_cmdArgReply(0x16, on ? 0x01 : 0x00);
}

// -----------------------------------------------------------
// Gets readable text for the last error, such as "Slot 4 is
// empty". text must be AR_TEXT_SIZE (64) bytes.
// -----------------------------------------------------------
void ar_getLastError(uint8_t *text) {

  ar_focusInterrupts();

  _ar_cmd(0x15);

  hcca_readBytes(0, AR_TEXT_SIZE, text);

  ar_restoreInterrupts();

  text[AR_TEXT_SIZE - 1] = 0x00;
}

// **************************************************************************
// Recording
// **************************************************************************

// -----------------------------------------------------------
// Starts recording into slot (AR_AUTO_SLOT for the lowest free
// one; a slot with sound in it is replaced) and returns at once
// with the slot number, or AR_NO_SLOT (see ar_getLastError()).
//
// The adapter records in the background until maxMs, silence
// (AR_REC_STOP_ON_SILENCE), the memory limit or
// ar_stopRecording(). Starting a new recording finishes the one
// running. Watch it with ar_isRecording() / ar_getStatus().
// -----------------------------------------------------------
uint8_t ar_record(uint8_t slot, ArRecordParams *params) {

  ar_focusInterrupts();

  _ar_cmd(0x02);

  hcca_writeByte(slot);

  hcca_writeBytes(0, sizeof(ArRecordParams), (uint8_t *)params);

  uint8_t result = hcca_readByte();

  ar_restoreInterrupts();

  return result;
}

// Fills params and records into a free slot
uint8_t _ar_recordWith(uint8_t flags, uint32_t maxMs, uint16_t silenceMs, uint16_t voiceTimeoutMs) {

  ArRecordParams p;

  memset(&p, 0x00, sizeof(p));

  p.flags = flags;
  p.maxMs = maxMs;
  p.silenceMs = silenceMs;
  p.voiceTimeoutMs = voiceTimeoutMs;

  return ar_record(AR_AUTO_SLOT, &p);
}

// -----------------------------------------------------------
// Records for ms milliseconds into a free slot. Returns the slot.
// -----------------------------------------------------------
uint8_t ar_recordFor(uint16_t ms) {

  return _ar_recordWith(0, ms, 0, 0);
}

// -----------------------------------------------------------
// Records into a free slot until the person has been quiet for
// silenceMs after they started talking (or maxMs, 0 = no limit).
// The silence is trimmed off both ends. Returns the slot.
// -----------------------------------------------------------
uint8_t ar_recordUntilSilence(uint16_t silenceMs, uint16_t maxMs) {

  return _ar_recordWith(AR_REC_STOP_ON_SILENCE | AR_REC_TRIM, maxMs, silenceMs, 0);
}

// -----------------------------------------------------------
// The parrot: waits up to waitMs (0 = forever) for someone to
// talk, records what they say until silenceMs of quiet (or maxMs)
// and trims it. What was said just before the voice was detected
// is kept, so the first syllable isn't lost. Returns the slot. If
// nobody talks, the slot is deleted and the status says
// AR_STOP_NO_VOICE.
// -----------------------------------------------------------
uint8_t ar_recordVoice(uint16_t silenceMs, uint16_t maxMs, uint16_t waitMs) {

  return _ar_recordWith(AR_REC_START_ON_VOICE | AR_REC_STOP_ON_SILENCE | AR_REC_TRIM, maxMs, silenceMs, waitMs);
}

// -----------------------------------------------------------
// Records into a free slot until ar_stopRecording() (or the
// adapter's memory runs out). Returns the slot.
// -----------------------------------------------------------
uint8_t ar_recordUntilStopped() {

  return _ar_recordWith(0, 0, 0, 0);
}

// -----------------------------------------------------------
// Stops the recording. Returns the slot it went into, or
// AR_NO_SLOT when nothing was recording (or it was still waiting
// for a voice: that slot is deleted).
// -----------------------------------------------------------
uint8_t ar_stopRecording() {

  return _ar_cmdReply(0x03);
}

// **************************************************************************
// Listening
// **************************************************************************

// -----------------------------------------------------------
// Gets everything about the recorder and the microphone. Works
// while it records.
// -----------------------------------------------------------
void ar_getStatus(ArStatus *status) {

  ar_focusInterrupts();

  _ar_cmd(0x04);

  hcca_readBytes(0, sizeof(ArStatus), (uint8_t *)status);

  ar_restoreInterrupts();
}

// -----------------------------------------------------------
// Gets the microphone level (0-100) and the AR_FLAG_* flags. Two
// bytes: cheap enough to call every frame for a meter.
// -----------------------------------------------------------
void ar_getMeter(ArMeter *meter) {

  ar_focusInterrupts();

  _ar_cmd(0x05);

  hcca_readBytes(0, sizeof(ArMeter), (uint8_t *)meter);

  ar_restoreInterrupts();
}

// -----------------------------------------------------------
// Microphone level 0-100 (0 if the microphone isn't open).
// -----------------------------------------------------------
uint8_t ar_getLevel() {

  ArMeter m;

  ar_getMeter(&m);

  return m.level;
}

// -----------------------------------------------------------
// True while someone is talking into the microphone.
// -----------------------------------------------------------
bool ar_isVoice() {

  ArMeter m;

  ar_getMeter(&m);

  return (m.flags & AR_FLAG_VOICE) != 0;
}

// -----------------------------------------------------------
// True while recording, or waiting for someone to talk.
// -----------------------------------------------------------
bool ar_isRecording() {

  ArMeter m;

  ar_getMeter(&m);

  return (m.flags & (AR_FLAG_RECORDING | AR_FLAG_WAITING)) != 0;
}

// -----------------------------------------------------------
// Gets the latest count (up to AR_MAX_READ) microphone samples,
// averaged down to rateHz (0 = 8000), as unsigned 8-bit, 128 =
// silence. AR_READ_FILL scales them so the loudest fills 0-255.
// For an oscilloscope, 40 samples at 4000 Hz is 10 ms.
// -----------------------------------------------------------
void ar_readLive(uint8_t flags, uint16_t rateHz, uint16_t count, uint8_t *buf) {

  ar_focusInterrupts();

  _ar_cmd(0x0e);

  hcca_writeByte(flags);

  hcca_writeUInt16(rateHz);

  hcca_writeUInt16(count);

  hcca_readBytes(0, count, buf);

  ar_restoreInterrupts();
}

// **************************************************************************
// Slots
// **************************************************************************

// -----------------------------------------------------------
// Gets a slot's state, length, levels and where it came from.
// state is AR_SLOT_EMPTY for an empty or out of range slot.
// -----------------------------------------------------------
void ar_getSlotInfo(uint8_t slot, ArSlotInfo *info) {

  ar_focusInterrupts();

  _ar_cmd(0x06);

  hcca_writeByte(slot);

  hcca_readBytes(0, sizeof(ArSlotInfo), (uint8_t *)info);

  ar_restoreInterrupts();
}

// -----------------------------------------------------------
// Gets which slots have sound: bitmap must be 32 bytes. Test a
// slot with ar_slotUsed().
// -----------------------------------------------------------
void ar_listSlots(uint8_t *bitmap) {

  ar_focusInterrupts();

  _ar_cmd(0x07);

  hcca_readBytes(0, 32, bitmap);

  ar_restoreInterrupts();
}

// -----------------------------------------------------------
// True when slot is set in a bitmap from ar_listSlots().
// -----------------------------------------------------------
bool ar_slotUsed(const uint8_t *bitmap, uint8_t slot) {

  return (bitmap[slot >> 3] & (1 << (slot & 7))) != 0;
}

// -----------------------------------------------------------
// Deletes a slot (AR_ALL_SLOTS for every slot). Deleting the slot
// that is recording stops the recording.
// -----------------------------------------------------------
uint8_t ar_deleteSlot(uint8_t slot) {

  return _ar_cmdArgReply(0x08, slot);
}

// -----------------------------------------------------------
// Deletes every slot.
// -----------------------------------------------------------
uint8_t ar_deleteAll() {

  return ar_deleteSlot(AR_ALL_SLOTS);
}

// -----------------------------------------------------------
// Copies src into dst (AR_AUTO_SLOT for a free slot). Returns the
// new slot or AR_NO_SLOT.
// -----------------------------------------------------------
uint8_t ar_copySlot(uint8_t src, uint8_t dst) {

  return _ar_cmdArg2Reply(0x09, src, dst);
}

// -----------------------------------------------------------
// Adds src to the end of dst. src can be dst (it doubles).
// -----------------------------------------------------------
uint8_t ar_appendSlot(uint8_t dst, uint8_t src) {

  return _ar_cmdArg2Reply(0x14, dst, src);
}

// -----------------------------------------------------------
// Keeps only startMs to endMs (0 = the end) of a slot.
// -----------------------------------------------------------
uint8_t ar_trimSlot(uint8_t slot, uint32_t startMs, uint32_t endMs) {

  ar_focusInterrupts();

  _ar_cmd(0x0a);

  hcca_writeByte(slot);

  hcca_writeUInt32(startMs);

  hcca_writeUInt32(endMs);

  uint8_t result = hcca_readByte();

  ar_restoreInterrupts();

  return result;
}

// -----------------------------------------------------------
// Cuts the quiet off both ends of a slot.
// -----------------------------------------------------------
uint8_t ar_trimSilence(uint8_t slot) {

  return _ar_cmdArgReply(0x0b, slot);
}

// -----------------------------------------------------------
// The outline of a slot for drawing it: the slot is split into
// count parts (0 = 256) and buf gets the loudest sample of each,
// 0-255 where 255 is the slot's loudest sample. All zero for an
// empty slot. Works while it records.
// -----------------------------------------------------------
void ar_getPeaks(uint8_t slot, uint8_t count, uint8_t *buf) {

  ar_focusInterrupts();

  _ar_cmd(0x10);

  hcca_writeByte(slot);

  hcca_writeByte(count);

  hcca_readBytes(0, count == 0 ? 256 : count, buf);

  ar_restoreInterrupts();
}

// -----------------------------------------------------------
// Reads count (up to AR_MAX_READ) samples of a slot from offsetMs,
// averaged down to rateHz (0 = 8000), as unsigned 8-bit, 128 =
// silence (also past the end). AR_READ_FILL scales by the slot's
// loudest sample. Works while the slot records: you get what's
// recorded so far, so the NABU can process a recording live.
// -----------------------------------------------------------
void ar_readSlot(uint8_t slot, uint8_t flags, uint16_t rateHz, uint32_t offsetMs, uint16_t count, uint8_t *buf) {

  ar_focusInterrupts();

  _ar_cmd(0x0f);

  hcca_writeByte(slot);

  hcca_writeByte(flags);

  hcca_writeUInt16(rateHz);

  hcca_writeUInt32(offsetMs);

  hcca_writeUInt16(count);

  hcca_readBytes(0, count, buf);

  ar_restoreInterrupts();
}

// -----------------------------------------------------------
// Plays src through the effects into a new slot (AR_AUTO_SLOT for
// a free one) instead of out of the speaker, e.g. to keep a
// reversed chipmunk copy. Returns the new slot or AR_NO_SLOT.
// -----------------------------------------------------------
uint8_t ar_render(uint8_t src, uint8_t dst, ArPlayParams *fx) {

  ar_focusInterrupts();

  _ar_cmd(0x0d);

  hcca_writeByte(src);

  hcca_writeByte(dst);

  hcca_writeBytes(0, sizeof(ArPlayParams), (uint8_t *)fx);

  uint8_t result = hcca_readByte();

  ar_restoreInterrupts();

  return result;
}

// **************************************************************************
// Files and speech
// **************************************************************************

// -----------------------------------------------------------
// Saves a slot as a WAV file (16 kHz, 16-bit, mono) in the
// RetroNET Store, e.g. "RECORDINGS/HELLO.WAV". Folders are made
// as needed.
// -----------------------------------------------------------
uint8_t ar_saveSlot(uint8_t slot, const char *filename) {

  return _ar_cmdSlotText(0x11, slot, filename);
}

// -----------------------------------------------------------
// Loads a WAV or MP3 file from the RetroNET Store, or from an
// http(s) URL, into slot (AR_AUTO_SLOT for a free one). Up to 10
// minutes. Returns the slot or AR_NO_SLOT.
// -----------------------------------------------------------
uint8_t ar_loadFile(uint8_t slot, const char *filenameOrUrl) {

  return _ar_cmdSlotText(0x12, slot, filenameOrUrl);
}

// -----------------------------------------------------------
// Says text with the PC's text to speech into slot (AR_AUTO_SLOT
// for a free one), so it can be played with effects (robot!).
// Windows adapters only. Returns the slot or AR_NO_SLOT.
// -----------------------------------------------------------
uint8_t ar_speak(uint8_t slot, const char *text) {

  return _ar_cmdSlotText(0x13, slot, text);
}

// **************************************************************************
// Playback
// **************************************************************************

// -----------------------------------------------------------
// Normal speed and volume, no effects, the whole sound once.
// -----------------------------------------------------------
void ar_defaultPlayParams(ArPlayParams *fx) {

  memset(fx, 0x00, sizeof(ArPlayParams));

  fx->speedPct = 100;
  fx->volumePct = 100;
}

// -----------------------------------------------------------
// Starts playing a slot out of the NABU's speaker and returns at
// once. slot can be AR_LIVE_SLOT for the live microphone. fx can
// be NULL for normal playback.
//
// Returns AR_OK, or why not (AR_ERR_EMPTY_SLOT...). While it
// plays, the program keeps running: call ar_isPlaying() often (it
// tidies up when the sound is over), read ar_playProgress() /
// ar_playLevel(), and change it with ar_playControl().
//
// A slot that is still recording is followed: it plays what has
// been recorded and keeps up with the microphone until the
// recording ends (unless fx->flags has AR_PLAY_NO_FOLLOW).
// -----------------------------------------------------------
uint8_t ar_playStart(uint8_t slot, ArPlayParams *fx) {

  ArPlayParams defaults;

  if (fx == NULL) {

    ar_defaultPlayParams(&defaults);

    fx = &defaults;
  }

  // Also stops a sound that is already playing
  ar_focusInterrupts();

  _ar_cmd(0x0c);

  hcca_writeByte(slot);

  hcca_writeBytes(0, sizeof(ArPlayParams), (uint8_t *)fx);

  uint8_t result = hcca_readByte();

  if (result != AR_OK) {

    ar_restoreInterrupts();

    return result;
  }

  // Ready the player before telling the adapter to go, so no byte arrives early
  _ar_prepareTables((fx->flags & AR_PLAY_DAC_MASK) >> 4);

  _ar_ended = 0;
  _ar_closed = 0;
  _ar_lastSample = _ar_silence;

  memset((uint8_t *)_ar_info, 0x00, sizeof(_ar_info));

  _ar_info[_AR_INFO_SPEED] = (uint8_t)(fx->speedPct / 2);
  _ar_info[_AR_INFO_PITCH] = (uint8_t)(fx->pitch + 64);
  _ar_info[_AR_INFO_VOLUME] = fx->volumePct / 2;

  // hcca_writeByte turned interrupts back on: the vector is two bytes, so swap it with
  // them off
  NABU_DisableInterrupts();

  _ar_ayDacMode();

  *(volatile uint16_t *)INTERUPT_VECTOR_MAP_ADDRESS = (uint16_t)_ar_isrPlay;

  _ar_playing = true;

  // Turns interrupts on again: from here on bytes go to the player
  hcca_writeByte(_AR_GO);

  // Back to the program's interrupts, making sure HCCA receive is one of them
  _ar_TmpOriginalInterrupt |= INT_MASK_HCCARX;

  ar_restoreInterrupts();

  return AR_OK;
}

// -----------------------------------------------------------
// Ends playback: tells the adapter to stop, puts NABU-LIB's HCCA
// interrupt back, throws away whatever was still on its way and
// restores the AY for NABU-LIB's sound functions.
// -----------------------------------------------------------
void _ar_finish() {

  if (!_ar_playing)
    return;

  _ar_playing = false;

  hcca_writeByte(_AR_CTL_STOP);

  NABU_DisableInterrupts();

  *(volatile uint16_t *)INTERUPT_VECTOR_MAP_ADDRESS = (uint16_t)isrHCCARX;

  ayWrite(8, 0);
  ayWrite(9, 0);
  ayWrite(10, 0);

  NABU_EnableInterrupts();

  // Everything up to the adapter's 0xF1 is left over from the stream
  while (!_ar_closed) {

    if (hcca_isRxBufferAvailable() && hcca_readByte() == _AR_STREAM_CLOSED)
      _ar_closed = 1;
  }

  initNABULIBAudio();
}

// -----------------------------------------------------------
// True while a sound plays. Call it often: when the sound is over
// it finishes up (puts the HCCA and AY back) and returns false.
// -----------------------------------------------------------
bool ar_isPlaying() {

  if (!_ar_playing)
    return false;

  if (_ar_ended) {

    _ar_finish();

    return false;
  }

  return true;
}

// -----------------------------------------------------------
// Changes the sound while it plays. control is one of AR_CTL_*:
// speed, pitch, volume, pause, reverse, echo, robot, jump back or
// ahead, restart. Ignored when nothing is playing.
// -----------------------------------------------------------
void ar_playControl(uint8_t control) {

  if (!_ar_playing || _ar_ended || control == _AR_CTL_STOP || control > AR_CTL_RESET_FX)
    return;

  hcca_writeByte(control);
}

// -----------------------------------------------------------
// Stops playing at once.
// -----------------------------------------------------------
void ar_playStop() {

  _ar_finish();
}

// -----------------------------------------------------------
// Plays a slot (or AR_LIVE_SLOT) and waits until it's over. fx can
// be NULL for normal playback. Returns AR_OK or why it couldn't
// play.
// -----------------------------------------------------------
uint8_t ar_play(uint8_t slot, ArPlayParams *fx) {

  uint8_t result = ar_playStart(slot, fx);

  if (result != AR_OK)
    return result;

  while (ar_isPlaying());

  return AR_OK;
}

// -----------------------------------------------------------
// Plays a slot normally and waits until it's over.
// -----------------------------------------------------------
uint8_t ar_playSlot(uint8_t slot) {

  return ar_play(slot, NULL);
}

// -----------------------------------------------------------
// Plays the live microphone out of the NABU's speaker, delayed by
// delayMs (0 - 5000), through fx (NULL = no effects; echo, pitch
// and robot work, speed and reverse don't). Runs until
// ar_playStop(). Keep the volume down or use headphones: the
// microphone hears the NABU and it can howl.
// -----------------------------------------------------------
uint8_t ar_monitorStart(uint16_t delayMs, ArPlayParams *fx) {

  ArPlayParams p;

  if (fx == NULL)
    ar_defaultPlayParams(&p);
  else
    memcpy(&p, fx, sizeof(ArPlayParams));

  p.liveDelayMs = delayMs;

  return ar_playStart(AR_LIVE_SLOT, &p);
}

// -----------------------------------------------------------
// While playing: how far through the slot, 0-100 (0 for live).
// These read what the stream reports about 10 times a second; no
// adapter traffic.
// -----------------------------------------------------------
uint8_t ar_playProgress() {

  return _ar_info[_AR_INFO_PROGRESS];
}

// -----------------------------------------------------------
// While playing: loudness of what's playing, 0-100.
// -----------------------------------------------------------
uint8_t ar_playLevel() {

  return _ar_info[_AR_INFO_OUT_LEVEL];
}

// -----------------------------------------------------------
// While playing: microphone level, 0-100.
// -----------------------------------------------------------
uint8_t ar_playMicLevel() {

  return _ar_info[_AR_INFO_MIC_LEVEL];
}

// -----------------------------------------------------------
// While playing: AR_PF_* flags.
// -----------------------------------------------------------
uint8_t ar_playFlags() {

  return _ar_info[_AR_INFO_FLAGS];
}

// -----------------------------------------------------------
// While playing: the current speed in percent.
// -----------------------------------------------------------
uint16_t ar_playSpeed() {

  return (uint16_t)_ar_info[_AR_INFO_SPEED] * 2;
}

// -----------------------------------------------------------
// While playing: the current pitch shift in semitones.
// -----------------------------------------------------------
int8_t ar_playPitch() {

  return (int8_t)(_ar_info[_AR_INFO_PITCH] - 64);
}

// -----------------------------------------------------------
// While playing: the current volume in percent.
// -----------------------------------------------------------
uint8_t ar_playVolume() {

  return _ar_info[_AR_INFO_VOLUME] * 2;
}

// -----------------------------------------------------------
// While playing: seconds played (not counting pauses).
// -----------------------------------------------------------
uint8_t ar_playSeconds() {

  return _ar_info[_AR_INFO_SECONDS];
}

// -----------------------------------------------------------
// The last sample byte played, raw: 0-15 (CLASSIC), 0-45 (SMOOTH)
// or 0-223 (HIFI). Use ar_playSwing() for something that doesn't
// depend on the mode.
// -----------------------------------------------------------
uint8_t ar_playSample() {

  return _ar_lastSample;
}

// -----------------------------------------------------------
// How far the last sample played is from silence, 0-100 (either
// direction). Changes 10169 times a second: sample it for a jumpy,
// live looking meter or a moving waveform.
// -----------------------------------------------------------
uint8_t ar_playSwing() {

  uint8_t s = _ar_lastSample;
  uint8_t d;
  uint8_t range;

  if (s >= _ar_silence) {

    d = s - _ar_silence;
    range = _ar_topLevel - _ar_silence;
  } else {

    d = _ar_silence - s;
    range = _ar_silence;
  }

  if (range == 0)
    return 0;

  return (uint8_t)((uint16_t)d * 100 / range);
}

// **************************************************************************
// Convenience
// **************************************************************************

// -----------------------------------------------------------
// Short readable name for a result code, never NULL.
// -----------------------------------------------------------
const char *ar_resultName(uint8_t result) {

  switch (result) {

    case AR_OK:
      return "OK";

    case AR_ERR_DISABLED:
      return "DISABLED";

    case AR_ERR_UNSUPPORTED:
      return "UNSUPPORTED";

    case AR_ERR_NO_MICROPHONE:
      return "NO MICROPHONE";

    case AR_ERR_NOT_INIT:
      return "NOT INIT";

    case AR_ERR_BAD_ARG:
      return "BAD ARG";

    case AR_ERR_NO_SLOT:
      return "NO FREE SLOT";

    case AR_ERR_EMPTY_SLOT:
      return "EMPTY SLOT";

    case AR_ERR_BUSY:
      return "BUSY";

    case AR_ERR_FILE:
      return "FILE ERROR";

    case AR_ERR_MEMORY:
      return "MEMORY FULL";
  }

  return "UNKNOWN";
}

// -----------------------------------------------------------
// Short readable name for ArStatus.stopReason, never NULL.
// -----------------------------------------------------------
const char *ar_stopReasonName(uint8_t reason) {

  switch (reason) {

    case AR_STOP_NONE:
      return "";

    case AR_STOP_MAX_TIME:
      return "TIME UP";

    case AR_STOP_SILENCE:
      return "SILENCE";

    case AR_STOP_NABU:
      return "STOPPED";

    case AR_STOP_NO_VOICE:
      return "NOBODY SPOKE";

    case AR_STOP_MEMORY:
      return "MEMORY FULL";

    case AR_STOP_DEVICE:
      return "MIC ERROR";
  }

  return "?";
}

#endif
