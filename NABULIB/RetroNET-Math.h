// ****************************************************************************************
// NABU-LIB RETRONET MATH
//
// DJ Sures (c) 2026
// https://nabu.ca
//
// Last updated on v2026.12.08.00
//
// Get latest copy and examples from: https://github.com/DJSures/NABU-LIB
//
// Hands maths the Z80 is slow at to the PC running the Internet Adapter, through the
// "RetroNET Math" plugin:
//
//   - TRUE RANDOM numbers from the PC's cryptographic random generator (fed by hardware
//     entropy), dice, shuffles, lottery draws, UUIDs, random points and directions
//   - 3D: 8 matrices, 16 models (12 built-in shapes), perspective projection, wireframes
//     with hidden lines removed and clipped to the screen, shaded polygons back to front
//   - GAME TRIG: sine / easing / perspective tables, angle + distance, polar, rotation,
//     aim-ahead interception, Bezier paths
//   - FLOATS (SDCC's IEEE float), 16.16 FIXED POINT and 32-bit INTEGERS: trig, powers,
//     logs, gamma, primes, factorials, a*b/c without overflow, number <-> text
//   - A CALCULATOR: "sin(pi/4)^2 + 3!" with variables, tables and plots of f(x)
//   - VECTORS and STATISTICS: dot / cross / normalize / reflect, mean / median / sort
//
// Every call is a round trip to the adapter: about a millisecond over TCP, a few over a
// serial cable. So send work in batches (a whole table, a whole model, every point at
// once) rather than one sin() per pixel. A table built at start-up costs one round trip
// and then runs at full Z80 speed.
//
// IMPORTANT
// ---------
// 1. Call mth_init() first and check for PL_OK. It checks the adapter is new enough for
//    plugins and asks for the plugin (the adapter downloads it the first time).
// 2. Code size: every function here is compiled into your program. Define one or more of
//    MTH_USE_RANDOM, MTH_USE_INTEGER, MTH_USE_REAL, MTH_USE_TRIG, MTH_USE_3D,
//    MTH_USE_VECTOR, MTH_USE_CALC, MTH_USE_STATS before including this file to get only
//    those groups. With none defined you get everything.
// 3. Float functions need -compiler=sdcc (its float is the IEEE single the plugin speaks).
//    Passing and returning floats needs no maths library; doing float arithmetic on the
//    NABU yourself does.
//
// Typical flow
// ------------
//   #include "NABU-LIB.h"
//   #include "RetroNET-Plugin.h"
//   #include "RetroNET-Math.h"
//
//   if (mth_init() != PL_OK)                        -> adapter too old / plugin not available
//
//   int16_t roll = mth_random(1, 6);                // a true random die roll
//
//   int16_t sine[256];                              // a sine table, -127..127
//   mth_table(MTH_TABLE_SIN, sine, 256, 127, 0);
//
//   mth_modelBuiltin(0, MTH_SHAPE_CUBE, 60, 0, NULL);   // a spinning cube
//   game loop:
//     mth_matIdentity(0);
//     mth_matRotateXYZ(0, ax, ay, 0);
//     mth_matTranslate(0, 0, 0, 250);
//     uint16_t n = mth_modelLines(0, 0, MTH_HIDE_BACK, lines, MAX_LINES);
//     ... draw n lines (MthLine: x0, y0, x1, y1 on a 256x192 screen)
//
// Include this after NABU-LIB.h and RetroNET-Plugin.h.
// **********************************************************************************************

// **********************************************************************************************
// CONVENTIONS
// -----------
// angle16   a binary angle: 65536 is a full circle, 16384 = 90 degrees, 0 points along +x
//           and 16384 along +y. The high byte is a 256-step angle. MTH_DEG(d) converts.
// fx8       8.8 fixed point in an int16_t: 256 = 1.0
// fx16      16.16 fixed point in an int32_t: 65536 = 1.0
// counts    arrays are 1..256 entries unless a function says otherwise. A count of 0 does
//           nothing.
// mth_status  functions that can fail leave MTH_OK or an MTH_ERR_* code here.
//
// 3D        camera space: +x right, +y up, the camera at the origin looking along +z.
//           Screen x = cx + x * focal / z, screen y = cy - y * focal / z. Defaults: focal
//           200, centre 128,96, near plane 8, screen 256x192 (see mth_projection).
//           Matrix operations happen AFTER what the matrix already does: identity, rotate,
//           translate spins an object about its centre, then moves it.
//           Faces list their vertices counter-clockwise as seen from outside the model.
// **********************************************************************************************

// **********************************************************************************************
// FUNCTION INDEX
// --------------
// SETUP
//   uint8_t  mth_init()                                  PL_OK, PL_ERR_*, or MTH_ERR_OLD_ADAPTER
//   bool     mth_ping()
//
// TRUE RANDOM                                                                    MTH_USE_RANDOM
//   void     mth_randomBytes(uint8_t *out, uint16_t count)        any count
//   uint8_t  mth_randomByte()
//   uint16_t mth_randomUInt16()
//   int16_t  mth_random(int16_t min, int16_t max)                 both ends included, unbiased
//   int32_t  mth_random32(int32_t min, int32_t max)
//   uint16_t mth_dice(uint8_t count, uint8_t sides, uint8_t *rolls)   total; rolls may be NULL
//   void     mth_shuffle(uint8_t *out, uint16_t count)           0..count-1 in random order
//   uint8_t  mth_sample(uint16_t *out, uint8_t count, uint16_t n) distinct values 0..n-1
//   float    mth_randomFloat()                                    0 <= f < 1
//   float    mth_randomGauss(float mean, float stddev)
//   void     mth_uuid(uint8_t *out16)
//   void     mth_randomFill(uint8_t *out, uint16_t count, uint8_t min, uint8_t max)
//   void     mth_randomInCircle(int16_t radius, int16_t *x, int16_t *y)
//   void     mth_randomOnSphere(int16_t length, MthVec3 *out)
//   uint8_t  mth_randomWeighted(uint8_t *weights, uint16_t count)  index, chance ~ weight
//
// INTEGERS (int32)                                                              MTH_USE_INTEGER
//   int32_t  mth_intOp(uint8_t op, int32_t a, int32_t b)          MTH_INT_* ops; sets mth_status
//   int32_t  mth_intFunc(uint8_t fn, int32_t a)                   MTH_IFN_* functions
//   int32_t  mth_mulDiv(int32_t a, int32_t b, int32_t c)          a * b / c, rounded, 64-bit middle
//   uint8_t  mth_intToText(int32_t a, uint8_t base, uint8_t flags, char *out)   MTH_INT_TEXT_SIZE
//   int32_t  mth_textToInt(char *text, uint8_t base)              base 0 = 0x / $ / 0b / % / decimal
//   uint8_t  mth_factorize(uint32_t a, uint32_t *primes, uint8_t *exponents)    max 9 primes
//   + shortcuts: mth_mul32 mth_div32 mth_mod32 mth_pow32 mth_gcd mth_lcm mth_isqrt
//                mth_factorial mth_isPrime mth_nextPrime mth_fibonacci
//
// REALS (float, fx16)                                                              MTH_USE_REAL
//   float    mth_fltOp(uint8_t op, float a, float b)              MTH_FOP_* ops
//   float    mth_fltFunc(uint8_t fn, float a)                     MTH_FN_* functions
//   void     mth_fltBatch(uint8_t fn, float *values, uint16_t count)   in place
//   uint8_t  mth_floatToText(float a, uint8_t decimals, char *out)     MTH_FLOAT_TEXT_SIZE
//   float    mth_textToFloat(char *text)
//   uint32_t mth_convert(uint8_t op, uint32_t raw)                MTH_CV_* (bits in, bits out)
//   float    mth_intToFloat(int32_t a) / int32_t mth_floatToInt(float a)   rounded
//   int32_t  mth_floatToFx16(float a) / float mth_fx16ToFloat(int32_t a)
//   uint8_t  mth_quadratic(float a, float b, float c, float *r1, float *r2)  real roots 0-2
//   float    mth_polynomial(float x, float *coefficients, uint8_t count)    highest power first
//   int32_t  mth_fxOp(uint8_t op, int32_t a, int32_t b) / mth_fxFunc(uint8_t fn, int32_t a)
//   + shortcuts: mth_sin mth_cos mth_tan mth_atan2 mth_sqrt mth_pow mth_exp mth_ln mth_log10
//                mth_sind mth_cosd mth_fxMul mth_fxDiv mth_fxSqrt mth_fxSin mth_fxCos
//
// GAME TRIG                                                                        MTH_USE_TRIG
//   void     mth_table(uint8_t kind, int16_t *out, uint16_t count, int16_t scale, int16_t offset)
//   void     mth_table8(uint8_t kind, uint8_t *out, uint16_t count, int16_t scale, int16_t offset)
//   uint16_t mth_angleTo(int16_t dx, int16_t dy, uint16_t *distance)  angle16; distance may be NULL
//   void     mth_polar(uint16_t angle, int16_t length, int16_t *x, int16_t *y)
//   void     mth_sinCos(uint16_t angle, int16_t scale, int16_t *s, int16_t *c)
//   void     mth_rotate2D(uint16_t angle, int16_t cx, int16_t cy, MthPoint *pts, uint16_t count)
//   bool     mth_intercept(MthPoint *shooter, MthPoint *target, int16_t vx, int16_t vy,
//                          int16_t speed, uint16_t *angle, uint16_t *frames)   fx8 speeds
//   void     mth_bezier(MthPoint *p4, MthPoint *out, uint16_t count)
//
// 3D                                                                                 MTH_USE_3D
//   uint8_t  mth_matIdentity(uint8_t m)
//   uint8_t  mth_matRotate(uint8_t m, uint8_t axis, uint16_t angle)   MTH_AXIS_X / Y / Z
//   uint8_t  mth_matRotateXYZ(uint8_t m, uint16_t ax, uint16_t ay, uint16_t az)
//   uint8_t  mth_matTranslate(uint8_t m, int16_t x, int16_t y, int16_t z)
//   uint8_t  mth_matScale(uint8_t m, int16_t sx, int16_t sy, int16_t sz)     fx8
//   uint8_t  mth_matMultiply(uint8_t dst, uint8_t first, uint8_t then)
//   uint8_t  mth_matLookAt(uint8_t m, MthVec3 *eye, MthVec3 *target)
//   uint8_t  mth_matSet(uint8_t m, float *m16) / void mth_matGet(uint8_t m, float *m16)
//   uint8_t  mth_matInvert(uint8_t dst, uint8_t src) / mth_matCopy(uint8_t dst, uint8_t src)
//   void     mth_transform(uint8_t m, MthVec3 *pts, uint16_t count)           in place
//   void     mth_project(uint8_t m, MthVec3 *in, MthPoint *out, uint16_t count)
//   void     mth_project8(uint8_t m, MthVec3 *in, MthPoint8 *out, uint16_t count)
//   uint8_t  mth_projection(int16_t focal, int16_t cx, int16_t cy, int16_t nearZ,
//                           int16_t width, int16_t height)
//   uint8_t  mth_light(int16_t x, int16_t y, int16_t z)      direction towards the light
//   uint8_t  mth_modelVertices(uint8_t slot, MthVec3 *v, uint16_t count)
//   uint8_t  mth_modelEdges(uint8_t slot, uint8_t *pairs, uint16_t count)
//   uint8_t  mth_modelFaces(uint8_t slot, uint8_t *faces, uint16_t count, uint16_t bytes)
//   uint16_t mth_modelBuiltin(uint8_t slot, uint8_t shape, int16_t size, uint8_t detail,
//                             MthModelInfo *info)          vertices; info may be NULL
//   void     mth_modelInfo(uint8_t slot, MthModelInfo *info)
//   uint16_t mth_modelLines(uint8_t slot, uint8_t m, uint8_t flags, MthLine *out, uint16_t max)
//   uint16_t mth_sceneLines(uint8_t *slotMatrixPairs, uint8_t count, uint8_t flags,
//                           MthLine *out, uint16_t max)
//   uint16_t mth_modelPoints(uint8_t slot, uint8_t m, MthPoint8 *out, uint16_t max)
//   uint8_t  mth_modelPolygons(uint8_t slot, uint8_t m, uint8_t flags, uint8_t *buf,
//                              uint16_t bufSize)           faces stored (see the function)
//
// VECTORS                                                                        MTH_USE_VECTOR
//   int32_t  mth_vecDot(MthVec3 *a, MthVec3 *b)
//   void     mth_vecCross(MthVec3 *a, MthVec3 *b, int32_t *out3)
//   uint16_t mth_vecLength(MthVec3 *a)
//   void     mth_vecNormalize(MthVec3 *v, int16_t length)                   in place
//   uint16_t mth_vecAngle(MthVec3 *a, MthVec3 *b)                          angle16 0..32768
//   void     mth_vecReflect(MthVec3 *v, MthVec3 *normal)                    in place
//
// CALCULATOR                                                                       MTH_USE_CALC
//   uint8_t  mth_eval(char *expr, float *value, int32_t *intValue, char *text, uint8_t textSize)
//   uint8_t  mth_evalTable(char *expr, float x0, float dx, float *out, uint16_t count)
//   uint8_t  mth_evalPlot(char *expr, float xmin, float xmax, float ymin, float ymax,
//                         uint8_t *rows, uint16_t count, uint16_t height)
//   uint8_t  mth_setVar(char *name, float value) / float mth_getVar(char *name)
//
// STATISTICS                                                                      MTH_USE_STATS
//   void     mth_stats(int16_t *values, uint16_t count, MthStats *out)
//   void     mth_sort(int16_t *values, uint16_t count, bool descending)    in place
//   void     mth_sortIndex(int16_t *values, uint16_t count, bool descending, uint8_t *indexes)
//   void     mth_linReg(MthPoint *pts, uint16_t count, float *slope, float *intercept, float *r)
// **********************************************************************************************

