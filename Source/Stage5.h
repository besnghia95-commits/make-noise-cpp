#pragma once
#include <JuceHeader.h>
#include "PinkNoise.h"
#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#include <memory>
#include <cstdint>
#include <limits>
#include <thread>
#include <utility>
// Giai doan 5: SPL / Generator / Oscilloscope / Polarity.
// Moi muc phat ghi theo RMS dBFS; peak suy tu crest factor tung dang song,
// khong nhan he so khong giai thich nhu ban cu.
//
// Hop dong thread (vong B):
// - Generator::next(sr) chay trong audio callback: khong cap phat,
//   khong khoa, khong doc file, khong goi UI. No chi doc cac atomic
//   type/freq/levelDb/on va snapshot WAV bat bien (xem publishWav).
// - setWavData/restoreWavSnapshot goi tu mot thread dieu khien duy
//   nhat (UI) bat ky luc nao, ke ca dang phat: du lieu moi duoc dung
//   xong moi cong bo nguyen tu, callback khong bao gio doc vector
//   dang bi ghi/realloc (het race use-after-free cua ban cu, noi
//   callback doc thang wav/wavNorm con UI gan lai wav).
// - reset() va cac trang thai pha/AGC/pink la cua thread phat: chi
//   goi reset() khi callback da dung / Generator tat, nhu truoc day.
namespace mn {
// 0 Pink,1 White,2 Sine,3 Square,4 Sweep log one-shot,5 WAV,
// 6 Quet nhieu hong 1 luot 10s (pink qua lowpass 1 cuc bam fr),7 SMPTE (60Hz+7kHz 4:1)

// Crest gia dinh cho Pink/PinkSweep/WAV-chua-nap: 14,0 dB. Day la
// headroom de kep muc, KHONG phai cam ket peak: pink do that crest
// ~12,8 dB o 10 s va ~13,45 dB o 60 s (seed 42, 48/96 kHz), va crest
// cua nhieu khong co tran huu han theo thoi gian phat. Ban cu dung
// 12 dB, thap hon ca so do 10 s, nen cong Trim/peak bao peak thap
// hon that ~0,8 dB va mau bi kep cung +-0,99 im lang. Nay muc RMS
// trong next() bi kep theo crest nay (peak ky vong <= -0,1 dBFS),
// mau nao van vuot +-0,99 thi bi kep cung VA dem vao clippedSamples
// de khong con clip im lang.
inline constexpr double kPinkCrestDb=14.0;
inline double sanitizeCrestDb(double crest){
 // Tran 120 dB nhu crest WAV that trong setWavData: crest huu han
 // cuc lon (1e6) truoc keo capDb/smoothLevelDb xuong -1e6, muc mem
 // hoi phuc theo tau 10 ms trong mien dB mat nhieu giay im lang
 // sau khi crest tro lai binh thuong.
 return std::isfinite(crest)?juce::jlimit(0.0,120.0,crest):kPinkCrestDb;}

inline double clampTrimDb(double v){return std::isnan(v)?0.0:juce::jlimit(-60.0,12.0,v);} // NaN->0, +inf->12, -inf->-60; khop UI/Config -60..12 (vong E, truoc lech 24)
inline double clampGenLevelDb(double v){return std::isfinite(v)?juce::jlimit(-60.0,0.0,v):-48.0;}
inline int clampGenType(int t){return juce::jlimit(0,7,t);}
inline double clampGenFreqHz(double f){return std::isfinite(f)?juce::jlimit(10.0,20000.0,f):1000.0;}
inline double clampGenLevelDbForCrest(double req,double crest){return juce::jmin(clampGenLevelDb(req),-0.1-sanitizeCrestDb(crest));}
inline double effectiveTrimDbForCrest(double rms,double crest,double trim){
 double r=std::isfinite(rms)?rms:-48.0;
 return juce::jmin(clampTrimDb(trim),-0.1-r-sanitizeCrestDb(crest));}
inline double genTrimOutputDb(double rms,double crest,double trim){
 double r=std::isfinite(rms)?rms:-48.0;
 return r+effectiveTrimDbForCrest(r,crest,trim);} // RMS dau ra sau Trim hieu dung, rms NaN/inf ve -48 thay vi lot NaN ra UI/meter
inline double genTrimOutputDbCapped(double rms,double crest,double trim,double cap){
 double out=genTrimOutputDb(rms,crest,trim);
 return std::isfinite(cap)?juce::jmin(out,cap):out;} // cap NaN/inf = khong cap, khong de jmin voi NaN cho ket qua tuy ban JUCE
inline double effectiveTrimDbForActualRmsCapped(double rms,double crest,double trim,double cap){
 double r=std::isfinite(rms)?rms:-48.0;
 double eff=effectiveTrimDbForCrest(r,crest,trim);
 return std::isfinite(cap)?juce::jmin(eff,cap-r):eff;}
inline double genTrimCrestDbForState(double cached,double target,bool audible){
 return audible?juce::jmax(sanitizeCrestDb(cached),sanitizeCrestDb(target))
               :sanitizeCrestDb(target);} // cached/target NaN/inf khong lot ra Trim/UI
inline bool genNeedsWarningCrest(double req,int,double crest,double trim){
 return clampGenLevelDb(req)+sanitizeCrestDb(crest)+clampTrimDb(trim)>-12.1;}
inline bool genConfirmedAllows(double req,int,double crest,double trim,double confirmed,double){
 return std::isfinite(confirmed)
  &&clampGenLevelDb(req)+sanitizeCrestDb(crest)+clampTrimDb(trim)<=confirmed+0.01;}

inline bool genFreqOnlyWhilePendingOrHold(bool pendingOrHold,double wantLv,double curLv,int wantType,int curType){
 return pendingOrHold&&std::abs(wantLv-curLv)<=0.01&&wantType==curType;}
inline bool genFreqOnlyCancelsTrimPending(bool trimPending,double wantLv,double curLv,int wantType,int curType){
 return trimPending&&std::abs(wantLv-curLv)<=0.01&&wantType==curType;}
inline double genOutputDbCrest(double lv,double crest,double trim){
 return clampGenLevelDb(lv)+sanitizeCrestDb(crest)+clampTrimDb(trim);} // peak ky vong, sanitize nhu next()
// Bang Unicode 15 day du (dong bo AudioTypes CI279, kiem bang
// unicodedata 15.0: Cf va Mn/Me/Mc khop 0 lech). Ban cu Stage5
// chi liet ke tay mot phan mien vong O-U nen dau to hop/format
// ngoai cac mien do (Greek/Cyrillic/Hebrew/Arabic/Indic/Tibetan/
// kana/astral...) lot vao clean roi bi parse tu choi o CI283.
inline bool genLevelInRanges(int c,const int (*rs)[2],int n){
 int lo=0,hi=n-1;
 while(lo<=hi){int mid=(lo+hi)/2;
  if(c<rs[mid][0])hi=mid-1;
  else if(c>rs[mid][1])lo=mid+1; else return true;}
 return false;}
inline bool genLevelIsFormatCf(int c){
 static const int kRanges[][2]={{0xAD,0xAD}, {0x600,0x605}, {0x61C,0x61C}, {0x6DD,0x6DD}, {0x70F,0x70F}, {0x890,0x891}, 
  {0x8E2,0x8E2}, {0x180E,0x180E}, {0x200B,0x200F}, {0x202A,0x202E}, {0x2060,0x2064}, {0x2066,0x206F}, 
  {0xFEFF,0xFEFF}, {0xFFF9,0xFFFB}, {0x110BD,0x110BD}, {0x110CD,0x110CD}, {0x13430,0x1343F}, {0x1BCA0,0x1BCA3}, 
  {0x1D173,0x1D17A}, {0xE0001,0xE0001}, {0xE0020,0xE007F}};
 return genLevelInRanges(c,kRanges,(int)(sizeof(kRanges)/sizeof(kRanges[0])));}
inline bool genLevelIsCombiningMark(int c){
 static const int kRanges[][2]={{0x300,0x36F}, {0x483,0x489}, {0x591,0x5BD}, {0x5BF,0x5BF}, {0x5C1,0x5C2}, {0x5C4,0x5C5}, 
  {0x5C7,0x5C7}, {0x610,0x61A}, {0x64B,0x65F}, {0x670,0x670}, {0x6D6,0x6DC}, {0x6DF,0x6E4}, 
  {0x6E7,0x6E8}, {0x6EA,0x6ED}, {0x711,0x711}, {0x730,0x74A}, {0x7A6,0x7B0}, {0x7EB,0x7F3}, 
  {0x7FD,0x7FD}, {0x816,0x819}, {0x81B,0x823}, {0x825,0x827}, {0x829,0x82D}, {0x859,0x85B}, 
  {0x898,0x89F}, {0x8CA,0x8E1}, {0x8E3,0x903}, {0x93A,0x93C}, {0x93E,0x94F}, {0x951,0x957}, 
  {0x962,0x963}, {0x981,0x983}, {0x9BC,0x9BC}, {0x9BE,0x9C4}, {0x9C7,0x9C8}, {0x9CB,0x9CD}, 
  {0x9D7,0x9D7}, {0x9E2,0x9E3}, {0x9FE,0x9FE}, {0xA01,0xA03}, {0xA3C,0xA3C}, {0xA3E,0xA42}, 
  {0xA47,0xA48}, {0xA4B,0xA4D}, {0xA51,0xA51}, {0xA70,0xA71}, {0xA75,0xA75}, {0xA81,0xA83}, 
  {0xABC,0xABC}, {0xABE,0xAC5}, {0xAC7,0xAC9}, {0xACB,0xACD}, {0xAE2,0xAE3}, {0xAFA,0xAFF}, 
  {0xB01,0xB03}, {0xB3C,0xB3C}, {0xB3E,0xB44}, {0xB47,0xB48}, {0xB4B,0xB4D}, {0xB55,0xB57}, 
  {0xB62,0xB63}, {0xB82,0xB82}, {0xBBE,0xBC2}, {0xBC6,0xBC8}, {0xBCA,0xBCD}, {0xBD7,0xBD7}, 
  {0xC00,0xC04}, {0xC3C,0xC3C}, {0xC3E,0xC44}, {0xC46,0xC48}, {0xC4A,0xC4D}, {0xC55,0xC56}, 
  {0xC62,0xC63}, {0xC81,0xC83}, {0xCBC,0xCBC}, {0xCBE,0xCC4}, {0xCC6,0xCC8}, {0xCCA,0xCCD}, 
  {0xCD5,0xCD6}, {0xCE2,0xCE3}, {0xCF3,0xCF3}, {0xD00,0xD03}, {0xD3B,0xD3C}, {0xD3E,0xD44}, 
  {0xD46,0xD48}, {0xD4A,0xD4D}, {0xD57,0xD57}, {0xD62,0xD63}, {0xD81,0xD83}, {0xDCA,0xDCA}, 
  {0xDCF,0xDD4}, {0xDD6,0xDD6}, {0xDD8,0xDDF}, {0xDF2,0xDF3}, {0xE31,0xE31}, {0xE34,0xE3A}, 
  {0xE47,0xE4E}, {0xEB1,0xEB1}, {0xEB4,0xEBC}, {0xEC8,0xECE}, {0xF18,0xF19}, {0xF35,0xF35}, 
  {0xF37,0xF37}, {0xF39,0xF39}, {0xF3E,0xF3F}, {0xF71,0xF84}, {0xF86,0xF87}, {0xF8D,0xF97}, 
  {0xF99,0xFBC}, {0xFC6,0xFC6}, {0x102B,0x103E}, {0x1056,0x1059}, {0x105E,0x1060}, {0x1062,0x1064}, 
  {0x1067,0x106D}, {0x1071,0x1074}, {0x1082,0x108D}, {0x108F,0x108F}, {0x109A,0x109D}, {0x135D,0x135F}, 
  {0x1712,0x1715}, {0x1732,0x1734}, {0x1752,0x1753}, {0x1772,0x1773}, {0x17B4,0x17D3}, {0x17DD,0x17DD}, 
  {0x180B,0x180D}, {0x180F,0x180F}, {0x1885,0x1886}, {0x18A9,0x18A9}, {0x1920,0x192B}, {0x1930,0x193B}, 
  {0x1A17,0x1A1B}, {0x1A55,0x1A5E}, {0x1A60,0x1A7C}, {0x1A7F,0x1A7F}, {0x1AB0,0x1ACE}, {0x1B00,0x1B04}, 
  {0x1B34,0x1B44}, {0x1B6B,0x1B73}, {0x1B80,0x1B82}, {0x1BA1,0x1BAD}, {0x1BE6,0x1BF3}, {0x1C24,0x1C37}, 
  {0x1CD0,0x1CD2}, {0x1CD4,0x1CE8}, {0x1CED,0x1CED}, {0x1CF4,0x1CF4}, {0x1CF7,0x1CF9}, {0x1DC0,0x1DFF}, 
  {0x20D0,0x20F0}, {0x2CEF,0x2CF1}, {0x2D7F,0x2D7F}, {0x2DE0,0x2DFF}, {0x302A,0x302F}, {0x3099,0x309A}, 
  {0xA66F,0xA672}, {0xA674,0xA67D}, {0xA69E,0xA69F}, {0xA6F0,0xA6F1}, {0xA802,0xA802}, {0xA806,0xA806}, 
  {0xA80B,0xA80B}, {0xA823,0xA827}, {0xA82C,0xA82C}, {0xA880,0xA881}, {0xA8B4,0xA8C5}, {0xA8E0,0xA8F1}, 
  {0xA8FF,0xA8FF}, {0xA926,0xA92D}, {0xA947,0xA953}, {0xA980,0xA983}, {0xA9B3,0xA9C0}, {0xA9E5,0xA9E5}, 
  {0xAA29,0xAA36}, {0xAA43,0xAA43}, {0xAA4C,0xAA4D}, {0xAA7B,0xAA7D}, {0xAAB0,0xAAB0}, {0xAAB2,0xAAB4}, 
  {0xAAB7,0xAAB8}, {0xAABE,0xAABF}, {0xAAC1,0xAAC1}, {0xAAEB,0xAAEF}, {0xAAF5,0xAAF6}, {0xABE3,0xABEA}, 
  {0xABEC,0xABED}, {0xFB1E,0xFB1E}, {0xFE00,0xFE0F}, {0xFE20,0xFE2F}, {0x101FD,0x101FD}, {0x102E0,0x102E0}, 
  {0x10376,0x1037A}, {0x10A01,0x10A03}, {0x10A05,0x10A06}, {0x10A0C,0x10A0F}, {0x10A38,0x10A3A}, {0x10A3F,0x10A3F}, 
  {0x10AE5,0x10AE6}, {0x10D24,0x10D27}, {0x10EAB,0x10EAC}, {0x10EFD,0x10EFF}, {0x10F46,0x10F50}, {0x10F82,0x10F85}, 
  {0x11000,0x11002}, {0x11038,0x11046}, {0x11070,0x11070}, {0x11073,0x11074}, {0x1107F,0x11082}, {0x110B0,0x110BA}, 
  {0x110C2,0x110C2}, {0x11100,0x11102}, {0x11127,0x11134}, {0x11145,0x11146}, {0x11173,0x11173}, {0x11180,0x11182}, 
  {0x111B3,0x111C0}, {0x111C9,0x111CC}, {0x111CE,0x111CF}, {0x1122C,0x11237}, {0x1123E,0x1123E}, {0x11241,0x11241}, 
  {0x112DF,0x112EA}, {0x11300,0x11303}, {0x1133B,0x1133C}, {0x1133E,0x11344}, {0x11347,0x11348}, {0x1134B,0x1134D}, 
  {0x11357,0x11357}, {0x11362,0x11363}, {0x11366,0x1136C}, {0x11370,0x11374}, {0x11435,0x11446}, {0x1145E,0x1145E}, 
  {0x114B0,0x114C3}, {0x115AF,0x115B5}, {0x115B8,0x115C0}, {0x115DC,0x115DD}, {0x11630,0x11640}, {0x116AB,0x116B7}, 
  {0x1171D,0x1172B}, {0x1182C,0x1183A}, {0x11930,0x11935}, {0x11937,0x11938}, {0x1193B,0x1193E}, {0x11940,0x11940}, 
  {0x11942,0x11943}, {0x119D1,0x119D7}, {0x119DA,0x119E0}, {0x119E4,0x119E4}, {0x11A01,0x11A0A}, {0x11A33,0x11A39}, 
  {0x11A3B,0x11A3E}, {0x11A47,0x11A47}, {0x11A51,0x11A5B}, {0x11A8A,0x11A99}, {0x11C2F,0x11C36}, {0x11C38,0x11C3F}, 
  {0x11C92,0x11CA7}, {0x11CA9,0x11CB6}, {0x11D31,0x11D36}, {0x11D3A,0x11D3A}, {0x11D3C,0x11D3D}, {0x11D3F,0x11D45}, 
  {0x11D47,0x11D47}, {0x11D8A,0x11D8E}, {0x11D90,0x11D91}, {0x11D93,0x11D97}, {0x11EF3,0x11EF6}, {0x11F00,0x11F01}, 
  {0x11F03,0x11F03}, {0x11F34,0x11F3A}, {0x11F3E,0x11F42}, {0x13440,0x13440}, {0x13447,0x13455}, {0x16AF0,0x16AF4}, 
  {0x16B30,0x16B36}, {0x16F4F,0x16F4F}, {0x16F51,0x16F87}, {0x16F8F,0x16F92}, {0x16FE4,0x16FE4}, {0x16FF0,0x16FF1}, 
  {0x1BC9D,0x1BC9E}, {0x1CF00,0x1CF2D}, {0x1CF30,0x1CF46}, {0x1D165,0x1D169}, {0x1D16D,0x1D172}, {0x1D17B,0x1D182}, 
  {0x1D185,0x1D18B}, {0x1D1AA,0x1D1AD}, {0x1D242,0x1D244}, {0x1DA00,0x1DA36}, {0x1DA3B,0x1DA6C}, {0x1DA75,0x1DA75}, 
  {0x1DA84,0x1DA84}, {0x1DA9B,0x1DA9F}, {0x1DAA1,0x1DAAF}, {0x1E000,0x1E006}, {0x1E008,0x1E018}, {0x1E01B,0x1E021}, 
  {0x1E023,0x1E024}, {0x1E026,0x1E02A}, {0x1E08F,0x1E08F}, {0x1E130,0x1E136}, {0x1E2AE,0x1E2AE}, {0x1E2EC,0x1E2EF}, 
  {0x1E4EC,0x1E4EF}, {0x1E8D0,0x1E8D6}, {0x1E944,0x1E94A}, {0xE0100,0xE01EF}};
 return genLevelInRanges(c,kRanges,(int)(sizeof(kRanges)/sizeof(kRanges[0])));}
// Chu so thap phan Unicode (Nd) dan tu web/tai lieu: Arabic-Indic,
// Devanagari, Thai, fullwidth... chuan hoa ve ASCII theo gia tri.
inline int genLevelUnicodeDigit(int c){
 static const int kRuns[][3]={{0x30,0x39,0}, {0x660,0x669,0}, {0x6F0,0x6F9,0}, {0x7C0,0x7C9,0}, {0x966,0x96F,0}, 
  {0x9E6,0x9EF,0}, {0xA66,0xA6F,0}, {0xAE6,0xAEF,0}, {0xB66,0xB6F,0}, {0xBE6,0xBEF,0}, 
  {0xC66,0xC6F,0}, {0xCE6,0xCEF,0}, {0xD66,0xD6F,0}, {0xDE6,0xDEF,0}, {0xE50,0xE59,0}, 
  {0xED0,0xED9,0}, {0xF20,0xF29,0}, {0x1040,0x1049,0}, {0x1090,0x1099,0}, {0x17E0,0x17E9,0}, 
  {0x1810,0x1819,0}, {0x1946,0x194F,0}, {0x19D0,0x19D9,0}, {0x1A80,0x1A89,0}, {0x1A90,0x1A99,0}, 
  {0x1B50,0x1B59,0}, {0x1BB0,0x1BB9,0}, {0x1C40,0x1C49,0}, {0x1C50,0x1C59,0}, {0xA620,0xA629,0}, 
  {0xA8D0,0xA8D9,0}, {0xA900,0xA909,0}, {0xA9D0,0xA9D9,0}, {0xA9F0,0xA9F9,0}, {0xAA50,0xAA59,0}, 
  {0xABF0,0xABF9,0}, {0xFF10,0xFF19,0}, {0x104A0,0x104A9,0}, {0x10D30,0x10D39,0}, {0x11066,0x1106F,0}, 
  {0x110F0,0x110F9,0}, {0x11136,0x1113F,0}, {0x111D0,0x111D9,0}, {0x112F0,0x112F9,0}, {0x11450,0x11459,0}, 
  {0x114D0,0x114D9,0}, {0x11650,0x11659,0}, {0x116C0,0x116C9,0}, {0x11730,0x11739,0}, {0x118E0,0x118E9,0}, 
  {0x11950,0x11959,0}, {0x11C50,0x11C59,0}, {0x11D50,0x11D59,0}, {0x11DA0,0x11DA9,0}, {0x11F50,0x11F59,0}, 
  {0x16A60,0x16A69,0}, {0x16AC0,0x16AC9,0}, {0x16B50,0x16B59,0}, {0x1D7CE,0x1D7D7,0}, {0x1D7D8,0x1D7E1,0}, 
  {0x1D7E2,0x1D7EB,0}, {0x1D7EC,0x1D7F5,0}, {0x1D7F6,0x1D7FF,0}, {0x1E140,0x1E149,0}, {0x1E2F0,0x1E2F9,0}, 
  {0x1E4F0,0x1E4F9,0}, {0x1E950,0x1E959,0}, {0x1FBF0,0x1FBF9,0}};
 int lo=0,hi=(int)(sizeof(kRuns)/sizeof(kRuns[0]))-1;
 while(lo<=hi){int mid=(lo+hi)/2;
  if(c<kRuns[mid][0])hi=mid-1;
  else if(c>kRuns[mid][1])lo=mid+1;
  else return kRuns[mid][2]+(c-kRuns[mid][0]);}
 return -1;}
inline bool parseGenLevelDb(const juce::String& text,double& out){
 // Chan do dai tho truoc trim: chuoi hang MB toan khoang trang
 // truoc van bi trim quet/sao chep toan bo tren UI roi moi toi
 // tran 64 ky tu sau trim o duoi.
 if(text.length()>128)return false;
 // Dan tu tai lieu/web: dau tru/cong/thap phan Unicode, chu so
 // Nd, chu/so/dau fullwidth U+FF01..U+FF5E, khoang trang Unicode
 // (NBSP/ogham/en-em/narrow/medium/ideographic, tach dong/doan
 // U+2028/U+2029, tab/CR/LF/NEL) va ky tu format Cf/dau to hop
 // Mn/Me/Mc mo coi/sau so (bang day du o tren, gom U+0483,
 // Arabic Extended, Indic stress, accent Hebrew/Arabic vong
 // O-U) truoc day bi tu choi du muc doc ro rang. Chuan hoa ve
 // ASCII/bo format truoc khi parse, van chan ky tu la. Duyet
 // CharPointer mot luot O(n), khong index text[k] quet lai UTF-8.
 juce::String clean;
 for(auto p=text.getCharPointer();!p.isEmpty();){
  int c=(int)p.getAndAdvance();
  int digit=genLevelUnicodeDigit(c);
  if(digit>=0)clean+=juce::String::charToString('0'+digit);
  else if(c>=0xFF01&&c<=0xFF5E)clean+=juce::String::charToString(c-0xFEE0);
  else if(c==0x2212||(c>=0x2010&&c<=0x2015)||c==0xFE58||c==0xFE63
   ||c==0x207B||c==0x208B||c==0x2796)clean+="-";
  else if(c==0xFE62||c==0x207A||c==0x208A)clean+="+";
  else if(c==0x066B||c==0x2024||c==0xFE52||c==0x3002)clean+=".";
  else if(c==0x00A0||c==0x1680||(c>=0x2000&&c<=0x200A)
   ||c==0x2028||c==0x2029||c==0x202F||c==0x205F||c==0x3000
   ||c=='\t'||c=='\r'||c=='\n'||c==0x0B||c==0x0C||c==0x0085)clean+=" ";
  else if(genLevelIsFormatCf(c)||genLevelIsCombiningMark(c)
   ||c<0x20||(c>=0x7F&&c<=0x9F)
   ||c==0x115F||c==0x1160||c==0x2065||c==0x2800||c==0x3164
   ||c==0xFFA0||c==0xFFFC||c==0xFFFD
   ||(c>=0xFFF0&&c<=0xFFF8)||(c>=0xFDD0&&c<=0xFDEF)
   ||(c>=0xE0080&&c<=0xE00FF)
   ||(c<=0x10FFFF&&(c&0xFFFE)==0xFFFE)
   ||(c>=0xD800&&c<=0xDFFF)||c>0x10FFFF)continue;
  else clean+=juce::String::charToString((juce::juce_wchar)c);}
 // Khoang trang trong token muc ("- 48", "-48 dBFS", "d B F S"
 // sau khi khoang trang Unicode chuan hoa) khong doi gia tri:
 // bo het khoang trang truoc khi xet hau to/so; hai so dan nhau
 // "-48 -20" van bi chan o vong so vi dau tru thu hai.
 auto t=clean.removeCharacters(" ");
 if(t.isEmpty())return false;
 // Chuoi muc hop le rat ngan; chuoi khong lo (dan nham ca doan
 // van ban/so rat dai) tu choi de caller giu muc an toan, thay vi
 // quet/replace ca chuoi tren UI roi kep so duong khong lo ve
 // 0 dB (muc toi da) nhu vong J.
 if(t.length()>64)return false;
 // Hau to don vi dan tu UI/tai lieu: "dBFS" truoc "dB" (muc
 // Generator la dBFS), khong nhan hau to la khac.
 if(t.endsWithIgnoreCase("dBFS"))t=t.dropLastCharacters(4);
 else if(t.endsWithIgnoreCase("dB"))t=t.dropLastCharacters(2);
 if(t.isEmpty())return false;
 int i=0; if(i<t.length()&&(t[i]=='-'||t[i]=='+'))++i;
 bool hasDigit=false,dot=false;
 for(;i<t.length();++i){juce::juce_wchar c=t[i];
  if(c>='0'&&c<='9')hasDigit=true;
  else if((c=='.'||c==',')&&!dot)dot=true;
  else return false;}
 if(!hasDigit)return false;
 double v=t.replace(",",".").getDoubleValue();
 // Chuoi so trong tran 64 ky tu van co the tran double thanh
 // inf: kep ve bien muc nhu so huu han lon.
 if(!std::isfinite(v)){out=(t[0]=='-')?-60.0:0.0;return true;}
 out=clampGenLevelDb(v); return true;}
// Overload const char*: juce::String(const char*) chi nhan ASCII
// (tai lieu JUCE: byte >127 khong giai ma duoc), nen chuoi UTF-8
// dan tu tai lieu/config/selftest literal "\u221248,5" bi bien
// tung byte thanh codepoint U+0080..U+00FF truoc khi vao ban
// String o tren va bi tu choi o CI283/CI286 du bang Unicode day
// du. Caller const char* (literal, c_str()) phai giai ma UTF-8
// tuong minh qua CharPointer_UTF8; caller UI getText() van vao
// ban String Unicode that, khong doi hanh vi.
inline bool parseGenLevelDb(const char* text,double& out){
 if(text==nullptr)return false;
 return parseGenLevelDb(
  juce::String(juce::CharPointer_UTF8(text)),out);}
inline double genWarningCrestDb(double crest){return sanitizeCrestDb(crest);}
// PinkSweep (type 6): pink RMS=1 qua lowpass 1 cuc bam ft, he so co
// dinh 1,27 cu cho RMS dau luot thap ~4,4 dB va cuoi luot cao ~1,7 dB
// so nhan RMS (do mo phong seed 42, 48 kHz, cua so 1 s). Bu gain theo
// ft: 1,27*2,36/sqrt(ln(1+ft/3)) khop RMS tung giay trong ~0,8 dB,
// nhan RMS that dung muc dat thay vi thap dau luot.
inline double pinkSweepGain(double ft){
 // +inf kep ve dau cao 20 kHz nhu so huu han cuc lon, khong
 // roi ve gain dau thap 20 Hz; NaN/-inf ve 20 Hz.
 double f=std::isnan(ft)?20.0:juce::jlimit(20.0,20000.0,ft);
 return juce::jlimit(0.5,2.5,1.27*2.36/std::sqrt(std::log(1.0+f/3.0)));}
inline double genExpectedRmsDb(double req,double crest){
 return clampGenLevelDbForCrest(req,crest);} // RMS ky vong sau kep crest, moi loai ke ca PinkSweep da bu gain
// Square PolyBLEP: canh mem 1 mau moi canh lam RMS that thap
// hon muc dat theo dt=f/sr (RMS^2 ~ 1-2dt khi hai canh chua
// chong nhau; do: -20 dB dat cho -21,8 dB o 8 kHz/48 kHz va
// -26,3 dB o 20 kHz). Bu gain 1/sqrt(1-2dt), kep dt hieu dung
// 0,375 (gain toi da 2) vi vung canh chong nhau RMS roi cham
// hon cong thuc; do lech con lai <= ~0,9 dB o tan rat cao.
// Peak song PolyBLEP <=1 truoc bu nen crest khai cho cap muc
// la 20log10(gain): cap RMS theo crest nay giu peak <= -0,1.
inline double squarePolyBlepGain(double freqHz,double sr){
 double s=PinkNoise::sanitizeSampleRate(sr,48000.0);
 double f=juce::jmin(clampGenFreqHz(freqHz),0.45*s);
 double dt=juce::jlimit(0.0,0.375,f/s);
 return 1.0/std::sqrt(1.0-2.0*dt);}
inline double squareCrestDb(double freqHz,double sr){
 return 20.0*std::log10(squarePolyBlepGain(freqHz,sr));}
// Tan so quet log 20 Hz -> min(20 kHz, 0,45*sr) trong dung 10 s.
// Ban cu quet 20->20k roi kep 0,45*sr: sr 8 kHz cham tran 3,6 kHz
// o giay 7,5 va dung yen tan so tran 2,5 s cuoi (do: 3600 diem qua
// 0 trong giay cuoi), khong con la quet log va don nang luong o
// tan so tran. Chia lai thang log theo tran Nyquist thuc dung.
inline double sweepFreqHz(double sweepT,double sr){
 // Sr loi (NaN/inf/<=0/ngoai 8..384k) ve 48k nhu sanitize cua
 // PinkNoise: truoc day sr am cho pow(so am, phan so)=NaN, sr=0
 // cho tan so 0, helper cong khai khong duoc tra NaN/0.
 double end=juce::jmin(20000.0,
     0.45*PinkNoise::sanitizeSampleRate(sr,48000.0));
 // sweepT=+inf la da qua cuoi luot (10 s), khong phai dau luot;
 // NaN/-inf ve 0.
 double t=std::isnan(sweepT)?0.0:juce::jlimit(0.0,10.0,sweepT);
 return 20.0*std::pow(end/20.0,t/10.0);}
struct Generator {
    // Mac dinh -48 dBFS va tat: khong tu phat, khong hop canh bao dB.
    std::atomic<int> type{0};
    std::atomic<double> freq{1000}, levelDb{-48};
    std::atomic<bool> on{false}, sweepDone{false};
    double phase=0, phase7k=0, sweepT=0, bpLow=0, bpBand=0, lpPink=0;
    PinkNoise pink{42};
    // AGC chuan hoa RMS Pink ve 1.0 truoc khi nhan muc RMS dBFS o UI.
    // Pink tho RMS ~0,189 @44,1k / ~0,182 @48k / ~0,136 @96k (he so
    // theo sr trong PinkNoise.h). Khoi tao uoc luong/gain theo 0,19,
    // sau do do RMS truot (tau 250ms) va chinh gain mem (tau 100ms)
    // theo mau that, kep gain 2..12 (du cho 1/0,136=7,4 o 96 kHz).
    // Tau du dai de khong dieu bien bien do theo dao dong tan so thap.
    double pinkMsEst=0.19*0.19, pinkAgcGain=1.0/0.19, pinkAgcSr=0; bool prevWantOn=false;
    double normalizedPink(double sr){
        // Doi sr thiet bi (48k->96k): RMS tho doi 0,182->0,136, AGC
        // cu lam muc tut ~2,5dB trong tau 100ms. Khoi tao lai uoc
        // luong theo approxRawRms(sr) ngay mau dau o sr moi.
        // sr jitter duoi 1 Hz (driver bao 47999,6/48000,4) khong
        // phai doi thiet bi: reset AGC moi mau lam muc nhay lien tuc.
        if(std::abs(pinkAgcSr-sr)>1.0){ pinkAgcSr=sr;
            double r=PinkNoise::approxRawRms(sr);
            pinkMsEst=r*r; pinkAgcGain=1.0/r; }
        double raw=pink.next(sr); // sr that -> he so Kellet theo sr
        if(!std::isfinite(raw)) raw=0;
        if(!std::isfinite(pinkMsEst)||pinkMsEst<=0) pinkMsEst=0.19*0.19;
        if(!std::isfinite(pinkAgcGain)) pinkAgcGain=1.0/0.19;
        double aMs=1.0-std::exp(-1.0/(sr*0.250));
        pinkMsEst+=aMs*(raw*raw-pinkMsEst);
        double target=juce::jlimit(2.0,12.0,
            1.0/std::sqrt(juce::jmax(1e-12,pinkMsEst)));
        double aGain=1.0-std::exp(-1.0/(sr*0.100));
        pinkAgcGain+=aGain*(target-pinkAgcGain);
        double out=raw*pinkAgcGain; // RMS ~1.0
        return std::isfinite(out)?out:0.0;
    }
    uint32_t rng=22222;
    // WAV snapshot bat bien, cong bo nguyen tu hai o (double-buffer):
    // thread dieu khien ghi o khong active roi store wavActive
    // (release); callback load wavActive (acquire), tang wavInUse[o],
    // kiem tra lai wavActive van la o do roi moi copy shared_ptr.
    // Thread dieu khien chi ghi de mot o khi wavInUse[o]==0 (cho bang
    // yield tren thread UI, khong bao gio cho trong callback), nen
    // shared_ptr trong o khong bi ghi de trong luc callback copy, va
    // ban copy local giu du lieu song suot mau dang phat ke ca khi
    // WAV moi duoc nap giua chung. Khong khoa trong callback, khong
    // cap phat trong callback (copy shared_ptr chi tang refcount).
    struct WavData{std::vector<float> samples;double rate=48000;
                   double crestDb=kPinkCrestDb;double norm=1;uint64_t gen=0;
                   bool silent=false;}; // RMS=0: im lang that du co file
    std::shared_ptr<const WavData> wavSlots[2];
    std::atomic<int> wavActive{-1};
    mutable std::atomic<int> wavInUse[2]{{0},{0}};
    std::atomic<size_t> wavPos{0};
    std::atomic<uint64_t> wavGen{0},epoch{0},sweepDoneEpoch{0};
    std::atomic<bool> audibleAtomic{false}; std::atomic<double> cachedCrest{kPinkCrestDb};
    std::atomic<uint64_t> clippedSamples{0};
    std::atomic<bool> crestCappedAtomic{false};
    double wavPosLocal=0; uint64_t wavSeenGen=0; // chi thread phat
    const WavData* wavSeenPtr=nullptr; // danh tinh snapshot dang phat
    // Fade bat/tat/doi loai/doi muc (vong E): truoc chi Sweep/PinkSweep
    // co fade 0,1s, cac loai con lai bat/tat/doi loai click cung.
    // fadeGain ramp tuyen tinh 10 ms; doi loai khi dang nghe thi fade
    // xuong bang loai cu roi moi chuyen loai moi va fade len.
    // smoothLevelDb lam mem doi muc (tau 10 ms) tranh nhay bien do.
    double fadeGain=0, smoothLevelDb=-48; int activeType=-1;
    bool audible() const {return audibleAtomic.load();}
    double activeCachedCrestDb() const {return cachedCrest.load();}
    bool levelCappedByCrest() const {return crestCappedAtomic.load();}
    std::shared_ptr<const WavData> acquireWav() const {
        for(;;){
            int idx=wavActive.load(std::memory_order_acquire);
            if(idx<0) return nullptr;
            wavInUse[idx].fetch_add(1,std::memory_order_acq_rel);
            if(wavActive.load(std::memory_order_acquire)==idx){
                auto snap=wavSlots[idx];
                wavInUse[idx].fetch_sub(1,std::memory_order_acq_rel);
                return snap;
            }
            wavInUse[idx].fetch_sub(1,std::memory_order_acq_rel);
        }
    }
    void publishWavRaw(std::shared_ptr<const WavData> w){
        int cur=wavActive.load(std::memory_order_acquire);
        int target=(cur==0)?1:0;
        while(wavInUse[target].load(std::memory_order_acquire)>0)
            std::this_thread::yield(); // chi thread dieu khien cho
        wavSlots[target]=std::move(w);
        wavActive.store(target,std::memory_order_release);
        wavGen.fetch_add(1,std::memory_order_acq_rel);
    }
    // Dung WavData chuan tu mau tho: kep mau +-4, do peak/RMS
    // that, suy crest/norm/silent. Dung chung setWavData va
    // sanitize snapshot khoi phuc/cong bo tu ngoai.
    static std::shared_ptr<const WavData> buildWavData(
            std::vector<float> s,double rate,uint64_t gen){
        auto w=std::make_shared<WavData>();
        for(auto& v:s) // mau NaN/inf -> 0, kep cuc tri tranh tran ms
            v=std::isfinite(v)?juce::jlimit(-4.0f,4.0f,v):0.0f;
        w->samples=std::move(s);
        w->rate=PinkNoise::sanitizeSampleRate(rate,48000.0);
        double peak=0,ms=0;
        for(float v:w->samples){peak=std::max(peak,(double)std::abs(v));ms+=(double)v*v;}
        double rms=w->samples.empty()?0:std::sqrt(ms/(double)w->samples.size());
        // Crest that cua file (peak/RMS), khong gia dinh 12 dB.
        // Tran 120 dB (khong phai 60): file xung rat thua crest
        // >60 dB, kep crest 60 lam cap RMS cao hon that va mau
        // peak bi kep cung 0,99. Norm khong kep 1e12 nua: file
        // RMS 1e-20 truoc chuan hoa thieu 160 dB, phat -180 dBFS
        // ma audible bao dang phat. Norm double toi 1e60 van
        // huu han, crest cap trong next() giu peak <= -0,1 vi
        // peak*norm=10^(crest/20) theo cung mau da do.
        w->crestDb=(peak>0&&rms>0)?juce::jlimit(0.0,120.0,20*std::log10(peak/rms))
                                  :kPinkCrestDb;
        w->norm=rms>0?juce::jlimit(0.0,1e60,1.0/rms):1.0;
        w->silent=!(rms>0);
        w->gen=gen;
        return w;
    }
    // Cong bo snapshot tu ngoai (restore/publish thang): khong
    // tin norm/crest/silent/mau khai san. Snapshot thu cong
    // mau 1e30 norm 1 truoc phat kep cung 0,99 moi mau (no
    // tieng), norm 1e-300 thi im lang ma audible bao dang
    // phat. Dung lai ban chuan tu mau (giu rate/gen), snapshot
    // lay tu wavSnapshot() dung lai cho ket qua nhu cu.
    void publishWav(std::shared_ptr<const WavData> w){
        if(!w){publishWavRaw(nullptr);return;}
        // Snapshot dang active (lay tu wavSnapshot) da chuan:
        // cong bo lai nguyen ban, khong dung lai/khong phat lai
        // tu dau file.
        if(w==acquireWav()){publishWavRaw(std::move(w));return;}
        publishWavRaw(buildWavData(w->samples,w->rate,w->gen));
    }
    std::shared_ptr<const WavData> wavSnapshot() const {return acquireWav();}
    // Khong ghi de cachedCrest dang phat/fade, callback next cap nhat.
    void restoreWavSnapshot(std::shared_ptr<const WavData> w){publishWav(std::move(w));}
    void setWavData(std::vector<float> s,double rate){
        publishWavRaw(buildWavData(std::move(s),rate,
            wavGen.load(std::memory_order_acquire)+1));
    }
    void reset(){phase=0;phase7k=0;sweepT=0;bpLow=bpBand=lpPink=0;pink.reset(42);
        pinkMsEst=0.19*0.19;pinkAgcGain=1.0/0.19;
        rng=22222;wavPos=0;wavPosLocal=0;wavSeenGen=0;wavSeenPtr=nullptr;
        sweepDone=false;
        fadeGain=0;smoothLevelDb=-48;activeType=-1;pinkAgcSr=0;prevWantOn=false;
        clippedSamples=0;crestCappedAtomic=false;audibleAtomic=false;
        cachedCrest=kPinkCrestDb;}
    static double crestDb(int t){ // peak-RMS, gia dinh headroom (xem kPinkCrestDb)
        switch(clampGenType(t)){
            case 1:return 4.77;              // white bi chan sqrt(3): chinh xac
            case 2:return 3.01;case 3:return 0.0;case 4:return 3.01;
            case 7:return 4.69;              // SMPTE 4:1: 5/sqrt(8,5)
            default:return kPinkCrestDb;} }  // Pink/PinkSweep/WAV-chua-nap
    // Crest that theo tan so/sr: Square PolyBLEP crest tang
    // theo f/sr (bu gain vong O), SMPTE sr thap bo thanh 7k
    // nen crest la sine 3,01 thay 4,69. UI/Trim/canh bao truoc
    // khi phat phai dung ban nay; crestForType(t) khong sr chi
    // la crest danh nghia (Square 0 dB o tan thap).
    static double crestDb(int t,double freqHz,double sr){
        int ct=clampGenType(t);
        if(ct==3) return squareCrestDb(freqHz,sr);
        if(ct==7&&std::isfinite(sr)&&sr>=8000.0&&sr<=384000.0
           &&7000.0>0.45*sr) return 3.01;
        return crestDb(ct);
    }
    double crestForType(int t) const {
        int ct=clampGenType(t);
        if(ct==5){ auto w=acquireWav();
                   return w?sanitizeCrestDb(w->crestDb):kPinkCrestDb; }
        return crestDb(ct);
    }
    double crestForType(int t,double freqHz,double sr) const {
        int ct=clampGenType(t);
        if(ct==5) return crestForType(ct);
        return crestDb(ct,freqHz,sr);
    }
    float next(double sr){
        bool wantOn=on.load();
        if(!wantOn&&fadeGain<=0.0){prevWantOn=false;audibleAtomic=false;crestCappedAtomic=false;return 0.0f;}
        // Bien callback tu sanitize: sr/level/freq/type ghi tu ngoai
        // (settings hong, snapshot cu) khong duoc lam mau NaN/inf lot
        // ra DAC/meter/FFT, va sr sai khong duoc dau doc pha/AGC.
        // Kiem sr truoc moi thay doi trang thai ke ca bat lai quet.
        if(!std::isfinite(sr)||sr<8000.0||sr>384000.0){
            // Sr loi la im lang that: xoa fade de khi sr dung tro
            // lai phai fade len tu 0, khong phat tiep duoi fade cu
            // sau mot khoang mat tieng (dac biet khi da tat on).
            fadeGain=0;audibleAtomic=false;crestCappedAtomic=false;
            return 0.0f; } // khong tien pha/quet/AGC
        // Bat lai Sweep/PinkSweep sau khi het luot: het luot next()
        // tu tat on, nen on=true khi sweepDone chi co the la caller
        // bat lai. Khong dua vao canh len prevWantOn: canh bi nuot
        // neu lan bat lai dau tien trung sr loi (return som) thi
        // luot moi khong bao gio chay. Chi khi loai dang active
        // dung la loai quet; doi loai sang quet xu ly o duoi.
        if(wantOn&&sweepDone&&sweepT>=10.0
           &&(clampGenType(type.load())==4||clampGenType(type.load())==6)
           &&(activeType<0||activeType==clampGenType(type.load()))){
            sweepT=0;sweepDone=false;activeType=clampGenType(type.load());
            phase=0;lpPink=0; } // luot moi khong mang pha/lowpass luot cu
        prevWantOn=wantOn;
        int wantType=clampGenType(type.load());
        if(activeType<0) activeType=wantType;
        // Het luot quet ma caller da doi loai: chuyen thang loai
        // moi. Khong xu ly o day thi case quet cu o duoi tu tat on
        // va nuot yeu cau doi loai o mau cuoi luot.
        if(wantOn&&wantType!=activeType
           &&(activeType==4||activeType==6)&&sweepT>=10.0){
            activeType=wantType; fadeGain=0;
            if(activeType==4||activeType==6){
                sweepT=0;sweepDone=false;phase=0;lpPink=0; } }
        // Doi loai khi dang nghe: giu loai cu fade xuong het moi chuyen
        bool switching=wantOn&&wantType!=activeType&&fadeGain>0.001;
        if(wantOn&&wantType!=activeType&&!switching){
            activeType=wantType;
            if(activeType==4||activeType==6){sweepT=0;sweepDone=false;phase=0;lpPink=0;} }
        int t=activeType;
        double level=clampGenLevelDb(levelDb.load()); // non-finite -> -48
        double f=juce::jmin(clampGenFreqHz(freq.load()),0.45*sr);
        if(!std::isfinite(phase)) phase=0;
        if(!std::isfinite(phase7k)) phase7k=0;
        if(!std::isfinite(sweepT)) sweepT=(t==4||t==6)?10.0:0.0;
        if(!std::isfinite(lpPink)) lpPink=0;
        if(!std::isfinite(bpLow)) bpLow=0;
        if(!std::isfinite(bpBand)) bpBand=0;
        std::shared_ptr<const WavData> wav;
        // Crest that theo f/sr nhu crestForType(t,f,sr) phia
        // UI/Trim: Square PolyBLEP tang theo f/sr, SMPTE sr
        // thap bo thanh 7k crest 3,01. Ban vong P next() van
        // cap SMPTE sr thap theo 4,69 danh nghia: muc -3,5 dB
        // o 8 kHz bi kep ve -4,79 va co capped bat du peak
        // that chi -0,49 dBFS, lech so UI bao truoc khi phat.
        double crest=crestDb(t,f,sr);
        if(t==5){ wav=acquireWav();
                  if(wav) crest=sanitizeCrestDb(wav->crestDb); }
        cachedCrest=crest;
        // WAV chua nap/rong/im lang (RMS=0, ke ca file toan mau
        // NaN da sanitize ve 0) la im lang that: fade ve 0 thay
        // vi fade len 1 roi case 5 tru nguoc moi mau (net fade
        // dung yen, audible bao dang phat du khong co tieng; khi
        // tat thi fade bi tru hai lan moi mau, tat nhanh gap doi).
        bool wavSilent=(t==5&&(!wav||wav->samples.empty()||wav->silent
            ||!(wav->norm>0.0))); // snapshot thu cong norm<=0/NaN: im lang that
        // Tran headroom trung thuc: RMS hieu dung khong vuot
        // -0,1-crest dBFS ke ca khi caller ghi thang levelDb cao
        // (AudioEngine da kep cung cong thuc nay, kep lai la idempotent).
        double capDb=-0.1-crest;
        // Dang fade tat van nghe thay muc bi kep crest: co bao
        // khong duoc tat ngay khi wantOn=false trong luc fade.
        crestCappedAtomic=!wavSilent&&(wantOn||fadeGain>0.001)&&level>capDb+0.01;
        double targetDb=juce::jmin(level,capDb);
        // CI283: bat tu im lang (fadeGain=0) thi muc mem phai
        // snap thang targetDb: truoc day smoothLevelDb khoi dau
        // -48 va hoi phuc tau 10ms trong mien dB, do RMS cua so
        // ngan sau khi bat (Pink/White theo moc) thap hon muc
        // dat nhieu dB du AGC/RMS chuan hoa dung. Fade 10ms o
        // duoi van chong click; doi muc khi dang phat van mem.
        if(wantOn&&fadeGain<=0.0) smoothLevelDb=targetDb;
        if(!std::isfinite(smoothLevelDb)) smoothLevelDb=-48;
        if(!std::isfinite(fadeGain)) fadeGain=0;
        double aLv=1.0-std::exp(-1.0/(sr*0.010));
        smoothLevelDb+=(targetDb-smoothLevelDb)*aLv;
        // Doi sang loai crest cao hon: muc mem cu co the vuot tran
        // peak vai ms. Kep ngay xuong capDb (chi keo xuong, khong
        // keo len) de peak ky vong khong vuot -0,1 dBFS.
        if(smoothLevelDb>capDb) smoothLevelDb=capDb;
        double rms=std::pow(10.0,smoothLevelDb/20.0);
        double fadeTarget=(wantOn&&!switching&&!wavSilent)?1.0:0.0;
        double step=1.0/(0.010*sr); // fade 10 ms
        fadeGain=juce::jlimit(0.0,1.0,
            fadeGain+juce::jlimit(-step,step,fadeTarget-fadeGain));
        audibleAtomic=fadeGain>0.0||wantOn;
        double s=0;
        const double twoPi=6.283185307179586;
        switch(t){
        case 0: s=normalizedPink(sr); break;               // AGC RMS=1
        case 1: rng=rng*1664525u+1013904223u;
                s=((rng>>8)/16777216.0*2.0-1.0)*1.7320508; break; // white RMS=1
        case 2: s=std::sin(phase)*1.41421356; phase+=twoPi*f/sr; break;
        case 3: { // Square PolyBLEP: song vuong cung alias manh o f cao,
                  // BLEP lam mem canh 1 mau, RMS/peak van ~1
                  double ph=std::fmod(phase,twoPi)/twoPi; if(ph<0)ph+=1.0;
                  double dt=f/sr; s=ph<0.5?1.0:-1.0;
                  auto blep=[dt](double t){ if(t<dt){t/=dt;return t+t-t*t-1.0;}
                      if(t>1.0-dt){t=(t-1.0)/dt;return t*t+t+t+1.0;} return 0.0; };
                  s+=blep(ph)-blep(std::fmod(ph+0.5,1.0));
                  s*=squarePolyBlepGain(f,sr); // bu RMS canh mem
                  phase+=twoPi*f/sr; break; }
        case 4: { // log sweep 20->20k, 10s, pha tich phan dung
                  if(sweepT>=10.0){on=false;prevWantOn=false;sweepDone=true;sweepDoneEpoch=epoch.load();fadeGain=0;audibleAtomic=false;return 0.0f;}
                  double ft=sweepFreqHz(sweepT,sr);
                  s=std::sin(phase)*1.41421356*juce::jmin(1.0,juce::jmin(sweepT/0.1,(10.0-sweepT)/0.1)); phase+=twoPi*ft/sr; sweepT+=1.0/sr; break; }
        case 5: { if(wavSilent){audibleAtomic=fadeGain>0;return 0.0f;}
                  // Restore snapshot cu co the trung gen voi ban
                  // dang phat (gen chi tang khi nap moi): so danh
                  // tinh con tro, doi snapshot la phat tu dau file.
                  if(wav.get()!=wavSeenPtr||wav->gen!=wavSeenGen){
                      wavSeenPtr=wav.get();wavSeenGen=wav->gen;wavPosLocal=0;}
                  // Resample tuyen tinh theo rate file -> sr phat
                  // (ban cu bo qua wavRate, file 44,1k phat o 48k sai
                  // cao do/toc do). Noi suy tuyen tinh: ha mau co the
                  // alias, ghi ro o NOTES, khong phai resampler chuan.
                  double rate=PinkNoise::sanitizeSampleRate(wav->rate,sr);
                  double norm=std::isfinite(wav->norm)
                      ?juce::jlimit(0.0,1e60,wav->norm):1.0;
                  const size_t n=wav->samples.size();
                  if(!std::isfinite(wavPosLocal)||wavPosLocal<0) wavPosLocal=0;
                  double pos=std::fmod(wavPosLocal,(double)n);
                  size_t i0=(size_t)pos; double frac=pos-(double)i0;
                  double s0=wav->samples[i0];
                  double s1=wav->samples[(i0+1)%n];
                  if(!std::isfinite(s0)) s0=0;
                  if(!std::isfinite(s1)) s1=0;
                  s=(s0+(s1-s0)*frac)*norm; // chuan hoa RMS file ve muc UI
                  // Wrap ngay: file ngan + rate file >> sr phat
                  // (10 mau 384k phat 8k, buoc 48 mau) truoc de
                  // wavPosLocal/wavPos vuot do dai file (48>10),
                  // UI doc vi tri/tien do ngoai file.
                  wavPosLocal=std::fmod(pos+rate/sr,(double)n);
                  wavPos.store((size_t)wavPosLocal,std::memory_order_relaxed);
                  break; }
        case 6: { // quet nhieu hong: pink qua lowpass 1 cuc bam fr, fade 0.1s
                  if(sweepT>=10.0){on=false;prevWantOn=false;sweepDone=true;sweepDoneEpoch=epoch.load();fadeGain=0;audibleAtomic=false;return 0.0f;}
                  double ft=sweepFreqHz(sweepT,sr);
                  double a=1.0-std::exp(-twoPi*ft/sr);
                  lpPink+=a*(normalizedPink(sr)-lpPink);
                  s=lpPink*pinkSweepGain(ft)*juce::jmin(1.0,juce::jmin(sweepT/0.1,(10.0-sweepT)/0.1)); sweepT+=1.0/sr; break; }
        case 7: { // SMPTE 60Hz:7kHz 4:1, RMS=1; pha 7k rieng de viec
                  // wrap pha 60Hz khong lam nhay pha 7k (ti so khong nguyen)
                  double a=std::sin(phase);
                  // sr thap (<~15,6k): 7kHz vuot 0,45*sr, phat thang
                  // se alias thanh tan so gia. Bo thanh 7k, chuan hoa
                  // lai RMS=1 bang 60Hz don (crest 3,01 thay 4,69,
                  // tran cap o tren dung crestDb(t,f,sr) nay).
                  if(7000.0<=0.45*sr){ double b=std::sin(phase7k);
                      s=(4.0*a+b)/std::sqrt((16.0+1.0)/2.0); }
                  else s=a*1.41421356;
                  phase+=twoPi*60.0/sr; phase7k+=twoPi*7000.0/sr; break; }
        default: s=0;
        }
        if(phase>twoPi*1000) phase=std::fmod(phase,twoPi);
        if(phase7k>twoPi*1000) phase7k=std::fmod(phase7k,twoPi);
        double out=s*rms*fadeGain;
        if(!std::isfinite(out)) return 0.0f;
        if(out>0.99){clippedSamples.fetch_add(1,std::memory_order_relaxed);out=0.99;}
        else if(out<-0.99){clippedSamples.fetch_add(1,std::memory_order_relaxed);out=-0.99;}
        return (float)out;
    }
};
// CI283: phep toan bang TF (trace) trong mien phuc. Magnitude
// ghi dB, phase do; tong/hieu la cong/tru vector phuc (khong cong
// dB truc tiep), tich/thuong cong/tru dB va phase, phase wrap ve
// (-180,180]. Mono = trung binh cong suat magnitude + phase vector
// trung binh; L/R = chenh magnitude/phase giua hai kenh. Dau vao
// khong huu han cho ket qua NaN ro rang, khong bia so 0.
struct TfTracePoint{double magDb=std::numeric_limits<double>::quiet_NaN();
                    double phaseDeg=std::numeric_limits<double>::quiet_NaN();};
inline double wrapPhaseDeg(double deg){
 if(!std::isfinite(deg)) return std::numeric_limits<double>::quiet_NaN();
 double w=std::fmod(deg+180.0,360.0); if(w<=0.0) w+=360.0; return w-180.0;}
inline TfTracePoint tfFromComplex(double re,double im){
 if(!std::isfinite(re)||!std::isfinite(im)) return {};
 double m=std::hypot(re,im);
 if(!(m>0.0)) return {-std::numeric_limits<double>::infinity(),0.0};
 return {20.0*std::log10(m),wrapPhaseDeg(std::atan2(im,re)*180.0/3.141592653589793)};}
inline void tfToComplex(const TfTracePoint& a,double& re,double& im){
 double m=std::pow(10.0,a.magDb/20.0),r=a.phaseDeg*3.141592653589793/180.0;
 re=m*std::cos(r); im=m*std::sin(r);}
inline bool tfPointValid(const TfTracePoint& a){
 return std::isfinite(a.magDb)&&std::isfinite(a.phaseDeg);}
inline TfTracePoint tfTraceAdd(const TfTracePoint& a,const TfTracePoint& b){
 if(!tfPointValid(a)||!tfPointValid(b)) return {};
 double ar,ai,br,bi; tfToComplex(a,ar,ai); tfToComplex(b,br,bi);
 return tfFromComplex(ar+br,ai+bi);}
inline TfTracePoint tfTraceSub(const TfTracePoint& a,const TfTracePoint& b){
 if(!tfPointValid(a)||!tfPointValid(b)) return {};
 double ar,ai,br,bi; tfToComplex(a,ar,ai); tfToComplex(b,br,bi);
 return tfFromComplex(ar-br,ai-bi);}
inline TfTracePoint tfTraceMul(const TfTracePoint& a,const TfTracePoint& b){
 if(!tfPointValid(a)||!tfPointValid(b)) return {};
 return {a.magDb+b.magDb,wrapPhaseDeg(a.phaseDeg+b.phaseDeg)};}
inline TfTracePoint tfTraceDiv(const TfTracePoint& a,const TfTracePoint& b){
 if(!tfPointValid(a)||!tfPointValid(b)) return {};
 return {a.magDb-b.magDb,wrapPhaseDeg(a.phaseDeg-b.phaseDeg)};}
inline TfTracePoint tfTraceMono(const TfTracePoint& a,const TfTracePoint& b){
 if(!tfPointValid(a)||!tfPointValid(b)) return {};
 double mag=10.0*std::log10((std::pow(10.0,a.magDb/10.0)
     +std::pow(10.0,b.magDb/10.0))*0.5);
 TfTracePoint v=tfTraceAdd(a,b);
 return {mag,v.phaseDeg};}
inline TfTracePoint tfTraceLR(const TfTracePoint& l,const TfTracePoint& r){
 return tfTraceDiv(l,r);} // chenh L so R: dB va phase
struct SplMeter {
    int weight=1;          // 0 Z,1 A,2 C
    bool fast=true;        // Fast 125ms, Slow 1s
    double calOffset=0;    // cong that vao moi so doc
    double current=-120, leqEnergy=0; long leqCount=0;
    // Leq/histogram trong so theo dt that (giay), khong dem so lan
    // update: leqEnergy = sum(10^(inst/10) * dt), leqTimeSec = sum(dt)
    // cua cac frame hop le, khong clip, khong gap. Frame NaN/dt sai/
    // clip/gap khong cong gia vao Leq/L10/L50/L90 (dem rieng ben duoi).
    double leqTimeSec=0;
    double lmax=-120, lmin=999;
    // Histogram -200..200 dB buoc 1 dB, khop mien inst kep
    // -200..200: ban cu -120..120 kep L10/L50/L90 o +-120 du
    // current/Lmax/Lmin/Leq da dung muc that ngoai dai (vong J
    // current -130 nhung L50 van -120).
    std::array<long,401> hist{};    // dem update
    std::array<double,401> histSec{}; // thoi gian (giay) moi bin
    long rejectedUpdates=0, gapUpdates=0, clippedUpdates=0, skippedBands=0;
    std::vector<juce::String> log;
    bool hasCurrent=false; // false: current/lmax/lmin la sentinel, chua do
    int lastWeight=1; bool lastFast=true; double lastCalOffset=0;
    void reset(){current=-120;leqEnergy=0;leqCount=0;leqTimeSec=0;
        lmax=-120;lmin=999;hist.fill(0);histSec.fill(0);log.clear();
        rejectedUpdates=gapUpdates=clippedUpdates=skippedBands=0;
        hasCurrent=false;lastWeight=juce::jlimit(0,2,weight);
        lastFast=fast;lastCalOffset=calOffset;}
    // Doi Weight/Cal giua phien: Leq/histogram cu thuoc thang do
    // khac, cong tiep roi ghi nhan thang moi la tron so. Reset
    // thong ke o update hop le ke tiep (truong public gan thang
    // tu UI nen phai tu phat hien o day). Doi Fast/Slow: Leq
    // khong phu thuoc time weighting nen giu, chi reset
    // current/Lmax/Lmin/histogram von theo Fast/Slow cu.
    void applyConfigChange(){
        int w=juce::jlimit(0,2,weight); weight=w;
        // Cal sai (NaN/|cal|>200) bi update() tu choi: khong reset
        // thong ke dang co vi mot gia tri cau hinh hong chua dung.
        bool calValid=std::isfinite(calOffset)&&std::abs(calOffset)<=200.0;
        if(w!=lastWeight||(calValid&&calOffset!=lastCalOffset)){
            current=-120;leqEnergy=0;leqCount=0;leqTimeSec=0;
            lmax=-120;lmin=999;hist.fill(0);histSec.fill(0);
            hasCurrent=false;
        }else if(fast!=lastFast){
            current=-120;lmax=-120;lmin=999;
            hist.fill(0);histSec.fill(0);hasCurrent=false;
        }
        lastWeight=w;lastFast=fast;
        if(calValid)lastCalOffset=calOffset;
    }
    // bandDb/centerHz tu SpectrumFrame; weightDb(hz) do noi goi cap.
    // dtSec la thoi luong that frame nay dai dien. dtSec>2s coi la
    // gap (mat frame/nghi): chi bat lai current, khong cong ca khoang
    // gap vao Leq/histogram o muc inst. clipped=true (dau vao clip,
    // muc doc thap hon that): khong cap nhat current/Lmax/Lmin/
    // Leq/histogram. valid=false/dt=0: giu nguyen moi so.
    // Noi goi (Main/AudioEngine) phai truyen dt that va co clip that;
    // truyen dt co dinh 0,05 khi frame thua/day hon la cong gia.
    template<typename W>
    void update(const std::vector<double>& bandDb,const std::vector<double>& hz,
                double dtSec,W weightDb,bool clipped=false,bool valid=true){
        // dt=0 (pause/demo/tick trung): giu nguyen moi so, khong
        // tinh rejected, khong cong Leq/histogram.
        if(dtSec==0.0) return;
        if(!valid||bandDb.empty()||hz.empty()
           ||!std::isfinite(dtSec)||dtSec<0.0
           ||!std::isfinite(calOffset)||std::abs(calOffset)>200.0){
            ++rejectedUpdates; return; }
        // Frame clip: muc doc thap hon that, KHONG cap nhat
        // current/Lmax/Lmin/Leq/histogram; chi dem clippedUpdates.
        if(clipped){ ++clippedUpdates; return; }
        double e=0; long used=0;
        size_t n=juce::jmin(bandDb.size(),hz.size());
        skippedBands+=(long)(juce::jmax(bandDb.size(),hz.size())-n);
        for(size_t i=0;i<n;++i){
            double b=bandDb[i], f=hz[i];
            if(!std::isfinite(b)||!std::isfinite(f)||f<=0.0
               ||b<-300.0||b>200.0){ ++skippedBands; continue; }
            double w=weightDb(f);
            if(!std::isfinite(w)){ ++skippedBands; continue; }
            double term=b+w;
            if(term<-300.0||term>220.0){ ++skippedBands; continue; }
            e+=std::pow(10.0,term/10.0); ++used;
        }
        if(!used||!std::isfinite(e)||e<=0.0){ ++rejectedUpdates; return; }
        // Chi reset thong ke khi frame that su duoc chap nhan:
        // doi Weight/Cal/Fast roi gap frame dt=0/clip/hong truoc
        // day xoa Leq/histogram ngay du chua co frame moi nao
        // theo thang do moi (comment applyConfigChange von ghi
        // reset o update hop le ke tiep).
        applyConfigChange();
        double inst=10.0*std::log10(e)+calOffset;
        if(!std::isfinite(inst)){ ++rejectedUpdates; return; }
        inst=juce::jlimit(-200.0,200.0,inst);
        bool gap=dtSec>2.0;
        if(gap||!hasCurrent||!std::isfinite(current)) current=inst; // -120 la sentinel chua do, khong phai san muc do that
        else { double tau=fast?0.125:1.0;
               double a=1.0-std::exp(-dtSec/tau);
               double ec=std::pow(10.0,current/10.0);
               ec+=(std::pow(10.0,inst/10.0)-ec)*a;
               current=10.0*std::log10(juce::jmax(1e-30,ec)); } // san 1e-12 keo muc <-120 ve -120 gia
        if(!std::isfinite(current)) current=inst;
        if(!hasCurrent){lmax=current;lmin=current;}
        else {lmax=juce::jmax(lmax,current);lmin=juce::jmin(lmin,current);}
        hasCurrent=true;
        if(gap){ ++gapUpdates; return; }        // khong cong gap
        leqEnergy+=std::pow(10.0,inst/10.0)*dtSec;
        leqTimeSec+=dtSec; ++leqCount;
        // Do dai han muc cao: leqEnergy tran double sau nhieu ngay.
        // Chia ca tu/mau 1e100 giu nguyen Leq, histSec khong doi.
        if(leqEnergy>1e250){leqEnergy*=1e-100;leqTimeSec*=1e-100;}
        int bin=juce::jlimit(0,400,(int)std::lround(
            juce::jlimit(-200.0,200.0,current))+200);
        hist[(size_t)bin]++; histSec[(size_t)bin]+=dtSec;
    }
    double leq() const {
        return (leqTimeSec>0&&std::isfinite(leqEnergy)&&leqEnergy>0)
            ?10.0*std::log10(leqEnergy/leqTimeSec):-120; }
    double percentile(double p) const { // L10 = muc vuot 10% thoi gian
        if(std::isnan(p)) return -120;
        p=juce::jlimit(0.0,100.0,p); // +/-inf kep ve L0/L100 nhu so cuc tri
        // L0 = bin cao nhat co thoi gian, L100 = bin thap nhat:
        // vong lap need=0 truoc day tra bin cao nhat dung L0 nhung
        // need=total co the dung som o bin giua do cong don float.
        { double tot=0; for(auto c:histSec)tot+=c;
          if(!(tot>0))return -120;
          if(p<=0){for(int i=400;i>=0;--i)if(histSec[(size_t)i]>0)return i-200;}
          if(p>=100){for(int i=0;i<=400;++i)if(histSec[(size_t)i]>0)return i-200;} }
        double total=0; for(auto c:histSec)total+=c;
        if(!(total>0))return -120;
        double need=total*p/100.0, acc=0;
        for(int i=400;i>=0;--i){acc+=histSec[(size_t)i];
            if(acc>0&&acc>=need)return i-200;}
        return -120;
    }
    juce::String summary() const {
        int w=juce::jlimit(0,2,weight);
        auto W=w==1?"A":(w==2?"C":"Z");
        bool calValid=std::isfinite(calOffset)&&std::abs(calOffset)<=200.0;
        double cal=calValid?calOffset:0;
        double histTotal=0; for(auto c:histSec)histTotal+=c;
        // Chua co frame hop le: "--" thay sentinel -120 gia dang
        // so do. Leq/percentile cung "--" khi chua tich luy du
        // (chi co frame gap/clip), khong bia -120.
        auto num=[&](bool have,double v,int dec){
            return have&&std::isfinite(v)?juce::String(v,dec)
                                         :juce::String("--"); };
        return juce::String("SPL ")+W+(fast?" Fast":" Slow")+" "
            +num(hasCurrent,current,1)+" dB Leq "
            +num(leqTimeSec>0,leq(),1)
            +" Lmax "+num(hasCurrent,lmax,1)
            +" Lmin "+num(hasCurrent&&lmin<=900,lmin,1)
            +" L10 "+num(histTotal>0,percentile(10),0)
            +" L50 "+num(histTotal>0,percentile(50),0)
            +" L90 "+num(histTotal>0,percentile(90),0)
            +" CalOffset "+(calValid?juce::String(cal,1):juce::String("--"))
            +(hasCurrent?"":" (chua co du lieu)");
    }
};
// Scope ring co dinh 16384 mau/kenh, audio callback chi ghi, khong cap phat.
// Mau la atomic<float> relaxed: window() (UI) doc dong thoi push()
// (callback) khong con data race UB nhu array<float> thuong; snapshot
// van co the tron hai chu ky neu writer chay vong qua diem bat dau
// trong luc copy, window() thu lai toi da 3 lan khi bi ghi de.
struct ScopeRing {
    static constexpr int N=16384;
    std::array<std::atomic<float>,N> L{},R{};
    std::atomic<uint64_t> writePos{0};
    static float clean(float a){
        return std::isfinite(a)?juce::jlimit(-4.0f,4.0f,a):0.0f; }
    void push(const float* l,const float* r,int n){
        if(!l||!r||n<=0) return;
        uint64_t w=writePos.load(std::memory_order_relaxed);
        // Block lon hon ring: chi N mau cuoi con giu duoc, ghi
        // vong phan dau chi ton callback ma ket qua bi ghi de.
        if(n>N){int skip=n-N;l+=skip;r+=skip;w+=(uint64_t)skip;n=N;}
        for(int i=0;i<n;++i){
            L[(w+(uint64_t)i)&(N-1)].store(clean(l[i]),std::memory_order_relaxed);
            R[(w+(uint64_t)i)&(N-1)].store(clean(r[i]),std::memory_order_relaxed); }
        writePos.store(w+(uint64_t)n,std::memory_order_release);
    }
    // Xoa sach ring (doi thiet bi/nguon): chi goi khi callback da
    // dung, nhu Generator::reset. Khong xoa thi window() hien song
    // cu cua nguon truoc nhu dang do that.
    void clear(){
        for(int i=0;i<N;++i){
            L[(size_t)i].store(0.0f,std::memory_order_relaxed);
            R[(size_t)i].store(0.0f,std::memory_order_relaxed); }
        writePos.store(0,std::memory_order_release);
    }
    void pushMono(const float* l,int n){
        if(!l||n<=0) return;
        uint64_t w=writePos.load(std::memory_order_relaxed);
        if(n>N){int skip=n-N;l+=skip;w+=(uint64_t)skip;n=N;}
        for(int i=0;i<n;++i){
            L[(w+(uint64_t)i)&(N-1)].store(clean(l[i]),std::memory_order_relaxed);
            R[(w+(uint64_t)i)&(N-1)].store(0.0f,std::memory_order_relaxed); }
        writePos.store(w+(uint64_t)n,std::memory_order_release);
    }
    // Cua so n mau, trigger canh len muc trig tren kenh L dat tai
    // 1/4 cua so. Crossing phai nam <= writePos-3n/4 de cua so ket
    // thuc truoc writePos: ban cu tim crossing o nua sau cua so
    // moi nhat roi lui n/4, cua so vuot writePos toi 3n/4 mau va
    // doc mau tuong lai/chu ky cu trong ring. Tim crossing moi
    // nhat trong lich su con giu duoc (start >= writePos-N).
    std::pair<std::vector<float>,std::vector<float>>
    window(int n,double trigLevel,bool useTrig) const {
        if(n<=0) return {{},{}};
        n=juce::jmin(n,N/2);
        // Trig +/-inf kep ve bien mau +-4 (khong crossing gia o
        // muc 0 nhu ban cu); NaN ve 0.
        double trig=std::isnan(trigLevel)?0.0
            :juce::jlimit(-4.0,4.0,trigLevel);
        auto at=[&](uint64_t pos){
            return L[pos&(N-1)].load(std::memory_order_relaxed); };
        for(int attempt=0;attempt<3;++attempt){
            uint64_t w=writePos.load(std::memory_order_acquire);
            // Chua ghi du n mau: dem 0 o dau cua so, mau moi nhat
            // o cuoi. Start=0 nhu ban cu dem 0 o cuoi, song moi
            // nam o dau va phan tuong lai chua ghi thanh song gia.
            int64_t start=(int64_t)w-(int64_t)n;
            // Crossing tai offset n/4, phan con lai n-n/4 mau phai
            // nam trong lich su: cMax=w-(n-n/4). Dung 3*n/4 lam
            // tron xuong khi n khong chia het 4 (n=5: cua so vuot
            // writePos 1 mau tuong lai; n=1 doc thang mau chua ghi).
            if(useTrig&&n>=4&&w>=(uint64_t)(n-n/4)+1){
                uint64_t cMax=w-(uint64_t)(n-n/4);
                uint64_t cMin=1; // crossing som: dem 0 truoc start
                if(w>(uint64_t)N)
                    cMin=juce::jmax(cMin,w-(uint64_t)N+(uint64_t)(n/4));
                for(uint64_t c=cMax;;--c){
                    if(c>=1&&at(c-1)<trig&&at(c)>=trig){
                        start=(int64_t)c-(int64_t)(n/4); break; }
                    if(c<=cMin||c==0) break;
                }
            }
            std::vector<float> oL((size_t)n),oR((size_t)n);
            for(int i=0;i<n;++i){
                int64_t pos=start+(int64_t)i;
                oL[(size_t)i]=pos<0?0.0f:at((uint64_t)pos);
                oR[(size_t)i]=pos<0?0.0f
                    :R[((uint64_t)pos)&(N-1)].load(std::memory_order_relaxed); }
            // Writer ghi de diem bat dau trong luc copy: snapshot
            // tron chu ky, thu lai cua so moi hon.
            if(writePos.load(std::memory_order_acquire)
               <=(uint64_t)(start+(int64_t)N)||attempt==2)
                return {oL,oR};
        }
        return {{},{}};
    }
};
struct PolarityResult{double corr=0,quality=0; int verdict=0;}; // 1 cung, -1 nguoc, 0 chua ro
// Tuong quan Mea/Ref bu delayMs (Mea tre hon Ref), cong chat luong:
// RMS AC du lon va |corr|>=0.5 moi ket luan. Khu DC ca hai kenh
// truoc tuong quan (offset DC chung truoc day cho corr cao gia ke
// ca nhieu khong lien quan), noi suy tuyen tinh delay le mau
// (lam tron mau nguyen o tan so cao lam corr sup), kep mau +-4
// chong tran xx/yy voi mau cuc tri.
inline PolarityResult polarityCheck(const std::vector<float>& mea,
        const std::vector<float>& ref,double delayMs,double sr){
    PolarityResult r;
    // Delay ngoai +-1000 ms: bao chua ro thay vi kep ve 1000 ms
    // roi ket luan tren delay khac delay caller khai (khai 2000 ms,
    // thuc 1000 ms truoc cho corr 1,0 verdict dung o delay sai).
    if(!std::isfinite(delayMs)||std::abs(delayMs)>1000.0
       ||!std::isfinite(sr)||sr<8000.0||sr>384000.0) return r;
    double d=delayMs*sr/1000.0;
    auto pairAt=[&](size_t i,double& m,double& f)->bool{
        double pos=(double)i+d;
        double fl=std::floor(pos);
        if(fl<-1.0||fl>(double)mea.size()) return false;
        long j=(long)fl; double frac=pos-fl;
        double m0,m1;
        if(frac<1e-12){
            if(j<0||j>=(long)mea.size()) return false;
            m0=m1=mea[(size_t)j];
        }else if(j<0){
            // Diem dau le mau (delay am le): kep mau dau doi
            // xung kep mau cuoi vong M, khong bo cap bien.
            if(mea.empty()) return false;
            m0=m1=mea[0];
        }else{
            if(j>=(long)mea.size()) return false;
            m0=mea[(size_t)j];
            // Diem cuoi le mau: kep mau cuoi thay vi bo cap, do
            // phu khong mat mau bien khi delay le.
            m1=(j+1<(long)mea.size())?mea[(size_t)(j+1)]:m0;
        }
        double rv=ref[i];
        if(!std::isfinite(m0)||!std::isfinite(m1)||!std::isfinite(rv))
            return false;
        m=juce::jlimit(-4.0,4.0,m0+(m1-m0)*frac);
        f=juce::jlimit(-4.0,4.0,rv);
        return true;
    };
    double sumM=0,sumF=0; int n=0; long possible=0;
    for(size_t i=0;i<ref.size();++i){
        double pos=(double)i+d;
        // Mau so do phu khop dung mien pairAt tra cap (kep hai
        // bien): truoc day cap kep cuoi nam ngoai possible nen
        // coverage co the >1 va cong verdict de hon that.
        if(pos>-1.0&&pos<(double)mea.size()) ++possible;
        double m,f; if(!pairAt(i,m,f)) continue;
        sumM+=m; sumF+=f; ++n;
    }
    if(n<256||possible<=0) return r;
    // Do phu du lieu: 256 mau hop le trong 1 trieu mau NaN van cho
    // corr dep nhung khong dai dien ca doan do. Quality nhan do
    // phu, verdict doi phu it nhat mot nua doan chong lap.
    double coverage=(double)n/(double)possible;
    double meanM=sumM/n,meanF=sumF/n;
    double xy=0,xx=0,yy=0;
    for(size_t i=0;i<ref.size();++i){
        double m,f; if(!pairAt(i,m,f)) continue;
        m-=meanM; f-=meanF;
        xy+=m*f; xx+=m*m; yy+=f*f;
    }
    if(xx<1e-9||yy<1e-9) return r;
    r.corr=juce::jlimit(-1.0,1.0,xy/std::sqrt(xx*yy));
    if(!std::isfinite(r.corr)) return PolarityResult{};
    // Chat luong theo RMS AC nho hon cua Mea/Ref: Ref to ma Mea
    // gan im (mic hong) khong quality cao theo Ref, DC khong tinh.
    double rms=juce::jmin(std::sqrt(yy/n),std::sqrt(xx/n));
    r.quality=juce::jlimit(0.0,1.0,std::abs(r.corr))
        *(rms>0.001?1.0:rms/0.001)*juce::jlimit(0.0,1.0,coverage);
    if(std::abs(r.corr)>=0.5&&rms>0.001&&coverage>=0.5)
        r.verdict=r.corr>0?1:-1;
    return r;
}

// Fix277 stage5 preset: duong dan preset tuong doi neo theo thu muc
// du an (khong theo CWD luc chay), ten file da co dau cham (ke ca
// nhieu cham va file an ".mnpreset") giu nguyen phan mo rong, chi
// ten khong dau cham moi tu them ".mnpreset" (khong dung
// withFileExtension vi no thay duoi cu). Chon thiet bi mo that bai /
// nap preset khi thiet bi loi / preset loi deu khong ghi de duong
// dan preset dang mo va thiet bi dang dung.
// Fix279: ve sinh duong dan/ten preset dan tu web/tai lieu truoc khi
// neo thu muc du an: fullwidth ve ASCII, dau tru Unicode ve '-',
// khoang trang Unicode/tach dong/doan ve dau cach (gom lien tiep,
// cat bien), format Cf/ZWJ/ky tu an/VS/tag/noncharacter/U+FFFD bo,
// dau to hop/accent/Arabic/Indic MO COI (khong co chu goc ngay
// truoc) bo; dau sau chu goc giu nguyen de khong mat dau tieng Viet
// decomposed hay chu Indic/Hebrew/Arabic that. Chu/so/dau phan cach
// duong dan/dau cham giu nguyen, ten khong mat chu.
inline bool presetMarkChar(juce::juce_wchar c){
 return (c>=0x0300&&c<=0x036F)||(c>=0x0483&&c<=0x0489)
  ||(c>=0x0591&&c<=0x05BD)||c==0x05BF
  ||(c>=0x05C1&&c<=0x05C2)||(c>=0x05C4&&c<=0x05C7)
  ||(c>=0x0610&&c<=0x061A)||(c>=0x064B&&c<=0x065F)||c==0x0670
  ||(c>=0x06D6&&c<=0x06DC)||(c>=0x06DF&&c<=0x06E4)
  ||(c>=0x06E7&&c<=0x06E8)||(c>=0x06EA&&c<=0x06ED)
  ||(c>=0x0898&&c<=0x089F)||(c>=0x08CA&&c<=0x08E1)
  ||(c>=0x08E3&&c<=0x08FF)
  ||(c>=0x0900&&c<=0x0903)||c==0x093C||(c>=0x093A&&c<=0x093B)
  ||(c>=0x093E&&c<=0x094C)||(c>=0x094E&&c<=0x094F)
  ||(c>=0x0951&&c<=0x0957)||(c>=0x0962&&c<=0x0963)
  ||(c>=0x0981&&c<=0x0983)||c==0x09BC||(c>=0x09BE&&c<=0x09C4)
  ||(c>=0x09C7&&c<=0x09C8)||(c>=0x09CB&&c<=0x09CC)||c==0x09D7
  ||(c>=0x09E2&&c<=0x09E3)||(c>=0x0A01&&c<=0x0A03)||c==0x0A3C
  ||(c>=0x0A3E&&c<=0x0A42)||(c>=0x0A47&&c<=0x0A48)
  ||(c>=0x0A4B&&c<=0x0A4C)||(c>=0x0A70&&c<=0x0A71)||c==0x0A75
  ||(c>=0x0A81&&c<=0x0A83)||(c>=0x0ABE&&c<=0x0AC5)
  ||(c>=0x0AC7&&c<=0x0AC9)||(c>=0x0ACB&&c<=0x0ACC)
  ||(c>=0x0AE2&&c<=0x0AE3)||(c>=0x0AFA&&c<=0x0AFF)
  ||(c>=0x0B01&&c<=0x0B03)||c==0x0B3C||(c>=0x0B3E&&c<=0x0B44)
  ||(c>=0x0B47&&c<=0x0B48)||(c>=0x0B4B&&c<=0x0B4C)
  ||(c>=0x0B55&&c<=0x0B57)||(c>=0x0B62&&c<=0x0B63)||c==0x0B82
  ||(c>=0x0BBE&&c<=0x0BC2)||(c>=0x0BC6&&c<=0x0BC8)
  ||(c>=0x0BCA&&c<=0x0BCC)||c==0x0BD7
  ||(c>=0x0C00&&c<=0x0C04)||(c>=0x0C3E&&c<=0x0C44)
  ||(c>=0x0C46&&c<=0x0C48)||(c>=0x0C4A&&c<=0x0C4C)||c==0x0C56
  ||(c>=0x0C62&&c<=0x0C63)||(c>=0x0C81&&c<=0x0C83)
  ||(c>=0x0CBE&&c<=0x0CC4)||(c>=0x0CC6&&c<=0x0CC8)
  ||(c>=0x0CCA&&c<=0x0CCC)||(c>=0x0CD5&&c<=0x0CD6)
  ||(c>=0x0CE2&&c<=0x0CE3)||c==0x0CF3
  ||(c>=0x0D00&&c<=0x0D03)||(c>=0x0D3E&&c<=0x0D44)
  ||(c>=0x0D46&&c<=0x0D48)||(c>=0x0D4A&&c<=0x0D4C)||c==0x0D57
  ||(c>=0x0D62&&c<=0x0D63)||c==0x0DCA
  ||(c>=0x0F71&&c<=0x0F84)||c==0x3099||c==0x309A
  ||(c>=0x1AB0&&c<=0x1AFF)||(c>=0x1CD0&&c<=0x1CD2)
  ||(c>=0x1CD4&&c<=0x1CE0)||c==0x1CE1
  ||(c>=0x1CE2&&c<=0x1CE8)||c==0x1CED||c==0x1CF4||c==0x1CF7
  ||(c>=0x1CF8&&c<=0x1CF9)||(c>=0x1DC0&&c<=0x1DFF)
  ||(c>=0x20D0&&c<=0x20FF)||(c>=0xFE20&&c<=0xFE2F)
  ||(c>=0xA8E0&&c<=0xA8F1)||c==0xA8FF
  ||c==0x09FE||c==0x0A51||c==0x0B55||c==0x17B4||c==0x17B5;}
inline bool presetInvisibleChar(juce::juce_wchar c){
 return c==0x00AD||c==0x034F||c==0x061C||c==0x115F||c==0x1160
  ||c==0x180E||(c>=0x180B&&c<=0x180D)||c==0x180F
  ||(c>=0x200B&&c<=0x200F)||(c>=0x202A&&c<=0x202E)
  ||(c>=0x2060&&c<=0x206F)||c==0x2800||c==0x3164
  ||(c>=0xFE00&&c<=0xFE0F)||c==0xFEFF||c==0xFFA0||c==0xFFFC
  ||c==0xFFFD||(c>=0xFFF0&&c<=0xFFFB)||(c>=0xFDD0&&c<=0xFDEF)
  ||(c&0xFFFE)==0xFFFE
  ||(c>=0x0600&&c<=0x0605)||c==0x06DD||c==0x070F
  ||(c>=0x0890&&c<=0x0891)||c==0x08E2
  ||c==0x110BD||c==0x110CD||(c>=0x13430&&c<=0x1343F)
  ||(c>=0xD800&&c<=0xDFFF)||c>0x10FFFF
  ||(c>=0x1BCA0&&c<=0x1BCA3)||(c>=0x1D173&&c<=0x1D17A)
  ||c==0xE0001||(c>=0xE0020&&c<=0xE00FF)
  ||(c>=0xE0100&&c<=0xE01EF);}
inline juce::String cleanPresetPathText(const juce::String& text){
 juce::String clean; bool lastSpace=true; bool lastLetter=false;
 for(int k=0;k<text.length();++k){juce::juce_wchar c=text[k];
  if(c>=0xFF01&&c<=0xFF5E)c-=0xFEE0;
  if(c==0x2212||(c>=0x2010&&c<=0x2015))c='-';
  if(c==' '||c=='\t'||c=='\r'||c=='\n'||c==0x00A0||c==0x1680
     ||(c>=0x2000&&c<=0x200A)||c==0x2028||c==0x2029
     ||c==0x202F||c==0x205F||c==0x3000){
   if(!lastSpace){clean+=" ";lastSpace=true;lastLetter=false;}
   continue;}
  if(presetInvisibleChar(c))continue;
  if(presetMarkChar(c)){
   if(lastLetter)clean+=juce::String::charToString(c);
   continue;}
  clean+=juce::String::charToString(c);
  lastSpace=false;
  lastLetter=juce::CharacterFunctions::isLetter(c);}
 return clean.trim();}
inline bool presetPathIsAbsolute(const juce::String& p){
    if(p.isEmpty())return false;
    const auto c0=p[0];
    if(c0=='/'||c0=='\\')return true;
    return p.length()>=2&&p[1]==':'
        &&((c0>='A'&&c0<='Z')||(c0>='a'&&c0<='z'));
}
inline juce::String resolvePresetPath(const juce::String& projectDir,
                                      const juce::String& userPath){
    const auto user=cleanPresetPathText(userPath);
    if(user.isEmpty())return {};
    juce::String full=user;
    if(!presetPathIsAbsolute(user)){
        auto dir=cleanPresetPathText(projectDir);
        if(!dir.isEmpty()){
            while(dir.length()>1
                  &&(dir[dir.length()-1]=='/'
                     ||dir[dir.length()-1]=='\\')
                  &&!(dir.length()==3&&dir[1]==':'))
                dir=dir.dropLastCharacters(1);
            full=dir+"/"+user;
        }
    }
    int lastSep=-1;
    for(int i=0;i<full.length();++i)
        if(full[i]=='/'||full[i]=='\\')lastSep=i;
    bool hasDot=false;
    for(int i=lastSep+1;i<full.length();++i)
        if(full[i]=='.')hasDot=true;
    if(!hasDot)full+=".mnpreset";
    return full;
}
struct PresetFileState{
    juce::String path;     // preset dang mo, rong = chua mo
    juce::String deviceId; // thiet bi dang dung
    // Mo thiet bi that bai: giu nguyen ca thiet bi lan duong dan preset.
    bool selectDevice(const juce::String& id,bool openOk){
        if(!openOk)return false;
        deviceId=id;
        return true;
    }
    // Nap preset loi hoac thiet bi loi: khong ghi de preset dang mo.
    bool loadPreset(const juce::String& projectDir,
                    const juce::String& userPath,
                    bool loadOk,bool deviceOk){
        if(!loadOk||!deviceOk)return false;
        const auto resolved=resolvePresetPath(projectDir,userPath);
        if(resolved.isEmpty())return false;
        path=resolved;
        return true;
    }
};

// CI280 Stage5 popup: panel KHONG modal (khong dung PopupMenu async)
// nen mo menu chinh (File/Config/...) khong dismiss no nhu PopupMenu.
// Mac dinh dung 8 muc id 2/3/5/6/7/8/9/10 (id handler menu that cua
// MainComponent) chia Main (2/3/5/6) va Advanced (7/8/9/10), tick san.
// Hanh vi: click nut mo, click lai dong; Space mo; Enter dong; Esc
// dong + focus ve nut; Tab dong roi de focus di tiep; bam ra ngoai
// dong tru bam vao nut menu chinh/panel/nut Stage5.
struct Stage5PopupPanel final:juce::Component{
    struct Item{int id;const char* label;bool advanced;};
    static constexpr Item kItems[8]={
        {2,"2 Nap lai cai dat",false},{3,"3 Lam moi thiet bi",false},
        {5,"5 Dat lai trung binh",false},{6,"6 Xoa Peak",false},
        {7,"7 Thanh du lieu",true},{8,"8 Thanh dieu khien",true},
        {9,"9 Xem Spectrum",true},{10,"10 Xem TF",true}};
    juce::Label mainLabel{"","Main"},advLabel{"","Advanced"};
    juce::ToggleButton boxes[8];
    std::function<void(int)> onItem;
    std::function<void()> onCloseKey; // Esc/Enter/Tab tu panel
    Stage5PopupPanel(){
        setName("Stage5Popup");
        setWantsKeyboardFocus(true);
        for(auto*l:{&mainLabel,&advLabel}){
            l->setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::bold));
            addAndMakeVisible(*l);}
        for(int i=0;i<8;++i){
            boxes[i].setButtonText(juce::String::fromUTF8(kItems[i].label));
            boxes[i].setToggleState(true,juce::dontSendNotification);
            boxes[i].setName("Stage5PopupItem"+juce::String(kItems[i].id));
            boxes[i].onClick=[this,i]{if(onItem)onItem(kItems[i].id);};
            addAndMakeVisible(boxes[i]);}
        setSize(220,8*26+2*22+12);}
    bool defaultItemsOk()const{
        for(int i=0;i<8;++i)if(!boxes[i].getToggleState())return false;
        return true;}
    void paint(juce::Graphics&g)override{
        g.setColour(juce::Colour(0xff2a2f33));g.fillRoundedRectangle(getLocalBounds().toFloat(),4.0f);
        g.setColour(juce::Colour(0xff8a8f94));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f),4.0f,1.0f);}
    void resized()override{
        auto a=getLocalBounds().reduced(6);
        mainLabel.setBounds(a.removeFromTop(22));
        for(int i=0;i<4;++i)boxes[i].setBounds(a.removeFromTop(26));
        advLabel.setBounds(a.removeFromTop(22));
        for(int i=4;i<8;++i)boxes[i].setBounds(a.removeFromTop(26));}
    bool keyPressed(const juce::KeyPress&k)override{
        if(k==juce::KeyPress::escapeKey||k==juce::KeyPress::returnKey){
            if(onCloseKey)onCloseKey();return true;}
        if(k==juce::KeyPress::tabKey){
            if(onCloseKey)onCloseKey();return false;} // dong + focus di tiep
        return juce::Component::keyPressed(k);}
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Stage5PopupPanel)
};
struct Stage5PopupButton final:juce::TextButton{ // MouseListener qua Component, khong ke thua trung
    Stage5PopupPanel panel;
    juce::Component* host=nullptr; // top-level chua panel khi dang mo
    std::function<void(int)> onItem;
    Stage5PopupButton():juce::TextButton("Stage5"){
        setName("Stage5PopupButton");
        setTooltip(juce::String::fromUTF8("Popup Stage5 (Main/Advanced)"));
        setWantsKeyboardFocus(true);
        panel.setVisible(false);
        panel.onItem=[this](int id){if(onItem)onItem(id);};
        panel.onCloseKey=[this]{closePopup(true);};
        onClick=[this]{togglePopup();};}
    ~Stage5PopupButton()override{
        if(host!=nullptr)host->removeMouseListener(this);
        if(panel.getParentComponent()!=nullptr)
            panel.getParentComponent()->removeChildComponent(&panel);}
    bool isPopupOpen()const{return panel.isVisible();}
    void openPopup(){
        if(panel.isVisible())return;
        auto*top=getTopLevelComponent();
        if(top==nullptr)top=getParentComponent();
        if(top==nullptr)return;
        host=top;
        if(panel.getParentComponent()!=top)top->addChildComponent(panel);
        auto btn=top->getLocalArea(this,getLocalBounds());
        int x=juce::jlimit(0,juce::jmax(0,top->getWidth()-panel.getWidth()),
                           btn.getRight()-panel.getWidth());
        int y=btn.getBottom()+2;
        if(y+panel.getHeight()>top->getHeight())
            y=juce::jmax(0,btn.getY()-panel.getHeight()-2);
        panel.setTopLeftPosition(x,y);
        panel.setVisible(true);
        panel.toFront(true);
        top->addMouseListener(this,true);
        panel.grabKeyboardFocus();}
    void closePopup(bool focusButton){
        if(host!=nullptr){host->removeMouseListener(this);host=nullptr;}
        panel.setVisible(false);
        if(focusButton)grabKeyboardFocus();}
    void togglePopup(){
        if(panel.isVisible())closePopup(true);else openPopup();}
    bool keyPressed(const juce::KeyPress&k)override{
        if(k.getTextCharacter()==' '||k==juce::KeyPress::spaceKey){
            openPopup();return true;}
        if(k==juce::KeyPress::returnKey){closePopup(true);return true;}
        if(k==juce::KeyPress::escapeKey){closePopup(true);return true;}
        if(k==juce::KeyPress::tabKey){closePopup(false);return false;}
        return juce::TextButton::keyPressed(k);}
    void mouseDown(const juce::MouseEvent&e)override{
        if(!panel.isVisible())return;
        auto*src=e.eventComponent;
        if(src==this||src==&panel||panel.isParentOf(src))return;
        // Bam nut menu chinh (File/Config/Options/View/Command/
        // Window/Help) mo menu Main khong dong popup Stage5.
        if(auto*b=dynamic_cast<juce::TextButton*>(src)){
            const auto t=b->getButtonText();
            for(auto*n:{"File","Config","Options","View","Command",
                        "Window","Help"})
                if(t==n)return;}
        closePopup(false);}
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Stage5PopupButton)
};

bool stage5SelfTest(juce::String& log);
} // namespace mn
