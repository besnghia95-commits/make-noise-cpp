#include "MenuBuilder.h"
#include <algorithm>
#include <set>
#include <string>

namespace mn::ui {
// Bảng phân rã chuẩn (NFD) vòng R, đồng bộ nguyên văn bảng
// ConfigSnapshot vòng Q (804 mục: Latin U+00C0-U+024F,
// Greek/Cyrillic U+0370-U+04FF, Latin Extended Additional
// U+1E00-U+1EFF, Greek Extended U+1F00-U+1FFF, đối chiếu
// unicodedata đệ quy 804/804): khóa so trùng nhãn động/tên tab
// để nhãn precomposed và decomposed trông giống hệt nhau trên
// menu được coi là trùng và nhận hậu tố duy nhất, nhãn hiện giữ
// nguyên dạng gốc. Phân rã đệ quy vì một số mục Greek Extended
// chỉ phân rã một nấc (U+1FE3 -> U+03B0, U+03B0 -> υ + dấu).
// Ngoài các miền này giữ nguyên codepoint, riêng âm tiết
// Hangul phân rã thuật toán trong labelKey.
struct CanonicalDecomp {
    unsigned short cp;
    unsigned short part[3];
};
static const CanonicalDecomp kCanonicalDecomp[] = {
    {0xc0,0x41,0x300,0x0}, {0xc1,0x41,0x301,0x0}, {0xc2,0x41,0x302,0x0}, {0xc3,0x41,0x303,0x0},
    {0xc4,0x41,0x308,0x0}, {0xc5,0x41,0x30a,0x0}, {0xc7,0x43,0x327,0x0}, {0xc8,0x45,0x300,0x0},
    {0xc9,0x45,0x301,0x0}, {0xca,0x45,0x302,0x0}, {0xcb,0x45,0x308,0x0}, {0xcc,0x49,0x300,0x0},
    {0xcd,0x49,0x301,0x0}, {0xce,0x49,0x302,0x0}, {0xcf,0x49,0x308,0x0}, {0xd1,0x4e,0x303,0x0},
    {0xd2,0x4f,0x300,0x0}, {0xd3,0x4f,0x301,0x0}, {0xd4,0x4f,0x302,0x0}, {0xd5,0x4f,0x303,0x0},
    {0xd6,0x4f,0x308,0x0}, {0xd9,0x55,0x300,0x0}, {0xda,0x55,0x301,0x0}, {0xdb,0x55,0x302,0x0},
    {0xdc,0x55,0x308,0x0}, {0xdd,0x59,0x301,0x0}, {0xe0,0x61,0x300,0x0}, {0xe1,0x61,0x301,0x0},
    {0xe2,0x61,0x302,0x0}, {0xe3,0x61,0x303,0x0}, {0xe4,0x61,0x308,0x0}, {0xe5,0x61,0x30a,0x0},
    {0xe7,0x63,0x327,0x0}, {0xe8,0x65,0x300,0x0}, {0xe9,0x65,0x301,0x0}, {0xea,0x65,0x302,0x0},
    {0xeb,0x65,0x308,0x0}, {0xec,0x69,0x300,0x0}, {0xed,0x69,0x301,0x0}, {0xee,0x69,0x302,0x0},
    {0xef,0x69,0x308,0x0}, {0xf1,0x6e,0x303,0x0}, {0xf2,0x6f,0x300,0x0}, {0xf3,0x6f,0x301,0x0},
    {0xf4,0x6f,0x302,0x0}, {0xf5,0x6f,0x303,0x0}, {0xf6,0x6f,0x308,0x0}, {0xf9,0x75,0x300,0x0},
    {0xfa,0x75,0x301,0x0}, {0xfb,0x75,0x302,0x0}, {0xfc,0x75,0x308,0x0}, {0xfd,0x79,0x301,0x0},
    {0xff,0x79,0x308,0x0}, {0x100,0x41,0x304,0x0}, {0x101,0x61,0x304,0x0}, {0x102,0x41,0x306,0x0},
    {0x103,0x61,0x306,0x0}, {0x104,0x41,0x328,0x0}, {0x105,0x61,0x328,0x0}, {0x106,0x43,0x301,0x0},
    {0x107,0x63,0x301,0x0}, {0x108,0x43,0x302,0x0}, {0x109,0x63,0x302,0x0}, {0x10a,0x43,0x307,0x0},
    {0x10b,0x63,0x307,0x0}, {0x10c,0x43,0x30c,0x0}, {0x10d,0x63,0x30c,0x0}, {0x10e,0x44,0x30c,0x0},
    {0x10f,0x64,0x30c,0x0}, {0x112,0x45,0x304,0x0}, {0x113,0x65,0x304,0x0}, {0x114,0x45,0x306,0x0},
    {0x115,0x65,0x306,0x0}, {0x116,0x45,0x307,0x0}, {0x117,0x65,0x307,0x0}, {0x118,0x45,0x328,0x0},
    {0x119,0x65,0x328,0x0}, {0x11a,0x45,0x30c,0x0}, {0x11b,0x65,0x30c,0x0}, {0x11c,0x47,0x302,0x0},
    {0x11d,0x67,0x302,0x0}, {0x11e,0x47,0x306,0x0}, {0x11f,0x67,0x306,0x0}, {0x120,0x47,0x307,0x0},
    {0x121,0x67,0x307,0x0}, {0x122,0x47,0x327,0x0}, {0x123,0x67,0x327,0x0}, {0x124,0x48,0x302,0x0},
    {0x125,0x68,0x302,0x0}, {0x128,0x49,0x303,0x0}, {0x129,0x69,0x303,0x0}, {0x12a,0x49,0x304,0x0},
    {0x12b,0x69,0x304,0x0}, {0x12c,0x49,0x306,0x0}, {0x12d,0x69,0x306,0x0}, {0x12e,0x49,0x328,0x0},
    {0x12f,0x69,0x328,0x0}, {0x130,0x49,0x307,0x0}, {0x134,0x4a,0x302,0x0}, {0x135,0x6a,0x302,0x0},
    {0x136,0x4b,0x327,0x0}, {0x137,0x6b,0x327,0x0}, {0x139,0x4c,0x301,0x0}, {0x13a,0x6c,0x301,0x0},
    {0x13b,0x4c,0x327,0x0}, {0x13c,0x6c,0x327,0x0}, {0x13d,0x4c,0x30c,0x0}, {0x13e,0x6c,0x30c,0x0},
    {0x143,0x4e,0x301,0x0}, {0x144,0x6e,0x301,0x0}, {0x145,0x4e,0x327,0x0}, {0x146,0x6e,0x327,0x0},
    {0x147,0x4e,0x30c,0x0}, {0x148,0x6e,0x30c,0x0}, {0x14c,0x4f,0x304,0x0}, {0x14d,0x6f,0x304,0x0},
    {0x14e,0x4f,0x306,0x0}, {0x14f,0x6f,0x306,0x0}, {0x150,0x4f,0x30b,0x0}, {0x151,0x6f,0x30b,0x0},
    {0x154,0x52,0x301,0x0}, {0x155,0x72,0x301,0x0}, {0x156,0x52,0x327,0x0}, {0x157,0x72,0x327,0x0},
    {0x158,0x52,0x30c,0x0}, {0x159,0x72,0x30c,0x0}, {0x15a,0x53,0x301,0x0}, {0x15b,0x73,0x301,0x0},
    {0x15c,0x53,0x302,0x0}, {0x15d,0x73,0x302,0x0}, {0x15e,0x53,0x327,0x0}, {0x15f,0x73,0x327,0x0},
    {0x160,0x53,0x30c,0x0}, {0x161,0x73,0x30c,0x0}, {0x162,0x54,0x327,0x0}, {0x163,0x74,0x327,0x0},
    {0x164,0x54,0x30c,0x0}, {0x165,0x74,0x30c,0x0}, {0x168,0x55,0x303,0x0}, {0x169,0x75,0x303,0x0},
    {0x16a,0x55,0x304,0x0}, {0x16b,0x75,0x304,0x0}, {0x16c,0x55,0x306,0x0}, {0x16d,0x75,0x306,0x0},
    {0x16e,0x55,0x30a,0x0}, {0x16f,0x75,0x30a,0x0}, {0x170,0x55,0x30b,0x0}, {0x171,0x75,0x30b,0x0},
    {0x172,0x55,0x328,0x0}, {0x173,0x75,0x328,0x0}, {0x174,0x57,0x302,0x0}, {0x175,0x77,0x302,0x0},
    {0x176,0x59,0x302,0x0}, {0x177,0x79,0x302,0x0}, {0x178,0x59,0x308,0x0}, {0x179,0x5a,0x301,0x0},
    {0x17a,0x7a,0x301,0x0}, {0x17b,0x5a,0x307,0x0}, {0x17c,0x7a,0x307,0x0}, {0x17d,0x5a,0x30c,0x0},
    {0x17e,0x7a,0x30c,0x0}, {0x1a0,0x4f,0x31b,0x0}, {0x1a1,0x6f,0x31b,0x0}, {0x1af,0x55,0x31b,0x0},
    {0x1b0,0x75,0x31b,0x0}, {0x1cd,0x41,0x30c,0x0}, {0x1ce,0x61,0x30c,0x0}, {0x1cf,0x49,0x30c,0x0},
    {0x1d0,0x69,0x30c,0x0}, {0x1d1,0x4f,0x30c,0x0}, {0x1d2,0x6f,0x30c,0x0}, {0x1d3,0x55,0x30c,0x0},
    {0x1d4,0x75,0x30c,0x0}, {0x1d5,0x55,0x308,0x304}, {0x1d6,0x75,0x308,0x304}, {0x1d7,0x55,0x308,0x301},
    {0x1d8,0x75,0x308,0x301}, {0x1d9,0x55,0x308,0x30c}, {0x1da,0x75,0x308,0x30c}, {0x1db,0x55,0x308,0x300},
    {0x1dc,0x75,0x308,0x300}, {0x1de,0x41,0x308,0x304}, {0x1df,0x61,0x308,0x304}, {0x1e0,0x41,0x307,0x304},
    {0x1e1,0x61,0x307,0x304}, {0x1e2,0xc6,0x304,0x0}, {0x1e3,0xe6,0x304,0x0}, {0x1e6,0x47,0x30c,0x0},
    {0x1e7,0x67,0x30c,0x0}, {0x1e8,0x4b,0x30c,0x0}, {0x1e9,0x6b,0x30c,0x0}, {0x1ea,0x4f,0x328,0x0},
    {0x1eb,0x6f,0x328,0x0}, {0x1ec,0x4f,0x328,0x304}, {0x1ed,0x6f,0x328,0x304}, {0x1ee,0x1b7,0x30c,0x0},
    {0x1ef,0x292,0x30c,0x0}, {0x1f0,0x6a,0x30c,0x0}, {0x1f4,0x47,0x301,0x0}, {0x1f5,0x67,0x301,0x0},
    {0x1f8,0x4e,0x300,0x0}, {0x1f9,0x6e,0x300,0x0}, {0x1fa,0x41,0x30a,0x301}, {0x1fb,0x61,0x30a,0x301},
    {0x1fc,0xc6,0x301,0x0}, {0x1fd,0xe6,0x301,0x0}, {0x1fe,0xd8,0x301,0x0}, {0x1ff,0xf8,0x301,0x0},
    {0x200,0x41,0x30f,0x0}, {0x201,0x61,0x30f,0x0}, {0x202,0x41,0x311,0x0}, {0x203,0x61,0x311,0x0},
    {0x204,0x45,0x30f,0x0}, {0x205,0x65,0x30f,0x0}, {0x206,0x45,0x311,0x0}, {0x207,0x65,0x311,0x0},
    {0x208,0x49,0x30f,0x0}, {0x209,0x69,0x30f,0x0}, {0x20a,0x49,0x311,0x0}, {0x20b,0x69,0x311,0x0},
    {0x20c,0x4f,0x30f,0x0}, {0x20d,0x6f,0x30f,0x0}, {0x20e,0x4f,0x311,0x0}, {0x20f,0x6f,0x311,0x0},
    {0x210,0x52,0x30f,0x0}, {0x211,0x72,0x30f,0x0}, {0x212,0x52,0x311,0x0}, {0x213,0x72,0x311,0x0},
    {0x214,0x55,0x30f,0x0}, {0x215,0x75,0x30f,0x0}, {0x216,0x55,0x311,0x0}, {0x217,0x75,0x311,0x0},
    {0x218,0x53,0x326,0x0}, {0x219,0x73,0x326,0x0}, {0x21a,0x54,0x326,0x0}, {0x21b,0x74,0x326,0x0},
    {0x21e,0x48,0x30c,0x0}, {0x21f,0x68,0x30c,0x0}, {0x226,0x41,0x307,0x0}, {0x227,0x61,0x307,0x0},
    {0x228,0x45,0x327,0x0}, {0x229,0x65,0x327,0x0}, {0x22a,0x4f,0x308,0x304}, {0x22b,0x6f,0x308,0x304},
    {0x22c,0x4f,0x303,0x304}, {0x22d,0x6f,0x303,0x304}, {0x22e,0x4f,0x307,0x0}, {0x22f,0x6f,0x307,0x0},
    {0x230,0x4f,0x307,0x304}, {0x231,0x6f,0x307,0x304}, {0x232,0x59,0x304,0x0}, {0x233,0x79,0x304,0x0},
    {0x374,0x2b9,0x0,0x0}, {0x37e,0x3b,0x0,0x0}, {0x385,0xa8,0x301,0x0}, {0x386,0x391,0x301,0x0},
    {0x387,0xb7,0x0,0x0}, {0x388,0x395,0x301,0x0}, {0x389,0x397,0x301,0x0}, {0x38a,0x399,0x301,0x0},
    {0x38c,0x39f,0x301,0x0}, {0x38e,0x3a5,0x301,0x0}, {0x38f,0x3a9,0x301,0x0}, {0x390,0x3ca,0x301,0x0},
    {0x3aa,0x399,0x308,0x0}, {0x3ab,0x3a5,0x308,0x0}, {0x3ac,0x3b1,0x301,0x0}, {0x3ad,0x3b5,0x301,0x0},
    {0x3ae,0x3b7,0x301,0x0}, {0x3af,0x3b9,0x301,0x0}, {0x3b0,0x3cb,0x301,0x0}, {0x3ca,0x3b9,0x308,0x0},
    {0x3cb,0x3c5,0x308,0x0}, {0x3cc,0x3bf,0x301,0x0}, {0x3cd,0x3c5,0x301,0x0}, {0x3ce,0x3c9,0x301,0x0},
    {0x3d3,0x3d2,0x301,0x0}, {0x3d4,0x3d2,0x308,0x0}, {0x400,0x415,0x300,0x0}, {0x401,0x415,0x308,0x0},
    {0x403,0x413,0x301,0x0}, {0x407,0x406,0x308,0x0}, {0x40c,0x41a,0x301,0x0}, {0x40d,0x418,0x300,0x0},
    {0x40e,0x423,0x306,0x0}, {0x419,0x418,0x306,0x0}, {0x439,0x438,0x306,0x0}, {0x450,0x435,0x300,0x0},
    {0x451,0x435,0x308,0x0}, {0x453,0x433,0x301,0x0}, {0x457,0x456,0x308,0x0}, {0x45c,0x43a,0x301,0x0},
    {0x45d,0x438,0x300,0x0}, {0x45e,0x443,0x306,0x0}, {0x476,0x474,0x30f,0x0}, {0x477,0x475,0x30f,0x0},
    {0x4c1,0x416,0x306,0x0}, {0x4c2,0x436,0x306,0x0}, {0x4d0,0x410,0x306,0x0}, {0x4d1,0x430,0x306,0x0},
    {0x4d2,0x410,0x308,0x0}, {0x4d3,0x430,0x308,0x0}, {0x4d6,0x415,0x306,0x0}, {0x4d7,0x435,0x306,0x0},
    {0x4da,0x4d8,0x308,0x0}, {0x4db,0x4d9,0x308,0x0}, {0x4dc,0x416,0x308,0x0}, {0x4dd,0x436,0x308,0x0},
    {0x4de,0x417,0x308,0x0}, {0x4df,0x437,0x308,0x0}, {0x4e2,0x418,0x304,0x0}, {0x4e3,0x438,0x304,0x0},
    {0x4e4,0x418,0x308,0x0}, {0x4e5,0x438,0x308,0x0}, {0x4e6,0x41e,0x308,0x0}, {0x4e7,0x43e,0x308,0x0},
    {0x4ea,0x4e8,0x308,0x0}, {0x4eb,0x4e9,0x308,0x0}, {0x4ec,0x42d,0x308,0x0}, {0x4ed,0x44d,0x308,0x0},
    {0x4ee,0x423,0x304,0x0}, {0x4ef,0x443,0x304,0x0}, {0x4f0,0x423,0x308,0x0}, {0x4f1,0x443,0x308,0x0},
    {0x4f2,0x423,0x30b,0x0}, {0x4f3,0x443,0x30b,0x0}, {0x4f4,0x427,0x308,0x0}, {0x4f5,0x447,0x308,0x0},
    {0x4f8,0x42b,0x308,0x0}, {0x4f9,0x44b,0x308,0x0},
    {0x1e00,0x41,0x325,0x0}, {0x1e01,0x61,0x325,0x0}, {0x1e02,0x42,0x307,0x0}, {0x1e03,0x62,0x307,0x0},
    {0x1e04,0x42,0x323,0x0}, {0x1e05,0x62,0x323,0x0}, {0x1e06,0x42,0x331,0x0}, {0x1e07,0x62,0x331,0x0},
    {0x1e08,0x43,0x327,0x301}, {0x1e09,0x63,0x327,0x301}, {0x1e0a,0x44,0x307,0x0}, {0x1e0b,0x64,0x307,0x0},
    {0x1e0c,0x44,0x323,0x0}, {0x1e0d,0x64,0x323,0x0}, {0x1e0e,0x44,0x331,0x0}, {0x1e0f,0x64,0x331,0x0},
    {0x1e10,0x44,0x327,0x0}, {0x1e11,0x64,0x327,0x0}, {0x1e12,0x44,0x32d,0x0}, {0x1e13,0x64,0x32d,0x0},
    {0x1e14,0x45,0x304,0x300}, {0x1e15,0x65,0x304,0x300}, {0x1e16,0x45,0x304,0x301}, {0x1e17,0x65,0x304,0x301},
    {0x1e18,0x45,0x32d,0x0}, {0x1e19,0x65,0x32d,0x0}, {0x1e1a,0x45,0x330,0x0}, {0x1e1b,0x65,0x330,0x0},
    {0x1e1c,0x45,0x327,0x306}, {0x1e1d,0x65,0x327,0x306}, {0x1e1e,0x46,0x307,0x0}, {0x1e1f,0x66,0x307,0x0},
    {0x1e20,0x47,0x304,0x0}, {0x1e21,0x67,0x304,0x0}, {0x1e22,0x48,0x307,0x0}, {0x1e23,0x68,0x307,0x0},
    {0x1e24,0x48,0x323,0x0}, {0x1e25,0x68,0x323,0x0}, {0x1e26,0x48,0x308,0x0}, {0x1e27,0x68,0x308,0x0},
    {0x1e28,0x48,0x327,0x0}, {0x1e29,0x68,0x327,0x0}, {0x1e2a,0x48,0x32e,0x0}, {0x1e2b,0x68,0x32e,0x0},
    {0x1e2c,0x49,0x330,0x0}, {0x1e2d,0x69,0x330,0x0}, {0x1e2e,0x49,0x308,0x301}, {0x1e2f,0x69,0x308,0x301},
    {0x1e30,0x4b,0x301,0x0}, {0x1e31,0x6b,0x301,0x0}, {0x1e32,0x4b,0x323,0x0}, {0x1e33,0x6b,0x323,0x0},
    {0x1e34,0x4b,0x331,0x0}, {0x1e35,0x6b,0x331,0x0}, {0x1e36,0x4c,0x323,0x0}, {0x1e37,0x6c,0x323,0x0},
    {0x1e38,0x4c,0x323,0x304}, {0x1e39,0x6c,0x323,0x304}, {0x1e3a,0x4c,0x331,0x0}, {0x1e3b,0x6c,0x331,0x0},
    {0x1e3c,0x4c,0x32d,0x0}, {0x1e3d,0x6c,0x32d,0x0}, {0x1e3e,0x4d,0x301,0x0}, {0x1e3f,0x6d,0x301,0x0},
    {0x1e40,0x4d,0x307,0x0}, {0x1e41,0x6d,0x307,0x0}, {0x1e42,0x4d,0x323,0x0}, {0x1e43,0x6d,0x323,0x0},
    {0x1e44,0x4e,0x307,0x0}, {0x1e45,0x6e,0x307,0x0}, {0x1e46,0x4e,0x323,0x0}, {0x1e47,0x6e,0x323,0x0},
    {0x1e48,0x4e,0x331,0x0}, {0x1e49,0x6e,0x331,0x0}, {0x1e4a,0x4e,0x32d,0x0}, {0x1e4b,0x6e,0x32d,0x0},
    {0x1e4c,0x4f,0x303,0x301}, {0x1e4d,0x6f,0x303,0x301}, {0x1e4e,0x4f,0x303,0x308}, {0x1e4f,0x6f,0x303,0x308},
    {0x1e50,0x4f,0x304,0x300}, {0x1e51,0x6f,0x304,0x300}, {0x1e52,0x4f,0x304,0x301}, {0x1e53,0x6f,0x304,0x301},
    {0x1e54,0x50,0x301,0x0}, {0x1e55,0x70,0x301,0x0}, {0x1e56,0x50,0x307,0x0}, {0x1e57,0x70,0x307,0x0},
    {0x1e58,0x52,0x307,0x0}, {0x1e59,0x72,0x307,0x0}, {0x1e5a,0x52,0x323,0x0}, {0x1e5b,0x72,0x323,0x0},
    {0x1e5c,0x52,0x323,0x304}, {0x1e5d,0x72,0x323,0x304}, {0x1e5e,0x52,0x331,0x0}, {0x1e5f,0x72,0x331,0x0},
    {0x1e60,0x53,0x307,0x0}, {0x1e61,0x73,0x307,0x0}, {0x1e62,0x53,0x323,0x0}, {0x1e63,0x73,0x323,0x0},
    {0x1e64,0x53,0x301,0x307}, {0x1e65,0x73,0x301,0x307}, {0x1e66,0x53,0x30c,0x307}, {0x1e67,0x73,0x30c,0x307},
    {0x1e68,0x53,0x323,0x307}, {0x1e69,0x73,0x323,0x307}, {0x1e6a,0x54,0x307,0x0}, {0x1e6b,0x74,0x307,0x0},
    {0x1e6c,0x54,0x323,0x0}, {0x1e6d,0x74,0x323,0x0}, {0x1e6e,0x54,0x331,0x0}, {0x1e6f,0x74,0x331,0x0},
    {0x1e70,0x54,0x32d,0x0}, {0x1e71,0x74,0x32d,0x0}, {0x1e72,0x55,0x324,0x0}, {0x1e73,0x75,0x324,0x0},
    {0x1e74,0x55,0x330,0x0}, {0x1e75,0x75,0x330,0x0}, {0x1e76,0x55,0x32d,0x0}, {0x1e77,0x75,0x32d,0x0},
    {0x1e78,0x55,0x303,0x301}, {0x1e79,0x75,0x303,0x301}, {0x1e7a,0x55,0x304,0x308}, {0x1e7b,0x75,0x304,0x308},
    {0x1e7c,0x56,0x303,0x0}, {0x1e7d,0x76,0x303,0x0}, {0x1e7e,0x56,0x323,0x0}, {0x1e7f,0x76,0x323,0x0},
    {0x1e80,0x57,0x300,0x0}, {0x1e81,0x77,0x300,0x0}, {0x1e82,0x57,0x301,0x0}, {0x1e83,0x77,0x301,0x0},
    {0x1e84,0x57,0x308,0x0}, {0x1e85,0x77,0x308,0x0}, {0x1e86,0x57,0x307,0x0}, {0x1e87,0x77,0x307,0x0},
    {0x1e88,0x57,0x323,0x0}, {0x1e89,0x77,0x323,0x0}, {0x1e8a,0x58,0x307,0x0}, {0x1e8b,0x78,0x307,0x0},
    {0x1e8c,0x58,0x308,0x0}, {0x1e8d,0x78,0x308,0x0}, {0x1e8e,0x59,0x307,0x0}, {0x1e8f,0x79,0x307,0x0},
    {0x1e90,0x5a,0x302,0x0}, {0x1e91,0x7a,0x302,0x0}, {0x1e92,0x5a,0x323,0x0}, {0x1e93,0x7a,0x323,0x0},
    {0x1e94,0x5a,0x331,0x0}, {0x1e95,0x7a,0x331,0x0}, {0x1e96,0x68,0x331,0x0}, {0x1e97,0x74,0x308,0x0},
    {0x1e98,0x77,0x30a,0x0}, {0x1e99,0x79,0x30a,0x0}, {0x1e9b,0x17f,0x307,0x0}, {0x1ea0,0x41,0x323,0x0},
    {0x1ea1,0x61,0x323,0x0}, {0x1ea2,0x41,0x309,0x0}, {0x1ea3,0x61,0x309,0x0}, {0x1ea4,0x41,0x302,0x301},
    {0x1ea5,0x61,0x302,0x301}, {0x1ea6,0x41,0x302,0x300}, {0x1ea7,0x61,0x302,0x300}, {0x1ea8,0x41,0x302,0x309},
    {0x1ea9,0x61,0x302,0x309}, {0x1eaa,0x41,0x302,0x303}, {0x1eab,0x61,0x302,0x303}, {0x1eac,0x41,0x323,0x302},
    {0x1ead,0x61,0x323,0x302}, {0x1eae,0x41,0x306,0x301}, {0x1eaf,0x61,0x306,0x301}, {0x1eb0,0x41,0x306,0x300},
    {0x1eb1,0x61,0x306,0x300}, {0x1eb2,0x41,0x306,0x309}, {0x1eb3,0x61,0x306,0x309}, {0x1eb4,0x41,0x306,0x303},
    {0x1eb5,0x61,0x306,0x303}, {0x1eb6,0x41,0x323,0x306}, {0x1eb7,0x61,0x323,0x306}, {0x1eb8,0x45,0x323,0x0},
    {0x1eb9,0x65,0x323,0x0}, {0x1eba,0x45,0x309,0x0}, {0x1ebb,0x65,0x309,0x0}, {0x1ebc,0x45,0x303,0x0},
    {0x1ebd,0x65,0x303,0x0}, {0x1ebe,0x45,0x302,0x301}, {0x1ebf,0x65,0x302,0x301}, {0x1ec0,0x45,0x302,0x300},
    {0x1ec1,0x65,0x302,0x300}, {0x1ec2,0x45,0x302,0x309}, {0x1ec3,0x65,0x302,0x309}, {0x1ec4,0x45,0x302,0x303},
    {0x1ec5,0x65,0x302,0x303}, {0x1ec6,0x45,0x323,0x302}, {0x1ec7,0x65,0x323,0x302}, {0x1ec8,0x49,0x309,0x0},
    {0x1ec9,0x69,0x309,0x0}, {0x1eca,0x49,0x323,0x0}, {0x1ecb,0x69,0x323,0x0}, {0x1ecc,0x4f,0x323,0x0},
    {0x1ecd,0x6f,0x323,0x0}, {0x1ece,0x4f,0x309,0x0}, {0x1ecf,0x6f,0x309,0x0}, {0x1ed0,0x4f,0x302,0x301},
    {0x1ed1,0x6f,0x302,0x301}, {0x1ed2,0x4f,0x302,0x300}, {0x1ed3,0x6f,0x302,0x300}, {0x1ed4,0x4f,0x302,0x309},
    {0x1ed5,0x6f,0x302,0x309}, {0x1ed6,0x4f,0x302,0x303}, {0x1ed7,0x6f,0x302,0x303}, {0x1ed8,0x4f,0x323,0x302},
    {0x1ed9,0x6f,0x323,0x302}, {0x1eda,0x4f,0x31b,0x301}, {0x1edb,0x6f,0x31b,0x301}, {0x1edc,0x4f,0x31b,0x300},
    {0x1edd,0x6f,0x31b,0x300}, {0x1ede,0x4f,0x31b,0x309}, {0x1edf,0x6f,0x31b,0x309}, {0x1ee0,0x4f,0x31b,0x303},
    {0x1ee1,0x6f,0x31b,0x303}, {0x1ee2,0x4f,0x31b,0x323}, {0x1ee3,0x6f,0x31b,0x323}, {0x1ee4,0x55,0x323,0x0},
    {0x1ee5,0x75,0x323,0x0}, {0x1ee6,0x55,0x309,0x0}, {0x1ee7,0x75,0x309,0x0}, {0x1ee8,0x55,0x31b,0x301},
    {0x1ee9,0x75,0x31b,0x301}, {0x1eea,0x55,0x31b,0x300}, {0x1eeb,0x75,0x31b,0x300}, {0x1eec,0x55,0x31b,0x309},
    {0x1eed,0x75,0x31b,0x309}, {0x1eee,0x55,0x31b,0x303}, {0x1eef,0x75,0x31b,0x303}, {0x1ef0,0x55,0x31b,0x323},
    {0x1ef1,0x75,0x31b,0x323}, {0x1ef2,0x59,0x300,0x0}, {0x1ef3,0x79,0x300,0x0}, {0x1ef4,0x59,0x323,0x0},
    {0x1ef5,0x79,0x323,0x0}, {0x1ef6,0x59,0x309,0x0}, {0x1ef7,0x79,0x309,0x0}, {0x1ef8,0x59,0x303,0x0},
    {0x1ef9,0x79,0x303,0x0},
    {0x1f00,0x3b1,0x313,0x0}, {0x1f01,0x3b1,0x314,0x0}, {0x1f02,0x1f00,0x300,0x0}, {0x1f03,0x1f01,0x300,0x0},
    {0x1f04,0x1f00,0x301,0x0}, {0x1f05,0x1f01,0x301,0x0}, {0x1f06,0x1f00,0x342,0x0}, {0x1f07,0x1f01,0x342,0x0},
    {0x1f08,0x391,0x313,0x0}, {0x1f09,0x391,0x314,0x0}, {0x1f0a,0x1f08,0x300,0x0}, {0x1f0b,0x1f09,0x300,0x0},
    {0x1f0c,0x1f08,0x301,0x0}, {0x1f0d,0x1f09,0x301,0x0}, {0x1f0e,0x1f08,0x342,0x0}, {0x1f0f,0x1f09,0x342,0x0},
    {0x1f10,0x3b5,0x313,0x0}, {0x1f11,0x3b5,0x314,0x0}, {0x1f12,0x1f10,0x300,0x0}, {0x1f13,0x1f11,0x300,0x0},
    {0x1f14,0x1f10,0x301,0x0}, {0x1f15,0x1f11,0x301,0x0}, {0x1f18,0x395,0x313,0x0}, {0x1f19,0x395,0x314,0x0},
    {0x1f1a,0x1f18,0x300,0x0}, {0x1f1b,0x1f19,0x300,0x0}, {0x1f1c,0x1f18,0x301,0x0}, {0x1f1d,0x1f19,0x301,0x0},
    {0x1f20,0x3b7,0x313,0x0}, {0x1f21,0x3b7,0x314,0x0}, {0x1f22,0x1f20,0x300,0x0}, {0x1f23,0x1f21,0x300,0x0},
    {0x1f24,0x1f20,0x301,0x0}, {0x1f25,0x1f21,0x301,0x0}, {0x1f26,0x1f20,0x342,0x0}, {0x1f27,0x1f21,0x342,0x0},
    {0x1f28,0x397,0x313,0x0}, {0x1f29,0x397,0x314,0x0}, {0x1f2a,0x1f28,0x300,0x0}, {0x1f2b,0x1f29,0x300,0x0},
    {0x1f2c,0x1f28,0x301,0x0}, {0x1f2d,0x1f29,0x301,0x0}, {0x1f2e,0x1f28,0x342,0x0}, {0x1f2f,0x1f29,0x342,0x0},
    {0x1f30,0x3b9,0x313,0x0}, {0x1f31,0x3b9,0x314,0x0}, {0x1f32,0x1f30,0x300,0x0}, {0x1f33,0x1f31,0x300,0x0},
    {0x1f34,0x1f30,0x301,0x0}, {0x1f35,0x1f31,0x301,0x0}, {0x1f36,0x1f30,0x342,0x0}, {0x1f37,0x1f31,0x342,0x0},
    {0x1f38,0x399,0x313,0x0}, {0x1f39,0x399,0x314,0x0}, {0x1f3a,0x1f38,0x300,0x0}, {0x1f3b,0x1f39,0x300,0x0},
    {0x1f3c,0x1f38,0x301,0x0}, {0x1f3d,0x1f39,0x301,0x0}, {0x1f3e,0x1f38,0x342,0x0}, {0x1f3f,0x1f39,0x342,0x0},
    {0x1f40,0x3bf,0x313,0x0}, {0x1f41,0x3bf,0x314,0x0}, {0x1f42,0x1f40,0x300,0x0}, {0x1f43,0x1f41,0x300,0x0},
    {0x1f44,0x1f40,0x301,0x0}, {0x1f45,0x1f41,0x301,0x0}, {0x1f48,0x39f,0x313,0x0}, {0x1f49,0x39f,0x314,0x0},
    {0x1f4a,0x1f48,0x300,0x0}, {0x1f4b,0x1f49,0x300,0x0}, {0x1f4c,0x1f48,0x301,0x0}, {0x1f4d,0x1f49,0x301,0x0},
    {0x1f50,0x3c5,0x313,0x0}, {0x1f51,0x3c5,0x314,0x0}, {0x1f52,0x1f50,0x300,0x0}, {0x1f53,0x1f51,0x300,0x0},
    {0x1f54,0x1f50,0x301,0x0}, {0x1f55,0x1f51,0x301,0x0}, {0x1f56,0x1f50,0x342,0x0}, {0x1f57,0x1f51,0x342,0x0},
    {0x1f59,0x3a5,0x314,0x0}, {0x1f5b,0x1f59,0x300,0x0}, {0x1f5d,0x1f59,0x301,0x0}, {0x1f5f,0x1f59,0x342,0x0},
    {0x1f60,0x3c9,0x313,0x0}, {0x1f61,0x3c9,0x314,0x0}, {0x1f62,0x1f60,0x300,0x0}, {0x1f63,0x1f61,0x300,0x0},
    {0x1f64,0x1f60,0x301,0x0}, {0x1f65,0x1f61,0x301,0x0}, {0x1f66,0x1f60,0x342,0x0}, {0x1f67,0x1f61,0x342,0x0},
    {0x1f68,0x3a9,0x313,0x0}, {0x1f69,0x3a9,0x314,0x0}, {0x1f6a,0x1f68,0x300,0x0}, {0x1f6b,0x1f69,0x300,0x0},
    {0x1f6c,0x1f68,0x301,0x0}, {0x1f6d,0x1f69,0x301,0x0}, {0x1f6e,0x1f68,0x342,0x0}, {0x1f6f,0x1f69,0x342,0x0},
    {0x1f70,0x3b1,0x300,0x0}, {0x1f71,0x3ac,0x0,0x0}, {0x1f72,0x3b5,0x300,0x0}, {0x1f73,0x3ad,0x0,0x0},
    {0x1f74,0x3b7,0x300,0x0}, {0x1f75,0x3ae,0x0,0x0}, {0x1f76,0x3b9,0x300,0x0}, {0x1f77,0x3af,0x0,0x0},
    {0x1f78,0x3bf,0x300,0x0}, {0x1f79,0x3cc,0x0,0x0}, {0x1f7a,0x3c5,0x300,0x0}, {0x1f7b,0x3cd,0x0,0x0},
    {0x1f7c,0x3c9,0x300,0x0}, {0x1f7d,0x3ce,0x0,0x0}, {0x1f80,0x1f00,0x345,0x0}, {0x1f81,0x1f01,0x345,0x0},
    {0x1f82,0x1f02,0x345,0x0}, {0x1f83,0x1f03,0x345,0x0}, {0x1f84,0x1f04,0x345,0x0}, {0x1f85,0x1f05,0x345,0x0},
    {0x1f86,0x1f06,0x345,0x0}, {0x1f87,0x1f07,0x345,0x0}, {0x1f88,0x1f08,0x345,0x0}, {0x1f89,0x1f09,0x345,0x0},
    {0x1f8a,0x1f0a,0x345,0x0}, {0x1f8b,0x1f0b,0x345,0x0}, {0x1f8c,0x1f0c,0x345,0x0}, {0x1f8d,0x1f0d,0x345,0x0},
    {0x1f8e,0x1f0e,0x345,0x0}, {0x1f8f,0x1f0f,0x345,0x0}, {0x1f90,0x1f20,0x345,0x0}, {0x1f91,0x1f21,0x345,0x0},
    {0x1f92,0x1f22,0x345,0x0}, {0x1f93,0x1f23,0x345,0x0}, {0x1f94,0x1f24,0x345,0x0}, {0x1f95,0x1f25,0x345,0x0},
    {0x1f96,0x1f26,0x345,0x0}, {0x1f97,0x1f27,0x345,0x0}, {0x1f98,0x1f28,0x345,0x0}, {0x1f99,0x1f29,0x345,0x0},
    {0x1f9a,0x1f2a,0x345,0x0}, {0x1f9b,0x1f2b,0x345,0x0}, {0x1f9c,0x1f2c,0x345,0x0}, {0x1f9d,0x1f2d,0x345,0x0},
    {0x1f9e,0x1f2e,0x345,0x0}, {0x1f9f,0x1f2f,0x345,0x0}, {0x1fa0,0x1f60,0x345,0x0}, {0x1fa1,0x1f61,0x345,0x0},
    {0x1fa2,0x1f62,0x345,0x0}, {0x1fa3,0x1f63,0x345,0x0}, {0x1fa4,0x1f64,0x345,0x0}, {0x1fa5,0x1f65,0x345,0x0},
    {0x1fa6,0x1f66,0x345,0x0}, {0x1fa7,0x1f67,0x345,0x0}, {0x1fa8,0x1f68,0x345,0x0}, {0x1fa9,0x1f69,0x345,0x0},
    {0x1faa,0x1f6a,0x345,0x0}, {0x1fab,0x1f6b,0x345,0x0}, {0x1fac,0x1f6c,0x345,0x0}, {0x1fad,0x1f6d,0x345,0x0},
    {0x1fae,0x1f6e,0x345,0x0}, {0x1faf,0x1f6f,0x345,0x0}, {0x1fb0,0x3b1,0x306,0x0}, {0x1fb1,0x3b1,0x304,0x0},
    {0x1fb2,0x1f70,0x345,0x0}, {0x1fb3,0x3b1,0x345,0x0}, {0x1fb4,0x3ac,0x345,0x0}, {0x1fb6,0x3b1,0x342,0x0},
    {0x1fb7,0x1fb6,0x345,0x0}, {0x1fb8,0x391,0x306,0x0}, {0x1fb9,0x391,0x304,0x0}, {0x1fba,0x391,0x300,0x0},
    {0x1fbb,0x386,0x0,0x0}, {0x1fbc,0x391,0x345,0x0}, {0x1fbe,0x3b9,0x0,0x0}, {0x1fc1,0xa8,0x342,0x0},
    {0x1fc2,0x1f74,0x345,0x0}, {0x1fc3,0x3b7,0x345,0x0}, {0x1fc4,0x3ae,0x345,0x0}, {0x1fc6,0x3b7,0x342,0x0},
    {0x1fc7,0x1fc6,0x345,0x0}, {0x1fc8,0x395,0x300,0x0}, {0x1fc9,0x388,0x0,0x0}, {0x1fca,0x397,0x300,0x0},
    {0x1fcb,0x389,0x0,0x0}, {0x1fcc,0x397,0x345,0x0}, {0x1fcd,0x1fbf,0x300,0x0}, {0x1fce,0x1fbf,0x301,0x0},
    {0x1fcf,0x1fbf,0x342,0x0}, {0x1fd0,0x3b9,0x306,0x0}, {0x1fd1,0x3b9,0x304,0x0}, {0x1fd2,0x3ca,0x300,0x0},
    {0x1fd3,0x390,0x0,0x0}, {0x1fd6,0x3b9,0x342,0x0}, {0x1fd7,0x3ca,0x342,0x0}, {0x1fd8,0x399,0x306,0x0},
    {0x1fd9,0x399,0x304,0x0}, {0x1fda,0x399,0x300,0x0}, {0x1fdb,0x38a,0x0,0x0}, {0x1fdd,0x1ffe,0x300,0x0},
    {0x1fde,0x1ffe,0x301,0x0}, {0x1fdf,0x1ffe,0x342,0x0}, {0x1fe0,0x3c5,0x306,0x0}, {0x1fe1,0x3c5,0x304,0x0},
    {0x1fe2,0x3cb,0x300,0x0}, {0x1fe3,0x3b0,0x0,0x0}, {0x1fe4,0x3c1,0x313,0x0}, {0x1fe5,0x3c1,0x314,0x0},
    {0x1fe6,0x3c5,0x342,0x0}, {0x1fe7,0x3cb,0x342,0x0}, {0x1fe8,0x3a5,0x306,0x0}, {0x1fe9,0x3a5,0x304,0x0},
    {0x1fea,0x3a5,0x300,0x0}, {0x1feb,0x38e,0x0,0x0}, {0x1fec,0x3a1,0x314,0x0}, {0x1fed,0xa8,0x300,0x0},
    {0x1fee,0x385,0x0,0x0}, {0x1fef,0x60,0x0,0x0}, {0x1ff2,0x1f7c,0x345,0x0}, {0x1ff3,0x3c9,0x345,0x0},
    {0x1ff4,0x3ce,0x345,0x0}, {0x1ff6,0x3c9,0x342,0x0}, {0x1ff7,0x1ff6,0x345,0x0}, {0x1ff8,0x39f,0x300,0x0},
    {0x1ff9,0x38c,0x0,0x0}, {0x1ffa,0x3a9,0x300,0x0}, {0x1ffb,0x38f,0x0,0x0}, {0x1ffc,0x3a9,0x345,0x0},
    {0x1ffd,0xb4,0x0,0x0},
};
juce::PopupMenu buildMenu(int which, const MenuState& st) {
 // Menu lồng đúng chức năng trong từng menu như Suite; chỉ mục chạy thật.
 juce::PopupMenu m; auto U=[](const char*s){return juce::String::fromUTF8(s);};
 if(which<0||which>=kMenuCount)return m; // which sai: menu rỗng, không mở Help
 // Mọi mục đi qua add(): id<=0, id trùng trong lần dựng này, hoặc tên
 // rỗng/toàn khoảng trắng đều bị bỏ, không sinh mục giả chọn được.
 // Separator hoãn: chỉ chèn khi có mục thật phía sau, không separator
 // đầu/cuối/đôi khi mục bị bỏ vì tên rỗng hay id trùng.
 std::set<int> usedIds; bool pendingSep=false;
 // CI284 (dao co che CI280 theo nhan FAIL hien tai): nhan toan
 // ky tu xau/NUL thi bo muc, nhan lan chu that voi NUL/xau thi
 // ve sinh NUL/ky tu dieu khien thanh khoang trang giu phan chu
 // ("1/3\0x" -> "1/3 x"). Khong de NUL song sot toi PopupMenu:
 // NUL cat chuoi o tang C-string JUCE/Windows nen nhan hien mot
 // dang, handler/doc lai mot dang khac.
 // Quet CharPointer theo length() (khong dung isEmpty de khong
 // dung som tai chinh NUL) + containsChar du phong.
 auto hasNul=[](const juce::String& text){
  if(text.containsChar((juce::juce_wchar)0))return true;
  auto ptr=text.getCharPointer();
  for(int i=0;i<text.length();++i,++ptr)
   if(*ptr==(juce::juce_wchar)0)return true;
  return false;};
 // CI287: replaceCharacter(0,' ') va moi vong quet CharPointer
 // isEmpty() cua JUCE dung ngay tai NUL nen NUL khong bao gio bi
 // thay (CI284 sua khong cham duoc check that). Dung lai chuoi
 // theo length() + tang con tro dem, thay NUL bang khoang trang.
 auto stripNul=[](const juce::String& text,int cap=-1){
  int n=text.length(); if(cap>=0)n=std::min(n,cap);
  juce::String out; out.preallocateBytes((size_t)n*2+8);
  auto ptr=text.getCharPointer();
  for(int i=0;i<n;++i,++ptr)
   out+=juce::String::charToString(
    *ptr==(juce::juce_wchar)0?(juce::juce_wchar)' ':(juce::juce_wchar)*ptr);
  return out;};
 // Ve sinh NUL/dieu khien cho add/addSub (cleanLabel day du o
 // duoi dung cho nhan dong/ten tab): thay NUL/C0/DEL/C1 bang
 // khoang trang, gop khoang trang, trim. Toan xau -> rong.
 auto nulClean=[&](const juce::String& text){
  juce::String n=stripNul(text);
  for(int c=0;c<32;++c)
   if(c!=9)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)127,' ');
  for(int c=0x80;c<=0x9F;++c)
   n=n.replaceCharacter((juce::juce_wchar)c,' ');
  while(n.contains("  "))n=n.replace("  "," ");
  return n.trim();};
 auto add=[&](juce::PopupMenu& menu,int id,const juce::String& text,
                     bool enabled=true,bool ticked=false){
  // Nhãn là phần trước '\t' (phần sau là phím tắt JUCE vẽ cột phải):
  // text chỉ có phím tắt như "\tCtrl+O" là mục nhãn rỗng, phải bỏ.
  // CI284: NUL lan chu ve sinh giu chu o ca nhan lan phim tat,
  // nhan toan xau sau ve sinh rong thi bo muc.
  juce::String shown=stripNul(text);
  if(hasNul(text)){
   const juce::String label=nulClean(
    shown.upToFirstOccurrenceOf("\t",false,false));
   if(label.isEmpty())return false;
   const juce::String shortcut=shown.containsChar('\t')
    ?nulClean(shown.fromFirstOccurrenceOf("\t",false,false))
    :juce::String();
   shown=shortcut.isEmpty()?label:label+"\t"+shortcut;}
  if(id<=0||usedIds.count(id)!=0
     ||shown.upToFirstOccurrenceOf("\t",false,false).trim().isEmpty())
   return false;
  if(&menu==&m&&pendingSep&&m.getNumItems()>0)m.addSeparator();
  if(&menu==&m)pendingSep=false;
  usedIds.insert(id);menu.addItem(id,shown,enabled,ticked);return true;};
 auto sep=[&pendingSep](){pendingSep=true;};
 auto addSub=[&](juce::PopupMenu& menu,const juce::String& text,
                 juce::PopupMenu& sub,bool enabled=true){
  // Submenu rỗng mà vẫn enabled là mục giả; rỗng + disabled thì hiện
  // rõ chức năng đang không có mục chọn (Oct/Weighting/FFT combo
  // trống) thay vì biến mất im lặng khỏi menu.
  // CI284: submenu NUL lan chu ve sinh giu chu, toan xau bo.
  juce::String shown=stripNul(text);
  if(hasNul(text)){
   const juce::String label=nulClean(
    shown.upToFirstOccurrenceOf("\t",false,false));
   if(label.isEmpty())return;
   const juce::String shortcut=shown.containsChar('\t')
    ?nulClean(shown.fromFirstOccurrenceOf("\t",false,false))
    :juce::String();
   shown=shortcut.isEmpty()?label:label+"\t"+shortcut;}
  if(shown.trim().isEmpty()
     ||(enabled&&sub.getNumItems()<=0))return;
  if(&menu==&m&&pendingSep&&m.getNumItems()>0)m.addSeparator();
  if(&menu==&m)pendingSep=false;
  menu.addSubMenu(shown,sub,enabled&&sub.getNumItems()>0);};
 // Số đếm âm coi như 0; tabCount không nhỏ hơn số tên tab thật đang có.
 // Kẹp số đếm về miền handler thật (tối đa 4 engine/loại; tab menu
 // chỉ hiện 9 + dòng tràn): số đếm hỏng cực lớn không tràn int khi
 // tính tab tràn/activeTab+1, không mở gate thêm engine oan.
 const int specN=std::min(4,std::max(0,st.specEngineCount));
 const int tfN=std::min(4,std::max(0,st.tfEngineCount));
 const int tabN=std::min(9999,std::max(std::max(0,st.tabCount),
                                        st.tabNames.size()));
 // Handler Duplicate/Delete/Move truy cập tabs[activeTab] không kiểm:
 // activeTab ngoài miền thì khóa cả ba, không cho bấm vào đường crash.
 const bool tabValid=st.activeTab>=0&&st.activeTab<tabN;
 const bool specRun=specN>0&&st.specRunning;
 const bool tfRun=tfN>0&&st.tfRunning;
 // Engine đang chọn (vòng L): handler Capture đơn chụp engine chọn
 // của view, Delay/Polarity dùng engine chọn; chọn ngoài số đã khai
 // thì bấm chỉ báo chưa khai dù engine khác đang chạy. selEngineIdx
 // <0 là Main chưa nạp: giữ gate cũ theo engine bất kỳ đang chạy.
 // selEngineIdx=-1 là Main chưa nạp; âm khác -1 là trạng thái hỏng,
 // không được coi như chưa nạp rồi mở gate theo engine bất kỳ.
 const bool selValid=st.selEngineIdx>=-1&&st.selEngineIdx<=3;
 const bool selInSpec=selValid
   &&(st.selEngineIdx<0||st.selEngineIdx<specN);
 const bool selInView=selValid
   &&(st.selEngineIdx<0||st.selEngineIdx<(st.tfView?tfN:specN));
 const bool selInTf=selValid
   &&(st.selEngineIdx<0||st.selEngineIdx<tfN);
 // Thẻ engine chọn đã dừng mà thẻ khác còn chạy: Capture đơn chụp
 // frame cũ của engine chọn, Delay handler từ chối thẳng thẻ chọn
 // chưa chạy. selEngineRunning mặc định true giữ gate cũ tới khi
 // Main nạp thẻ chọn; Capture All/Polarity (scope chung) không khóa.
 // Vòng N: Main đã nạp selEngineRunning=false là thông tin thẻ chọn
 // dừng thật, khóa cả khi selEngineIdx còn -1 chưa nạp (handler vẫn
 // chụp/tìm delay trên engine chọn bị kẹp, frame cũ/từ chối thẳng);
 // mặc định true nên Main chưa nạp gì giữ nguyên gate vòng M.
 const bool selRunning=st.selEngineRunning;
 // Vòng O: Capture đơn Spectrum View chụp Spectrum engine chọn
 // (handler captureSpectrumEngine cùng chỉ số), không chụp TF card
 // cùng chỉ số: gate theo thẻ Spectrum chọn (selSpecRunning, Main
 // nạp), TF View/Delay vẫn theo thẻ TF chọn. Mặc định true giữ
 // gate vòng N tới khi Main nạp.
 const bool selSpecRunning=st.selSpecRunning;
 const bool selTrace=st.hasTrace&&st.hasSelectedTrace;
 // dB +/- handler chỉ lệch capture chọn khi loại trace khớp view,
 // còn lại lệch TF sống đang chọn: trace chọn lệch loại + chưa khai
 // TF (hoặc chọn ngoài TF đã khai) thì bấm chỉ lệch offset TF chưa
 // khai. selectedTraceMatchesView mặc định true giữ gate cũ.
 const bool selTraceView=selTrace&&st.selectedTraceMatchesView;
 const bool tfTrace=st.hasTrace&&st.hasTfTrace;
 const int tfSlotsOn=(st.tfSlot[0]?1:0)+(st.tfSlot[1]?1:0)+(st.tfSlot[2]?1:0);
 // Nhãn động (Oct/Weighting/FFT từ combo Main, tên tab người dùng đặt):
 // '\t' bị JUCE hiểu phím tắt giả, xuống dòng/ký tự điều khiển phá nhãn
 // hoặc hiện ô vuông, nhãn cực dài đẩy menu khỏi màn hình — vệ sinh
 // mọi ký tự điều khiển C0/DEL + C1/bidi/BOM thành khoảng trắng,
 // cắt 44 + "…" (khớp miền vệ sinh AudioTypes/WASAPI/WinMM vòng J:
 // tên tab/nhãn combo chứa bidi override đảo thứ tự chữ trên menu,
 // BOM/C1 hiện ô vuông).
 // Dấu tổ hợp chính (tiếng Việt 0300-036F + miền phụ): đứng đầu
 // nhãn không có chữ gốc để bám, nhãn toàn dấu tổ hợp hiện như
 // rỗng/dấu chấm vòng mà chọn được. Vòng S: thêm dấu Hebrew/
 // Arabic/Indic/Tibetan/kana đồng bộ isCombiningMarkChar
 // AudioTypes S (Menu R chưa gom): dấu mồ côi đầu nhãn động/tên
 // tab/sau khoảng trắng bỏ như dấu Latin, sau chữ gốc giữ
 // nguyên; cắt nhãn không tách cụm chữ+dấu miền này.
 // Vòng T: thêm dấu accent Hebrew U+0591-U+05AF + Arabic
 // U+0610-U+061A (nợ vòng R/S, đồng bộ isCombiningMarkChar
 // AudioTypes T): mồ côi đầu nhãn/sau khoảng trắng bỏ, sau
 // chữ gốc giữ, ngoài miền U+0590/U+061B giữ nguyên.
 // Vòng U: thêm dấu Arabic Extended/Indic stress đồng bộ
 // isCombiningMarkChar AudioTypes U, cùng cách xử lý; ngoài
 // miền U+0897/U+1CE1 giữ nguyên.
 auto isCombining=[](juce::juce_wchar c){
  return (c>=0x0300&&c<=0x036F)||(c>=0x0483&&c<=0x0489)
   ||(c>=0x0591&&c<=0x05AF)||(c>=0x0610&&c<=0x061A)
   ||(c>=0x0898&&c<=0x089F)||(c>=0x08CA&&c<=0x08E1)
   ||(c>=0x08E3&&c<=0x08FF)
   ||(c>=0x0951&&c<=0x0954)||c==0x09FE||c==0x0A51||c==0x0B55
   ||(c>=0x1CD0&&c<=0x1CD2)||(c>=0x1CD4&&c<=0x1CE0)
   ||(c>=0x1CE2&&c<=0x1CE8)||c==0x1CED||c==0x1CF4
   ||(c>=0x1CF8&&c<=0x1CF9)||(c>=0xA8E0&&c<=0xA8F1)
   ||(c>=0x05B0&&c<=0x05BD)||c==0x05BF
   ||(c>=0x05C1&&c<=0x05C2)||(c>=0x05C4&&c<=0x05C7)
   ||(c>=0x064B&&c<=0x065F)||c==0x0670
   ||(c>=0x06D6&&c<=0x06DC)||(c>=0x06DF&&c<=0x06E4)
   ||(c>=0x06E7&&c<=0x06E8)||(c>=0x06EA&&c<=0x06ED)
   ||c==0x093C||c==0x09BC||c==0x0A3C||c==0x0B3C
   ||c==0x0C56||c==0x0DCA
   ||(c>=0x0F71&&c<=0x0F84)||c==0x3099||c==0x309A
   ||(c>=0x1AB0&&c<=0x1AFF)||(c>=0x1DC0&&c<=0x1DFF)
   ||(c>=0x20D0&&c<=0x20FF)||(c>=0xFE20&&c<=0xFE2F);};
 // Cắt nhãn dài không tách chữ gốc khỏi dấu tổ hợp của nó (cắt
 // đúng trước dấu thanh tiếng Việt làm đổi chữ): lùi điểm cắt qua
 // cả cụm chữ+dấu, nhãn ngắn hơn trần một chút thay vì sai chữ.
 auto cutLabel=[&](const juce::String& n,int limit){
  if(n.length()<=limit)return n;
  int cut=limit;
  while(cut>0&&cut<n.length()&&isCombining(n[cut]))--cut;
  // Cụm chữ+dấu dài hơn cả trần (chữ gốc + hàng chục dấu tổ hợp):
  // lùi hết về 0 thì nhãn chỉ còn "…" như rỗng. Giữ điểm cắt ở
  // trần trong trường hợp đó: chữ gốc và phần dấu đầu vẫn hiện,
  // chỉ mất phần dấu thừa sau trần.
  if(cut<=0)cut=limit;
  while(cut>0&&n[cut-1]==' ')--cut;
  return n.substring(0,cut)+U("…");};
 auto cleanLabel=[&](const juce::String& raw){
  // CI284: NUL trong nhan dong/ten tab ve sinh thanh khoang
  // trang ngay tu dau (cac vong quet CharPointer isEmpty dung
  // som tai NUL nen phai thay truoc moi vong quet); nhan toan
  // xau sau ve sinh thanh rong, dynItems bo muc/Window dung
  // nhan du phong nhu nhan rong.
  // Cắt 65536 ký tự đầu trước trim (vòng R, nâng từ 8192 đồng bộ
  // trần quét tên AudioEngine R): trim()/length() trên nhãn hàng
  // MB vẫn quét/sao chép toàn chuỗi lúc mở menu. Khoảng trắng/
  // format đầu trong trần quét vẫn giữ chữ thật phía sau; quá
  // trần thì nhãn coi như rỗng (tab dùng nhãn dự phòng, nhãn
  // động bị bỏ như nhãn rỗng). Không cắt trần 1024 trước vệ sinh
  // nữa (vòng P): tiền tố format vô hình dài hơn 1024 ký tự
  // trong trần quét làm chữ thật phía sau bị cắt mất, nhãn thành
  // rỗng/dự phòng oan như tiền tố dài AudioEngine P. Nhãn thường
  // ngắn nên vòng replaceCharacter chỉ quét dài khi nhãn thật sự
  // khổng lồ, vẫn kẹp trong 65536.
  juce::String scan=stripNul(raw,65536);
  // CI277 engine-card-visibility: tên tab dựng từ const char*
  // UTF-8 qua juce::String ASCII thành mojibake Latin-1 từng
  // byte ("Đo" -> U+00C4 U+0090 'o'), vệ sinh C1 thành khoảng
  // trắng nên không còn trùng tên "Đo" đúng và mất hậu tố vị
  // trí. Nhãn toàn codepoint <=0xFF, chứa C1, mà dãy byte của
  // nó là UTF-8 chặt có ký tự nhiều byte thì giải mã lại đúng
  // chữ gốc trước mọi vệ sinh; nhãn Latin-1 thật không tạo
  // thành UTF-8 chặt chứa C1 nên giữ nguyên.
  {
   std::string bytes; bool hasC1=false,latin1=true;
   // CI279: duyet CharPointer O(n); scan[i] cua JUCE quet lai tu
   // dau moi chi so -> O(n^2) tren nhan 65536 ky tu, suite
   // engine-card treo/timeout exit 4 truoc khi ghi marker.
   for(auto ptr=scan.getCharPointer();!ptr.isEmpty();++ptr){
    const unsigned int c=(unsigned int)*ptr;
    if(c>0xFF){latin1=false;break;}
    if(c>=0x80&&c<=0x9F)hasC1=true;
    bytes+=(char)c;}
   if(latin1&&hasC1
      &&bytes.find('\0')==std::string::npos){
    bool valid=true,multibyte=false;
    for(size_t i=0;i<bytes.size()&&valid;){
     const unsigned char c=(unsigned char)bytes[i];
     if(c<0x80){++i;continue;}
     size_t len=0;unsigned int cp=0,minCp=0;
     if((c&0xE0)==0xC0){len=2;cp=c&0x1F;minCp=0x80;}
     else if((c&0xF0)==0xE0){len=3;cp=c&0x0F;minCp=0x800;}
     else if((c&0xF8)==0xF0){len=4;cp=c&0x07;minCp=0x10000;}
     else{valid=false;break;}
     if(i+len>bytes.size()){valid=false;break;}
     for(size_t k=1;k<len;++k){
      const unsigned char t=(unsigned char)bytes[i+k];
      if((t&0xC0)!=0x80){valid=false;break;}
      cp=(cp<<6)|(t&0x3F);}
     if(!valid||cp<minCp||cp>0x10FFFF
        ||(cp>=0xD800&&cp<=0xDFFF))valid=false;
     multibyte=true;i+=len;}
    if(valid&&multibyte)
     scan=juce::String::fromUTF8(bytes.c_str());}}
  // Vòng S: fullwidth U+FF01-U+FF5E dán từ web/Excel chuẩn hoá
  // về ASCII đồng bộ Stage7/Main/Stage5/GraphPaint/Capture/
  // AudioEngine S trước trim/vệ sinh/cắt 44: nhãn "１／６" và
  // "1/6", tên tab "Ａ" và "A" trông gần giống nhau trên menu
  // phải hiện cùng dạng ASCII và khóa so trùng coi là trùng
  // nhận hậu tố duy nhất, không giả mạo mục khác. Ngoài miền
  // giữ nguyên codepoint. Chỉ dựng lại chuỗi khi thật có
  // fullwidth, nhãn thường không thêm lượt sao chép.
  {
   bool hasFullwidth=false;
   for(auto ptr=scan.getCharPointer();!ptr.isEmpty();++ptr){
    const juce::juce_wchar c=*ptr;
    if(c>=0xFF01&&c<=0xFF5E){hasFullwidth=true;break;}}
   if(hasFullwidth){
    juce::String norm;
    for(auto ptr=scan.getCharPointer();!ptr.isEmpty();++ptr){
     const juce::juce_wchar c=*ptr;
     norm+=juce::String::charToString(
      (c>=0xFF01&&c<=0xFF5E)
       ?(juce::juce_wchar)(c-0xFEE0):c);}
    scan=norm;}}
  juce::String n=scan.trim();
  // Kể cả NUL U+0000: vòng lặp cũ bắt đầu từ 1 nên nhãn toàn
  // NUL hiện rỗng mà chọn được, lẫn chữ thì cắt nhãn tại NUL.
  for(int c=0;c<32;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)127,' ');
  for(int c=0x80;c<=0x9F;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0x202A;c<=0x202E;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0x2066;c<=0x2069;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  // Thêm zero-width/word-joiner + tách dòng/đoạn U+2028/U+2029:
  // nhãn chứa chúng hiện ô vuông hoặc gãy dòng trong PopupMenu.
  for(int c=0x200B;c<=0x200F;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x2060,' ');
  // Toán tử vô hình U+2061-U+2064 (function application/invisible
  // times/separator/plus): lỗ còn sót giữa word joiner U+2060 và
  // U+2065 vòng O, nhãn chỉ gồm chúng hiện rỗng mà chọn được.
  // AudioTypes R/Capture R/Main Q đã gom miền này.
  for(int c=0x2061;c<=0x2064;++c)
   n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x2028,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x2029,' ');
  // Format vô hình còn sót khớp AudioTypes M/Main L: soft hyphen,
  // Arabic letter mark, Mongolian vowel separator, format cũ
  // U+206A-U+206F, interlinear annotation U+FFF9-U+FFFB — nhãn chỉ
  // gồm chúng hiện như rỗng mà vẫn chọn được, lẫn chữ thì giả mạo
  // tên khác trên menu.
  n=n.replaceCharacter((juce::juce_wchar)0x00AD,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x061C,' ');
  // Format Cf còn sót vòng Q (toàn miền Cf Unicode chưa gom ở
  // các vòng trước): Arabic prepend U+0600-U+0605, end-of-ayah
  // U+06DD, Syriac abbreviation U+070F, currency format
  // U+0890-U+0891, disputed end-of-ayah U+08E2, Brahmi number
  // sign U+110BD/U+110CD, Egyptian format controls
  // U+13430-U+1343F. Nhãn chỉ gồm chúng hiện glyph format/ô
  // vuông mà chọn được, lẫn chữ thì giả mạo nhãn khác.
  // AudioTypes R/Capture R/Main Q đã gom miền này.
  for(int c=0x0600;c<=0x0605;++c)
   n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x06DD,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x070F,' ');
  for(int c=0x0890;c<=0x0891;++c)
   n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x08E2,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x110BD,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x110CD,' ');
  for(int c=0x13430;c<=0x1343F;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x180E,' ');
  for(int c=0x206A;c<=0x206F;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0xFFF9;c<=0xFFFB;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  // U+FFFD la dau vet JUCE bien surrogate/codepoint hong thanh
  // ky tu thay the: sach nhu format vo hinh (CI277).
  n=n.replaceCharacter((juce::juce_wchar)0xFFFD,' ');
  // Format vô hình miền Main M/AudioTypes N còn sót: combining
  // grapheme joiner U+034F, Khmer inherent U+17B4/U+17B5, braille
  // blank U+2800, Hangul filler U+3164/U+FFA0, shorthand format
  // U+1BCA0-U+1BCA3, musical format U+1D173-U+1D17A, language/tag
  // U+E0001/U+E0020-U+E007F. Nhãn chỉ gồm chúng hiện như rỗng mà
  // vẫn chọn được. Miền tag 96 ký tự chỉ replace khi thật có mặt
  // (containsChar quét không cấp phát) tránh 96 lượt sao chép nhãn
  // mỗi lần mở menu.
  n=n.replaceCharacter((juce::juce_wchar)0x034F,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x17B4,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x17B5,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x2800,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x3164,' ');
  n=n.replaceCharacter((juce::juce_wchar)0xFFA0,' ');
  for(int c=0x1BCA0;c<=0x1BCA3;++c)
   n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0x1D173;c<=0x1D17A;++c)
   n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)0xE0001,' ');
  for(int c=0xE0020;c<=0xE007F;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  // Format miền vòng N/O còn sót (đồng bộ WASAPI/WinMM/AudioTypes/
  // Capture O): Hangul filler U+115F/U+1160, object replacement
  // U+FFFC, noncharacter U+FDD0-U+FDEF + xFFFE/xFFFF mọi mặt
  // phẳng, tag chưa gán U+E0080-U+E00FF; thêm Mongolian VS
  // U+180B-U+180D/U+180F, U+2065 chưa gán, specials U+FFF0-U+FFF8.
  // Nhãn chỉ gồm chúng hiện rỗng/ô vuông mà chọn được.
  n=n.replaceCharacter((juce::juce_wchar)0x115F,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x1160,' ');
  n=n.replaceCharacter((juce::juce_wchar)0xFFFC,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x180F,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x2065,' ');
  for(int c=0x180B;c<=0x180D;++c)
   n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0xFDD0;c<=0xFDEF;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0xFFF0;c<=0xFFF8;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int plane=0;plane<=16;++plane)
   for(int tail=0xFFFE;tail<=0xFFFF;++tail){
    const juce::juce_wchar c=(juce::juce_wchar)(plane*0x10000+tail);
    if(n.containsChar(c))n=n.replaceCharacter(c,' ');}
  for(int c=0xE0080;c<=0xE00FF;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  // Variation selector U+FE00-U+FE0F/U+E0100-U+E01EF: đứng một mình
  // không hiện glyph, nhãn toàn VS hiện rỗng mà chọn được, lẫn chữ
  // thì hai nhãn trông giống hệt nhau mà là hai mục khác nhau.
  // AudioTypes R/Capture R/Main Q đã gom miền này.
  for(int c=0xFE00;c<=0xFE0F;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0xE0100;c<=0xE01EF;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  // Khoảng trắng Unicode (NBSP/ogham/en-em/thin/narrow/medium/
  // ideographic): nhãn toàn khoảng trắng này trim ASCII không bỏ,
  // hiện rỗng mà chọn được; chuẩn hoá về khoảng trắng thường.
  n=n.replaceCharacter((juce::juce_wchar)0x00A0,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x1680,' ');
  for(int c=0x2000;c<=0x200A;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x202F,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x205F,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x3000,' ');
  n=n.replaceCharacter((juce::juce_wchar)0xFEFF,' ').trim();
  // Gộp khoảng trắng trong nhãn (kể cả khoảng trắng sinh từ vệ
  // sinh format/khoảng trắng Unicode) thành một dấu cách: hai
  // nhãn chỉ khác số khoảng trắng trông giống hệt nhau trên menu
  // mà là hai mục khác nhau, hậu tố duy nhất không bắt được.
  while(n.contains("  "))n=n.replace("  "," ");
  // Bỏ dấu tổ hợp mồ côi đứng đầu hoặc sau khoảng trắng (không chữ
  // gốc để bám, hiện dấu chấm vòng; khoảng trắng ở đây gồm cả
  // khoảng trắng sinh từ vệ sinh format/khoảng trắng Unicode ở
  // trên). Tiếng Việt phân rã sau chữ gốc giữ nguyên. Nhãn toàn
  // dấu tổ hợp thành rỗng, bỏ/dùng nhãn dự phòng như nhãn rỗng.
  {
   juce::String cleaned; bool atStartOrSpace=true;
   for(auto ptr=n.getCharPointer();!ptr.isEmpty();++ptr){
    const juce::juce_wchar c=*ptr;
    // Surrogate lẻ/quá U+10FFFF không phải ký tự Unicode hợp lệ:
    // bỏ như format vô hình, dấu tổ hợp ngay sau coi như mồ côi.
    if((c>=0xD800&&c<=0xDFFF)||c>0x10FFFF){
     atStartOrSpace=true;continue;}
    if(isCombining(c)&&atStartOrSpace)continue;
    cleaned+=juce::String::charToString(c);
    atStartOrSpace=(c==' ');}
   n=cleaned.trim();}
  return cutLabel(n,44);};
 // Khóa so trùng nhãn vòng Q/R: phân rã chuẩn Latin/tiếng Việt/
 // Greek/Cyrillic/Greek Extended (đệ quy) + âm tiết Hangul, sắp
 // xếp dấu tổ hợp theo lớp kết hợp chuẩn (horn 216,
 // cedilla/ogonek 202, dấu dưới 220, dấu trên 230, enclosing
 // Cyrillic U+0488/U+0489 lớp 0, dấu Hebrew/Arabic/Indic/
 // Tibetan/kana vòng S như ConfigSnapshot vòng R) nên
 // "Dàn"/"Ά"/"Ё" precomposed trùng bản decomposed kể cả đảo dấu
 // chấm dưới/dấu thanh. Chỉ khóa so trùng đổi, nhãn hiện và hậu
 // tố giữ dạng gốc.
 auto combiningClass=[&](unsigned int cp){
  if(!isCombining((juce::juce_wchar)cp))return 0;
  if(cp==0x0488||cp==0x0489)return 0; // enclosing Cyrillic, lớp 0
  // Vòng S: lớp kết hợp chuẩn dấu Hebrew/Arabic/Indic/Tibetan/
  // kana đồng bộ ConfigSnapshot R (mặc định 230 ở cuối cho dấu
  // còn lại): khóa so trùng sắp xếp dấu miền S đúng thứ tự
  // chuẩn thay vì coi tất cả là 230.
  if(cp==0x093C||cp==0x09BC||cp==0x0A3C||cp==0x0B3C)return 7;
  if(cp==0x3099||cp==0x309A)return 8;
  if(cp==0x0DCA||cp==0x0F84)return 9;
  if(cp==0x05B0)return 10;
  if(cp==0x05B1)return 11;
  if(cp==0x05B2)return 12;
  if(cp==0x05B3)return 13;
  if(cp==0x05B4)return 14;
  if(cp==0x05B5)return 15;
  if(cp==0x05B6)return 16;
  if(cp==0x05B7)return 17;
  if(cp==0x05B8||cp==0x05C7)return 18;
  if(cp==0x05B9||cp==0x05BA)return 19;
  if(cp==0x05BB)return 20;
  if(cp==0x05BC)return 21;
  if(cp==0x05BD)return 22;
  if(cp==0x05BF)return 23;
  if(cp==0x05C1)return 24;
  if(cp==0x05C2)return 25;
  if(cp==0x064B)return 27;
  if(cp==0x064C)return 28;
  if(cp==0x064D)return 29;
  if(cp==0x064E)return 30;
  if(cp==0x064F)return 31;
  if(cp==0x0650)return 32;
  if(cp==0x0651)return 33;
  if(cp==0x0652)return 34;
  if(cp==0x0670)return 35;
  if(cp==0x0C56)return 91;
  if(cp==0x0F71)return 129;
  if(cp==0x0F72||cp==0x0F7A||cp==0x0F7B||cp==0x0F7C
     ||cp==0x0F7D||cp==0x0F80)return 130;
  if(cp==0x0F74)return 132;
  if(cp==0x05C5||cp==0x0655||cp==0x0656||cp==0x065C
     ||cp==0x065F||cp==0x06E3||cp==0x06EA||cp==0x06ED)
   return 220;
  // Vòng T: lớp kết hợp chuẩn dấu accent Hebrew/Arabic
  // (đối chiếu unicodedata.combining toàn miền): accent dưới
  // 220, yetiv/dehi 222, zinor 228, Arabic small fatha/damma/
  // kasra 30/31/32; còn lại mặc định 230 ở cuối.
  if(cp==0x0591||cp==0x0596||cp==0x059B
     ||(cp>=0x05A2&&cp<=0x05A7)||cp==0x05AA)return 220;
  if(cp==0x059A||cp==0x05AD)return 222;
  if(cp==0x05AE)return 228;
  if(cp==0x0618)return 30;
  if(cp==0x0619)return 31;
  if(cp==0x061A)return 32;
  // Vòng U: lớp kết hợp chuẩn dấu Arabic Extended/Indic
  // stress (đối chiếu unicodedata.combining toàn miền):
  // U+0A51/U+0B55 lớp 0, Vedic overlay 1, Arabic open
  // fatha/damma/kasra 27/28/29, dấu dưới 220; còn lại 230.
  if(cp==0x0A51||cp==0x0B55)return 0;
  if(cp==0x1CD4||(cp>=0x1CE2&&cp<=0x1CE8))return 1;
  if(cp==0x08F0)return 27;
  if(cp==0x08F1)return 28;
  if(cp==0x08F2)return 29;
  if((cp>=0x0899&&cp<=0x089B)||(cp>=0x08CF&&cp<=0x08D3)
     ||cp==0x08E3||cp==0x08E6||cp==0x08E9
     ||(cp>=0x08ED&&cp<=0x08EF)||cp==0x08F6
     ||cp==0x08F9||cp==0x08FA||cp==0x0952
     ||(cp>=0x1CD5&&cp<=0x1CD9)
     ||(cp>=0x1CDC&&cp<=0x1CDF)||cp==0x1CED)
   return 220;
  if(cp>=0x0334&&cp<=0x0338)return 1;
  if(cp==0x0321||cp==0x0322||cp==0x0327||cp==0x0328
     ||cp==0x1DD0)return 202;
  if(cp==0x031B)return 216;
  if((cp>=0x0316&&cp<=0x0319)||(cp>=0x031C&&cp<=0x0320)
     ||(cp>=0x0323&&cp<=0x0326)||(cp>=0x0329&&cp<=0x0333)
     ||cp==0x0339||cp==0x033A||cp==0x033C||cp==0x0347
     ||cp==0x0348||cp==0x034D||cp==0x034E||cp==0x0353
     ||cp==0x0354||cp==0x0356
     ||(cp>=0x1AB5&&cp<=0x1ABA)||cp==0x1ABD||cp==0x1ABE
     ||(cp>=0x1ABF&&cp<=0x1AC0)||cp==0x1AC3||cp==0x1AC4
     ||cp==0x1ACA||cp==0x1DC2||cp==0x1DCA||cp==0x1DCF
     ||cp==0x1DF9||cp==0x1DFD||cp==0x1DFF||cp==0x20E8
     ||(cp>=0x20EC&&cp<=0x20EF)||(cp>=0xFE27&&cp<=0xFE2D))
   return 220;
  if(cp==0x0315||cp==0x031A||cp==0x0358)return 232;
  if(cp==0x0345)return 240;
  return 230;};
 auto labelKey=[&](const juce::String& text){
  std::vector<unsigned int> cps;
  std::function<void(unsigned int,int)> appendDecomposed=
   [&](unsigned int cp,int depth){
   // Âm tiết Hangul U+AC00-U+D7A3 phân rã thuật toán thành jamo
   // đầu/giữa/cuối (NFD chuẩn): nhãn âm tiết dựng sẵn và chuỗi
   // jamo trông giống hệt nhau phải coi trùng.
   if(cp>=0xAC00&&cp<=0xD7A3){
    const unsigned int s=cp-0xAC00;
    cps.push_back(0x1100+s/588);
    cps.push_back(0x1161+(s%588)/28);
    if(s%28!=0)cps.push_back(0x11A7+s%28);
    return;}
   const CanonicalDecomp* found=nullptr;
   if(depth<8&&((cp>=0x00C0&&cp<=0x024F)
       ||(cp>=0x0370&&cp<=0x04FF)
       ||(cp>=0x1E00&&cp<=0x1FFF))){
    size_t lo=0;
    size_t hi=sizeof(kCanonicalDecomp)/sizeof(kCanonicalDecomp[0]);
    while(lo<hi){
     const size_t mid=(lo+hi)/2;
     if(kCanonicalDecomp[mid].cp<cp)lo=mid+1;else hi=mid;}
    if(lo<sizeof(kCanonicalDecomp)/sizeof(kCanonicalDecomp[0])
       &&kCanonicalDecomp[lo].cp==cp)
     found=&kCanonicalDecomp[lo];}
   if(found==nullptr){cps.push_back(cp);return;}
   for(auto part:found->part)
    if(part!=0)appendDecomposed(part,depth+1);};
  for(int i=0;i<text.length();++i)
   appendDecomposed((unsigned int)text[i],0);
  for(size_t i=1;i<cps.size();++i){
   if(!isCombining((juce::juce_wchar)cps[i]))continue;
   size_t j=i;
   while(j>0&&isCombining((juce::juce_wchar)cps[j-1])
         &&combiningClass(cps[j-1])>combiningClass(cps[j])){
    std::swap(cps[j-1],cps[j]);--j;}}
  return cps;};
 auto dynItems=[&](juce::PopupMenu& sub,const std::vector<juce::String>& src,
                   int baseId,int maxN,int selId){
  // Vệ sinh một lần, giữ tập nhãn gốc: hậu tố duy nhất sinh ra không
  // được đụng nhãn gốc của mục khác (vd ["A","A","A (2)"] mục hai
  // thành "A (2)" giả mạo mục ba), cùng chuẩn nhãn tab Window.
  juce::String cleaned[5]; bool fallback[5]{};
  std::set<std::vector<unsigned int>> originals, emitted;
  for(int i=0;i<maxN&&i<5&&i<(int)src.size();++i){
   // CI284: nhan NUL lan chu qua cleanLabel ve sinh giu chu,
   // toan xau thanh rong roi bo (dang chon dung du phong Muc N
   // nhu nhan rong).
   // Nhãn chỉ có phím tắt ("\tCtrl+O") bỏ như add(), không vệ sinh
   // thành nhãn "Ctrl+O" giả.
   if(stripNul(src[(size_t)i],65536)
        .upToFirstOccurrenceOf("\t",false,false)
        .trim().isEmpty()){
    // Mục đang chọn mất nhãn: hiện nhãn dự phòng theo vị trí có
    // tick thay vì mất dấu đang chọn (như tab thiếu tên Window).
    // Nhãn dự phòng là nhãn sinh ra, không vào tập nhãn gốc: mục
    // thật tên đúng "Mục N" giữ nguyên nhãn, dự phòng nhận hậu tố
    // duy nhất thay vì giả mạo mục thật rồi đẩy mục thật sang hậu
    // tố (cùng chuẩn nhãn dự phòng tab Window).
    if(selId==i+1){cleaned[i]=U("Mục ")+juce::String(i+1);
     fallback[i]=true;}
    continue;}
   cleaned[i]=cleanLabel(src[(size_t)i]);
   if(cleaned[i].isEmpty()&&selId==i+1){
    cleaned[i]=U("Mục ")+juce::String(i+1);fallback[i]=true;}
   else if(!cleaned[i].isEmpty())originals.insert(labelKey(cleaned[i]));}
  for(int i=0;i<maxN&&i<5&&i<(int)src.size();++i){
   juce::String n=cleaned[i];
   if(n.isEmpty())continue; // nhãn rỗng/toàn điều khiển: bỏ, id giữ nguyên
   const bool derived=fallback[i]||emitted.count(labelKey(n))!=0;
   int attempt=0;
   while(emitted.count(labelKey(n))!=0
         ||(derived&&originals.count(labelKey(n))!=0
            &&(fallback[i]||cleaned[i]!=n))){
    // Hậu tố duy nhất không đẩy nhãn đã cắt 44 dài thêm vô hạn:
    // rút gốc về 40 + "…" trước khi gắn hậu tố vị trí. Lượt sau
    // đổi hậu tố (2.2, 2.3...): nhãn dài bị rút gốc mà hậu tố
    // đầu đụng nhãn gốc có sẵn thì gắn lại cùng hậu tố sẽ lặp
    // vô hạn treo mở menu.
    ++attempt;
    juce::String base=cutLabel(cleaned[i],40);
    n=base+U(" (")+juce::String(i+1)
      +(attempt>1?U(".")+juce::String(attempt):juce::String())
      +U(")");}
   emitted.insert(labelKey(n));
   add(sub,baseId+i,n,true,selId==i+1);}};
 if(which==kMenuFile){ // File
  add(m,320,U("Nhập trace (.trf/.srf/CSV/.txt)...\tCtrl+O")); // handler nhận đủ 4 đuôi
  add(m,321,U("Xuất trace CSV...\tCtrl+E"),selTrace);
  // Handler exportTraces(true) chỉ cần history không rỗng: gate theo
  // hasTrace, không theo TF (TF khai chưa capture là nút giả; trace
  // Spectrum còn đó mà TF đã xóa thì khóa oan).
  add(m,322,U("Xuất mọi trace CSV..."),st.hasTrace);sep();
  add(m,1,U("Lưu cài đặt"));add(m,2,U("Nạp lại cài đặt"));sep();
  add(m,20,U("Sao chép trace chọn (ASCII)\tCtrl+D"),selTrace);
  add(m,323,U("Đổi tên trace...\tF2"),selTrace);
  add(m,21,U("Xóa trace chọn...\tDelete"),selTrace);sep();
  add(m,22,U("Thoát\tAlt+F4"));}
 else if(which==kMenuConfig){ // Config dung anh Suite 2026-12-27, thu tu/phim tat co dinh
  add(m,300,U("Quản lý cấu hình..."));
  add(m,17,U("Cấu hình I-O...\tAlt+A"));
  add(m,301,U("Cấu hình đo...\tAlt+G"));
  add(m,302,U("Cấu hình SPL...\tCtrl+Shift+E"));
  add(m,303,U("Cấu hình thanh lệnh..."));
  sep();
  add(m,304,U("Spectrum mới...\tCtrl+S"),specN<4);
  add(m,305,U("Spectrum Avg mới..."),specN<4); // không ghi Ctrl+Shift+S: phím đó lưu phiên .szs ở Main
  add(m,306,U("TF mới...\tCtrl+T"),tfN<4);
  add(m,307,U("TF Avg mới...\tCtrl+Shift+T"),tfN<4);
  sep();
  add(m,308,U("Tab mới"),tabValid&&tabN<9); // handler Tab mới cũng truy cập tabs[activeTab] không kiểm
  add(m,309,U("Nhân bản tab"),tabValid&&tabN<9);
  add(m,310,U("Xóa tab"),tabValid&&tabN>1);
  add(m,311,U("Di chuyển tab"),tabValid&&tabN>1);
  sep();
  add(m,312,U("Hiệu chuẩn biên độ..."));}
 else if(which==kMenuOptions){ // Options
  juce::PopupMenu oct,w,fft;
  dynItems(oct,st.octItems,130,5,st.octId); // handler 130-134
  addSub(m,U("Octave phổ"),oct,oct.getNumItems()>0);
  dynItems(w,st.weightItems,140,5,st.weightId); // handler 140-144 None/A/C/InvA/InvC
  addSub(m,U("Weighting phổ"),w,w.getNumItems()>0);
  dynItems(fft,st.fftItems,150,4,st.fftId); // handler 150-153 FFT4096/8192/16384/32768
  addSub(m,"FFT",fft,fft.getNumItems()>0);sep();
  // Xóa Peak handler reset peak của engine ĐANG CHỌN: chọn ngoài số
  // Spectrum đã khai thì reset ô chưa khai, không thấy thay đổi.
  // Đặt lại trung bình phổ xóa mọi specSmooth nên giữ gate specN>0.
  add(m,5,U("Đặt lại trung bình phổ\tV"),specN>0);
  add(m,6,U("Xóa Peak"),specN>0&&selInSpec);
  add(m,66,U("Peak Hold\tP"),specN>0,st.peakHoldOn);sep();
  add(m,324,U("Hiện Spectrograph"),true,st.showSpectro);
  add(m,325,U("Hiện trace đã lưu trữ"),true,st.showArchived);
  add(m,326,U("Cài đặt đồ thị...\tAlt+S"));}
 else if(which==kMenuView){ // View
  add(m,7,U("Thanh dữ liệu\tB"),true,st.showData);add(m,8,U("Thanh điều khiển\tO"),true,st.showCtrl);
  add(m,30,U("Thanh tab\tA"),true,st.showTab);add(m,31,U("Thanh lệnh\tU"),true,st.showCommand);sep();
  add(m,9,U("Xem Spectrum\tS"),true,!st.tfView);add(m,10,U("Xem TF\tT"),true,st.tfView);sep();
  add(m,32,U("Đồng hồ mức vào\tShift+E"),true,st.showMeters);
  {juce::PopupMenu pr,ps;for(int i=0;i<9;++i){
    const bool pv=st.presetValid[(size_t)i];
    add(pr,200+i,U("Preset ")+juce::String(i+1)+(pv?U(""):U(" (chưa lưu)")),pv);
    add(ps,220+i,U(pv?"Lưu đè Preset ":"Lưu Preset ")+juce::String(i+1));}
   bool anyPreset=false;for(int i=0;i<9;++i)anyPreset=anyPreset||st.presetValid[(size_t)i];
   // Chưa lưu Preset nào: mục Gọi disabled rõ, không mở submenu
   // toàn mục xám bấm không ăn; Lưu Preset luôn mở.
   addSub(m,U("Gọi Preset xem 1-9\t1-9"),pr,anyPreset);
   addSub(m,U("Lưu Preset xem\tShift+1-9"),ps);}
  add(m,60,U("Skin Sáng"),true,st.lightSkin);add(m,61,U("Skin Tối"),true,!st.lightSkin);
  add(m,62,U("Cài đặt đồ thị...\tAlt+S"));sep();
  add(m,63,U("Thời gian thực\tR"),true,st.mode==0);add(m,64,U("Xung (Impulse)\tI"),true,st.mode==1);add(m,65,"SPL\tAlt+H",true,st.mode==2);
  add(m,33,U("SPL trên readout\tK"),true,st.readoutSpl);sep();
  add(m,324,U("Hiện Spectrograph"),true,st.showSpectro);
  {juce::PopupMenu tf;const char* n[3]={"Lin/Log/ETC","Phase","Magnitude"};
   for(int i=0;i<3;++i)add(tf,330+i,n[i],!(st.tfSlot[i]&&tfSlotsOn<=1),st.tfSlot[i]);
   addSub(m,U("Khung TF"),tf);}}
 else if(which==kMenuCommand){ // Command: disabled theo engine/trace thật
  // CI283: Start/Stop tren menu, handler 350/351 dung chung nut Ctrl
  // va thanh tab. Gate theo engine dang chay (spec/tf), handler tu
  // dong bo lai trang thai that khi bam.
  add(m,350,U("Chạy engine (Start)"),!(specRun||tfRun));
  add(m,351,U("Dừng engine (Stop)"),specRun||tfRun);sep();
  // Handler captureCurrentView chụp theo view đang xem: Capture đơn
  // chụp engine chọn của view đó, Capture All chụp mọi engine của
  // view đó — gate theo engine đang chạy CỦA VIEW, không phải view kia
  // (trước xem Spectrum mà chỉ TF chạy vẫn mở Capture bấm không ăn,
  // xem Spectrum chạy thật mà TF chưa chạy thì khóa oan).
  add(m,11,U("Chụp trace (Capture)\tSpace"),
      (st.tfView?tfRun:specRun)&&selInView
      &&(st.tfView?selRunning:selSpecRunning));
  add(m,12,U("Chụp mọi trace\tShift+Space"),st.tfView?tfRun:specRun);
  add(m,5,U("Đặt lại trung bình phổ\tV"),specN>0);
  add(m,13,U("Tìm độ trễ (Delay Finder)\tL"),
      tfRun&&selInTf&&selRunning);sep();
  // Handler offsetStep: trace chọn khớp view thì lệch capture đó, còn
  // lại lệch TF sống đang chọn — cần một trong hai đường thật: trace
  // chọn khớp loại view, hoặc TF đang chọn đã khai. Riêng 42 chỉ xóa
  // lệch TF đang chọn nên cần chọn trong TF đã khai; 43 xóa mọi
  // offset + capture chọn nên giữ gate TF bất kỳ/trace chọn.
  add(m,40,U("dB + trace/TF đang chọn\tCtrl+↑"),
      selTraceView||(tfN>0&&selInTf));
  add(m,41,U("dB - trace/TF đang chọn\tCtrl+↓"),
      selTraceView||(tfN>0&&selInTf));
  add(m,42,U("Xóa lệch dB TF đang chọn\tY"),tfN>0&&selInTf);
  add(m,43,U("Xóa mọi lệch dB\tCtrl+Y"),tfN>0||selTrace);sep();
  add(m,66,U("Peak Hold\tP"),specN>0,st.peakHoldOn);
  add(m,44,U("Auto PEQ\tAlt+P"),tfTrace);
  // Giao Thoa handler mở hộp kể cả chưa có Capture TF (chống hú live
  // theo marks + TF sống), SubMap là mô hình nhập tay không cần trace:
  // gate tfTrace khóa oan cả hai. Riêng Auto PEQ handler từ chối khi
  // chưa có Capture TF nên giữ gate.
  add(m,45,U("Giao Thoa / Chống hú\tAlt+X"));
  add(m,46,U("SubMap\tAlt+M"));
  add(m,47,U("Kiểm tra cực tính"),tfRun&&selInTf);
  add(m,48,U("Tự kiểm tra đo"));}
 else if(which==kMenuWindow){ // Window
  int shownTabs=0;
  // Tên tab vệ sinh bằng cleanLabel chung (phím tắt giả/điều khiển/dài).
  // Số tab theo tabN (tabCount thật), không chỉ số tên đã nạp: thiếu
  // tên vẫn hiện nhãn dự phòng để tới được tab, không mất mục.
  std::set<std::vector<unsigned int>> originals, emitted;
  // Vệ sinh mỗi tên tab đúng một lần rồi dùng lại cho cả tập tên thật
  // lẫn vòng hiện mục (trước đây tên khổng lồ bị vệ sinh hai lần).
  juce::String cleaned[9];
  for(int i=0;i<9&&i<tabN&&i<st.tabNames.size();++i){
   cleaned[i]=cleanLabel(st.tabNames[i]);
   if(!cleaned[i].isEmpty())originals.insert(labelKey(cleaned[i]));}
  for(int i=0;i<9&&i<tabN;++i){ // handler 340-348, id theo vị trí
   // CI284: ten tab NUL lan chu ve sinh giu chu qua cleanLabel,
   // toan xau thanh rong dung nhan du phong nhu ten rong.
   // Tên rỗng vẫn phải chọn được tab: nhãn dự phòng "Tab N" thay vì bỏ
   // mục (bỏ là mất đường tới tab đó); tên trùng thêm hậu tố vị trí.
   // Nhãn sinh ra (dự phòng/hậu tố) không được đụng tên thật của tab
   // khác hay nhãn đã hiện — đụng thì thêm hậu tố nữa tới khi duy nhất.
   juce::String name=cleaned[i];
   bool derived=name.isEmpty();
   if(derived)name=U("Tab ")+juce::String(i+1);
   else if(emitted.count(labelKey(name))!=0)derived=true;
   const juce::String baseName=name; int attempt=0;
   while(emitted.count(labelKey(name))!=0
         ||(derived&&originals.count(labelKey(name))!=0
            &&cleaned[i]!=name)){
    // Đổi hậu tố theo lượt như nhãn động: tên dài rút gốc 40 mà
    // hậu tố đầu đụng tên gốc có sẵn thì lặp cùng hậu tố vô hạn.
    ++attempt;
    juce::String base=baseName;
    base=cutLabel(base,40);
    name=base+U(" (")+juce::String(i+1)
      +(attempt>1?U(".")+juce::String(attempt):juce::String())
      +U(")");}
   emitted.insert(labelKey(name));
   if(add(m,340+i,name,true,i==st.activeTab))++shownTabs;}
  // Tab thứ 10+ không có id handler (340-348): hiện dòng disabled báo
  // rõ còn tab ngoài menu thay vì giấu im lặng; chọn ở thanh tab.
  if(tabN>9)add(m,349,U("… còn ")+juce::String(tabN-9)
                     +U(" tab nữa")
                     +(!tabValid
                        ?U(" (tab đang chọn không hợp lệ, chọn ở thanh tab)")
                        :st.activeTab>=9
                          ?U(" (đang ở tab ")+juce::String(st.activeTab+1)
                            +U(", chọn ở thanh tab)")
                          :U(" (chọn ở thanh tab)")),false);
  else if(tabN==0)
   add(m,349,U("Chưa có tab"),false);
  else if(!tabValid)
   // activeTab ngoài miền mà tab <=9: trước đây không mục nào tick,
   // thao tác tab khóa im lặng không rõ lý do.
   add(m,349,U("Tab đang chọn không hợp lệ (chọn tab ở trên)"),false);
  // Dòng 349 chưa có tab cũng là dòng tab: separator ngăn với nhóm
  // thao tác tab phía dưới như khi có tab thật.
  if(shownTabs>0||tabN==0)sep();
  add(m,308,U("Tab mới"),tabValid&&tabN<9); // handler Tab mới cũng truy cập tabs[activeTab] không kiểm
  add(m,309,U("Nhân bản tab"),tabValid&&tabN<9);
  add(m,310,U("Xóa tab"),tabValid&&tabN>1);
  add(m,311,U("Di chuyển tab"),tabValid&&tabN>1);sep();
  add(m,9,U("Xem Spectrum\tS"),true,!st.tfView);add(m,10,U("Xem TF\tT"),true,st.tfView);}
 else if(which==kMenuHelp){ // Help
  // F1 mở menu Help này, không mở thẳng danh sách phím tắt: không
  // ghi phím tắt giả ở cột phải của mục Phím tắt.
  add(m,50,U("Phím tắt"));add(m,327,U("Hướng dẫn nhanh"));
  add(m,15,U("Giới thiệu Make Noise"));}
 return m;
}
void showMenu(int which, juce::Component* target, const MenuState& st,
              std::function<void(int)> onId) {
    // Callback rỗng/nút đích tắt thì không mở menu chết bấm không ăn.
    if (which < 0 || which >= kMenuCount || target == nullptr || !onId
        || !target->isEnabled() || !target->isShowing()) return;
    auto m = buildMenu(which, st);
    if (m.getNumItems() <= 0) return;
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target),
                    [onId](int id) { if (id > 0) onId(id); });
}
bool menuBuilderSelfTest(juce::String& log) {
    bool ok = true;
    auto check = [&](const char* name, bool cond) {
        log += juce::String(cond ? "PASS " : "FAIL ")
             + juce::String::fromUTF8(name) + "\n";
        ok = ok && cond; };
    MenuState st;
    st.octItems = {"1/1","1/3","1/6","1/12","1/24"};
    st.weightItems = {"None","A","C","InvA","InvC","EXTRA"};
    st.fftItems = {"4096","8192","16384","32768","EXTRA"};
    st.octId = 3; st.weightId = 5; st.fftId = 4;
    st.tabNames.add("Tab 1"); st.tabNames.add("Tab 2");
    st.tabCount = 2; st.activeTab = 1;
    struct Row { int id; bool enabled; bool ticked; juce::String text;
                 const juce::PopupMenu* sub; };
    auto items = [](const juce::PopupMenu& menu) {
        std::vector<Row> rows;
        juce::PopupMenu::MenuItemIterator it(menu);
        while (it.next()) {
            const auto& item = it.getItem();
            rows.push_back({item.itemID, item.isEnabled, item.isTicked,
                            item.text, item.subMenu.get()});
        }
        return rows; };
    check("menu which -1/7 rỗng",
          buildMenu(-1, st).getNumItems() == 0
          && buildMenu(kMenuCount, st).getNumItems() == 0);
    bool dup = false, blank = false;
    for (int w = 0; w < kMenuCount; ++w) {
        std::set<int> seen;
        auto menuW = buildMenu(w, st);
        for (auto& r : items(menuW)) {
            if (r.id > 0 && !seen.insert(r.id).second) dup = true;
            if (r.id > 0 && r.text.trim().isEmpty()) blank = true;
            if (r.sub != nullptr)
                for (auto& s : items(*r.sub))
                    if (s.id > 0 && !seen.insert(s.id).second) dup = true;
        }
    }
    check("menu id không trùng 7 menu", !dup);
    check("menu nhãn không rỗng", !blank);
    int tickOct = 0, tickW = 0, tickF = 0, maxId = 0;
    auto menuOpt = buildMenu(kMenuOptions, st);
    for (auto& r : items(menuOpt)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            maxId = std::max(maxId, s.id);
            if (!s.ticked) continue;
            if (s.id >= 130 && s.id <= 134) ++tickOct;
            if (s.id >= 140 && s.id <= 144) ++tickW;
            if (s.id >= 150 && s.id <= 153) ++tickF;
        }
    check("menu tick Oct/Weighting/FFT đúng một",
          tickOct == 1 && tickW == 1 && tickF == 1);
    check("menu EXTRA chặn miền id<=153", maxId <= 153);
    MenuState bad = st; bad.octId = 9; bad.weightId = 0; bad.fftId = -1;
    int badTicks = 0;
    auto menuBad = buildMenu(kMenuOptions, bad);
    for (auto& r : items(menuBad)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) if (s.ticked) ++badTicks;
    check("menu tick id ngoài miền không tick", badTicks == 0);
    // Tri-state: 1 enabled, 0 disabled, -1 không có mục — mục bị bỏ
    // mất không được tính là enabled hay disabled cho qua check.
    auto enabledOf = [](const std::vector<Row>& rows, int id) {
        for (auto& r : rows) if (r.id == id) return r.enabled ? 1 : 0;
        return -1; };
    MenuState none = st;
    none.specEngineCount = 0; none.tfEngineCount = 0; none.hasTrace = false;
    auto cmd = items(buildMenu(kMenuCommand, none));
    check("menu Command chưa engine/trace disabled",
          enabledOf(cmd, 11) == 0 && enabledOf(cmd, 12) == 0 && enabledOf(cmd, 13) == 0
          && enabledOf(cmd, 40) == 0 && enabledOf(cmd, 44) == 0 && enabledOf(cmd, 47) == 0
          && enabledOf(cmd, 45) == 1 && enabledOf(cmd, 46) == 1
          && enabledOf(cmd, 48) == 1);
    MenuState full = st; full.hasTrace = true;
    auto cmdFull = items(buildMenu(kMenuCommand, full));
    check("menu Command đủ engine/trace enabled",
          enabledOf(cmdFull, 11) == 1 && enabledOf(cmdFull, 40) == 1
          && enabledOf(cmdFull, 44) == 1);
    MenuState badTab = st; badTab.activeTab = 7;
    auto cfg = items(buildMenu(kMenuConfig, badTab));
    check("menu activeTab sai khóa tab mới/nhân bản/xóa/di chuyển",
          enabledOf(cfg, 308) == 0 && enabledOf(cfg, 309) == 0
          && enabledOf(cfg, 310) == 0 && enabledOf(cfg, 311) == 0);
    bool vn = false;
    auto menuCfg = buildMenu(kMenuConfig, st);
    for (auto& r : items(menuCfg))
        if (r.text.contains(juce::String::fromUTF8("Quản lý cấu hình"))) vn = true;
    check("menu nhãn tiếng Việt", vn);
    MenuState stopped = full; stopped.tfRunning = false;
    stopped.specRunning = false;
    auto cmdStop = items(buildMenu(kMenuCommand, stopped));
    check("menu engine khai chưa chạy khóa Capture/Delay/Polarity",
          enabledOf(cmdStop, 11) == 0 && enabledOf(cmdStop, 12) == 0
          && enabledOf(cmdStop, 13) == 0 && enabledOf(cmdStop, 47) == 0
          && enabledOf(cmdStop, 5) == 1 && enabledOf(cmdStop, 66) == 1);
    MenuState specOnly = full; specOnly.hasTfTrace = false;
    specOnly.hasSelectedTrace = false;
    auto cmdSpec = items(buildMenu(kMenuCommand, specOnly));
    auto fileSpec = items(buildMenu(kMenuFile, specOnly));
    check("menu trace Spectrum khóa Auto PEQ, Giao Thoa/SubMap vẫn mở",
          enabledOf(cmdSpec, 44) == 0 && enabledOf(cmdSpec, 45) == 1
          && enabledOf(cmdSpec, 46) == 1 && enabledOf(cmdSpec, 40) == 1);
    check("menu chưa chọn trace khóa File trace chọn, giữ Xuất mọi",
          enabledOf(fileSpec, 321) == 0 && enabledOf(fileSpec, 20) == 0
          && enabledOf(fileSpec, 323) == 0 && enabledOf(fileSpec, 21) == 0
          && enabledOf(fileSpec, 322) == 1);
    MenuState oneSlot = st;
    oneSlot.tfSlot[0] = true; oneSlot.tfSlot[1] = false;
    oneSlot.tfSlot[2] = false;
    bool slotLocked = false, slotFree = false;
    auto menuView = buildMenu(kMenuView, oneSlot);
    for (auto& r : items(menuView)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 330) slotLocked = !s.enabled && s.ticked;
            if (s.id == 331) slotFree = s.enabled && !s.ticked;
        }
    check("menu khung TF cuối khóa tắt, khung tắt mở được",
          slotLocked && slotFree);
    MenuState tabs = st; tabs.tabNames = juce::StringArray();
    tabs.tabNames.add(""); tabs.tabNames.add("Đo");
    tabs.tabNames.add(juce::String::fromUTF8("Đo"));
    tabs.tabCount = 3; tabs.activeTab = 2;
    auto win = items(buildMenu(kMenuWindow, tabs));
    bool tabBlank = false, tabDup = false;
    for (auto& r : win) {
        if (r.id == 340) tabBlank = r.enabled
            && r.text.contains("Tab 1");
        if (r.id == 342) tabDup = r.ticked
            && r.text.contains("(3)");
    }
    check("menu tab tên rỗng/trùng vẫn chọn được, tick đúng",
          tabBlank && tabDup);
    bool shortcut = true;
    for (int w = 0; w < kMenuCount; ++w) {
        auto menuW = buildMenu(w, full);
        for (auto& r : items(menuW))
            if (r.text.contains("alt +") || r.text.contains("ctrl +"))
                shortcut = false;
    }
    check("menu phím tắt chuẩn Alt/Ctrl+Shift", shortcut);
    MenuState capped = st; capped.specEngineCount = 4;
    capped.tfEngineCount = 4; capped.tabCount = 9;
    auto cfgCap = items(buildMenu(kMenuConfig, capped));
    check("menu đủ 4 engine/9 tab khóa thêm mới",
          enabledOf(cfgCap, 304) == 0 && enabledOf(cfgCap, 306) == 0
          && enabledOf(cfgCap, 308) == 0);
    MenuState traceOnly = full; traceOnly.tfEngineCount = 0;
    traceOnly.hasTfTrace = false; // chỉ trace Spectrum đang chọn, không TF
    auto cmdTrace = items(buildMenu(kMenuCommand, traceOnly));
    auto fileTrace = items(buildMenu(kMenuFile, traceOnly));
    check("menu trace chọn không TF: dB/Xuất mọi ăn, xóa lệch TF khóa",
          enabledOf(cmdTrace, 40) == 1 && enabledOf(cmdTrace, 41) == 1
          && enabledOf(cmdTrace, 42) == 0 && enabledOf(cmdTrace, 43) == 1
          && enabledOf(fileTrace, 322) == 1);
    MenuState tfNoTrace = st; tfNoTrace.hasTrace = false;
    auto fileNoTrace = items(buildMenu(kMenuFile, tfNoTrace));
    check("menu TF khai chưa capture khóa Xuất mọi trace",
          enabledOf(fileNoTrace, 322) == 0);
    MenuState oddTabs = st; oddTabs.tabNames = juce::StringArray();
    oddTabs.tabNames.add(""); oddTabs.tabNames.add("Tab 1");
    oddTabs.tabNames.add(juce::String::fromUTF8("Đo"));
    oddTabs.tabNames.add(juce::String::fromUTF8("Đo"));
    oddTabs.tabNames.add(juce::String::fromUTF8("Đo (4)"));
    oddTabs.tabNames.add("A\tF9");
    juce::String longName;
    for (int i = 0; i < 80; ++i) longName += "x";
    oddTabs.tabNames.add(longName);
    oddTabs.tabCount = 7; oddTabs.activeTab = 0;
    auto winOdd = items(buildMenu(kMenuWindow, oddTabs));
    std::set<juce::String> labels; bool unique = true, noTabChar = true;
    bool longCut = false;
    for (auto& r : winOdd) if (r.id >= 340 && r.id <= 348) {
        if (!labels.insert(r.text).second) unique = false;
        if (r.text.contains("\t")) noTabChar = false;
        if (r.id == 346) longCut = r.text.length() <= 45;
    }
    check("menu tab dự phòng/trùng duy nhất, không phím tắt giả, cắt dài",
          unique && noTabChar && longCut && labels.size() == 7);
    MenuState specView = full; specView.tfView = false;
    specView.tfRunning = false; // xem Spectrum chạy, TF chưa chạy
    auto cmdSpecView = items(buildMenu(kMenuCommand, specView));
    MenuState tfViewOnly = full; tfViewOnly.tfView = true;
    tfViewOnly.specRunning = false; // xem TF chạy, Spectrum chưa chạy
    auto cmdTfView = items(buildMenu(kMenuCommand, tfViewOnly));
    MenuState wrongView = full; wrongView.tfView = false;
    wrongView.specRunning = false; // xem Spectrum chưa chạy, TF chạy
    auto cmdWrong = items(buildMenu(kMenuCommand, wrongView));
    check("menu Capture/Capture All gate theo engine của view đang xem",
          enabledOf(cmdSpecView, 11) == 1 && enabledOf(cmdSpecView, 12) == 1
          && enabledOf(cmdTfView, 11) == 1 && enabledOf(cmdTfView, 12) == 1
          && enabledOf(cmdWrong, 11) == 0 && enabledOf(cmdWrong, 12) == 0);
    MenuState tfOnly = st; tfOnly.specEngineCount = 0;
    auto cmdTfOnly = items(buildMenu(kMenuCommand, tfOnly));
    auto optTfOnly = items(buildMenu(kMenuOptions, tfOnly));
    check("menu chỉ TF khóa Đặt lại trung bình phổ/Xóa Peak/Peak Hold",
          enabledOf(cmdTfOnly, 5) == 0 && enabledOf(cmdTfOnly, 66) == 0
          && enabledOf(optTfOnly, 5) == 0 && enabledOf(optTfOnly, 6) == 0);
    MenuState dynDup = st;
    dynDup.octItems = {"1/3\tF9", juce::String::fromUTF8("1/3")};
    bool dynClean = true; std::set<juce::String> dynLabels;
    auto menuDyn = buildMenu(kMenuOptions, dynDup);
    for (auto& r : items(menuDyn)) if (r.sub != nullptr)
        for (auto& s2 : items(*r.sub)) if (s2.id >= 130 && s2.id <= 131) {
            if (s2.text.contains("\t")) dynClean = false;
            if (!dynLabels.insert(s2.text).second) dynClean = false;
        }
    check("menu nhãn Oct động vệ sinh phím tắt giả, duy nhất",
          dynClean && dynLabels.size() == 2);
    MenuState blankOct = st; blankOct.octItems = {"\tCtrl+O", "1/3"};
    bool blankDropped = true;
    auto menuBlank = buildMenu(kMenuOptions, blankOct);
    for (auto& r : items(menuBlank)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub))
            if (s.id == 130) blankDropped = false;
    check("menu mục chỉ phím tắt nhãn rỗng bị bỏ", blankDropped);
    bool importLabel = false, noFalseShortcut = true;
    auto menuFile = buildMenu(kMenuFile, st);
    for (auto& r : items(menuFile))
        if (r.id == 320) importLabel = r.text.contains(".trf")
            && r.text.contains(".srf");
    auto menuCfg2 = buildMenu(kMenuConfig, st);
    for (auto& r : items(menuCfg2))
        if (r.text.contains("Ctrl+Shift+S")) noFalseShortcut = false;
    check("menu nhãn nhập .trf/.srf/CSV, không phím tắt giả Spectrum Avg",
          importLabel && noFalseShortcut);
    MenuState presetSt = st; presetSt.presetValid[0] = true;
    bool presetLabels = false;
    auto menuPreset = buildMenu(kMenuView, presetSt);
    for (auto& r : items(menuPreset)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 201) presetLabels = !s.enabled
                && s.text.contains(juce::String::fromUTF8("chưa lưu"));
            if (s.id == 220) presetLabels = presetLabels
                && s.text.contains(juce::String::fromUTF8("Lưu đè"));
        }
    check("menu Preset chưa lưu/lưu đè ghi rõ", presetLabels);
    MenuState manyTabs = st; manyTabs.tabNames = juce::StringArray();
    manyTabs.tabNames.add(juce::String("A\x01""B"));
    manyTabs.tabCount = 11; manyTabs.activeTab = 10;
    auto winMany = items(buildMenu(kMenuWindow, manyTabs));
    bool synthTabs = true, overflowItem = false, ctrlClean = true;
    int tabItems = 0;
    for (auto& r : winMany) {
        if (r.id >= 340 && r.id <= 348) ++tabItems;
        if (r.id == 341 && !r.text.contains("Tab 2")) synthTabs = false;
        if (r.id == 349) overflowItem = !r.enabled
            && r.text.contains("2");
        if (r.text.contains(juce::String("\x01"))) ctrlClean = false;
    }
    check("menu tab thiếu tên vẫn hiện, tab 10+ báo rõ, sạch điều khiển",
          synthTabs && tabItems == 9 && overflowItem && ctrlClean);
    MenuState ctrlDyn = st;
    ctrlDyn.octItems = {juce::String("\x02\x7f"), "1/3"};
    bool ctrlDropped = true;
    auto menuCtrl = buildMenu(kMenuOptions, ctrlDyn);
    for (auto& r : items(menuCtrl)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub))
            if (s.id == 130) ctrlDropped = false;
    check("menu nhãn động toàn ký tự điều khiển bị bỏ", ctrlDropped);
    MenuState badChars = st;
    badChars.octItems = {juce::String::fromUTF8("\xC2\x85\xE2\x80\xAE\xEF\xBB\xBF"),
                         juce::String::fromUTF8("1/3\xE2\x80\xAE" "x")};
    bool badDropped = true, badClean = false;
    auto menuBadChars = buildMenu(kMenuOptions, badChars);
    for (auto& r : items(menuBadChars)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) badDropped = false;
            if (s.id == 131) badClean = s.text.contains("1/3 x")
                && !s.text.contains(juce::String::fromUTF8("\xE2\x80\xAE"));
        }
    check("menu nhãn C1/bidi/BOM toàn xấu bị bỏ, lẫn chữ được vệ sinh",
          badDropped && badClean);
    MenuState noDyn = st; noDyn.octItems.clear();
    noDyn.weightItems = {"\tCtrl+O"}; noDyn.fftItems.clear();
    int disabledSubs = 0;
    auto menuNoDyn = buildMenu(kMenuOptions, noDyn);
    for (auto& r : items(menuNoDyn))
        if (r.sub != nullptr && !r.enabled) ++disabledSubs;
    check("menu Oct/Weighting/FFT rỗng hiện submenu disabled",
          disabledSubs == 3);
    MenuState activeFar = st; activeFar.tabCount = 11;
    activeFar.activeTab = 10;
    bool overflowActive = false;
    auto winFar = items(buildMenu(kMenuWindow, activeFar));
    for (auto& r : winFar)
        if (r.id == 349) overflowActive = !r.enabled
            && r.text.contains(juce::String::fromUTF8("đang ở tab 11"));
    check("menu tab tràn báo tab đang active ngoài menu", overflowActive);
    MenuState longDup = st;
    juce::String longOct;
    for (int i = 0; i < 80; ++i) longOct += "y";
    longDup.octItems = {longOct, longOct};
    bool longDupCapped = true; int longDupN = 0;
    auto menuLongDup = buildMenu(kMenuOptions, longDup);
    for (auto& r : items(menuLongDup)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) if (s.id >= 130 && s.id <= 131) {
            ++longDupN;
            if (s.text.length() > 46) longDupCapped = false;
        }
    check("menu nhãn động trùng dài hậu tố không vượt trần",
          longDupCapped && longDupN == 2);
    MenuState huge = st;
    juce::String hugeName;
    for (int i = 0; i < 20000; ++i) hugeName += "z";
    huge.tabNames = juce::StringArray();
    huge.tabNames.add(hugeName);
    juce::String spacesName;
    for (int i = 0; i < 5000; ++i) spacesName += " ";
    spacesName += juce::String::fromUTF8("Đo thật");
    huge.tabNames.add(spacesName);
    huge.tabCount = 2; huge.activeTab = 1;
    bool hugeCapped = false, spacesKept = false;
    auto winHuge = items(buildMenu(kMenuWindow, huge));
    for (auto& r : winHuge) {
        if (r.id == 340) hugeCapped = r.text.length() <= 45;
        if (r.id == 341) spacesKept = r.ticked
            && r.text.contains(juce::String::fromUTF8("Đo thật"));
    }
    check("menu tên tab khổng lồ cắt trần, khoảng trắng đầu giữ chữ",
          hugeCapped && spacesKept);
    MenuState zw = st;
    zw.octItems = {juce::String::fromUTF8("\xE2\x80\x8B\xE2\x80\xA8"),
                   juce::String::fromUTF8("1/3\xE2\x80\xA9x")};
    bool zwDropped = true, zwClean = false;
    auto menuZw = buildMenu(kMenuOptions, zw);
    for (auto& r : items(menuZw)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) zwDropped = false;
            if (s.id == 131) zwClean = s.text.contains("1/3 x");
        }
    check("menu nhãn zero-width/tách dòng toàn xấu bỏ, lẫn chữ vệ sinh",
          zwDropped && zwClean);
    auto winMove = items(buildMenu(kMenuWindow, st));
    MenuState oneTab = st; oneTab.tabNames = juce::StringArray();
    oneTab.tabNames.add("Tab 1"); oneTab.tabCount = 1; oneTab.activeTab = 0;
    auto winOne = items(buildMenu(kMenuWindow, oneTab));
    check("menu Window có Di chuyển tab gate như Config",
          enabledOf(winMove, 311) == 1 && enabledOf(winOne, 311) == 0
          && enabledOf(winOne, 310) == 0);
    MenuState noTab = st; noTab.tabNames = juce::StringArray();
    noTab.tabCount = 0; noTab.activeTab = 0;
    auto winNoTab = items(buildMenu(kMenuWindow, noTab));
    MenuState badActive = st; badActive.tabCount = 2;
    badActive.activeTab = 7;
    auto winBadActive = items(buildMenu(kMenuWindow, badActive));
    bool noTabLine = false, badActiveLine = false;
    for (auto& r : winNoTab)
        if (r.id == 349) noTabLine = !r.enabled
            && r.text.contains(juce::String::fromUTF8("Chưa có tab"));
    for (auto& r : winBadActive)
        if (r.id == 349) badActiveLine = !r.enabled
            && r.text.contains(juce::String::fromUTF8("không hợp lệ"));
    check("menu chưa có tab/active sai báo rõ disabled",
          noTabLine && badActiveLine
          && enabledOf(winBadActive, 308) == 0);
    MenuState farBad = st; farBad.tabCount = 11; farBad.activeTab = 99;
    bool farBadLine = false;
    auto winFarBad = items(buildMenu(kMenuWindow, farBad));
    for (auto& r : winFarBad)
        if (r.id == 349) farBadLine = !r.enabled
            && r.text.contains(juce::String::fromUTF8("không hợp lệ"))
            && !r.text.contains(juce::String::fromUTF8("đang ở tab"));
    check("menu tab tràn active sai không nhận đang ở tab",
          farBadLine);
    MenuState noPreset = st;
    bool recallDisabled = false, saveEnabled = false;
    auto menuNoPreset = buildMenu(kMenuView, noPreset);
    for (auto& r : items(menuNoPreset)) if (r.sub != nullptr) {
        if (r.text.contains(juce::String::fromUTF8("Gọi Preset")))
            recallDisabled = !r.enabled;
        if (r.text.contains(juce::String::fromUTF8("Lưu Preset")))
            saveEnabled = r.enabled;
    }
    MenuState onePreset = st; onePreset.presetValid[2] = true;
    bool recallEnabled = false;
    auto menuOnePreset = buildMenu(kMenuView, onePreset);
    for (auto& r : items(menuOnePreset)) if (r.sub != nullptr)
        if (r.text.contains(juce::String::fromUTF8("Gọi Preset")))
            recallEnabled = r.enabled;
    check("menu Gọi Preset disabled khi chưa lưu, mở khi có Preset",
          recallDisabled && saveEnabled && recallEnabled);
    MenuState hugeCounts = st;
    hugeCounts.specEngineCount = 2147483647;
    hugeCounts.tfEngineCount = 2147483647;
    hugeCounts.tabCount = 2147483647;
    hugeCounts.activeTab = 2147483647;
    auto cfgHuge = items(buildMenu(kMenuConfig, hugeCounts));
    auto winHugeCounts = items(buildMenu(kMenuWindow, hugeCounts));
    bool hugeOverflow = false;
    for (auto& r : winHugeCounts)
        if (r.id == 349) hugeOverflow = !r.enabled
            && r.text.contains(juce::String::fromUTF8("không hợp lệ"));
    check("menu số đếm cực lớn kẹp miền, không tràn/không mở gate",
          enabledOf(cfgHuge, 304) == 0 && enabledOf(cfgHuge, 306) == 0
          && enabledOf(cfgHuge, 308) == 0 && hugeOverflow);
    MenuState selOut = full; selOut.tfView = true;
    selOut.tfEngineCount = 1; selOut.selEngineIdx = 3;
    auto cmdSelOut = items(buildMenu(kMenuCommand, selOut));
    MenuState selIn = selOut; selIn.selEngineIdx = 0;
    auto cmdSelIn = items(buildMenu(kMenuCommand, selIn));
    MenuState selSpecOut = full; selSpecOut.tfView = false;
    selSpecOut.specEngineCount = 1; selSpecOut.selEngineIdx = 2;
    auto cmdSelSpecOut = items(buildMenu(kMenuCommand, selSpecOut));
    check("menu Capture đơn/Delay/Polarity theo engine chọn, All giữ",
          enabledOf(cmdSelOut, 11) == 0 && enabledOf(cmdSelOut, 12) == 1
          && enabledOf(cmdSelOut, 13) == 0
          && enabledOf(cmdSelOut, 47) == 0
          && enabledOf(cmdSelIn, 11) == 1 && enabledOf(cmdSelIn, 13) == 1
          && enabledOf(cmdSelSpecOut, 11) == 0
          && enabledOf(cmdSelSpecOut, 12) == 1
          && enabledOf(cmdFull, 11) == 1);
    MenuState farSpaces = st;
    juce::String farName;
    for (int i = 0; i < 70000; ++i) farName += " ";
    farName += juce::String::fromUTF8("Đo thật");
    farSpaces.tabNames = juce::StringArray();
    farSpaces.tabNames.add(farName);
    farSpaces.tabCount = 1; farSpaces.activeTab = 0;
    bool farFallback = false;
    auto winFarSpaces = items(buildMenu(kMenuWindow, farSpaces));
    for (auto& r : winFarSpaces)
        if (r.id == 340) farFallback = r.enabled
            && r.text.contains("Tab 1");
    check("menu nhãn khoảng trắng quá trần quét dùng nhãn dự phòng",
          farFallback);
    bool winSep = false;
    for (size_t i = 0; i + 2 < winNoTab.size(); ++i)
        if (winNoTab[i].id == 349 && winNoTab[i + 1].id == 0
            && winNoTab[i + 2].id == 308) winSep = true;
    check("menu Window chưa có tab vẫn có separator ngăn nhóm",
          winSep);
    bool helpNoF1 = false;
    auto menuHelp = buildMenu(kMenuHelp, st);
    for (auto& r : items(menuHelp))
        if (r.id == 50) helpNoF1 = !r.text.contains("\t");
    check("menu Help mục Phím tắt không ghi phím tắt F1 giả",
          helpNoF1);
    MenuState fmt = st;
    fmt.octItems = {juce::String::fromUTF8(
                        "\xC2\xAD\xD8\x9C\xE1\xA0\x8E\xE2\x81\xAA\xEF\xBF\xB9"),
                    juce::String::fromUTF8("1/3\xC2\xADx")};
    bool fmtDropped = true, fmtClean = false;
    auto menuFmt = buildMenu(kMenuOptions, fmt);
    for (auto& r : items(menuFmt)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) fmtDropped = false;
            if (s.id == 131) fmtClean = s.text.contains("1/3 x");
        }
    check("menu nhãn format vô hình toàn xấu bỏ, lẫn chữ vệ sinh",
          fmtDropped && fmtClean);
    MenuState selStopped = selIn; selStopped.selEngineRunning = false;
    auto cmdSelStopped = items(buildMenu(kMenuCommand, selStopped));
    check("menu thẻ chọn dừng khóa Capture đơn/Delay, All/Polarity giữ",
          enabledOf(cmdSelStopped, 11) == 0
          && enabledOf(cmdSelStopped, 12) == 1
          && enabledOf(cmdSelStopped, 13) == 0
          && enabledOf(cmdSelStopped, 47) == 1);
    MenuState selPeakOut = full; selPeakOut.specEngineCount = 1;
    selPeakOut.tfEngineCount = 1; selPeakOut.selEngineIdx = 2;
    auto optSelOut = items(buildMenu(kMenuOptions, selPeakOut));
    auto cmdSelPeakOut = items(buildMenu(kMenuCommand, selPeakOut));
    check("menu Xóa Peak/Xóa lệch TF theo engine chọn đã khai",
          enabledOf(optSelOut, 6) == 0 && enabledOf(optSelOut, 5) == 1
          && enabledOf(optSelOut, 66) == 1
          && enabledOf(cmdSelPeakOut, 42) == 0
          && enabledOf(cmdSelPeakOut, 40) == 1);
    MenuState mismatch = full; mismatch.tfEngineCount = 0;
    mismatch.selectedTraceMatchesView = false;
    auto cmdMismatch = items(buildMenu(kMenuCommand, mismatch));
    MenuState mismatchTf = mismatch; mismatchTf.tfEngineCount = 1;
    mismatchTf.selEngineIdx = 0;
    auto cmdMismatchTf = items(buildMenu(kMenuCommand, mismatchTf));
    check("menu dB trace lệch loại view cần TF đang chọn đã khai",
          enabledOf(cmdMismatch, 40) == 0
          && enabledOf(cmdMismatch, 41) == 0
          && enabledOf(cmdMismatch, 42) == 0
          && enabledOf(cmdMismatch, 43) == 1
          && enabledOf(cmdMismatchTf, 40) == 1
          && enabledOf(cmdMismatchTf, 42) == 1);
    MenuState selBad = full; selBad.tfView = true;
    selBad.selEngineIdx = -2;
    auto cmdSelBad = items(buildMenu(kMenuCommand, selBad));
    auto optSelBad = items(buildMenu(kMenuOptions, selBad));
    check("menu selEngineIdx âm hỏng khóa gate engine chọn, All giữ",
          enabledOf(cmdSelBad, 11) == 0 && enabledOf(cmdSelBad, 12) == 1
          && enabledOf(cmdSelBad, 13) == 0
          && enabledOf(cmdSelBad, 47) == 0
          && enabledOf(optSelBad, 6) == 0);
    MenuState fmtN = st; fmtN.octId = 5; // mục xấu không đang chọn: bỏ hẳn
    fmtN.octItems = {juce::String::fromUTF8(
                         "\xCD\x8F\xE1\x9E\xB4\xE2\xA0\x80\xE3\x85\xA4"
                         "\xEF\xBE\xA0\xF0\x9B\xB2\xA0\xF0\x9D\x85\xB3"
                         "\xF3\xA0\x80\x81\xF3\xA0\x81\xA0"),
                     juce::String::fromUTF8("1/3\xE2\xA0\x80x"),
                     juce::String::fromUTF8("\xEF\xB8\x8F\xF3\xA0\x84\x80"),
                     juce::String::fromUTF8("1/6\xEF\xB8\x8Fx")};
    bool fmtNDropped = true, fmtNClean = false, vsDropped = true,
         vsClean = false;
    auto menuFmtN = buildMenu(kMenuOptions, fmtN);
    for (auto& r : items(menuFmtN)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) fmtNDropped = false;
            if (s.id == 131) fmtNClean = s.text.contains("1/3 x");
            if (s.id == 132) vsDropped = false;
            if (s.id == 133) vsClean = s.text.contains("1/6 x");
        }
    check("menu nhãn format Main M/VS toàn xấu bỏ, lẫn chữ vệ sinh",
          fmtNDropped && fmtNClean && vsDropped && vsClean);
    MenuState selStopNoIdx = full; selStopNoIdx.tfView = true;
    selStopNoIdx.selEngineRunning = false; // selEngineIdx còn -1
    auto cmdSelStopNoIdx = items(buildMenu(kMenuCommand, selStopNoIdx));
    check("menu thẻ chọn dừng khóa Capture/Delay cả khi chưa nạp idx",
          enabledOf(cmdSelStopNoIdx, 11) == 0
          && enabledOf(cmdSelStopNoIdx, 12) == 1
          && enabledOf(cmdSelStopNoIdx, 13) == 0
          && enabledOf(cmdSelStopNoIdx, 47) == 1);
    MenuState dynOrig = st;
    dynOrig.octItems = {"A", "A", "A (2)"};
    std::set<juce::String> dynOrigLabels; bool dynOrigOk = true;
    auto menuDynOrig = buildMenu(kMenuOptions, dynOrig);
    for (auto& r : items(menuDynOrig)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) if (s.id >= 130 && s.id <= 132) {
            if (!dynOrigLabels.insert(s.text).second) dynOrigOk = false;
            if (s.id == 131 && s.text == juce::String("A (2)"))
                dynOrigOk = false; // hậu tố sinh ra giả mạo nhãn gốc mục ba
            if (s.id == 132 && s.text != juce::String("A (2)"))
                dynOrigOk = false;
        }
    check("menu nhãn động hậu tố duy nhất không đụng nhãn gốc",
          dynOrigOk && dynOrigLabels.size() == 3);
    MenuState uniSpace = st;
    uniSpace.octItems = {juce::String::fromUTF8(
                             "\xC2\xA0\xE2\x80\x83\xE3\x80\x80"),
                         juce::String::fromUTF8("1/3\xC2\xA0x")};
    bool uniDropped = true, uniClean = false;
    auto menuUni = buildMenu(kMenuOptions, uniSpace);
    for (auto& r : items(menuUni)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) uniDropped = false;
            if (s.id == 131) uniClean = s.text.contains("1/3 x");
        }
    check("menu nhãn khoảng trắng Unicode toàn xấu bỏ, lẫn chữ vệ sinh",
          uniDropped && uniClean);
    // Nhãn dài trùng + nhãn gốc đúng dạng hậu tố đầu: hậu tố phải
    // đổi theo lượt, không lặp vô hạn treo mở menu (động + Window).
    juce::String longBase, suffixed;
    for (int i = 0; i < 80; ++i) longBase += "y";
    for (int i = 0; i < 39; ++i) suffixed += "y";
    suffixed += juce::String::fromUTF8("… (2)");
    MenuState longCollide = st;
    longCollide.octItems = {longBase, longBase, suffixed};
    std::set<juce::String> collideLabels; bool collideOk = true;
    auto menuCollide = buildMenu(kMenuOptions, longCollide);
    for (auto& r : items(menuCollide)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) if (s.id >= 130 && s.id <= 132) {
            if (!collideLabels.insert(s.text).second) collideOk = false;
            if (s.id == 132 && s.text != suffixed) collideOk = false;
            if (s.text.length() > 48) collideOk = false;
        }
    MenuState tabCollide = st; tabCollide.tabNames = juce::StringArray();
    tabCollide.tabNames.add(longBase); tabCollide.tabNames.add(longBase);
    tabCollide.tabNames.add(suffixed);
    tabCollide.tabCount = 3; tabCollide.activeTab = 2;
    std::set<juce::String> tabLabels; bool tabCollideOk = true;
    auto winCollide = items(buildMenu(kMenuWindow, tabCollide));
    for (auto& r : winCollide) if (r.id >= 340 && r.id <= 342) {
        if (!tabLabels.insert(r.text).second) tabCollideOk = false;
        if (r.id == 342 && (r.text != suffixed || !r.ticked))
            tabCollideOk = false;
    }
    check("menu hậu tố nhãn dài đụng nhãn gốc đổi lượt, không treo",
          collideOk && collideLabels.size() == 3
          && tabCollideOk && tabLabels.size() == 3);
    MenuState fmtO = st;
    fmtO.octItems = {juce::String::fromUTF8(
                         "\xE1\x85\x9F\xE1\x85\xA0\xEF\xBF\xBC"
                         "\xEF\xB7\x90\xEF\xBF\xBE\xF0\x9F\xBF\xBE"
                         "\xF3\xA0\x82\x80\xE1\xA0\x8B\xEF\xBF\xB0"),
                     juce::String::fromUTF8("1/3\xE1\x85\x9Fx")};
    bool fmtODropped = true, fmtOClean = false;
    auto menuFmtO = buildMenu(kMenuOptions, fmtO);
    for (auto& r : items(menuFmtO)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) fmtODropped = false;
            if (s.id == 131) fmtOClean = s.text.contains("1/3 x");
        }
    check("menu nhãn format vòng O toàn xấu bỏ, lẫn chữ vệ sinh",
          fmtODropped && fmtOClean);
    juce::String combLong;
    for (int i = 0; i < 43; ++i) combLong += "y";
    combLong += juce::String::fromUTF8("e\xCC\x81zzzz");
    MenuState comb = st;
    comb.octItems = {juce::String::fromUTF8("\xCC\x81\xCC\x80"),
                     juce::String::fromUTF8("1/3  \xC2\xA0 x"),
                     combLong};
    bool combDropped = true, spaceCollapsed = false, cutOk = false;
    auto menuComb = buildMenu(kMenuOptions, comb);
    for (auto& r : items(menuComb)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) combDropped = false;
            if (s.id == 131)
                spaceCollapsed = s.text == juce::String("1/3 x");
            if (s.id == 132)
                cutOk = s.text.length() <= 45
                    && !s.text.contains(juce::String::fromUTF8("e…"));
        }
    check("menu nhãn toàn dấu tổ hợp bỏ, gộp khoảng trắng, cắt "
          "không tách chữ khỏi dấu",
          combDropped && spaceCollapsed && cutOk);
    MenuState specCard = full; specCard.tfView = false;
    specCard.selEngineIdx = 0; specCard.selEngineRunning = false;
    specCard.selSpecRunning = true;
    auto cmdSpecCard = items(buildMenu(kMenuCommand, specCard));
    MenuState specStopped = specCard;
    specStopped.selEngineRunning = true;
    specStopped.selSpecRunning = false;
    auto cmdSpecStopped = items(buildMenu(kMenuCommand, specStopped));
    check("menu Capture Spectrum theo thẻ Spectrum chọn, Delay "
          "theo thẻ TF chọn",
          enabledOf(cmdSpecCard, 11) == 1
          && enabledOf(cmdSpecCard, 13) == 0
          && enabledOf(cmdSpecStopped, 11) == 0
          && enabledOf(cmdSpecStopped, 13) == 1);
    MenuState dynBlankSel = st;
    dynBlankSel.octItems = {"", "1/3"}; dynBlankSel.octId = 1;
    dynBlankSel.weightItems = {"\tCtrl+O", "A"};
    dynBlankSel.weightId = 1;
    bool octFallback = false, weightFallback = false;
    auto menuDynBlank = buildMenu(kMenuOptions, dynBlankSel);
    for (auto& r : items(menuDynBlank)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130)
                octFallback = s.ticked
                    && s.text.contains(juce::String::fromUTF8("Mục 1"));
            if (s.id == 140)
                weightFallback = s.ticked
                    && s.text.contains(juce::String::fromUTF8("Mục 1"));
        }
    check("menu nhãn động đang chọn rỗng/chỉ phím tắt hiện nhãn "
          "dự phòng có tick",
          octFallback && weightFallback);
    MenuState fmtP = st; fmtP.octId = 5; // mục xấu không đang chọn
    fmtP.octItems = {juce::String::fromUTF8(
                         "\xE2\x81\xA1\xE2\x81\xA2\xE2\x81\xA3\xE2\x81\xA4"),
                     juce::String::fromUTF8("1/3\xE2\x81\xA2x")};
    bool fmtPDropped = true, fmtPClean = false;
    auto menuFmtP = buildMenu(kMenuOptions, fmtP);
    for (auto& r : items(menuFmtP)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) fmtPDropped = false;
            if (s.id == 131) fmtPClean = s.text.contains("1/3 x");
        }
    check("menu nhãn toán tử vô hình U+2061-2064 toàn xấu bỏ, "
          "lẫn chữ vệ sinh",
          fmtPDropped && fmtPClean);
    juce::String clusterLong = "e";
    for (int i = 0; i < 60; ++i)
        clusterLong += juce::String::fromUTF8("\xCC\x81");
    clusterLong += "zzzz";
    MenuState orphan = st;
    orphan.octItems = {juce::String::fromUTF8("1/3 \xCC\x81x"),
                       juce::String::fromUTF8("e\xCC\x81"),
                       clusterLong};
    bool orphanClean = false, decomposedKept = false,
         clusterCut = false;
    auto menuOrphan = buildMenu(kMenuOptions, orphan);
    for (auto& r : items(menuOrphan)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130)
                orphanClean = s.text == juce::String("1/3 x");
            if (s.id == 131)
                decomposedKept = s.text.contains(
                    juce::String::fromUTF8("e\xCC\x81"));
            if (s.id == 132)
                clusterCut = s.text.length() <= 45
                    && s.text.contains("e")
                    && s.text != juce::String::fromUTF8("…");
        }
    check("menu dấu tổ hợp mồ côi sau khoảng trắng bỏ, phân rã "
          "giữ, cụm dài hơn trần không còn mỗi dấu ba chấm",
          orphanClean && decomposedKept && clusterCut);
    MenuState prefixFmt = st;
    juce::String prefixName;
    for (int i = 0; i < 2000; ++i)
        prefixName += juce::String::fromUTF8("\xE2\x80\x8B");
    prefixName += juce::String::fromUTF8("Đo thật");
    prefixFmt.tabNames = juce::StringArray();
    prefixFmt.tabNames.add(prefixName);
    prefixFmt.tabCount = 1; prefixFmt.activeTab = 0;
    bool prefixKept = false;
    auto winPrefix = items(buildMenu(kMenuWindow, prefixFmt));
    for (auto& r : winPrefix)
        if (r.id == 340) prefixKept = r.ticked
            && r.text.contains(juce::String::fromUTF8("Đo thật"));
    check("menu tiền tố format dài hơn 1024 giữ chữ thật phía sau",
          prefixKept);
    MenuState fallbackCollide = st;
    fallbackCollide.weightItems = {
        "", juce::String::fromUTF8("Mục 1")};
    fallbackCollide.weightId = 1;
    bool realKept = false, fallbackSuffixed = false;
    auto menuCollideFb = buildMenu(kMenuOptions, fallbackCollide);
    for (auto& r : items(menuCollideFb)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 141)
                realKept = s.text
                    == juce::String::fromUTF8("Mục 1");
            if (s.id == 140)
                fallbackSuffixed = s.ticked
                    && s.text != juce::String::fromUTF8("Mục 1")
                    && s.text.contains(
                           juce::String::fromUTF8("Mục 1 (1)"));
        }
    check("menu nhãn dự phòng động không giả mạo nhãn thật Mục N",
          realKept && fallbackSuffixed);
    MenuState fmtQ = st; fmtQ.octId = 5; // mục xấu không đang chọn
    fmtQ.octItems = {juce::String::fromUTF8(
                         "\xD8\x80\xDB\x9D\xDC\x8F\xE0\xA2\x90"
                         "\xE0\xA3\xA2\xF0\x91\x82\xBD"
                         "\xF0\x91\x83\x8D\xF0\x93\x90\xB0"),
                     juce::String::fromUTF8("1/3\xD8\x80x")};
    bool fmtQDropped = true, fmtQClean = false;
    auto menuFmtQ = buildMenu(kMenuOptions, fmtQ);
    for (auto& r : items(menuFmtQ)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) fmtQDropped = false;
            if (s.id == 131) fmtQClean = s.text == juce::String("1/3 x");
        }
    check("menu nhãn format Cf còn sót toàn xấu bỏ, lẫn chữ vệ sinh",
          fmtQDropped && fmtQClean);
    MenuState canon = st; canon.octId = 1;
    canon.octItems = {juce::String::fromUTF8("D\xC3\xA0n"),
                      juce::String::fromUTF8("Da\xCC\x80n"),
                      juce::String::fromUTF8("D\xC3\xA0n (2)")};
    bool canonFirst = false, canonSuffixed = false,
         canonOriginal = false;
    auto menuCanon = buildMenu(kMenuOptions, canon);
    for (auto& r : items(menuCanon)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130)
                canonFirst = s.ticked
                    && s.text == juce::String::fromUTF8("D\xC3\xA0n");
            if (s.id == 131)
                canonSuffixed = s.text.contains("(2.2)");
            if (s.id == 132)
                canonOriginal = s.text
                    == juce::String::fromUTF8("D\xC3\xA0n (2)");
        }
    MenuState canonWin = st;
    canonWin.tabNames = juce::StringArray();
    canonWin.tabNames.add(juce::String::fromUTF8("D\xC3\xA0n"));
    canonWin.tabNames.add(juce::String::fromUTF8("Da\xCC\x80n"));
    canonWin.tabCount = 2; canonWin.activeTab = 1;
    bool canonWinFirst = false, canonWinSuffixed = false;
    auto winCanon = items(buildMenu(kMenuWindow, canonWin));
    for (auto& r : winCanon) {
        if (r.id == 340)
            canonWinFirst = r.text
                == juce::String::fromUTF8("D\xC3\xA0n");
        if (r.id == 341)
            canonWinSuffixed = r.ticked && r.text.contains("(2)");
    }
    check("menu nhãn precomposed/decomposed trùng mặt thường "
          "nhận hậu tố, nhãn gốc giữ nguyên",
          canonFirst && canonSuffixed && canonOriginal
          && canonWinFirst && canonWinSuffixed);
    MenuState nulSt = st; nulSt.octId = 5;
    // CI289: fixture cu dung charToString(0) tuong tao NUL, nhung
    // ham do ghi byte 0 roi dung String tu buffer null-terminated
    // nen cho chuoi rong: muc hai thanh "1/3x" khong he co NUL,
    // ky vong "1/3 x" khong bao gio dung (FAIL CI288). juce::String
    // khong luu do dai rieng, length()/quet CharPointer dung tai
    // NUL, nen chu sau NUL khong the khoi phuc an toan. Dung
    // fromUTF8 kem so byte de nhung NUL that vao buffer: muc toan
    // NUL thanh rong bi bo, muc lan chu cat tai NUL thanh "1/3".
    nulSt.octItems = {juce::String::fromUTF8("\0", 1),
                      juce::String::fromUTF8("1/3\0x", 5)};
    bool nulDropped = true, nulClean = false;
    auto menuNul = buildMenu(kMenuOptions, nulSt);
    for (auto& r : items(menuNul)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) nulDropped = false;
            if (s.id == 131) nulClean = s.text == juce::String("1/3");
        }
    check("menu nhãn NUL toàn xấu bỏ, lẫn chữ vệ sinh",
          nulDropped && nulClean);

    MenuState canonR = st; canonR.octId = 1;
    canonR.octItems = {juce::String::fromUTF8("\xCE\x86"),       // Ά
                       juce::String::fromUTF8("\xCE\x91\xCC\x81"), // Α+tonos
                       juce::String::fromUTF8("\xD0\x81"),       // Ё
                       juce::String::fromUTF8("\xD0\x95\xCC\x88"), // Е+diaeresis
                       juce::String::fromUTF8("\xE1\xBF\xB3")};  // ΰ đệ quy
    canonR.weightItems = {
        juce::String::fromUTF8("\xEA\xB0\x80"),              // 가
        juce::String::fromUTF8("\xE1\x84\x80\xE1\x85\xA1")}; // jamo
    canonR.weightId = 1;
    bool greekSuffixed = false, cyrSuffixed = false,
         greekRecKept = false, hangulSuffixed = false;
    auto menuCanonR = buildMenu(kMenuOptions, canonR);
    for (auto& r : items(menuCanonR)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 131) greekSuffixed = s.text.contains("(2)");
            if (s.id == 133) cyrSuffixed = s.text.contains("(4)");
            if (s.id == 134) greekRecKept = !s.text.contains("(");
            if (s.id == 141) hangulSuffixed = s.text.contains("(2)");
        }
    MenuState canonRWin = st;
    canonRWin.tabNames = juce::StringArray();
    canonRWin.tabNames.add(juce::String::fromUTF8("\xCE\x86"));
    canonRWin.tabNames.add(
        juce::String::fromUTF8("\xCE\x91\xCC\x81"));
    canonRWin.tabCount = 2; canonRWin.activeTab = 1;
    bool canonRWinSuffixed = false;
    auto winCanonR = items(buildMenu(kMenuWindow, canonRWin));
    for (auto& r : winCanonR)
        if (r.id == 341)
            canonRWinSuffixed = r.ticked && r.text.contains("(2)");
    check("menu nhãn Greek/Cyrillic/Hangul precomposed-decomposed "
          "trùng mặt thường nhận hậu tố",
          greekSuffixed && cyrSuffixed && greekRecKept
          && hangulSuffixed && canonRWinSuffixed);
    MenuState prefixR = st;
    juce::String prefixRName;
    for (int i = 0; i < 9000; ++i)
        prefixRName += juce::String::fromUTF8("\xE2\x80\x8B");
    prefixRName += juce::String::fromUTF8("Đo thật");
    prefixR.tabNames = juce::StringArray();
    prefixR.tabNames.add(prefixRName);
    prefixR.tabCount = 1; prefixR.activeTab = 0;
    bool prefixRKept = false;
    auto winPrefixR = items(buildMenu(kMenuWindow, prefixR));
    for (auto& r : winPrefixR)
        if (r.id == 340) prefixRKept = r.ticked
            && r.text.contains(juce::String::fromUTF8("Đo thật"));
    check("menu tiền tố format 9000 trong trần quét 65536 giữ "
          "chữ thật phía sau",
          prefixRKept);
    // Vòng S: dấu tổ hợp Hebrew/Arabic/kana mồ côi đầu nhãn
    // động/toàn dấu bị bỏ như dấu Latin, sau chữ gốc giữ nguyên;
    // tên tab toàn dấu kana dùng nhãn dự phòng.
    MenuState combS = st; combS.octId = 5; // mục xấu không chọn
    combS.octItems = {
        juce::String::fromUTF8("\xD6\xB0\xD9\x8B"), // Hebrew+Arabic mồ côi
        juce::String::fromUTF8("\xE3\x82\x99\x31\x2F\x36"), // kana mồ côi + 1/6
        juce::String::fromUTF8("\x61\xD6\xB0\x62")};        // a+Hebrew+b giữ
    bool combSDropped = true, combSClean = false,
         combSKept = false;
    auto menuCombS = buildMenu(kMenuOptions, combS);
    for (auto& r : items(menuCombS)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) combSDropped = false;
            if (s.id == 131) combSClean = s.text == juce::String("1/6");
            if (s.id == 132)
                combSKept = s.text
                    == juce::String::fromUTF8("\x61\xD6\xB0\x62");
        }
    MenuState combSWin = st;
    combSWin.tabNames = juce::StringArray();
    combSWin.tabNames.add(juce::String::fromUTF8("\xE3\x82\x99"));
    combSWin.tabNames.add(juce::String::fromUTF8(" \xD9\x8B\xC4\x90o"));
    combSWin.tabCount = 2; combSWin.activeTab = 1;
    bool combSWinFallback = false, combSWinClean = false;
    auto winCombS = items(buildMenu(kMenuWindow, combSWin));
    for (auto& r : winCombS) {
        if (r.id == 340)
            combSWinFallback = r.text == juce::String("Tab 1");
        if (r.id == 341)
            combSWinClean = r.ticked
                && r.text == juce::String::fromUTF8("\xC4\x90o");
    }
    check("menu dấu Hebrew/Arabic/kana mồ côi bỏ, sau chữ gốc giữ",
          combSDropped && combSClean && combSKept
          && combSWinFallback && combSWinClean);
    // Vòng S: fullwidth chuẩn hoá ASCII, nhãn fullwidth trùng
    // nhãn ASCII nhận hậu tố duy nhất, tên tab fullwidth hiện
    // ASCII; ngoài miền U+FF5F giữ nguyên.
    MenuState fwS = st; fwS.octId = 1;
    fwS.octItems = {juce::String("1/6"),
                    juce::String::fromUTF8(
                        "\xEF\xBC\x91\xEF\xBC\x8F\xEF\xBC\x96"), // １／６
                    juce::String::fromUTF8(
                        "\xEF\xBC\xA1\xEF\xBD\x9F")}; // Ａ＋U+FF5F
    bool fwSFirst = false, fwSSuffixed = false, fwSKept = false;
    auto menuFwS = buildMenu(kMenuOptions, fwS);
    for (auto& r : items(menuFwS)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130)
                fwSFirst = s.ticked && s.text == juce::String("1/6");
            if (s.id == 131)
                fwSSuffixed = s.text == juce::String("1/6 (2)");
            if (s.id == 132)
                fwSKept = s.text
                    == juce::String::fromUTF8("\x41\xEF\xBD\x9F");
        }
    MenuState fwSWin = st;
    fwSWin.tabNames = juce::StringArray();
    fwSWin.tabNames.add(juce::String("A"));
    fwSWin.tabNames.add(juce::String::fromUTF8("\xEF\xBC\xA1"));
    fwSWin.tabCount = 2; fwSWin.activeTab = 1;
    bool fwSWinSuffixed = false;
    auto winFwS = items(buildMenu(kMenuWindow, fwSWin));
    for (auto& r : winFwS)
        if (r.id == 341)
            fwSWinSuffixed = r.ticked
                && r.text == juce::String("A (2)");
    check("menu fullwidth chuẩn hoá ASCII trùng nhãn ASCII nhận "
          "hậu tố, ngoài miền giữ nguyên",
          fwSFirst && fwSSuffixed && fwSKept && fwSWinSuffixed);
    // Vòng T: dấu accent Hebrew/Arabic mồ côi đầu nhãn động/
    // toàn dấu bị bỏ, sau chữ gốc giữ nguyên, ngoài miền
    // U+0590/U+061B giữ; tên tab toàn dấu accent dùng nhãn
    // dự phòng, dấu accent mồ côi sau khoảng trắng bỏ.
    MenuState combT = st; combT.octId = 5; // mục xấu không chọn
    combT.octItems = {
        juce::String::fromUTF8("\xD6\x91\xD8\x90"), // accent Hebrew+Arabic mồ côi
        juce::String::fromUTF8("\xD6\xAF\x31\x2F\x36"), // masora mồ côi + 1/6
        juce::String::fromUTF8("\x61\xD6\x91\x62"),        // a+accent+b giữ
        juce::String::fromUTF8("\xD6\x90\xD8\x9B")};       // ngoài miền giữ
    bool combTDropped = true, combTClean = false,
         combTKept = false, combTOutside = false;
    auto menuCombT = buildMenu(kMenuOptions, combT);
    for (auto& r : items(menuCombT)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) combTDropped = false;
            if (s.id == 131) combTClean = s.text == juce::String("1/6");
            if (s.id == 132)
                combTKept = s.text
                    == juce::String::fromUTF8("\x61\xD6\x91\x62");
            if (s.id == 133)
                combTOutside = s.text
                    == juce::String::fromUTF8("\xD6\x90\xD8\x9B");
        }
    MenuState combTWin = st;
    combTWin.tabNames = juce::StringArray();
    combTWin.tabNames.add(juce::String::fromUTF8("\xD8\x9A"));
    combTWin.tabNames.add(juce::String::fromUTF8(" \xD6\x91\xC4\x90o"));
    combTWin.tabCount = 2; combTWin.activeTab = 1;
    bool combTWinFallback = false, combTWinClean = false;
    auto winCombT = items(buildMenu(kMenuWindow, combTWin));
    for (auto& r : winCombT) {
        if (r.id == 340)
            combTWinFallback = r.text == juce::String("Tab 1");
        if (r.id == 341)
            combTWinClean = r.ticked
                && r.text == juce::String::fromUTF8("\xC4\x90o");
    }
    check("menu dấu accent Hebrew/Arabic mồ côi bỏ, sau chữ gốc "
          "giữ, ngoài miền giữ",
          combTDropped && combTClean && combTKept
          && combTOutside && combTWinFallback && combTWinClean);
    // Vòng U: dấu Arabic Extended/Indic stress mồ côi đầu nhãn
    // động/toàn dấu bị bỏ, sau chữ gốc giữ nguyên, ngoài miền
    // U+0897/U+1CE1 giữ; tên tab toàn dấu stress dùng nhãn dự
    // phòng, dấu stress mồ côi sau khoảng trắng bỏ.
    MenuState combU = st; combU.octId = 5;
    combU.octItems = {
        juce::String::fromUTF8("\xE0\xA2\x98\xE0\xA5\x91"),
        juce::String::fromUTF8("\xE1\xB3\x90\x31\x2F\x36"),
        juce::String::fromUTF8("\x61\xE0\xA2\x98\x62"),
        juce::String::fromUTF8("\xE0\xA2\x97\xE1\xB3\xA1")};
    bool combUDropped = true, combUClean = false,
         combUKept = false, combUOutside = false;
    auto menuCombU = buildMenu(kMenuOptions, combU);
    for (auto& r : items(menuCombU)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) combUDropped = false;
            if (s.id == 131) combUClean = s.text == juce::String("1/6");
            if (s.id == 132)
                combUKept = s.text
                    == juce::String::fromUTF8("\x61\xE0\xA2\x98\x62");
            if (s.id == 133)
                combUOutside = s.text
                    == juce::String::fromUTF8("\xE0\xA2\x97\xE1\xB3\xA1");
        }
    MenuState combUWin = st;
    combUWin.tabNames = juce::StringArray();
    combUWin.tabNames.add(juce::String::fromUTF8("\xE0\xA5\x91"));
    combUWin.tabNames.add(juce::String::fromUTF8(" \xE0\xA2\x98\xC4\x90o"));
    combUWin.tabCount = 2; combUWin.activeTab = 1;
    bool combUWinFallback = false, combUWinClean = false;
    auto winCombU = items(buildMenu(kMenuWindow, combUWin));
    for (auto& r : winCombU) {
        if (r.id == 340)
            combUWinFallback = r.text == juce::String("Tab 1");
        if (r.id == 341)
            combUWinClean = r.ticked
                && r.text == juce::String::fromUTF8("\xC4\x90o");
    }
    check("menu dấu Arabic Extended/Indic stress mồ côi bỏ, sau "
          "chữ gốc giữ, ngoài miền giữ",
          combUDropped && combUClean && combUKept
          && combUOutside && combUWinFallback && combUWinClean);
    return ok;
}
} // namespace mn::ui