#ifndef RETRONET_MATH_H
#define RETRONET_MATH_H

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "NABU-LIB.h"
#include "RetroNET-Plugin.h"

// **************************************************************************
// Configuration
// **************************************************************************

// The plugin's id. Define your own before including this file to override it.
#ifndef MTH_PLUGIN_ID
#define MTH_PLUGIN_ID 0x0002
#endif

// No group asked for: all of them
#if !defined(MTH_USE_RANDOM) && !defined(MTH_USE_INTEGER) && !defined(MTH_USE_REAL) && !defined(MTH_USE_TRIG) && !defined(MTH_USE_3D) && !defined(MTH_USE_VECTOR) && !defined(MTH_USE_CALC) && !defined(MTH_USE_STATS)
#define MTH_USE_RANDOM
#define MTH_USE_INTEGER
#define MTH_USE_REAL
#define MTH_USE_TRIG
#define MTH_USE_3D
#define MTH_USE_VECTOR
#define MTH_USE_CALC
#define MTH_USE_STATS
#endif

// **************************************************************************
// Status codes (mth_status and return values)
// **************************************************************************

#define MTH_OK                  0x00
#define MTH_ERR_OVERFLOW        0x01  // the answer didn't fit: the low 32 bits are returned
#define MTH_ERR_DIV_ZERO        0x02  // divide by zero (calculator: any maths error)
#define MTH_ERR_INVALID         0x03  // bad argument, slot or matrix number
#define MTH_ERR_SYNTAX          0x04  // text couldn't be read
#define MTH_ERR_UNKNOWN_NAME    0x05  // the calculator met a name it doesn't know
#define MTH_ERR_OLD_ADAPTER     0xFF  // mth_init: the adapter is older than PL_MIN_IA_VERSION

// **************************************************************************
// Types
// **************************************************************************

typedef struct {

  int16_t x;
  int16_t y;
  int16_t z;
} MthVec3;

typedef struct {

  int16_t x;
  int16_t y;
} MthPoint;

// A projected point on the screen
typedef struct {

  uint8_t x;
  uint8_t y;
  uint8_t flags;    // MTH_PT_BEHIND, MTH_PT_OFFSCREEN (then x, y are clamped to the edge)
} MthPoint8;

// A line clipped to the screen
typedef struct {

  uint8_t x0;
  uint8_t y0;
  uint8_t x1;
  uint8_t y1;
} MthLine;

typedef struct {

  uint16_t vertices;
  uint16_t edges;
  uint16_t faces;
} MthModelInfo;

typedef struct {

  int16_t min;
  int16_t max;
  int32_t sum;
  float   mean;
  float   median;
  float   stddev;
} MthStats;

// **************************************************************************
// Constants
// **************************************************************************

// Degrees to angle16 (a constant expression when d is a constant)
#define MTH_DEG(d)              ((uint16_t)((int32_t)(d) * 65536L / 360L))

#define MTH_AXIS_X              0
#define MTH_AXIS_Y              1
#define MTH_AXIS_Z              2

#define MTH_FX8(v)              ((int16_t)((v) * 256))      // MTH_FX8(1.5) = 384
#define MTH_FX16_ONE            65536L

#define MTH_HIDE_BACK           0x01  // mth_modelLines / mth_sceneLines / mth_modelPolygons

#define MTH_PT_BEHIND           0x01  // MthPoint8.flags: behind the near plane
#define MTH_PT_OFFSCREEN        0x02  //                  off the screen, clamped to the edge

#define MTH_INT_TEXT_SIZE       34    // mth_intToText buffer (32 binary digits, sign, NUL)
#define MTH_FLOAT_TEXT_SIZE     64    // mth_floatToText buffer

#define MTH_TEXT_UNSIGNED       0x01  // mth_intToText flags
#define MTH_TEXT_COMMAS         0x02

// mth_intOp
#define MTH_INT_ADD             0
#define MTH_INT_SUB             1
#define MTH_INT_MUL             2
#define MTH_INT_DIV             3     // truncates towards 0
#define MTH_INT_MOD             4     // sign of a
#define MTH_INT_POW             5
#define MTH_INT_MIN             6
#define MTH_INT_MAX             7
#define MTH_INT_GCD             8
#define MTH_INT_LCM             9
#define MTH_INT_AND             10
#define MTH_INT_OR              11
#define MTH_INT_XOR             12
#define MTH_INT_SHL             13
#define MTH_INT_SHR             14    // arithmetic (keeps the sign)
#define MTH_INT_USHR            15
#define MTH_INT_NCR             16    // combinations
#define MTH_INT_NPR             17    // permutations
#define MTH_INT_FLOORDIV        18    // rounds towards minus infinity
#define MTH_INT_EUCMOD          19    // always 0..|b|-1
#define MTH_INT_AVG             20    // (a + b) / 2 without overflow
#define MTH_INT_ABSDIFF         21

// mth_intFunc
#define MTH_IFN_ABS             0
#define MTH_IFN_NEG             1
#define MTH_IFN_ISQRT           2
#define MTH_IFN_ICBRT           3
#define MTH_IFN_FACTORIAL       4
#define MTH_IFN_ISPRIME         5     // 1 or 0
#define MTH_IFN_NEXTPRIME       6     // smallest prime > a
#define MTH_IFN_PREVPRIME       7     // largest prime < a
#define MTH_IFN_POPCOUNT        8
#define MTH_IFN_BITLENGTH       9
#define MTH_IFN_DIGITSUM        10
#define MTH_IFN_DIGITCOUNT      11
#define MTH_IFN_REVERSE         12    // 123 -> 321
#define MTH_IFN_FIBONACCI       13
#define MTH_IFN_SIGN            14
#define MTH_IFN_SQUARE          15
#define MTH_IFN_CUBE            16
#define MTH_IFN_LOG2            17    // floor
#define MTH_IFN_LOG10           18    // floor
#define MTH_IFN_DIVISORS        19    // how many divisors
#define MTH_IFN_SMALLESTFACTOR  20
#define MTH_IFN_TOTIENT         21    // Euler's phi
#define MTH_IFN_TRIANGULAR      22    // a (a + 1) / 2
#define MTH_IFN_COLLATZ         23    // steps to reach 1

// mth_fltOp / mth_fxOp
#define MTH_FOP_ADD             0
#define MTH_FOP_SUB             1
#define MTH_FOP_MUL             2
#define MTH_FOP_DIV             3
#define MTH_FOP_POW             4
#define MTH_FOP_ATAN2           5     // a = y, b = x
#define MTH_FOP_FMOD            6
#define MTH_FOP_MIN             7
#define MTH_FOP_MAX             8
#define MTH_FOP_HYPOT           9
#define MTH_FOP_LOGBASE         10    // log of a in base b
#define MTH_FOP_COPYSIGN        11

// mth_fltFunc / mth_fxFunc / mth_fltBatch (radians unless it says degrees)
#define MTH_FN_SIN              0
#define MTH_FN_COS              1
#define MTH_FN_TAN              2
#define MTH_FN_ASIN             3
#define MTH_FN_ACOS             4
#define MTH_FN_ATAN             5
#define MTH_FN_SINH             6
#define MTH_FN_COSH             7
#define MTH_FN_TANH             8
#define MTH_FN_ASINH            9
#define MTH_FN_ACOSH            10
#define MTH_FN_ATANH            11
#define MTH_FN_EXP              12
#define MTH_FN_EXP2             13
#define MTH_FN_LN               14
#define MTH_FN_LOG10            15
#define MTH_FN_LOG2             16
#define MTH_FN_SQRT             17
#define MTH_FN_CBRT             18
#define MTH_FN_ABS              19
#define MTH_FN_FLOOR            20
#define MTH_FN_CEIL             21
#define MTH_FN_ROUND            22
#define MTH_FN_TRUNC            23
#define MTH_FN_FRAC             24
#define MTH_FN_NEG              25
#define MTH_FN_RECIP            26
#define MTH_FN_SQUARE           27
#define MTH_FN_SIGN             28
#define MTH_FN_DEG2RAD          29
#define MTH_FN_RAD2DEG          30
#define MTH_FN_SIND             31    // degrees
#define MTH_FN_COSD             32    // degrees
#define MTH_FN_TAND             33    // degrees
#define MTH_FN_GAMMA            34
#define MTH_FN_ERF              35

// mth_convert
#define MTH_CV_I32_TO_F32       0
#define MTH_CV_F32_TO_I32       1     // rounded
#define MTH_CV_F32_TO_I32_TRUNC 2
#define MTH_CV_F32_TO_FX16      3
#define MTH_CV_FX16_TO_F32      4
#define MTH_CV_FX8_TO_F32       5     // the fx8 in the low 16 bits
#define MTH_CV_F32_TO_FX8       6     // the fx8 in the low 16 bits
#define MTH_CV_DEG_TO_ANGLE     7     // float degrees -> angle16 in the low 16 bits
#define MTH_CV_ANGLE_TO_DEG     8     // angle16 in the low 16 bits -> float degrees

// mth_table / mth_table8 kinds. Each entry is round(f * scale) + offset.
// Waves go once round the circle in count steps; ramps go 0..1 from the first entry
// to the last.
#define MTH_TABLE_SIN           0     // wave
#define MTH_TABLE_COS           1     // wave
#define MTH_TABLE_TAN           2     // wave, clamped near the asymptotes
#define MTH_TABLE_SQRT          3     // ramp
#define MTH_TABLE_SQUARE        4     // ramp: ease in
#define MTH_TABLE_SMOOTHSTEP    5     // ramp: ease in and out
#define MTH_TABLE_DECAY         6     // ramp: 1 falling fast to 0
#define MTH_TABLE_LOG           7     // ramp: rising fast then levelling off
#define MTH_TABLE_TRIANGLE      8     // wave -1 .. 1 .. -1
#define MTH_TABLE_SAWTOOTH      9     // wave -1 .. 1
#define MTH_TABLE_BOUNCE        10    // ramp: a ball dropped onto the floor (ease out bounce)
#define MTH_TABLE_EASE_SINE     11    // ramp: gentle ease in and out
#define MTH_TABLE_BELL          12    // ramp: 0 .. 1 in the middle .. 0
#define MTH_TABLE_ARC           13    // ramp: a semicircle 0 .. 1 .. 0 (a jump arc)
#define MTH_TABLE_LINEAR        14    // ramp
#define MTH_TABLE_RECIPROCAL    15    // scale / i (entry 0 = 32767): perspective divides

// mth_modelBuiltin shapes. size: the shape fits in a box from -size to +size.
#define MTH_SHAPE_CUBE          0
#define MTH_SHAPE_TETRAHEDRON   1
#define MTH_SHAPE_OCTAHEDRON    2
#define MTH_SHAPE_ICOSAHEDRON   3
#define MTH_SHAPE_DODECAHEDRON  4
#define MTH_SHAPE_PYRAMID       5
#define MTH_SHAPE_SPHERE        6     // detail 3-11 bands
#define MTH_SHAPE_TORUS         7     // detail 3-11
#define MTH_SHAPE_CYLINDER      8     // detail 3-64 sides
#define MTH_SHAPE_CONE          9     // detail 3-128 sides
#define MTH_SHAPE_GRID          10    // detail 1-15 cells a side, flat in x/z, edges only
#define MTH_SHAPE_STAR          11    // detail 3-32 points, flat in x/y with some depth

// **************************************************************************
// Internal helpers
// **************************************************************************

#define _MTH_PING            0x00
#define _MTH_RND_BYTES       0x10
#define _MTH_RND_RANGE       0x11
#define _MTH_RND_RANGE32     0x12
#define _MTH_RND_DICE        0x13
#define _MTH_RND_SHUFFLE     0x14
#define _MTH_RND_SAMPLE      0x15
#define _MTH_RND_FLOAT       0x16
#define _MTH_RND_GAUSS       0x17
#define _MTH_RND_UUID        0x18
#define _MTH_RND_FILL        0x19
#define _MTH_RND_IN_CIRCLE   0x1A
#define _MTH_RND_ON_SPHERE   0x1B
#define _MTH_RND_WEIGHTED    0x1C
#define _MTH_INT_OP          0x20
#define _MTH_INT_FUNC        0x21
#define _MTH_INT_MULDIV      0x22
#define _MTH_INT_TO_TEXT     0x23
#define _MTH_TEXT_TO_INT     0x24
#define _MTH_INT_FACTORS     0x25
#define _MTH_FLT_OP          0x30
#define _MTH_FLT_FUNC        0x31
#define _MTH_FLT_TO_TEXT     0x32
#define _MTH_TEXT_TO_FLT     0x33
#define _MTH_CONVERT         0x34
#define _MTH_FLT_BATCH       0x35
#define _MTH_QUADRATIC       0x36
#define _MTH_POLYNOMIAL      0x37
#define _MTH_FX_OP           0x38
#define _MTH_FX_FUNC         0x39
#define _MTH_TABLE           0x40
#define _MTH_TABLE8          0x41
#define _MTH_ATAN2           0x42
#define _MTH_POLAR           0x43
#define _MTH_ROTATE2D        0x44
#define _MTH_SINCOS          0x45
#define _MTH_INTERCEPT       0x46
#define _MTH_BEZIER          0x47
#define _MTH_MAT_IDENTITY    0x50
#define _MTH_MAT_ROTATE      0x51
#define _MTH_MAT_ROTATE_XYZ  0x52
#define _MTH_MAT_TRANSLATE   0x53
#define _MTH_MAT_SCALE       0x54
#define _MTH_MAT_MULTIPLY    0x55
#define _MTH_MAT_LOOKAT      0x56
#define _MTH_MAT_SET         0x57
#define _MTH_MAT_GET         0x58
#define _MTH_MAT_INVERT      0x59
#define _MTH_MAT_COPY        0x5A
#define _MTH_TRANSFORM       0x5B
#define _MTH_PROJECTION      0x5C
#define _MTH_PROJECT         0x5D
#define _MTH_PROJECT8        0x5E
#define _MTH_LIGHT           0x5F
#define _MTH_MODEL_VERTICES  0x60
#define _MTH_MODEL_EDGES     0x61
#define _MTH_MODEL_FACES     0x62
#define _MTH_MODEL_BUILTIN   0x63
#define _MTH_MODEL_LINES     0x64
#define _MTH_MODEL_POINTS    0x65
#define _MTH_MODEL_POLYGONS  0x66
#define _MTH_MODEL_INFO      0x67
#define _MTH_SCENE_LINES     0x68
#define _MTH_VEC_DOT         0x70
#define _MTH_VEC_CROSS       0x71
#define _MTH_VEC_LENGTH      0x72
#define _MTH_VEC_NORMALIZE   0x73
#define _MTH_VEC_ANGLE       0x74
#define _MTH_VEC_REFLECT     0x75
#define _MTH_EVAL            0x80
#define _MTH_EVAL_TABLE      0x81
#define _MTH_EVAL_PLOT       0x82
#define _MTH_EVAL_SETVAR     0x83
#define _MTH_EVAL_GETVAR     0x84
#define _MTH_STATS           0x90
#define _MTH_SORT            0x91
#define _MTH_SORT_INDEX      0x92
#define _MTH_LINREG          0x93

// The last status a function reported
uint8_t mth_status = MTH_OK;

// Starts a request: only the HCCA receive interrupt on, 0xF2, the id, the command
void _mth_begin(uint8_t cmd) {

  pl_focusInterrupts();

  pl_begin(MTH_PLUGIN_ID);

  hcca_writeByte(cmd);
}

#define _mth_end()          pl_restoreInterrupts()
#define _mth_send(p, n)     hcca_writeBytes(0, (n), (uint8_t *)(p))
#define _mth_recv(p, n)     hcca_readBytes(0, (n), (uint8_t *)(p))

// A whole request: the command, outLen bytes of arguments, then inLen bytes of reply
void _mth_call(uint8_t cmd, void *out, uint16_t outLen, void *in, uint16_t inLen) {

  _mth_begin(cmd);

  _mth_send(out, outLen);

  _mth_recv(in, inLen);

  _mth_end();
}

// Reads and drops n reply bytes (a reply longer than the caller's buffer)
void _mth_skip(uint16_t n) {

  while (n--)
    hcca_readByte();
}

// Sends text as len u8 + characters (at most 255)
void _mth_sendText(char *text) {

  uint16_t len = strlen(text);

  if (len > 255)
    len = 255;

  hcca_writeByte((uint8_t)len);

  _mth_send(text, len);
}

// Reads len u8 + characters into out (size bytes with the NUL), dropping what doesn't fit.
// Returns the length stored. out may be NULL.
uint8_t _mth_recvText(char *out, uint8_t size) {

  uint8_t len  = hcca_readByte();
  uint8_t keep = len;

  if (out == NULL || size == 0) {

    _mth_skip(len);

    return 0;
  }

  if (keep > size - 1)
    keep = size - 1;

  _mth_recv(out, keep);

  _mth_skip(len - keep);

  out[keep] = 0x00;

  return keep;
}

// **************************************************************************
// Setup
// **************************************************************************

// -----------------------------------------------------------
// Checks the adapter understands plugins and that RetroNET Math
// is ready, downloading it the first time. Returns PL_OK, one of
// PL_ERR_* (RetroNET-Plugin.h), or MTH_ERR_OLD_ADAPTER.
// -----------------------------------------------------------
uint8_t mth_init() {

  if (!pl_isSupported())
    return MTH_ERR_OLD_ADAPTER;

  return pl_getStatus(MTH_PLUGIN_ID, NULL);
}

// -----------------------------------------------------------
// True when the plugin answers.
// -----------------------------------------------------------
bool mth_ping() {

  uint8_t r;

  _mth_call(_MTH_PING, NULL, 0, &r, 1);

  return r == 0x55;
}

// **************************************************************************
// True random
// **************************************************************************

#ifdef MTH_USE_RANDOM

// -----------------------------------------------------------
// Fills out with count random bytes (any count).
// -----------------------------------------------------------
void mth_randomBytes(uint8_t *out, uint16_t count) {

  while (count > 0) {

    uint16_t n = count > 256 ? 256 : count;

    _mth_begin(_MTH_RND_BYTES);

    hcca_writeByte((uint8_t)n);

    _mth_recv(out, n);

    _mth_end();

    out   += n;
    count -= n;
  }
}

uint8_t mth_randomByte() {

  uint8_t r;

  mth_randomBytes(&r, 1);

  return r;
}

uint16_t mth_randomUInt16() {

  uint16_t r;

  mth_randomBytes((uint8_t *)&r, 2);

  return r;
}

// -----------------------------------------------------------
// A random number from min to max, both included. Every value
// is equally likely.
// -----------------------------------------------------------
int16_t mth_random(int16_t min, int16_t max) {

  int16_t a[2];
  int16_t r;

  a[0] = min;
  a[1] = max;

  _mth_call(_MTH_RND_RANGE, a, 4, &r, 2);

  return r;
}

int32_t mth_random32(int32_t min, int32_t max) {

  int32_t a[2];
  int32_t r;

  a[0] = min;
  a[1] = max;

  _mth_call(_MTH_RND_RANGE32, a, 8, &r, 4);

  return r;
}

// -----------------------------------------------------------
// Rolls count dice with sides sides. Returns the total; each
// roll goes into rolls (count bytes) unless it's NULL.
// -----------------------------------------------------------
uint16_t mth_dice(uint8_t count, uint8_t sides, uint8_t *rolls) {

  uint8_t  a[2];
  uint16_t total;

  a[0] = count;
  a[1] = sides;

  _mth_begin(_MTH_RND_DICE);

  _mth_send(a, 2);

  total = hcca_readUInt16();

  if (rolls != NULL)
    _mth_recv(rolls, count);
  else
    _mth_skip(count);

  _mth_end();

  return total;
}

// -----------------------------------------------------------
// Fills out with 0..count-1 in random order (count 1-256): a
// shuffled deck.
// -----------------------------------------------------------
void mth_shuffle(uint8_t *out, uint16_t count) {

  if (count == 0 || count > 256)
    return;

  _mth_begin(_MTH_RND_SHUFFLE);

  hcca_writeByte((uint8_t)count);

  _mth_recv(out, count);

  _mth_end();
}

// -----------------------------------------------------------
// count different random values from 0..n-1 (n 0 = 65536), a
// lottery draw. Returns how many it stored: count, or n if n
// is smaller.
// -----------------------------------------------------------
uint8_t mth_sample(uint16_t *out, uint8_t count, uint16_t n) {

  uint8_t got;

  _mth_begin(_MTH_RND_SAMPLE);

  hcca_writeByte(count);

  hcca_writeUInt16(n);

  got = hcca_readByte();

  _mth_recv(out, (uint16_t)got * 2);

  _mth_end();

  return got;
}

float mth_randomFloat() {

  float r;

  _mth_call(_MTH_RND_FLOAT, NULL, 0, &r, 4);

  return r;
}

// -----------------------------------------------------------
// A normally distributed random number (a bell curve).
// -----------------------------------------------------------
float mth_randomGauss(float mean, float stddev) {

  float a[2];
  float r;

  a[0] = mean;
  a[1] = stddev;

  _mth_call(_MTH_RND_GAUSS, a, 8, &r, 4);

  return r;
}

// -----------------------------------------------------------
// A version 4 UUID: 16 bytes.
// -----------------------------------------------------------
void mth_uuid(uint8_t *out16) {

  _mth_call(_MTH_RND_UUID, NULL, 0, out16, 16);
}

// -----------------------------------------------------------
// count random bytes from min to max (count 1-256).
// -----------------------------------------------------------
void mth_randomFill(uint8_t *out, uint16_t count, uint8_t min, uint8_t max) {

  uint8_t a[3];

  if (count == 0 || count > 256)
    return;

  a[0] = (uint8_t)count;
  a[1] = min;
  a[2] = max;

  _mth_call(_MTH_RND_FILL, a, 3, out, count);
}

// -----------------------------------------------------------
// A random point inside a circle, evenly spread.
// -----------------------------------------------------------
void mth_randomInCircle(int16_t radius, int16_t *x, int16_t *y) {

  int16_t r[2];

  _mth_call(_MTH_RND_IN_CIRCLE, &radius, 2, r, 4);

  *x = r[0];
  *y = r[1];
}

// -----------------------------------------------------------
// A random direction, length long, evenly spread over a sphere
// (stars, particles, explosions).
// -----------------------------------------------------------
void mth_randomOnSphere(int16_t length, MthVec3 *out) {

  _mth_call(_MTH_RND_ON_SPHERE, &length, 2, out, 6);
}

// -----------------------------------------------------------
// Picks an index 0..count-1 with chances in proportion to the
// weights (a loot table). All weights 0: evenly.
// -----------------------------------------------------------
uint8_t mth_randomWeighted(uint8_t *weights, uint16_t count) {

  uint8_t r;

  if (count == 0 || count > 256)
    return 0;

  _mth_begin(_MTH_RND_WEIGHTED);

  hcca_writeByte((uint8_t)count);

  _mth_send(weights, count);

  r = hcca_readByte();

  _mth_end();

  return r;
}

#endif

// **************************************************************************
// Integers
// **************************************************************************

#ifdef MTH_USE_INTEGER

// Sends args, reads an int32 and a status into mth_status
int32_t _mth_int(uint8_t cmd, void *args, uint8_t len) {

  int32_t r;

  _mth_begin(cmd);

  _mth_send(args, len);

  _mth_recv(&r, 4);

  mth_status = hcca_readByte();

  _mth_end();

  return r;
}

// -----------------------------------------------------------
// a op b with MTH_INT_* ops. mth_status: MTH_OK, MTH_ERR_OVERFLOW
// (the low 32 bits are returned), MTH_ERR_DIV_ZERO or
// MTH_ERR_INVALID.
// -----------------------------------------------------------
int32_t mth_intOp(uint8_t op, int32_t a, int32_t b) {

  uint8_t args[9];

  args[0] = op;

  memcpy(args + 1, &a, 4);
  memcpy(args + 5, &b, 4);

  return _mth_int(_MTH_INT_OP, args, 9);
}

// -----------------------------------------------------------
// f(a) with MTH_IFN_* functions. Sets mth_status.
// -----------------------------------------------------------
int32_t mth_intFunc(uint8_t fn, int32_t a) {

  uint8_t args[5];

  args[0] = fn;

  memcpy(args + 1, &a, 4);

  return _mth_int(_MTH_INT_FUNC, args, 5);
}

// -----------------------------------------------------------
// a * b / c rounded to the nearest, with a 64-bit middle so it
// never overflows on the way. Scales anything: mth_mulDiv(score,
// 100, total) is a percentage. Sets mth_status.
// -----------------------------------------------------------
int32_t mth_mulDiv(int32_t a, int32_t b, int32_t c) {

  int32_t args[3];

  args[0] = a;
  args[1] = b;
  args[2] = c;

  return _mth_int(_MTH_INT_MULDIV, args, 12);
}

#define mth_mul32(a, b)     mth_intOp(MTH_INT_MUL, (a), (b))
#define mth_div32(a, b)     mth_intOp(MTH_INT_DIV, (a), (b))
#define mth_mod32(a, b)     mth_intOp(MTH_INT_MOD, (a), (b))
#define mth_pow32(a, b)     mth_intOp(MTH_INT_POW, (a), (b))
#define mth_gcd(a, b)       mth_intOp(MTH_INT_GCD, (a), (b))
#define mth_lcm(a, b)       mth_intOp(MTH_INT_LCM, (a), (b))
#define mth_isqrt(a)        mth_intFunc(MTH_IFN_ISQRT, (a))
#define mth_factorial(a)    mth_intFunc(MTH_IFN_FACTORIAL, (a))
#define mth_isPrime(a)      (mth_intFunc(MTH_IFN_ISPRIME, (a)) != 0)
#define mth_nextPrime(a)    mth_intFunc(MTH_IFN_NEXTPRIME, (a))
#define mth_fibonacci(a)    mth_intFunc(MTH_IFN_FIBONACCI, (a))

// -----------------------------------------------------------
// a as text in base 2-36 (MTH_TEXT_UNSIGNED, MTH_TEXT_COMMAS).
// out must be MTH_INT_TEXT_SIZE bytes. Returns the length.
// -----------------------------------------------------------
uint8_t mth_intToText(int32_t a, uint8_t base, uint8_t flags, char *out) {

  uint8_t args[6];
  uint8_t len;

  memcpy(args, &a, 4);

  args[4] = base;
  args[5] = flags;

  _mth_begin(_MTH_INT_TO_TEXT);

  _mth_send(args, 6);

  len = _mth_recvText(out, MTH_INT_TEXT_SIZE);

  _mth_end();

  return len;
}

// -----------------------------------------------------------
// Reads a whole number from text. base 0: 0x or $ hex, 0b or %
// binary, 0o octal, otherwise decimal. Sets mth_status
// (MTH_ERR_SYNTAX, MTH_ERR_OVERFLOW).
// -----------------------------------------------------------
int32_t mth_textToInt(char *text, uint8_t base) {

  int32_t r;

  _mth_begin(_MTH_TEXT_TO_INT);

  hcca_writeByte(base);

  _mth_sendText(text);

  _mth_recv(&r, 4);

  mth_status = hcca_readByte();

  _mth_end();

  return r;
}

// -----------------------------------------------------------
// Prime factors of a, smallest first: primes[i] ^ exponents[i].
// Both arrays need 9 entries (no 32-bit number has more).
// Returns how many. 0 and 1 have none.
// -----------------------------------------------------------
uint8_t mth_factorize(uint32_t a, uint32_t *primes, uint8_t *exponents) {

  uint8_t count;

  _mth_begin(_MTH_INT_FACTORS);

  _mth_send(&a, 4);

  count = hcca_readByte();

  for (uint8_t i = 0; i < count; i++) {

    _mth_recv(&primes[i], 4);

    exponents[i] = hcca_readByte();
  }

  _mth_end();

  return count;
}

#endif

// **************************************************************************
// Reals
// **************************************************************************

#ifdef MTH_USE_REAL

// -----------------------------------------------------------
// a op b with MTH_FOP_* ops, worked out in double on the PC.
// -----------------------------------------------------------
float mth_fltOp(uint8_t op, float a, float b) {

  uint8_t args[9];
  float   r;

  args[0] = op;

  memcpy(args + 1, &a, 4);
  memcpy(args + 5, &b, 4);

  _mth_call(_MTH_FLT_OP, args, 9, &r, 4);

  return r;
}

// -----------------------------------------------------------
// f(a) with MTH_FN_* functions.
// -----------------------------------------------------------
float mth_fltFunc(uint8_t fn, float a) {

  uint8_t args[5];
  float   r;

  args[0] = fn;

  memcpy(args + 1, &a, 4);

  _mth_call(_MTH_FLT_FUNC, args, 5, &r, 4);

  return r;
}

#define mth_sin(a)          mth_fltFunc(MTH_FN_SIN, (a))
#define mth_cos(a)          mth_fltFunc(MTH_FN_COS, (a))
#define mth_tan(a)          mth_fltFunc(MTH_FN_TAN, (a))
#define mth_sind(a)         mth_fltFunc(MTH_FN_SIND, (a))
#define mth_cosd(a)         mth_fltFunc(MTH_FN_COSD, (a))
#define mth_sqrt(a)         mth_fltFunc(MTH_FN_SQRT, (a))
#define mth_exp(a)          mth_fltFunc(MTH_FN_EXP, (a))
#define mth_ln(a)           mth_fltFunc(MTH_FN_LN, (a))
#define mth_log10(a)        mth_fltFunc(MTH_FN_LOG10, (a))
#define mth_atan2(y, x)     mth_fltOp(MTH_FOP_ATAN2, (y), (x))
#define mth_pow(a, b)       mth_fltOp(MTH_FOP_POW, (a), (b))

// -----------------------------------------------------------
// Applies one MTH_FN_* function to every value, in place
// (count 1-256): a whole column of maths in one round trip.
// -----------------------------------------------------------
void mth_fltBatch(uint8_t fn, float *values, uint16_t count) {

  if (count == 0 || count > 256)
    return;

  _mth_begin(_MTH_FLT_BATCH);

  hcca_writeByte(fn);

  hcca_writeByte((uint8_t)count);

  _mth_send(values, count * 4);

  _mth_recv(values, count * 4);

  _mth_end();
}

// -----------------------------------------------------------
// A float as text: decimals 0-9 fixed, or 0xFF for the shortest
// text that reads back as the same float. out must be
// MTH_FLOAT_TEXT_SIZE bytes. Returns the length.
// -----------------------------------------------------------
uint8_t mth_floatToText(float a, uint8_t decimals, char *out) {

  uint8_t args[5];
  uint8_t len;

  memcpy(args, &a, 4);

  args[4] = decimals;

  _mth_begin(_MTH_FLT_TO_TEXT);

  _mth_send(args, 5);

  len = _mth_recvText(out, MTH_FLOAT_TEXT_SIZE);

  _mth_end();

  return len;
}

// -----------------------------------------------------------
// Reads a float from text ("3.5", "-2e-3"). Sets mth_status.
// -----------------------------------------------------------
float mth_textToFloat(char *text) {

  float r;

  _mth_begin(_MTH_TEXT_TO_FLT);

  _mth_sendText(text);

  _mth_recv(&r, 4);

  mth_status = hcca_readByte();

  _mth_end();

  return r;
}

// -----------------------------------------------------------
// Converts 32 bits with an MTH_CV_* operation.
// -----------------------------------------------------------
uint32_t mth_convert(uint8_t op, uint32_t raw) {

  uint8_t  args[5];
  uint32_t r;

  args[0] = op;

  memcpy(args + 1, &raw, 4);

  _mth_call(_MTH_CONVERT, args, 5, &r, 4);

  return r;
}

float mth_intToFloat(int32_t a) {

  uint32_t r = mth_convert(MTH_CV_I32_TO_F32, (uint32_t)a);

  return *(float *)&r;
}

int32_t mth_floatToInt(float a) {

  return (int32_t)mth_convert(MTH_CV_F32_TO_I32, *(uint32_t *)&a);
}

int32_t mth_floatToFx16(float a) {

  return (int32_t)mth_convert(MTH_CV_F32_TO_FX16, *(uint32_t *)&a);
}

float mth_fx16ToFloat(int32_t a) {

  uint32_t r = mth_convert(MTH_CV_FX16_TO_F32, (uint32_t)a);

  return *(float *)&r;
}

// -----------------------------------------------------------
// Real roots of a x^2 + b x + c: returns 0, 1 or 2, with
// r1 <= r2. r1 / r2 may be NULL.
// -----------------------------------------------------------
uint8_t mth_quadratic(float a, float b, float c, float *r1, float *r2) {

  float   args[3];
  uint8_t reply[9];

  args[0] = a;
  args[1] = b;
  args[2] = c;

  _mth_call(_MTH_QUADRATIC, args, 12, reply, 9);

  if (r1 != NULL)
    memcpy(r1, reply + 1, 4);

  if (r2 != NULL)
    memcpy(r2, reply + 5, 4);

  return reply[0];
}

// -----------------------------------------------------------
// A polynomial at x: coefficients highest power first, count
// 1-255. {1, 0, -4} is x^2 - 4.
// -----------------------------------------------------------
float mth_polynomial(float x, float *coefficients, uint8_t count) {

  float r;

  _mth_begin(_MTH_POLYNOMIAL);

  hcca_writeByte(count);

  _mth_send(&x, 4);

  _mth_send(coefficients, (uint16_t)count * 4);

  _mth_recv(&r, 4);

  _mth_end();

  return r;
}

// -----------------------------------------------------------
// 16.16 fixed point versions of mth_fltOp / mth_fltFunc.
// -----------------------------------------------------------
int32_t mth_fxOp(uint8_t op, int32_t a, int32_t b) {

  uint8_t args[9];
  int32_t r;

  args[0] = op;

  memcpy(args + 1, &a, 4);
  memcpy(args + 5, &b, 4);

  _mth_call(_MTH_FX_OP, args, 9, &r, 4);

  return r;
}

int32_t mth_fxFunc(uint8_t fn, int32_t a) {

  uint8_t args[5];
  int32_t r;

  args[0] = fn;

  memcpy(args + 1, &a, 4);

  _mth_call(_MTH_FX_FUNC, args, 5, &r, 4);

  return r;
}

#define mth_fxMul(a, b)     mth_fxOp(MTH_FOP_MUL, (a), (b))
#define mth_fxDiv(a, b)     mth_fxOp(MTH_FOP_DIV, (a), (b))
#define mth_fxSqrt(a)       mth_fxFunc(MTH_FN_SQRT, (a))
#define mth_fxSin(a)        mth_fxFunc(MTH_FN_SIN, (a))
#define mth_fxCos(a)        mth_fxFunc(MTH_FN_COS, (a))

#endif

// **************************************************************************
// Game trig
// **************************************************************************

#ifdef MTH_USE_TRIG

// Shared by mth_table and mth_table8
void _mth_table(uint8_t cmd, uint8_t kind, void *out, uint16_t count, int16_t scale, int16_t offset, uint8_t size) {

  uint8_t args[6];

  if (count == 0 || count > 256)
    return;

  args[0] = kind;
  args[1] = (uint8_t)count;

  memcpy(args + 2, &scale, 2);
  memcpy(args + 4, &offset, 2);

  _mth_call(cmd, args, 6, out, count * size);
}

// -----------------------------------------------------------
// A lookup table of count entries (1-256): round(f * scale) +
// offset, with an MTH_TABLE_* kind. One round trip at start-up,
// then full Z80 speed.
//
//   int16_t sine[256];
//   mth_table(MTH_TABLE_SIN, sine, 256, 127, 0);   // sine[angle8], -127..127
// -----------------------------------------------------------
void mth_table(uint8_t kind, int16_t *out, uint16_t count, int16_t scale, int16_t offset) {

  _mth_table(_MTH_TABLE, kind, out, count, scale, offset, 2);
}

// -----------------------------------------------------------
// The same as bytes (each value clamped to -128..255): half the
// RAM. mth_table8(MTH_TABLE_SIN, t, 256, 127, 128) gives 1..255.
// -----------------------------------------------------------
void mth_table8(uint8_t kind, uint8_t *out, uint16_t count, int16_t scale, int16_t offset) {

  _mth_table(_MTH_TABLE8, kind, out, count, scale, offset, 1);
}

// -----------------------------------------------------------
// The angle16 from (0,0) to (dx,dy), and the distance (may be
// NULL). Aim at the player: angle = mth_angleTo(px - x, py - y, NULL).
// -----------------------------------------------------------
uint16_t mth_angleTo(int16_t dx, int16_t dy, uint16_t *distance) {

  int16_t  args[2];
  uint16_t r[2];

  args[0] = dx;
  args[1] = dy;

  _mth_call(_MTH_ATAN2, args, 4, r, 4);

  if (distance != NULL)
    *distance = r[1];

  return r[0];
}

// -----------------------------------------------------------
// The point length away at angle16: x = length cos, y = length sin.
// -----------------------------------------------------------
void mth_polar(uint16_t angle, int16_t length, int16_t *x, int16_t *y) {

  int16_t args[2];
  int16_t r[2];

  args[0] = (int16_t)angle;
  args[1] = length;

  _mth_call(_MTH_POLAR, args, 4, r, 4);

  *x = r[0];
  *y = r[1];
}

// -----------------------------------------------------------
// sin and cos of angle16, times scale.
// -----------------------------------------------------------
void mth_sinCos(uint16_t angle, int16_t scale, int16_t *s, int16_t *c) {

  int16_t args[2];
  int16_t r[2];

  args[0] = (int16_t)angle;
  args[1] = scale;

  _mth_call(_MTH_SINCOS, args, 4, r, 4);

  *s = r[0];
  *c = r[1];
}

// -----------------------------------------------------------
// Rotates points about (cx,cy) by angle16, in place (count
// 1-256).
// -----------------------------------------------------------
void mth_rotate2D(uint16_t angle, int16_t cx, int16_t cy, MthPoint *pts, uint16_t count) {

  int16_t args[3];

  if (count == 0 || count > 256)
    return;

  args[0] = (int16_t)angle;
  args[1] = cx;
  args[2] = cy;

  _mth_begin(_MTH_ROTATE2D);

  _mth_send(args, 6);

  hcca_writeByte((uint8_t)count);

  _mth_send(pts, count * 4);

  _mth_recv(pts, count * 4);

  _mth_end();
}

// -----------------------------------------------------------
// Where to shoot so a bullet meets a moving target. Target
// velocity vx, vy and bullet speed are fx8 pixels per frame.
// Returns true with the angle16 and how many frames until they
// meet; false (angle straight at the target) when the target is
// too fast to catch.
// -----------------------------------------------------------
bool mth_intercept(MthPoint *shooter, MthPoint *target, int16_t vx, int16_t vy, int16_t speed, uint16_t *angle, uint16_t *frames) {

  int16_t args[7];
  uint8_t r[5];

  args[0] = shooter->x;
  args[1] = shooter->y;
  args[2] = target->x;
  args[3] = target->y;
  args[4] = vx;
  args[5] = vy;
  args[6] = speed;

  _mth_call(_MTH_INTERCEPT, args, 14, r, 5);

  memcpy(angle, r + 1, 2);
  memcpy(frames, r + 3, 2);

  return r[0] != 0;
}

// -----------------------------------------------------------
// count points (1-256) along the cubic Bezier curve p4[0] ->
// p4[3], with p4[1] and p4[2] pulling it: a path for an enemy to
// swoop along.
// -----------------------------------------------------------
void mth_bezier(MthPoint *p4, MthPoint *out, uint16_t count) {

  if (count == 0 || count > 256)
    return;

  _mth_begin(_MTH_BEZIER);

  hcca_writeByte((uint8_t)count);

  _mth_send(p4, 16);

  _mth_recv(out, count * 4);

  _mth_end();
}

#endif

// **************************************************************************
// 3D
// **************************************************************************

#ifdef MTH_USE_3D

// Sends args, reads a status
uint8_t _mth_status(uint8_t cmd, void *args, uint8_t len) {

  uint8_t r;

  _mth_call(cmd, args, len, &r, 1);

  mth_status = r;

  return r;
}

// -----------------------------------------------------------
// Matrices 0-7. Each returns MTH_OK or MTH_ERR_INVALID. Rotate,
// translate and scale happen AFTER what the matrix already does.
// -----------------------------------------------------------
uint8_t mth_matIdentity(uint8_t m) {

  return _mth_status(_MTH_MAT_IDENTITY, &m, 1);
}

uint8_t mth_matRotate(uint8_t m, uint8_t axis, uint16_t angle) {

  uint8_t args[4];

  args[0] = m;
  args[1] = axis;

  memcpy(args + 2, &angle, 2);

  return _mth_status(_MTH_MAT_ROTATE, args, 4);
}

// Rotates about x, then y, then z
uint8_t mth_matRotateXYZ(uint8_t m, uint16_t ax, uint16_t ay, uint16_t az) {

  uint8_t args[7];

  args[0] = m;

  memcpy(args + 1, &ax, 2);
  memcpy(args + 3, &ay, 2);
  memcpy(args + 5, &az, 2);

  return _mth_status(_MTH_MAT_ROTATE_XYZ, args, 7);
}

// Sends a matrix number and 3 int16s, reads a status
uint8_t _mth_mat3(uint8_t cmd, uint8_t m, int16_t x, int16_t y, int16_t z) {

  uint8_t args[7];

  args[0] = m;

  memcpy(args + 1, &x, 2);
  memcpy(args + 3, &y, 2);
  memcpy(args + 5, &z, 2);

  return _mth_status(cmd, args, 7);
}

uint8_t mth_matTranslate(uint8_t m, int16_t x, int16_t y, int16_t z) {

  return _mth_mat3(_MTH_MAT_TRANSLATE, m, x, y, z);
}

// fx8 factors: 256 = same size, MTH_FX8(2) = twice as big
uint8_t mth_matScale(uint8_t m, int16_t sx, int16_t sy, int16_t sz) {

  return _mth_mat3(_MTH_MAT_SCALE, m, sx, sy, sz);
}

// dst = what first does, then what then does (model, then camera)
uint8_t mth_matMultiply(uint8_t dst, uint8_t first, uint8_t then) {

  uint8_t args[3];

  args[0] = dst;
  args[1] = first;
  args[2] = then;

  return _mth_status(_MTH_MAT_MULTIPLY, args, 3);
}

// m becomes a camera at eye looking at target (+y up)
uint8_t mth_matLookAt(uint8_t m, MthVec3 *eye, MthVec3 *target) {

  uint8_t args[13];

  args[0] = m;

  memcpy(args + 1, eye, 6);
  memcpy(args + 7, target, 6);

  return _mth_status(_MTH_MAT_LOOKAT, args, 13);
}

// 16 floats, row major, for column vectors (m16[3], [7], [11] are the move)
uint8_t mth_matSet(uint8_t m, float *m16) {

  uint8_t r;

  _mth_begin(_MTH_MAT_SET);

  hcca_writeByte(m);

  _mth_send(m16, 64);

  r = hcca_readByte();

  _mth_end();

  mth_status = r;

  return r;
}

void mth_matGet(uint8_t m, float *m16) {

  _mth_call(_MTH_MAT_GET, &m, 1, m16, 64);
}

uint8_t mth_matInvert(uint8_t dst, uint8_t src) {

  uint8_t args[2];

  args[0] = dst;
  args[1] = src;

  return _mth_status(_MTH_MAT_INVERT, args, 2);
}

uint8_t mth_matCopy(uint8_t dst, uint8_t src) {

  uint8_t args[2];

  args[0] = dst;
  args[1] = src;

  return _mth_status(_MTH_MAT_COPY, args, 2);
}

// Sends m, count and count vertices for TRANSFORM / PROJECT / PROJECT8
void _mth_sendPoints(uint8_t cmd, uint8_t m, MthVec3 *pts, uint16_t count) {

  _mth_begin(cmd);

  hcca_writeByte(m);

  hcca_writeByte((uint8_t)count);

  _mth_send(pts, count * 6);
}

// -----------------------------------------------------------
// Puts count points (1-256) through matrix m, in place.
// -----------------------------------------------------------
void mth_transform(uint8_t m, MthVec3 *pts, uint16_t count) {

  if (count == 0 || count > 256)
    return;

  _mth_sendPoints(_MTH_TRANSFORM, m, pts, count);

  _mth_recv(pts, count * 6);

  _mth_end();
}

// -----------------------------------------------------------
// Points through matrix m onto the screen (not clipped).
// Points behind the near plane come back as -32768, -32768.
// -----------------------------------------------------------
void mth_project(uint8_t m, MthVec3 *in, MthPoint *out, uint16_t count) {

  if (count == 0 || count > 256)
    return;

  _mth_sendPoints(_MTH_PROJECT, m, in, count);

  _mth_recv(out, count * 4);

  _mth_end();
}

// -----------------------------------------------------------
// The same as screen bytes with MTH_PT_* flags.
// -----------------------------------------------------------
void mth_project8(uint8_t m, MthVec3 *in, MthPoint8 *out, uint16_t count) {

  if (count == 0 || count > 256)
    return;

  _mth_sendPoints(_MTH_PROJECT8, m, in, count);

  _mth_recv(out, count * 3);

  _mth_end();
}

// -----------------------------------------------------------
// The camera: screen x = cx + x * focal / z, y = cy - y * focal
// / z; nothing nearer than nearZ; lines clipped to width x
// height (each 1-256). Defaults: 200, 128, 96, 8, 256, 192.
// -----------------------------------------------------------
uint8_t mth_projection(int16_t focal, int16_t cx, int16_t cy, int16_t nearZ, int16_t width, int16_t height) {

  int16_t args[6];

  args[0] = focal;
  args[1] = cx;
  args[2] = cy;
  args[3] = nearZ;
  args[4] = width;
  args[5] = height;

  return _mth_status(_MTH_PROJECTION, args, 12);
}

// -----------------------------------------------------------
// The direction towards the light for mth_modelPolygons'
// shading, in camera space. Default: up, left, behind the
// camera (-1, 1, -1).
// -----------------------------------------------------------
uint8_t mth_light(int16_t x, int16_t y, int16_t z) {

  int16_t args[3];

  args[0] = x;
  args[1] = y;
  args[2] = z;

  return _mth_status(_MTH_LIGHT, args, 6);
}

// -----------------------------------------------------------
// Models 0-15. A model's vertices (count 1-256); clears its
// edges and faces.
// -----------------------------------------------------------
uint8_t mth_modelVertices(uint8_t slot, MthVec3 *v, uint16_t count) {

  uint8_t r;

  if (count == 0 || count > 256)
    return MTH_ERR_INVALID;

  _mth_begin(_MTH_MODEL_VERTICES);

  hcca_writeByte(slot);

  hcca_writeByte((uint8_t)count);

  _mth_send(v, count * 6);

  r = hcca_readByte();

  _mth_end();

  mth_status = r;

  return r;
}

// -----------------------------------------------------------
// A model's edges: count pairs of vertex numbers (2 bytes each).
// Edges not on any face are always drawn.
// -----------------------------------------------------------
uint8_t mth_modelEdges(uint8_t slot, uint8_t *pairs, uint16_t count) {

  uint8_t r;

  _mth_begin(_MTH_MODEL_EDGES);

  hcca_writeByte(slot);

  hcca_writeUInt16(count);

  _mth_send(pairs, count * 2);

  r = hcca_readByte();

  _mth_end();

  mth_status = r;

  return r;
}

// -----------------------------------------------------------
// A model's faces (count 1-256), which also become its edges.
// faces is bytes long: for each face its corner count (3 or
// more) then its vertex numbers, counter-clockwise as seen from
// outside the model:
//
//   uint8_t square[] = { 4, 0, 1, 2, 3 };
//   mth_modelFaces(0, square, 1, sizeof(square));
// -----------------------------------------------------------
uint8_t mth_modelFaces(uint8_t slot, uint8_t *faces, uint16_t count, uint16_t bytes) {

  uint8_t r;

  if (count == 0 || count > 256)
    return MTH_ERR_INVALID;

  _mth_begin(_MTH_MODEL_FACES);

  hcca_writeByte(slot);

  hcca_writeByte((uint8_t)count);

  _mth_send(faces, bytes);

  r = hcca_readByte();

  _mth_end();

  mth_status = r;

  return r;
}

// -----------------------------------------------------------
// Makes a model from an MTH_SHAPE_*: it fits in a box from
// -size to +size. Returns how many vertices (0: bad shape or
// slot). info (may be NULL) gets the vertex, edge and face
// counts.
// -----------------------------------------------------------
uint16_t mth_modelBuiltin(uint8_t slot, uint8_t shape, int16_t size, uint8_t detail, MthModelInfo *info) {

  uint8_t      args[5];
  MthModelInfo r;

  args[0] = slot;
  args[1] = shape;

  memcpy(args + 2, &size, 2);

  args[4] = detail;

  _mth_call(_MTH_MODEL_BUILTIN, args, 5, &r, 6);

  if (info != NULL)
    memcpy(info, &r, 6);

  return r.vertices;
}

void mth_modelInfo(uint8_t slot, MthModelInfo *info) {

  _mth_call(_MTH_MODEL_INFO, &slot, 1, info, 6);
}

// Reads count u16 then count records of size bytes, keeping at most max
uint16_t _mth_recvList(void *out, uint16_t max, uint8_t size) {

  uint16_t count = hcca_readUInt16();
  uint16_t keep  = count < max ? count : max;

  _mth_recv(out, keep * size);

  _mth_skip((count - keep) * size);

  return keep;
}

// -----------------------------------------------------------
// The model through matrix m as screen lines, clipped to the
// near plane and the screen. flags MTH_HIDE_BACK leaves out
// edges of faces turned away. Stores at most max lines and
// returns how many.
// -----------------------------------------------------------
uint16_t mth_modelLines(uint8_t slot, uint8_t m, uint8_t flags, MthLine *out, uint16_t max) {

  uint8_t  args[3];
  uint16_t n;

  args[0] = slot;
  args[1] = m;
  args[2] = flags;

  _mth_begin(_MTH_MODEL_LINES);

  _mth_send(args, 3);

  n = _mth_recvList(out, max, 4);

  _mth_end();

  return n;
}

// -----------------------------------------------------------
// Several models at once: slotMatrixPairs is count (1-255)
// pairs of model slot and matrix number. Their lines come back
// together.
// -----------------------------------------------------------
uint16_t mth_sceneLines(uint8_t *slotMatrixPairs, uint8_t count, uint8_t flags, MthLine *out, uint16_t max) {

  uint16_t n;

  _mth_begin(_MTH_SCENE_LINES);

  hcca_writeByte(count);

  _mth_send(slotMatrixPairs, (uint16_t)count * 2);

  hcca_writeByte(flags);

  n = _mth_recvList(out, max, 4);

  _mth_end();

  return n;
}

// -----------------------------------------------------------
// Every vertex of the model through matrix m as a screen point.
// Stores at most max and returns how many.
// -----------------------------------------------------------
uint16_t mth_modelPoints(uint8_t slot, uint8_t m, MthPoint8 *out, uint16_t max) {

  uint8_t  args[2];
  uint16_t n;

  args[0] = slot;
  args[1] = m;

  _mth_begin(_MTH_MODEL_POINTS);

  _mth_send(args, 2);

  n = _mth_recvList(out, max, 3);

  _mth_end();

  return n;
}

// -----------------------------------------------------------
// The model's faces to fill, farthest first (paint them in this
// order and near faces cover far ones). buf gets, per face:
//
//   face u8, shade u8 (0 dark - 255 lit), n u8, n x (x int16, y int16)
//
// Corners aren't clipped to the screen; faces crossing the near
// plane are left out. Stores the faces that fit in bufSize and
// returns how many it stored.
// -----------------------------------------------------------
uint8_t mth_modelPolygons(uint8_t slot, uint8_t m, uint8_t flags, uint8_t *buf, uint16_t bufSize) {

  uint8_t  args[3];
  uint8_t  count;
  uint8_t  stored = 0;
  uint16_t used   = 0;

  args[0] = slot;
  args[1] = m;
  args[2] = flags;

  _mth_begin(_MTH_MODEL_POLYGONS);

  _mth_send(args, 3);

  count = hcca_readByte();

  for (uint8_t i = 0; i < count; i++) {

    uint8_t  head[3];
    uint16_t size;

    _mth_recv(head, 3);

    size = 3 + (uint16_t)head[2] * 4;

    if (used + size <= bufSize) {

      memcpy(buf + used, head, 3);

      _mth_recv(buf + used + 3, size - 3);

      used += size;
      stored++;
    } else {

      _mth_skip(size - 3);
    }
  }

  _mth_end();

  return stored;
}

#endif

// **************************************************************************
// Vectors
// **************************************************************************

#ifdef MTH_USE_VECTOR

int32_t mth_vecDot(MthVec3 *a, MthVec3 *b) {

  MthVec3 args[2];
  int32_t r;

  args[0] = *a;
  args[1] = *b;

  _mth_call(_MTH_VEC_DOT, args, 12, &r, 4);

  return r;
}

// out3: x, y, z as int32
void mth_vecCross(MthVec3 *a, MthVec3 *b, int32_t *out3) {

  MthVec3 args[2];

  args[0] = *a;
  args[1] = *b;

  _mth_call(_MTH_VEC_CROSS, args, 12, out3, 12);
}

uint16_t mth_vecLength(MthVec3 *a) {

  uint16_t r;

  _mth_call(_MTH_VEC_LENGTH, a, 6, &r, 2);

  return r;
}

// Same direction, length long, in place
void mth_vecNormalize(MthVec3 *v, int16_t length) {

  uint8_t args[8];

  memcpy(args, v, 6);
  memcpy(args + 6, &length, 2);

  _mth_call(_MTH_VEC_NORMALIZE, args, 8, v, 6);
}

// The angle16 between two vectors, 0..32768 (0..180 degrees)
uint16_t mth_vecAngle(MthVec3 *a, MthVec3 *b) {

  MthVec3  args[2];
  uint16_t r;

  args[0] = *a;
  args[1] = *b;

  _mth_call(_MTH_VEC_ANGLE, args, 12, &r, 2);

  return r;
}

// Bounces v off a surface facing along normal, in place
void mth_vecReflect(MthVec3 *v, MthVec3 *normal) {

  MthVec3 args[2];

  args[0] = *v;
  args[1] = *normal;

  _mth_call(_MTH_VEC_REFLECT, args, 12, v, 6);
}

#endif

// **************************************************************************
// Calculator
// **************************************************************************

#ifdef MTH_USE_CALC

// -----------------------------------------------------------
// Works out expr, e.g. "sin(pi/4)^2 + 3!" or "x = 5". Returns
// MTH_OK or an error. value (float), intValue (rounded) and text
// (the answer, or what went wrong, textSize bytes with the NUL)
// may each be NULL. Variables and "ans" are kept until the NABU
// resets. Names it knows: see the plugin's documentation.
// -----------------------------------------------------------
uint8_t mth_eval(char *expr, float *value, int32_t *intValue, char *text, uint8_t textSize) {

  uint8_t head[9];

  _mth_begin(_MTH_EVAL);

  _mth_sendText(expr);

  _mth_recv(head, 9);

  _mth_recvText(text, textSize);

  _mth_end();

  if (value != NULL)
    memcpy(value, head + 1, 4);

  if (intValue != NULL)
    memcpy(intValue, head + 5, 4);

  mth_status = head[0];

  return head[0];
}

// -----------------------------------------------------------
// expr at x = x0, x0 + dx, ... for count values (1-256) into
// out. A point that can't be worked out (sqrt(-1)) is NaN.
// Returns MTH_OK or the expression's error.
// -----------------------------------------------------------
uint8_t mth_evalTable(char *expr, float x0, float dx, float *out, uint16_t count) {

  float   args[2];
  uint8_t st;

  if (count == 0 || count > 256)
    return MTH_ERR_INVALID;

  args[0] = x0;
  args[1] = dx;

  _mth_begin(_MTH_EVAL_TABLE);

  _mth_send(args, 8);

  hcca_writeByte((uint8_t)count);

  _mth_sendText(expr);

  st = hcca_readByte();

  _mth_recv(out, count * 4);

  _mth_end();

  mth_status = st;

  return st;
}

// -----------------------------------------------------------
// A graph of expr: count columns (1-256) from xmin to xmax; each
// row is where y lands between ymax (row 0, the top) and ymin
// (row height - 1), or 0xFF when it's off the graph. height
// 1-256. Returns MTH_OK or the expression's error.
// -----------------------------------------------------------
uint8_t mth_evalPlot(char *expr, float xmin, float xmax, float ymin, float ymax, uint8_t *rows, uint16_t count, uint16_t height) {

  float   args[4];
  uint8_t st;

  if (count == 0 || count > 256 || height == 0 || height > 256)
    return MTH_ERR_INVALID;

  args[0] = xmin;
  args[1] = xmax;
  args[2] = ymin;
  args[3] = ymax;

  _mth_begin(_MTH_EVAL_PLOT);

  _mth_send(args, 16);

  hcca_writeByte((uint8_t)count);

  hcca_writeByte((uint8_t)height);

  _mth_sendText(expr);

  st = hcca_readByte();

  _mth_recv(rows, count);

  _mth_end();

  mth_status = st;

  return st;
}

// -----------------------------------------------------------
// Sets / gets a calculator variable.
// -----------------------------------------------------------
uint8_t mth_setVar(char *name, float value) {

  uint8_t st;

  _mth_begin(_MTH_EVAL_SETVAR);

  _mth_sendText(name);

  _mth_send(&value, 4);

  st = hcca_readByte();

  _mth_end();

  return st;
}

float mth_getVar(char *name) {

  float r;

  _mth_begin(_MTH_EVAL_GETVAR);

  _mth_sendText(name);

  _mth_recv(&r, 4);

  _mth_end();

  return r;
}

#endif

// **************************************************************************
// Statistics
// **************************************************************************

#ifdef MTH_USE_STATS

// Sends [flags] count values
void _mth_sendValues(uint8_t cmd, int16_t *values, uint16_t count, int16_t flags) {

  _mth_begin(cmd);

  if (flags >= 0)
    hcca_writeByte((uint8_t)flags);

  hcca_writeByte((uint8_t)count);

  _mth_send(values, count * 2);
}

// -----------------------------------------------------------
// min, max, sum, mean, median and standard deviation of count
// values (1-256).
// -----------------------------------------------------------
void mth_stats(int16_t *values, uint16_t count, MthStats *out) {

  if (count == 0 || count > 256)
    return;

  _mth_sendValues(_MTH_STATS, values, count, -1);

  _mth_recv(out, 20);

  _mth_end();
}

// -----------------------------------------------------------
// Sorts count values (1-256) in place.
// -----------------------------------------------------------
void mth_sort(int16_t *values, uint16_t count, bool descending) {

  if (count == 0 || count > 256)
    return;

  _mth_sendValues(_MTH_SORT, values, count, descending ? 1 : 0);

  _mth_recv(values, count * 2);

  _mth_end();
}

// -----------------------------------------------------------
// The order values would sort into, as indexes (equal values
// keep their order): sort sprites by depth, scores by player.
// -----------------------------------------------------------
void mth_sortIndex(int16_t *values, uint16_t count, bool descending, uint8_t *indexes) {

  if (count == 0 || count > 256)
    return;

  _mth_sendValues(_MTH_SORT_INDEX, values, count, descending ? 1 : 0);

  _mth_recv(indexes, count);

  _mth_end();
}

// -----------------------------------------------------------
// The straight line through count points (1-256): y = slope x
// + intercept, and how well it fits (r, -1..1). Any output may
// be NULL.
// -----------------------------------------------------------
void mth_linReg(MthPoint *pts, uint16_t count, float *slope, float *intercept, float *r) {

  float reply[3];

  if (count == 0 || count > 256)
    return;

  _mth_begin(_MTH_LINREG);

  hcca_writeByte((uint8_t)count);

  _mth_send(pts, count * 4);

  _mth_recv(reply, 12);

  _mth_end();

  if (slope != NULL)
    *slope = reply[0];

  if (intercept != NULL)
    *intercept = reply[1];

  if (r != NULL)
    *r = reply[2];
}

#endif

#endif
