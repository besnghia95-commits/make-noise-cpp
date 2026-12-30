#include "Backends.h"
// WinMM successor vong T (dau Arabic Extended/Indic stress
// theo AudioTypes T 780db2f3 + Backends T a805b75b, nen vong S
// 536112dc, xep sau WASAPI vong T 2f016d74):
// - Dau Arabic Extended-B U+0898-U+089F, Extended-A
//   U+08CA-U+08E1/U+08E3-U+08FF (U+08E2 format Cf chan rieng)
//   + Indic stress Devanagari U+0951-U+0954/Bengali U+09FE/
//   Gurmukhi U+0A51/Oriya U+0B55/Vedic (tru U+1CE1 Mc) +
//   Devanagari Ext U+A8E0-U+A8F1 vao mien dau to hop backend
//   dong bo Config/Stage7/Main/WASAPI vong T: mo coi ve sinh
//   khi doc ten caps, chan o validate ten/identity/note; id
//   chua dau mien T bat ky bi chan; sau chu goc giu, cat 256
//   khong tach cum.
// - Bo ban sao hasFullwidthChar cuc bo vong S (ambiguous voi
//   AudioTypes T), dung chung helper AudioTypes T; hanh vi
//   fullwidth vong S giu nguyen.
// WinMM successor vong S (dau accent/fullwidth con lai theo
// AudioTypes S a3b37586 + Backends S 26b8deb5, nen vong R
// e75e472e, xep sau WASAPI vong S 40902457):
// - Dau accent Hebrew U+0591-U+05AF + Arabic U+0610-U+061A
//   (no vong R ghi ro chua xet) vao mien dau to hop backend
//   dong bo Config/Stage7/Main/WASAPI vong S: mo coi ve sinh
//   khi doc ten caps, chan o validate ten/identity/note; id
//   chua dau accent bat ky bi chan; sau chu goc giu, cat 256
//   khong tach cum.
// - Fullwidth U+FF01-U+FF5E chuan hoa ve ASCII khi doc ten
//   caps (dong bo cleanText AudioEngine/WASAPI vong S: ten
//   listed fullwidth khop ten ASCII trong identity exact);
//   cfg ten/id/identity/note con fullwidth khong khop ten da
//   chuan hoa/id/identity ASCII that nen chan o validate
//   truoc khi dong stream cu. Ngoai mien U+FF5F giu nguyen.
// Giu nguyen vong R:
// - Identity exact dang backend phat ra winmm:<mid>:<pid>:<ten>
//   voi phan ten bang ten cfg: identity legacy khong tien to,
//   thieu phan ten (winmm:1:2) hay phan ten lech ten cfg khong
//   bao gio khop caps exact, chan o validate truoc khi dong
//   stream cu nhu WASAPI R siet GUID exact.
// - Dau to hop Hebrew/Arabic/Indic/Tibetan/kana dong bo mien
//   isCombiningMark Config/Stage7/Main/WASAPI vong R: mo coi
//   ve sinh khi doc ten caps, chan o validate ten/identity/
//   note; id ASCII chua dau to hop bat ky bi chan. AudioTypes
//   R chua gom mien nay nen backend xet them tai nguon.
// Giu nguyen vong Q:
// - Format Cf con sot toan mien Cf Unicode Menu/Config/Stage7/
//   Main/WASAPI vong Q da gom (U+0600-U+0605, U+06DD, U+070F,
//   U+0890-U+0891, U+08E2, U+110BD, U+110CD, U+13430-U+1343F)
//   ve sinh thanh dau cach khi doc ten caps/identity, chan o
//   validate ten/identity/id/note cfg truoc khi dong stream cu
//   nhu format vong L/M/N/O/P. AudioTypes vong Q da gom toan tu
//   vo hinh U+2061-U+2064 (backend giu mien nay vo hai trung)
//   nhung chua gom mien Cf con sot nen backend chan rieng.
// - Surrogate le U+D800-U+DFFF va codepoint qua U+10FFFF (Menu/
//   WASAPI vong Q) ve sinh thanh dau cach khi doc, chan o
//   validate: ten/id/identity/note chua chung khong phai chuoi
//   Unicode hop le, khong khop ten da ve sinh luc open.
// Giu nguyen vong E-P: format vo hinh L/K/M/N/O/P ve sinh/chan,
// dau to hop dung chung AudioTypes, trim khoang trang dau/cuoi
// ten ve sinh, cum chu+dau dai hon tran cat 256 giu phan cat,
// khoang trang Unicode chuan hoa/chan cfg ten/id/identity (note
// chi hien thi van cho phep khoang trang doi/Unicode), gop khoang
// trang lien tiep ten caps, validate ten/identity rong/tran
// szPname 32/identity 50, kenh cheo khac 0 chan, latency mirror
// kep moi buffer o framesPerBuffer, caps rate chi khai khi bit
// dwFormats dung kenh + query QUERY|DIRECT exact (ALLOCATED giu
// theo bit), rate cfg da khai phai chua rate chon/trung/khong
// ho tro/dai >64 chan, thu mono bit mono, phat mono khong khai
// rate, In1 khong downmix, ten caps ve sinh fallback WinMM,
// id/identity chuan hoa chat, wMid/wPid khac nhau chan cung,
// identity model-only + mo ho bi chan, latency can duoi khong
// cong queue stale sau stop/lost, stall tinh tu Start.
#if JUCE_WINDOWS
#include <windows.h>
#include <mmsystem.h>
#include <cstdint>
#include <mutex>
#include <thread>
#pragma comment(lib,"winmm.lib")
#ifndef WAVE_FORMAT_4M16
#define WAVE_FORMAT_4M16 0x00000400
#endif
#ifndef WAVE_FORMAT_48M16
#define WAVE_FORMAT_48M16 0x00004000
#endif
#ifndef WAVE_FORMAT_48S16
#define WAVE_FORMAT_48S16 0x00008000
#endif
#ifndef WAVE_FORMAT_96M16
#define WAVE_FORMAT_96M16 0x00040000
#endif
#ifndef WAVE_FORMAT_96S16
#define WAVE_FORMAT_96S16 0x00080000
#endif
#ifndef WAVE_FORMAT_DIRECT
#define WAVE_FORMAT_DIRECT 0x0008
#endif
#ifndef MMSYSERR_ALLOCATED
#define MMSYSERR_ALLOCATED 4
#endif
#ifndef MMSYSERR_INVALHANDLE
#define MMSYSERR_INVALHANDLE 5
#endif
#ifndef MMSYSERR_NODRIVER
#define MMSYSERR_NODRIVER 6
#endif
#ifndef MMSYSERR_NOMEM
#define MMSYSERR_NOMEM 7
#endif
namespace mn {
namespace {
juce::String U(const char* t){ return juce::String::fromUTF8(t); }

// Identity WinMM chi la MODEL (wMid/wPid + ten szPname bi cat 32 ky tu
// cua WinMM): nhieu chiec cung model cho identity giong nhau, KHONG
// chung minh cung mot chiec/clock (strongIdentity() trong AudioTypes
// cung khong coi "winmm:" la manh). id mo thiet bi van la index
// winmm-in/out:<index> va index DOI khi cam/rut thiet bi khac, nen
// open() doi chieu caps tai index voi identity+ten+kenh da khai,
// lech la loi ro, khong mo nham im lang.
// Ky tu khong duoc nam tho trong ten/identity thiet bi: C0/DEL nhu
// vong H, cong C1 + bidi override/isolate + BOM giua chuoi nhu
// friendly name WASAPI I (ten driver chua ky tu dao chieu khong gia
// mao ten endpoint khac tren UI/cfg). Dung chung capsName,
// winMmIdentity va validate cfg de ba phia nhat quan.
bool isDeviceNameControl(juce::juce_wchar c){
 return c<0x20||c==0x7F
  ||(c>=0x80&&c<=0x9F)            // C1
  ||(c>=0x202A&&c<=0x202E)        // bidi override
  ||(c>=0x2066&&c<=0x2069)        // bidi isolate
  ||(c>=0x200B&&c<=0x200F)        // zero-width (vong K)
  ||c==0x2060                     // word-joiner
  ||c==0x2028||c==0x2029          // tach dong/doan
  ||c==0x00AD||c==0x061C||c==0x180E // format vo hinh (vong L)
  ||(c>=0x206A&&c<=0x206F)
  ||(c>=0xFFF9&&c<=0xFFFB)
  ||c==0x034F||c==0x17B4||c==0x17B5 // format vo hinh (vong M)
  ||c==0x2800||c==0x3164||c==0xFFA0
  ||(c>=0x1BCA0&&c<=0x1BCA3)
  ||(c>=0x1D173&&c<=0x1D17A)
  ||c==0xE0001||(c>=0xE0020&&c<=0xE00FF)
  ||c==0x115F||c==0x1160          // format vo hinh (vong N)
  ||c==0xFFFC
  ||(c>=0xFDD0&&c<=0xFDEF)
  ||(c<=0x10FFFF&&(c&0xFFFE)==0xFFFE) // noncharacter xFFFE/xFFFF
  ||(c>=0xFE00&&c<=0xFE0F)        // variation selector
  ||(c>=0xE0100&&c<=0xE01EF)
  ||(c>=0x180B&&c<=0x180D)||c==0x180F // format vong O
  ||c==0x2065||(c>=0xFFF0&&c<=0xFFF8)
  ||(c>=0x2061&&c<=0x2064)        // toan tu vo hinh (vong P)
  ||(c>=0x0600&&c<=0x0605)||c==0x06DD // format Cf con sot (vong Q)
  ||c==0x070F||(c>=0x0890&&c<=0x0891)
  ||c==0x08E2||c==0x110BD||c==0x110CD
  ||(c>=0x13430&&c<=0x1343F)
  ||(c>=0xD800&&c<=0xDFFF)||c>0x10FFFF // surrogate le/qua tran
  ||c==0xFEFF;                    // BOM giua chuoi
}
bool hasDeviceNameControl(const juce::String& s){
 for(int i=0;i<s.length();++i)
  if(isDeviceNameControl(s[i])) return true;
 return false;
}
bool isExtraCombiningMarkChar(juce::juce_wchar c){
 return (c>=0x0591&&c<=0x05AF)||(c>=0x0610&&c<=0x061A)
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
  ||c==0x0C56||c==0x0DCA||(c>=0x0F71&&c<=0x0F84)
  ||c==0x3099||c==0x309A;
}
bool isAnyCombiningMarkChar(juce::juce_wchar c){
 return isCombiningMarkChar((int)c)||isExtraCombiningMarkChar(c);
}
bool hasAnyCombiningMark(const juce::String& s){
 for(int i=0;i<s.length();++i)
  if(isAnyCombiningMarkChar(s[i])) return true;
 return false;
}
bool hasOrphanAnyCombiningMark(const juce::String& s){
 bool atStartOrSpace=true;
 for(int i=0;i<s.length();++i){
  auto c=s[i];
  if(isAnyCombiningMarkChar(c)&&atStartOrSpace) return true;
  atStartOrSpace=c==' '||c=='\t'||c=='\r'||c=='\n'||c==':'
   ||isUnicodeSpaceChar((int)c)||isDeviceNameControl(c);}
 return false;
}
// Vong N/O: khoang trang Unicode khong phai khoang trang thuong
// trong doi chieu cfg/id/identity exact; ten caps chuan hoa ve
// khoang trang thuong khi doc, cfg chua chung khong khop duoc
// ten da ve sinh/id/identity that. Dung chung
// isUnicodeSpaceChar/hasUnicodeSpaceChar AudioTypes vong O.
// Vong P: dau to hop dung chung isCombiningMarkChar/
// hasOrphanCombiningMark AudioTypes vong P (tieng Viet
// U+0300-U+036F + mien phu). Mo coi dau chuoi/sau khoang trang/
// sau dau hai cham phan ten identity (colonSeparator=true o
// validate) khong co chu goc de bam; sau chu goc la tieng Viet
// phan ra that, giu.
// Vong T: AudioTypes vong T da co mn::hasFullwidthChar/
// isFullwidthChar cung chuan; ban sao cuc bo vong S gay
// ambiguous khi gop lineage T nen bo ban sao, dung chung
// helper AudioTypes. Chuan hoa tung ky tu giu helper cuc bo
// ten rieng tranh trung overload.
bool isFullwidthCp(juce::juce_wchar c){
 return c>=0xFF01&&c<=0xFF5E;
}
juce::String sanitizeDeviceName(const juce::String& raw){
 // szPname chi 32 ky tu nhung helper dung ca cho ten cfg/identity:
 // kep 256 nhu WASAPI o helper nay, ten khong lo khong phinh
 // cfg/UI/status; ten listed WinMM kep 32 o sanitize AudioEngine.
 // Dem codepoint de gop khoang trang lien tiep va lui cum
 // chu+dau to hop o bien cat ma khong quet chuoi khong lo.
 juce::juce_wchar buf[256];
 int count=0,scanned=0;
 bool truncated=false,nextIsCombining=false;
 for(int i=0;i<raw.length();++i){
  if(++scanned>8192) break; // ten tho khong lo khong quet het
  auto c=raw[i];
  if(isFullwidthCp(c)) c-=0xFEE0; // vong S: ve ASCII
  if(count>=256){
   truncated=true;
   nextIsCombining=isAnyCombiningMarkChar(c);
   break;
  }
  bool space=isDeviceNameControl(c)||isUnicodeSpaceChar((int)c)
   ||c==' '||c=='\t'||c=='\r'||c=='\n'
   ||(isAnyCombiningMarkChar(c)
      &&(count==0||buf[count-1]==' '||buf[count-1]==':'));
  if(space){
   // Gop khoang trang lien tiep thanh mot dau cach; bo khoang
   // trang dau (vong P trim) de " Line" khong gia mao "Line".
   if(count>0&&buf[count-1]!=' ') buf[count++]=' ';
  }else buf[count++]=c;
 }
 if(truncated&&nextIsCombining){
  // Cat dung truoc dau to hop cua chu cuoi: lui ca cum chu+dau
  // thay vi giu chu mat dau thanh chu khac, tru khi cum chiem
  // tron tran cat (vong P: giu phan da cat, khong lui ve rong).
  int start=count;
  while(start>0&&isAnyCombiningMarkChar(buf[start-1])) --start;
  if(start>0&&buf[start-1]!=' ') --start;
  if(start>0) count=start;
 }
 while(count>0&&buf[count-1]==' ') --count; // trim cuoi (vong P)
 juce::String clean;
 for(int i=0;i<count;++i) clean+=buf[i];
 return clean;
}
juce::String winMmIdentity(WORD mid,WORD pid,const juce::String& name){
 // Ve sinh ky tu dieu khien/newline/bidi trong ten driver: identity
 // duoc luu vao file cau hinh, ky tu tho co the pha dinh dang luu,
 // gia mao ten khac, va lam identity sau khi nap lai khong khop caps
 // (chan mo oan) hoac chen dong gia. Thay bang dau cach o ca
 // listDevices lan doi chieu caps nen hai phia nhat quan; ten goc
 // van doi chieu rieng.
 return "winmm:"+juce::String((int)mid)+":"+juce::String((int)pid)
  +":"+sanitizeDeviceName(name);
}
// Tach wMid/wPid tu identity winmm:<mid>:<pid>:<ten> (ten co the chua
// dau ':' nen chi tach hai truong so dau). Tra false neu sai dinh dang.
bool parseWinMmMidPid(const juce::String& identity,int& mid,int& pid){
 if(identity.length()>1024||hasDeviceNameControl(identity)) return false;
 if(!identity.startsWith("winmm:")) return false;
 auto rest=identity.substring(6);
 auto midText=rest.upToFirstOccurrenceOf(":",false,false);
 auto tail=rest.fromFirstOccurrenceOf(":",false,false);
 auto pidText=tail.upToFirstOccurrenceOf(":",false,false);
 // Chuan hoa nhu validWinMmIdentity AudioTypes I: so thuan toi da
 // 5 chu so, khong so 0 dan dau, 0..65535 (WORD caps); phan ten sau
 // dau ":" thu hai neu co phai co chu that ("winmm:1:2:"/ten toan
 // khoang trang la dang gia). Ban cu nhan "01"/so dai tran
 // getIntValue thanh mid/pid gia.
 auto word=[](const juce::String& t,int& v){
  if(t.isEmpty()||t.length()>5||!t.containsOnly("0123456789")
     ||(t.length()>1&&t[0]=='0')) return false;
  v=t.getIntValue();
  return v<=65535;};
 bool nameOk=!tail.contains(":")
  ||tail.fromFirstOccurrenceOf(":",false,false).trim().isNotEmpty();
 return word(midText,mid)&&word(pidText,pid)&&nameOk;
}
// Phan ten identity sau winmm:<mid>:<pid>: dai hon szPname 32
// khong the khop caps du tong identity chua qua 50 (mid/pid ngan).
bool winMmIdentityNameTooLong(const juce::String& identity){
 if(!identity.startsWith("winmm:")) return false;
 auto tail=identity.substring(6).fromFirstOccurrenceOf(":",false,false);
 return tail.contains(":")
  &&tail.fromFirstOccurrenceOf(":",false,false).length()>32;
}
// Phan ten identity chua khoang trang dau/cuoi khong khop ten
// caps da trim (vong P); ten chua ": " o giua van hop le.
bool winMmIdentityNameUntrimmed(const juce::String& identity){
 if(!identity.startsWith("winmm:")) return false;
 auto tail=identity.substring(6).fromFirstOccurrenceOf(":",false,false);
 if(!tail.contains(":")) return false;
 auto name=tail.fromFirstOccurrenceOf(":",false,false);
 return name.trim()!=name;
}
// Identity exact dang phat ra: winmm:<mid>:<pid>:<ten cfg>.
// Legacy/thieu ten/ten lech khong khop caps exact duoc.
bool winMmIdentityExact(const juce::String& identity,
                        const juce::String& name){
 int mid=0,pid=0;
 if(!parseWinMmMidPid(identity,mid,pid)) return false;
 auto tail=identity.substring(6).fromFirstOccurrenceOf(":",false,false);
 return tail.contains(":")
  &&tail.fromFirstOccurrenceOf(":",false,false)==name;
}
bool parseWinMmId(const juce::String& s,const char* prefix,UINT maxDev,UINT& out){
 if(!s.startsWith(prefix)) return false;
 // Chuan hoa nhu canonicalWinMmIndex AudioTypes I: chi chu so sau
 // tien to, khong trim khoang trang, khong so 0 dan dau tru "0"
 // ("winmm-in: 1"/"winmm-in:01" khong thanh id thu hai cung mo
 // mot thiet bi voi "winmm-in:1").
 auto t=s.substring((int)juce::String(prefix).length());
 if(t.isEmpty()||t.length()>6||!t.containsOnly("0123456789")
    ||(t.length()>1&&t[0]=='0')) return false;
 out=(UINT)t.getIntValue();
 return out<maxDev;
}
// Ten caps nam trong mang co dinh szPname[MAXPNAMELEN]: driver loi
// co the khong null-terminate, juce::String(wchar_t*) se doc vuot
// mang. Sao bounded + tu them null truoc khi dung o moi noi.
template<size_t N>
juce::String capsName(const wchar_t (&szPname)[N]){
 wchar_t bounded[N+1];
 for(size_t i=0;i<N;++i) bounded[i]=szPname[i];
 bounded[N]=0;
 // Ve sinh C0/DEL/C1/bidi/BOM ngay tai nguon (nhu friendly name
 // WASAPI I): ten chua newline/tab/ky tu dao chieu khong con bi
 // tang tren loai ca endpoint hay gia mao ten khac, va
 // listDevices/doi chieu caps/watchdog dung chung mot dang ten nen
 // cfg luu tu danh sach khop caps khi mo lai. Ten rong/toan khoang
 // trang (ke ca toan ky tu dieu khien) ve fallback ro thay ten
 // rong gia.
 juce::String clean=sanitizeDeviceName(juce::String(bounded));
 return clean.trim().isEmpty()?juce::String("WinMM"):clean;
}
// Bit dwFormats 16-bit dung so kenh format se mo (mono/stereo).
DWORD rateBitFor(int rate,int channels){
 if(channels==1)
  return rate==44100?WAVE_FORMAT_4M16
       :rate==48000?WAVE_FORMAT_48M16
       :rate==96000?WAVE_FORMAT_96M16:0;
 if(channels==2)
  return rate==44100?WAVE_FORMAT_4S16
       :rate==48000?WAVE_FORMAT_48S16
       :rate==96000?WAVE_FORMAT_96S16:0;
 return 0;
}
WAVEFORMATEX pcm16Format(int rate,int channels){
 WAVEFORMATEX fmt{};
 fmt.wFormatTag=WAVE_FORMAT_PCM;
 fmt.nChannels=(WORD)channels;
 fmt.nSamplesPerSec=(DWORD)rate;
 fmt.wBitsPerSample=16;
 fmt.nBlockAlign=(WORD)(channels*2);
 fmt.nAvgBytesPerSec=fmt.nSamplesPerSec*fmt.nBlockAlign;
 return fmt;
}
// Query exact kem WAVE_FORMAT_DIRECT: ACM khong duoc tu doi
// rate/kenh/bit thanh format gan dung (resample/downmix im lang).
// ALLOCATED = thiet bi dang mo (mo lai/list luc dang chay): khong
// ket luan format hong, caller giu khai theo bit caps.
bool queryFormatProven(bool isInput,UINT id,int rate,int channels){
 auto fmt=pcm16Format(rate,channels);
 MMRESULT rc=isInput
  ?waveInOpen(nullptr,id,&fmt,0,0,WAVE_FORMAT_QUERY|WAVE_FORMAT_DIRECT)
  :waveOutOpen(nullptr,id,&fmt,0,0,WAVE_FORMAT_QUERY|WAVE_FORMAT_DIRECT);
 return rc==MMSYSERR_NOERROR||rc==MMSYSERR_ALLOCATED;
}

// Hang doi su kien callback -> worker: ring MPSC bounded, lock-free
// (CAS claim o producer, mot consumer duy nhat la worker). Callback
// driver chi push ma hoa (index buffer + msg + generation) roi
// SetEvent; khong DSP, khong waveInAddBuffer/waveOutWrite, khong cap
// phat/khoa/file/UI trong callback. Suc chua 64 >> 4 buffer moi
// chieu (moi buffer chi hoan thanh mot lan truoc khi worker xep lai)
// nen tran ring chi xay ra khi loi vong doi; tran thi dem xrun+gap,
// khong ghi de su kien chua xu ly.
struct EventRing{
 static constexpr uint32_t capacity=64;
 static constexpr uint32_t emptyCode=0xFFFFFFFFu;
 std::atomic<uint32_t> head{0},tail{0};
 std::atomic<uint32_t> slots[capacity];
 EventRing(){ for(auto& s:slots) s.store(emptyCode,std::memory_order_relaxed); }
 bool push(uint32_t code){
  uint32_t pos=head.load(std::memory_order_acquire);
  for(;;){
   if(pos-tail.load(std::memory_order_acquire)>=capacity) return false;
   if(head.compare_exchange_weak(pos,pos+1,std::memory_order_acq_rel,
                                 std::memory_order_acquire)) break;
  }
  slots[pos&(capacity-1)].store(code,std::memory_order_release);
  return true;
 }
 bool pop(uint32_t& code){
  uint32_t pos=tail.load(std::memory_order_relaxed);
  uint32_t v=slots[pos&(capacity-1)].load(std::memory_order_acquire);
  if(v==emptyCode) return false;
  slots[pos&(capacity-1)].store(emptyCode,std::memory_order_relaxed);
  tail.store(pos+1,std::memory_order_release);
  code=v;
  return true;
 }
 bool isEmpty() const{
  return head.load(std::memory_order_acquire)
      ==tail.load(std::memory_order_acquire);
 }
};

// Toan bo trang thai stream nam trong State dung shared_ptr: callback
// driver nhan con tro State qua dwInstance. Neu close() het timeout ma
// callback/worker van ket (inFlight>0 hoac worker khong xong), backend
// CO Y leak mot shared_ptr giu State song mai thay vi huy State dang
// bi callback cham vao (use-after-free). Gioi han nen tang ghi ro:
// neu driver goi callback sau waveInClose/waveOutClose (khong dung
// chuan WinMM) thi khong co cach nao an toan tuyet doi; o day giam
// bang accepting=false + generation doi khi close + chi unprepare/
// close sau khi worker join va inFlight ve 0, va leak State khi ket.
struct WinMmState{
 static constexpr int numBuffers=4;
 static constexpr int drainTimeoutMs=2000;

 StreamConfig config;
 AudioCallback callback;
 AudioCallbackMulti callbackMulti;
 HWAVEIN inHandle=nullptr;
 HWAVEOUT outHandle=nullptr;
 UINT inId=0,outId=0;
 juce::String expectedInIdentity,expectedOutIdentity;
 juce::String expectedInName,expectedOutName;
 int framesPerBuffer=512;

 std::atomic<bool> accepting{false};   // callback chi xep hang khi true
 std::atomic<bool> running{false};
 std::atomic<bool> opened{false};
 std::atomic<bool> lostFlag{false};
 std::atomic<int> lostReason{0};      // ma ly do mat thiet bi (status)
 std::atomic<int> lostMmResult{0};    // MMRESULT gan nhat neu co
 std::atomic<uint64_t> droppedFramesTotal{0}; // frame bo uoc tinh cong don
 int formatChannels=2;                // kenh format thu that (stride)
 std::atomic<bool> gapPending{false};
 std::atomic<uint32_t> generation{1};  // epoch 24-bit: bump moi stop/start/close (N3)
 std::atomic<int> inFlight{0};         // callback dang chay trong driver
 std::atomic<int> workerBusy{0};       // worker dang xu ly mot buffer thu
 std::atomic<int> outIndex{0};
 std::atomic<uint64_t> frameCounter{0};
 std::atomic<uint64_t> xrunCount{0};
 std::atomic<bool> outInUse[numBuffers]{};
 // Mirror atomic so frame phat dang xep tung buffer cho
 // latencyFrames(): worker ghi truoc waveOutWrite, xoa khi
 // drainOut/reconcile/start giai phong buffer. latencyFrames() goi
 // tu thread bat ky chi doc atomic nay, KHONG doc
 // outHdr[].dwFlags/dwBufferLength (driver/worker ghi, doc cheo
 // thread la data race). dwFlags chi con doc o worker/lifecycle
 // (quyet dinh xep lai buffer theo chuan WinMM).
 std::atomic<int> outQueuedFrames[numBuffers]{};
 std::atomic<bool> midPidMismatch{false}; // wMid/wPid thu!=phat
 // Trang thai buffer thu: 0 stranded/free, 1 queued (INQUEUE),
 // 2 pending (WIM_DATA da xep hang cho worker), 3 processing (N2).
 std::atomic<int> inState[numBuffers]{};
 std::atomic<uint32_t> lastInCallbackMs32{0}; // timeGetTime, wrap-aware (7)
 std::atomic<bool> exhaustionGap{false};     // can buffer: gap sau pending (3)
 std::atomic<bool> exhaustionReported{false};
 std::atomic<uint64_t> pendingDroppedFrames{0};
 std::atomic<uint32_t> inSubmitGen[numBuffers]{};  // submit-epoch tung buffer (2)
 std::atomic<uint32_t> outSubmitGen[numBuffers]{};
 std::atomic<bool> inEventQueued[numBuffers]{};
 std::atomic<bool> outEventQueued[numBuffers]{};
 std::atomic<uint64_t> inStateSinceMs[numBuffers]{};
 std::atomic<uint64_t> outSubmitMs[numBuffers]{};
 std::atomic<bool> closedClean{false};
 std::atomic<bool> stallGapReported{false};
 std::atomic<bool> startedOnce{false};
 // N1: vi tri driver luc start de doi chieu frame da giao.
 std::atomic<bool> posBaselineValid{false};
 std::atomic<uint32_t> posBaseline{0};
 uint32_t posLastRaw=0; uint64_t posUnwrapped=0,posBaselineUnwrapped=0;
 UINT posUnit=0; // TIME_SAMPLES/TIME_BYTES da luu (7), worker-only
 std::atomic<uint64_t> lastPosXrunMs{0};

 EventRing inRing,outRing;
 HANDLE wakeEvent=nullptr;
 // wakeEvent CO Y khong CloseHandle: callback muon co the SetEvent
 // sau close; dong handle tao race SetEvent/CloseHandle. Leak 1
 // handle moi lan mo, khai ro o bao cao (2).
 std::thread worker;
 std::atomic<bool> workerStop{false};
 std::atomic<bool> workerDone{false};
 std::thread::id workerId{};
 std::atomic<int> consecutiveInErrors{0};   // N2: counter rieng tung chieu
 std::atomic<int> consecutiveOutErrors{0};
 std::atomic<uint64_t> lastWatchdogMs{0};

 std::vector<int16_t> inData[numBuffers],outData[numBuffers];
 std::vector<float> insBuf[8],outL,outR,zeroR;
 WAVEHDR inHdr[numBuffers]{},outHdr[numBuffers]{};

 mutable std::mutex statusMutex;
 juce::String statusText{U("WinMM chưa mở")};
 std::atomic<bool> closeAborted{false}; // close ket: retry duoc khi quiescent (N5)
 bool workerDetached=false;
 std::mutex lifecycleMutex;            // start/stop/close khong chen nhau (N5)

 ~WinMmState(){
  if(worker.joinable()) worker.detach();
  // wakeEvent khong dong (xem tren): callback muon van SetEvent an toan.
 }
 static const char* lostReasonText(int r){
  switch(r){
   case 1:return "lỗi AddBuffer/Write liên tiếp";
   case 2:return "không còn buffer thu xếp được";
   case 3:return "thiết bị tại index biến mất/đổi (cắm/rút USB)";
   case 4:return "caps tại index đã đổi khi Start";
   case 5:return "dừng bị kẹt (callback/worker chưa xong)";
   case 6:return "đóng bị kẹt (worker/callback chưa xong)";
   case 7:return "close gọi từ callback audio";
   case 8:return "callback/worker audio lỗi, đã dừng an toàn";
   case 9:return "buffer WinMM lỗi, đã dừng an toàn";
   default:return "chưa rõ lý do";}
 }
 // Ghi ly do lan dau mat (khong ghi de ly do goc bang loi he qua).
 bool markLost(int reason,int mmResult=0){
  // CI277: mat thiet bi/loi stream giua chung dung an toan ngay
  // (running=false), khong de worker/callback chay tiep tren
  // handle/format cu; owner dong/mo lai tu thread ngoai.
  running.store(false,std::memory_order_release);
  accepting.store(false,std::memory_order_release);
  if(lostFlag.exchange(true)) return false;
  lostReason.store(reason,std::memory_order_release);
  lostMmResult.store(mmResult,std::memory_order_release);
  gapPending.store(true,std::memory_order_release);
  return true;
 }
 void setStatus(const juce::String& s){
  std::lock_guard<std::mutex> lock(statusMutex);
  statusText=s;
 }
 juce::String status() const{
  juce::String s;
  { std::lock_guard<std::mutex> lock(statusMutex); s=statusText; }
  if(closedClean.load(std::memory_order_acquire)) return s;
  if(opened.load(std::memory_order_acquire)){
   s+=running.load(std::memory_order_acquire)?U(" | đang chạy")
                                             :U(" | đã mở, chưa chạy");
   s+=U(" | đệm ")+juce::String(framesPerBuffer)+"x"+juce::String(numBuffers)
     +U(" frame, latency ước tính ")+juce::String(latencyFrames())
     +U(" frame (đệm thu xếp hàng + frame phát đang xếp khi đang "
        "chạy/chưa mất thiết bị, cận dưới, không gồm đệm driver/USB)")
     +U(" | identity chỉ là model (wMid/wPid+tên cắt 32), ghép cặp dựa tên, "
        "không chứng minh cùng chiếc/clock");
   if(!posBaselineValid.load(std::memory_order_acquire)
      &&running.load(std::memory_order_acquire))
    s+=U(" | position driver chưa xác lập (unit không hỗ trợ), "
         "gap chỉ dựa exhaustion/stall");
   if(midPidMismatch.load(std::memory_order_acquire))
    s+=U(" | wMid/wPid thu/phát khác nhau: ghép cặp chỉ dựa tên, "
         "chưa chứng minh cùng chiếc/clock — kiểm tra đúng một soundcard");
   if(stallGapReported.load(std::memory_order_acquire))
    s+=U(" | capture stall (không callback thu quá ngưỡng), đã đếm xrun+gap");
  }
  if(xrunCount.load()) s+=" | xrun "+juce::String((int64_t)xrunCount.load());
  if(droppedFramesTotal.load())
   s+=U(" | bỏ mẫu ước tính ít nhất ")
     +juce::String((int64_t)droppedFramesTotal.load())+" frame";
  if(lostFlag.load()){
   s+=U(" | MẤT THIẾT BỊ (")+U(lostReasonText(lostReason.load()));
   if(lostMmResult.load())
    s+=", MMRESULT "+juce::String(lostMmResult.load());
   s+=U(") — đóng rồi mở lại");
  }
  if(closeAborted.load(std::memory_order_acquire))
   s+=U(" | ĐÓNG KẸT: thread/handle cũ còn bị chiếm, gọi đóng lại để thử lại"
        " khi callback/worker đã xong; mở thiết bị khác sẽ leak trạng thái"
        " cũ (giữ lost/xrun) và thiết bị cũ có thể vẫn bị chiếm");
  return s;
 }
 // latencyFrames = dem thu xep hang (framesPerBuffer x numBuffers)
 // + frame phat dang xep theo mirror atomic outQueuedFrames: phan
 // dem backend tu xep, KHONG gom dem driver/USB cua WinMM (khong
 // doc duoc), nen la can duoi cua do tre that. Goi duoc tu thread
 // bat ky: chi doc atomic (opened/outQueuedFrames) va
 // framesPerBuffer bat bien sau open (ghi truoc opened.store
 // release, doc sau opened.load acquire). Khong doc WAVEHDR nao.
 int latencyFrames() const{
  if(!opened.load(std::memory_order_acquire)) return 0;
  uint64_t total=(uint64_t)framesPerBuffer*(uint64_t)numBuffers;
  // Chi cong frame phat dang xep khi dang chay va chua mat thiet
  // bi (nhu queue WASAPI I): sau stop mirror da xoa, sau
  // deviceLost queue cu se khong bao gio phat nen cong vao la
  // latency stale bao cao gia. Dem thu van la uoc tinh da mo.
  if(running.load(std::memory_order_acquire)
     &&!lostFlag.load(std::memory_order_acquire))
   for(int i=0;i<numBuffers;++i){
    int q=outQueuedFrames[i].load(std::memory_order_acquire);
    if(q>framesPerBuffer) q=framesPerBuffer; // mirror hong khong phinh latency
    if(q>0) total+=(uint64_t)q;
   }
  return total>2147483647ull?2147483647:(int)total;
 }

 // dwInstance tro toi StateRef leak co chu y (nho, moi lan mo mot
 // cai): callback lock weak_ptr, State da huy thi lock fail va
 // thoat, khong dereference con tro da huy; lock thanh cong thi
 // shared_ptr giu State song suot callback (2).
 struct StateRef{ std::weak_ptr<WinMmState> weak; };
 static std::shared_ptr<WinMmState> lockRef(DWORD_PTR inst){
  auto* ref=(StateRef*)inst;
  return ref?ref->weak.lock():nullptr;
 }
 // ---- Callback driver: CHI xep hang + SetEvent ----
 // Khong DSP/processBuffer, khong waveInAddBuffer/waveOutWrite, khong
 // cap phat/khoa/file/UI. dwUser cua header ma hoa index+generation
 // luc prepare; callback muon cua lan mo truoc (generation khac) hoac
 // sau stop (accepting=false) bi bo, chi dem inFlight roi thoat.
 static void CALLBACK inProc(HWAVEIN,UINT msg,DWORD_PTR inst,DWORD_PTR p1,DWORD_PTR){
  auto holder=lockRef(inst); if(!holder) return;
  WinMmState* self=holder.get();
  self->inFlight.fetch_add(1,std::memory_order_acq_rel);
  if(msg==WIM_DATA&&p1){
   uint32_t idx=(uint32_t)((WAVEHDR*)p1)->dwUser&0xFFu; // dwUser chi index
   if(idx<(uint32_t)numBuffers){
    // Submit-epoch cua chinh buffer nay (2): callback xep hang tu
    // luot cu doc epoch luc submit, khong bi ghi de epoch moi.
    uint32_t gen=self->inSubmitGen[idx].load(std::memory_order_acquire);
    if(self->accepting.load(std::memory_order_acquire)
       &&gen==(self->generation.load(std::memory_order_acquire)&0xFFFFFFu)){
     self->inState[idx].store(2,std::memory_order_release);
     self->inStateSinceMs[idx].store((uint64_t)timeGetTime(),std::memory_order_relaxed);
     { uint32_t t=(uint32_t)timeGetTime();
       // 0 la moc "chua co" cua watchdog: timeGetTime quay ve 0
       // (wrap 49,7 ngay) khong duoc lam mat stall sau do.
       self->lastInCallbackMs32.store(t==0?1:t,std::memory_order_relaxed); }
     self->inEventQueued[idx].store(true,std::memory_order_release);
     if(!self->inRing.push(idx|(gen<<8))){
      self->inEventQueued[idx].store(false,std::memory_order_release);
      self->inState[idx].store(0,std::memory_order_release);
      self->xrunCount.fetch_add(1,std::memory_order_relaxed);
      self->exhaustionGap.store(true,std::memory_order_release);
     }else if(self->queuedInCount()==0
              &&!self->exhaustionReported.exchange(true)){
      // (3) buffer cuoi cung hoan thanh, driver khong con buffer
      // xep hang: mau tiep theo bi bo toi luc worker xep lai.
      // Gap ap SAU cac buffer pending lien tuc nay, khong danh
      // dau som vao buffer chua bi bo.
      self->xrunCount.fetch_add(1,std::memory_order_relaxed);
      self->exhaustionGap.store(true,std::memory_order_release);
     }
     if(self->wakeEvent) SetEvent(self->wakeEvent);
    }else{
     // Callback epoch cu/stop: buffer da tra ve, danh dau stranded
     // de start/watchdog xep lai voi submit-epoch moi.
     if(self->inState[idx].load(std::memory_order_acquire)==1)
      self->inState[idx].store(0,std::memory_order_release);
     self->xrunCount.fetch_add(1,std::memory_order_relaxed);
     self->gapPending.store(true,std::memory_order_release);
     if(self->wakeEvent) SetEvent(self->wakeEvent);
    }
   }
  }
  self->inFlight.fetch_sub(1,std::memory_order_acq_rel);
 }
 static void CALLBACK outProc(HWAVEOUT,UINT msg,DWORD_PTR inst,DWORD_PTR p1,DWORD_PTR){
  auto holder=lockRef(inst); if(!holder) return;
  WinMmState* self=holder.get();
  self->inFlight.fetch_add(1,std::memory_order_acq_rel);
  if(msg==WOM_DONE&&p1){
   uint32_t idx=(uint32_t)((WAVEHDR*)p1)->dwUser&0xFFu;
   if(idx<(uint32_t)numBuffers){
    uint32_t gen=self->outSubmitGen[idx].load(std::memory_order_acquire);
    if(self->accepting.load(std::memory_order_acquire)
       &&gen==(self->generation.load(std::memory_order_acquire)&0xFFFFFFu)){
     self->outEventQueued[idx].store(true,std::memory_order_release);
     if(!self->outRing.push(idx|(gen<<8))){
      self->outEventQueued[idx].store(false,std::memory_order_release);
      self->xrunCount.fetch_add(1,std::memory_order_relaxed);
      self->gapPending.store(true,std::memory_order_release);
     }
     if(self->wakeEvent) SetEvent(self->wakeEvent);
    }
    // WOM_DONE epoch cu: bo, khong xoa outInUse luot moi; reconcile
    // theo dwFlags+grace se giai phong neu that lac (4).
   }
  }
  self->inFlight.fetch_sub(1,std::memory_order_acq_rel);
 }

 // ---- Worker: processBuffer + xep lai buffer + watchdog ----
 void noteIoError(const char* what,bool isInput,int mmResult=0){
  // N2: loi chieu nay khong bi thanh cong chieu kia reset.
  auto& counter=isInput?consecutiveInErrors:consecutiveOutErrors;
  int errors=counter.fetch_add(1,std::memory_order_relaxed)+1;
  xrunCount.fetch_add(1,std::memory_order_relaxed);
  gapPending.store(true,std::memory_order_release);
  // WinMM khong co notification mat thiet bi chuan: phat hien qua loi
  // AddBuffer/Write lien tiep o day va watchdog caps o duoi. Chua
  // chung minh tren may that (rut USB giua luc chay).
  // CI277: buffer loi nghiem trong (handle khong hop le/khong
  // driver/het bo nho) dung an toan ngay, khong cho lien tiep;
  // loi tam thoi van dem xrun+gap va thu phuc hoi nhu cu.
  if((mmResult==MMSYSERR_INVALHANDLE||mmResult==MMSYSERR_NODRIVER
      ||mmResult==MMSYSERR_NOMEM)&&markLost(9,mmResult)){
   setStatus(U("WinMM mất thiết bị: buffer ")+U(what)
             +U(" lỗi, đã dừng an toàn — kiểm tra cáp/USB rồi mở lại thiết bị"));
  }else if(errors>=numBuffers&&markLost(1,mmResult)){
   setStatus(U("WinMM mất thiết bị: lỗi ")+U(what)
             +U(" liên tiếp — kiểm tra cáp/USB rồi mở lại thiết bị"));
  }
 }
 void noteIoOk(bool isInput){
  (isInput?consecutiveInErrors:consecutiveOutErrors)
   .store(0,std::memory_order_relaxed);
 }
 int queuedInCount() const{
  int n=0;
  for(auto& st:inState) if(st.load(std::memory_order_acquire)==1) ++n;
  return n;
 }
 // Xep buffer thu voi submit-epoch hien tai ghi truoc AddBuffer (2).
 bool queueInBuffer(int i){
  inSubmitGen[i].store(generation.load(std::memory_order_acquire)&0xFFFFFFu,
                       std::memory_order_release);
  inEventQueued[i].store(false,std::memory_order_release);
  if(waveInAddBuffer(inHandle,&inHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR)
   return false;
  inState[i].store(1,std::memory_order_release);
  inStateSinceMs[i].store((uint64_t)timeGetTime(),std::memory_order_relaxed);
  if(queuedInCount()>0) exhaustionReported.store(false,std::memory_order_release);
  return true;
 }
 // N2: phuc hoi buffer thu stranded (PREPARED, khong INQUEUE, khong
 // pending/processing). Goi tu worker (watchdog/drain), khong callback.
 void retryStrandedIn(){
  if(!running.load(std::memory_order_acquire)
     ||lostFlag.load(std::memory_order_acquire)||!inHandle) return;
  for(int i=0;i<numBuffers;++i){
   if(inState[i].load(std::memory_order_acquire)!=0) continue;
   if(!(inHdr[i].dwFlags&WHDR_PREPARED)||(inHdr[i].dwFlags&WHDR_INQUEUE))
    continue;
   if(queueInBuffer(i)){
    noteIoOk(true);
   }else{
    noteIoError("waveInAddBuffer (phục hồi buffer stranded)",true);
   }
  }
  int pendingOrProcessing=0;
  for(auto& st:inState){
   int v=st.load(std::memory_order_acquire);
   if(v==2||v==3) ++pendingOrProcessing;
  }
  if(queuedInCount()==0&&pendingOrProcessing==0&&markLost(2)){
   setStatus(U("WinMM mất thiết bị: không còn buffer thu xếp được "
               "(stranded toàn bộ) — đóng/mở lại thiết bị"));
  }
 }
 // (4) Reconcile moi buffer voi dwFlags + grace 250ms: callback
 // lac khong ket vinh vien, WOM_DONE/WIM_DATA binh thuong (event
 // dang xep hang) khong bi dem stranded.
 void reconcileBuffers(){
  uint64_t now=(uint64_t)timeGetTime();
  auto aged=[&](uint64_t since){ return since!=0&&(uint32_t)(now-since)>250; };
  if(running.load(std::memory_order_acquire)
     &&!lostFlag.load(std::memory_order_acquire)){
   for(int i=0;i<numBuffers;++i){
    int st=inState[i].load(std::memory_order_acquire);
    DWORD fl=inHdr[i].dwFlags;
    if(st==1&&(fl&WHDR_DONE)&&!(fl&WHDR_INQUEUE)
       &&aged(inStateSinceMs[i].load(std::memory_order_relaxed))){
     // WIM_DATA lac: buffer da day, tu xep vao ring xu ly that.
     inState[i].store(2,std::memory_order_release);
     inStateSinceMs[i].store(now,std::memory_order_relaxed);
     inEventQueued[i].store(true,std::memory_order_release);
     uint32_t gen=inSubmitGen[i].load(std::memory_order_acquire);
     if(!inRing.push((uint32_t)i|(gen<<8))){
      inEventQueued[i].store(false,std::memory_order_release);
      inState[i].store(0,std::memory_order_release);
     }
    }else if(st==2&&!inEventQueued[i].load(std::memory_order_acquire)
             &&aged(inStateSinceMs[i].load(std::memory_order_relaxed))){
     inEventQueued[i].store(true,std::memory_order_release);
     uint32_t gen=inSubmitGen[i].load(std::memory_order_acquire);
     if(!inRing.push((uint32_t)i|(gen<<8))){
      inEventQueued[i].store(false,std::memory_order_release);
      inState[i].store(0,std::memory_order_release);
     }
    }
   }
  }
  for(int i=0;i<numBuffers;++i){
   if(!outInUse[i].load(std::memory_order_acquire)) continue;
   DWORD fl=outHdr[i].dwFlags;
   if(fl&WHDR_INQUEUE) continue;
   if(outEventQueued[i].load(std::memory_order_acquire)) continue;
   if(!aged(outSubmitMs[i].load(std::memory_order_relaxed))) continue;
   // DONE lac hoac khong INQUEUE/DONE: giai phong co gap (4).
   outInUse[i].store(false,std::memory_order_release);
   outQueuedFrames[i].store(0,std::memory_order_release);
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   gapPending.store(true,std::memory_order_release);
  }
 }
 void recoverStrandedOut(){ reconcileBuffers(); }
 // N1: doc vi tri thu cua driver (frame). Tra false neu driver
 // khong ho tro TIME_SAMPLES/TIME_BYTES.
 bool driverPositionFrames(uint32_t& outPos,UINT& outUnit) const{
  if(!inHandle) return false;
  MMTIME mt{}; mt.wType=TIME_SAMPLES;
  if(waveInGetPosition(inHandle,&mt,sizeof(mt))!=MMSYSERR_NOERROR)
   return false;
  if(mt.wType==TIME_SAMPLES){ outPos=mt.u.sample; outUnit=TIME_SAMPLES; return true; }
  if(mt.wType==TIME_BYTES){
   int nCh=formatChannels>0?formatChannels:1;
   outPos=mt.u.cb/(uint32_t)(nCh*2); outUnit=TIME_BYTES; return true;
  }
  return false; // unit khac: khong doan (7)
 }
 // N1: driver chay truoc frame da giao + suc chua moi buffer qua
 // mot dem thi mau da bi bo im lang (worker tre/can buffer): gap +
 // xrun + nhay frameCounter bang so frame uoc tinh bi bo de
 // timestamp khong lien tuc gia. Chi worker goi sau drain.
 void checkDriverPosition(){
  if(!running.load(std::memory_order_acquire)) return;
  uint32_t raw=0; UINT unit=0;
  if(!driverPositionFrames(raw,unit)) return;
  if(!posBaselineValid.load(std::memory_order_acquire)){
   // Start chua doc duoc position: lap baseline khi doc duoc, khong
   // tinh dropped cho khoang chua xac lap (status da ghi chua xac lap).
   posUnit=unit; posLastRaw=raw; posUnwrapped=raw;
   posBaselineUnwrapped=raw;
   posBaseline.store(raw,std::memory_order_release);
   posBaselineValid.store(true,std::memory_order_release);
   return;
  }
  if(unit!=posUnit){ // doi unit: re-baseline + gap, khong dropped gia
   posUnit=unit; posLastRaw=raw; posUnwrapped=raw;
   posBaselineUnwrapped=raw;
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   gapPending.store(true,std::memory_order_release);
   setStatus(U("WinMM position driver đổi đơn vị — đã lập lại mốc, "
               "gap đã đánh dấu, không tính frame bỏ giả"));
   return;
  }
  uint32_t delta=(uint32_t)(raw-posLastRaw);
  // Position nhay nguoc/reset driver: delta unwrap thanh ~2^32, khong
  // duoc tinh hang ty frame bo. Nguong hop ly: 10 giay mau giua hai
  // lan doc (worker doc moi iteration); vuot la reset/wrap bat thuong.
  uint64_t maxDelta=config.sampleRate>0?(uint64_t)config.sampleRate*10:480000;
  if((uint64_t)delta>maxDelta){
   posLastRaw=raw; posUnwrapped=raw; posBaselineUnwrapped=raw;
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   gapPending.store(true,std::memory_order_release);
   setStatus(U("WinMM position driver nhảy bất thường/reset — đã lập lại "
               "mốc, gap đã đánh dấu, không tính frame bỏ giả"));
   return;
  }
  posUnwrapped+=delta; // unwrap 32-bit (7)
  posLastRaw=raw;
  uint64_t driverFrames=posUnwrapped-posBaselineUnwrapped;
  uint64_t delivered=frameCounter.load(std::memory_order_acquire);
  // (3) pending/processing chua vao frameCounter + suc chua buffer
  // dang xep hang (current-fill khong doc duoc, tinh ca suc chua
  // la can tren nen dropped la can duoi, khong bao gia).
  uint64_t pending=0; int nCh=formatChannels>0?formatChannels:1;
  for(int i=0;i<numBuffers;++i){
   int st=inState[i].load(std::memory_order_acquire);
   if(st==2||st==3) pending+=inHdr[i].dwBytesRecorded/(DWORD)(nCh*2);
  }
  uint64_t queuedCap=(uint64_t)queuedInCount()*(uint64_t)framesPerBuffer;
  uint64_t accounted=delivered+pending+queuedCap;
  if(driverFrames<=accounted+(uint64_t)framesPerBuffer/2) return;
  uint64_t dropped=driverFrames-accounted;
  // Ap dropped sau khi pending lien tuc xu ly het (drainIn), khong
  // nhay frameCounter truoc du lieu pending (3).
  pendingDroppedFrames.fetch_add(dropped,std::memory_order_relaxed);
  droppedFramesTotal.fetch_add(dropped,std::memory_order_relaxed);
  posBaselineUnwrapped+=dropped; // khong dem lai cung dropped
  uint64_t now=(uint64_t)GetTickCount64();
  if(now-lastPosXrunMs.load(std::memory_order_relaxed)>100){
   lastPosXrunMs.store(now,std::memory_order_relaxed);
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   setStatus(U("WinMM bỏ mẫu: worker/driver trễ hơn tổng đệm, ước tính mất ít nhất ")
             +juce::String((int64_t)dropped)
             +U(" frame (gap đã đánh dấu) — tăng bộ đệm nếu lặp lại"));
  }
 }

 bool drainOut(){
  bool any=false;
  uint32_t code=0;
  while(outRing.pop(code)){
   any=true;
   uint32_t idx=code&0xFFu,gen=(code>>8)&0xFFFFFFu;
   if(idx<(uint32_t)numBuffers) outEventQueued[idx].store(false,std::memory_order_release);
   if(idx<(uint32_t)numBuffers
      &&gen==(generation.load(std::memory_order_acquire)&0xFFFFFFu)
      &&!(outHdr[idx].dwFlags&WHDR_INQUEUE)){
    outInUse[idx].store(false,std::memory_order_release);
    outQueuedFrames[idx].store(0,std::memory_order_release);
   }
  }
  return any;
 }
 bool drainIn(){ return drainInSlice(numBuffers); }
 // (3) Drain theo lat: workerLoop xen checkDriverPosition/watchdog
 // giua cac lat, drain dai khong lam doi gap/position/watchdog.
 bool drainInSlice(int maxBuffers){
  bool any=false; int done=0; uint32_t code=0;
  while(done<maxBuffers&&inRing.pop(code)){
   any=true; ++done;
   uint32_t idx=code&0xFFu; uint32_t gen=(code>>8)&0xFFFFFFu;
   if(idx>=(uint32_t)numBuffers) continue;
   inEventQueued[idx].store(false,std::memory_order_release);
   if(gen!=(generation.load(std::memory_order_acquire)&0xFFFFFFu)
      ||!accepting.load(std::memory_order_acquire)
      ||!running.load(std::memory_order_acquire)){
    if(inState[idx].load(std::memory_order_acquire)==2)
     inState[idx].store(0,std::memory_order_release);
    continue;
   }
   stallGapReported.store(false,std::memory_order_release);
   inState[idx].store(3,std::memory_order_release);
   inStateSinceMs[idx].store((uint64_t)timeGetTime(),std::memory_order_relaxed);
   processBuffer((int)idx);
   if(accepting.load(std::memory_order_acquire)
      &&running.load(std::memory_order_acquire)
      &&!lostFlag.load(std::memory_order_acquire)&&inHandle){
    if(queueInBuffer((int)idx)) noteIoOk(true);
    else{ inState[idx].store(0,std::memory_order_release);
          noteIoError("waveInAddBuffer",true); }
   }else inState[idx].store(0,std::memory_order_release);
   // Pending lien tuc het: ap exhaustion/dropped vao gap ke tiep (3).
   if(inRing.isEmpty()){
    uint64_t dropped=pendingDroppedFrames.exchange(0,std::memory_order_acq_rel);
    if(dropped>0) frameCounter.fetch_add(dropped,std::memory_order_relaxed);
    if(dropped>0||exhaustionGap.exchange(false,std::memory_order_acq_rel))
     gapPending.store(true,std::memory_order_release);
   }
  }
  return any;
 }
 void watchdog(){
  if(!running.load(std::memory_order_acquire)) return;
  uint64_t now=(uint64_t)GetTickCount64();
  if(now-lastWatchdogMs.load(std::memory_order_relaxed)<500) return;
  lastWatchdogMs.store(now,std::memory_order_relaxed);
  reconcileBuffers();  // (4)
  retryStrandedIn();   // N2
  // N1: khong callback thu qua lau du dang chay (driver dung/worker
  // ket) thi gap+xrun mot lan cho dot dung, khong im lang.
  {
   uint32_t last=lastInCallbackMs32.load(std::memory_order_relaxed);
   uint32_t now32=(uint32_t)timeGetTime();
   uint64_t totalMs=config.sampleRate>0
    ?(uint64_t)numBuffers*(uint64_t)framesPerBuffer*1000
      /(uint64_t)config.sampleRate:0;
   uint64_t threshold=totalMs*3>250?totalMs*3:250;
   if(last!=0&&(uint32_t)(now32-last)>threshold
      &&!stallGapReported.exchange(true)){
    xrunCount.fetch_add(1,std::memory_order_relaxed);
    gapPending.store(true,std::memory_order_release);
   }
  }
  // Doi chieu caps DAY DU nhu start (identity+ten+kenh+bit rate),
  // khong chi identity: doi sang thiet bi cung model/ten nhung khac
  // kenh, hoac driver doi che do mat bit rate, cung la mat thiet bi
  // da khai, khong chay tiep tren caps khac im lang.
  bool gone=!capsStillMatch();
  // Index doi khi cam/rut thiet bi khac cung lam identity tai index
  // lech va watchdog bao mat: bao thu, khong doan thiet bi con dung.
  if(gone&&markLost(3)){
   setStatus(U("WinMM mất thiết bị: thiết bị tại index thu/phát đã biến mất "
               "hoặc đổi (cắm/rút USB) — mở lại thiết bị"));
  }
 }
 void workerLoop(){
  while(!workerStop.load(std::memory_order_acquire)){
   bool busyCounted=false;
   try{
   if(wakeEvent) WaitForSingleObject(wakeEvent,100);
   else Sleep(10);
   // (1) workerBusy phu TOAN BO iteration: drainOut/drainIn/
   // checkDriverPosition/watchdog/reconcile. stop/close cho
   // workerBusy==0 moi coi quiescent, worker cu khong ghi state
   // run moi sau stop/start.
   workerBusy.fetch_add(1,std::memory_order_acq_rel);
   busyCounted=true;
   for(;;){
    bool any=drainOut();
    any=drainInSlice(2)||any;      // lat 2 buffer (3)
    checkDriverPosition();
    watchdog();
    if(!any&&inRing.isEmpty()&&outRing.isEmpty()) break;
    if(workerStop.load(std::memory_order_acquire)) break;
   }
   if(wakeEvent) ResetEvent(wakeEvent);
   for(;;){
    bool any=drainOut();
    any=drainInSlice(2)||any;
    checkDriverPosition();
    watchdog();
    if(!any&&inRing.isEmpty()&&outRing.isEmpty()) break;
    if(workerStop.load(std::memory_order_acquire)) break;
   }
   workerBusy.fetch_sub(1,std::memory_order_acq_rel);
   busyCounted=false;
   }catch(...){
    // CI277: audio thread loi khong terminate/treo workerBusy:
    // markLost dung an toan, bao ro, worker ket thuc sach.
    if(busyCounted)workerBusy.fetch_sub(1,std::memory_order_acq_rel);
    if(markLost(8))
     setStatus(U("WinMM audio thread/callback lỗi — đã dừng an toàn, đóng/mở lại thiết bị"));
    break;
   }
  }
  workerDone.store(true,std::memory_order_release);
 }

 void processBuffer(int inIdx){
  uint32_t procGen=generation.load(std::memory_order_acquire)&0xFFFFFFu;
  WAVEHDR* hdr=&inHdr[inIdx];
  int nCh=config.inputChannelCount; // 1..2 yeu cau, da chan o open
  int stride=formatChannels>0?formatChannels:nCh; // kenh format that
  if(!hdr->lpData){
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   gapPending.store(true,std::memory_order_release);
   return;
  }
  if(hdr->dwBytesRecorded%(DWORD)(stride*2)!=0){
   // Byte le khong tron frame: phan le bi bo, danh gap ro thay vi
   // cat im lang thanh du lieu lien tuc gia.
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   gapPending.store(true,std::memory_order_release);
  }
  int frames=(int)(hdr->dwBytesRecorded/(DWORD)(stride*2));
  if(frames<=0) return;
  if(frames>framesPerBuffer){
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   gapPending.store(true,std::memory_order_release);
   frameCounter.fetch_add((uint64_t)frames,std::memory_order_relaxed);
   return;
  }
  auto* src=(int16_t*)hdr->lpData;
  for(int c=0;c<nCh;++c)
   std::fill(insBuf[c].begin(),insBuf[c].begin()+frames,0.0f);
  std::fill(outL.begin(),outL.begin()+frames,0.0f);
  std::fill(outR.begin(),outR.begin()+frames,0.0f);
  for(int i=0;i<frames;++i)
   for(int c=0;c<nCh;++c)
    insBuf[c][(size_t)i]=src[i*stride+c]/32768.0f;
  bool gap=gapPending.exchange(false,std::memory_order_acq_rel);
  double ts=(double)frameCounter.fetch_add((uint64_t)frames,
                                           std::memory_order_relaxed)
            /(double)config.sampleRate;
  try{
   if(callbackMulti){
    const float* ptrs[8];
    for(int c=0;c<nCh;++c) ptrs[c]=insBuf[c].data();
    callbackMulti(ptrs,nCh,outL.data(),outR.data(),frames,ts,gap);
   }else if(callback){
    callback(insBuf[0].data(),nCh>1?insBuf[1].data():zeroR.data(),
             outL.data(),outR.data(),frames,ts,nCh,gap);
   }
  }catch(...){
   // CI277: callback loi dung an toan, dau ra im lang, buffer
   // phat khong ghi block loi (recheck lost o duoi chan Write).
   if(markLost(8))
    setStatus(U("WinMM callback audio lỗi — đã dừng an toàn, đóng/mở lại thiết bị"));
   std::fill(outL.begin(),outL.begin()+frames,0.0f);
   std::fill(outR.begin(),outR.begin()+frames,0.0f);
  }
  drainOut(); // giai phong buffer phat da xong truoc khi chon
  recoverStrandedOut();
  int idx=-1;
  for(int t=0;t<numBuffers;++t){
   int cand=outIndex.fetch_add(1,std::memory_order_relaxed)%numBuffers;
   // N3: khong bao gio dung lai header con WHDR_INQUEUE.
   if(outHdr[cand].dwFlags&WHDR_INQUEUE) continue;
   if(!outInUse[cand].exchange(true,std::memory_order_acq_rel)){
    idx=cand;
    break;
   }
  }
  if(idx<0){
   // Moi buffer phat chua xong/con INQUEUE: mat mot block phat that.
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   gapPending.store(true,std::memory_order_release);
   return;
  }
  // Mirror latency ghi ngay khi chiem buffer (frame sap phat),
  // truoc waveOutWrite; moi duong giai phong ben duoi xoa mirror.
  outQueuedFrames[idx].store(frames,std::memory_order_release);
  auto& dst=outData[idx];
  for(int i=0;i<frames;++i){
   // Sanitize finite truoc cast int16: NaN/inf -> 0, kep [-1,1];
   // cast thang NaN sang int la UB.
   float l=limitSample(outL[(size_t)i]); // tran +/-0.99 hop dong chung
   float r=limitSample(outR[(size_t)i]);
   dst[(size_t)i*2]=(int16_t)juce::jlimit(-32768,32767,(int)(l*32767.0f));
   dst[(size_t)i*2+1]=(int16_t)juce::jlimit(-32768,32767,(int)(r*32767.0f));
  }
  outHdr[idx].dwBufferLength=(DWORD)(frames*4);
  // (6) Recheck sau DSP, truoc waveOutWrite: stop/close/lost/
  // generation doi trong luc DSP thi khong ghi block cu.
  if(!running.load(std::memory_order_acquire)
     ||!accepting.load(std::memory_order_acquire)
     ||lostFlag.load(std::memory_order_acquire)
     ||procGen!=(generation.load(std::memory_order_acquire)&0xFFFFFFu)){
   outInUse[idx].store(false,std::memory_order_release);
   outQueuedFrames[idx].store(0,std::memory_order_release);
   gapPending.store(true,std::memory_order_release);
   return;
  }
  outSubmitGen[idx].store(procGen,std::memory_order_release);
  outEventQueued[idx].store(false,std::memory_order_release);
  outSubmitMs[idx].store((uint64_t)timeGetTime(),std::memory_order_relaxed);
  MMRESULT writeRc=outHandle?waveOutWrite(outHandle,&outHdr[idx],sizeof(WAVEHDR))
                            :MMSYSERR_INVALHANDLE;
  if(writeRc!=MMSYSERR_NOERROR){
   outInUse[idx].store(false,std::memory_order_release);
   outQueuedFrames[idx].store(0,std::memory_order_release);
   noteIoError("waveOutWrite",false,(int)writeRc);
  }else{
   noteIoOk(false);
  }
 }

 bool waitQuiescent(int timeoutMs){
  for(int waited=0;;waited+=1){
   if(inFlight.load(std::memory_order_acquire)==0
      &&workerBusy.load(std::memory_order_acquire)==0
      &&inRing.isEmpty()&&outRing.isEmpty())
    return true;
   if(waited>=timeoutMs) return false;
   Sleep(1);
  }
 }
 bool waitInFlightZero(int timeoutMs){
  for(int waited=0;;waited+=1){
   if(inFlight.load(std::memory_order_acquire)==0) return true;
   if(waited>=timeoutMs) return false;
   Sleep(1);
  }
 }

 // N4: doi chieu caps tai index voi identity/ten/kenh da khai.
 bool capsStillMatch() const{
  WAVEINCAPSW ic{};
  if(inId>=waveInGetNumDevs()
     ||waveInGetDevCapsW(inId,&ic,sizeof(ic))!=MMSYSERR_NOERROR
     ||winMmIdentity(ic.wMid,ic.wPid,capsName(ic.szPname))!=expectedInIdentity
     ||capsName(ic.szPname)!=expectedInName
     ||(int)ic.wChannels!=config.input.inputChannels)
   return false;
  WAVEOUTCAPSW oc{};
  if(outId>=waveOutGetNumDevs()
     ||waveOutGetDevCapsW(outId,&oc,sizeof(oc))!=MMSYSERR_NOERROR
     ||winMmIdentity(oc.wMid,oc.wPid,capsName(oc.szPname))!=expectedOutIdentity
     ||capsName(oc.szPname)!=expectedOutName
     ||(int)oc.wChannels!=config.output.outputChannels)
   return false;
  // Bit rate 16-bit dung kenh format phai con nhu luc open
  // (checkCapsMatch, ke ca thu mono theo bit mono): driver doi che
  // do/mat bit rate giua chung thi start/watchdog bao mat thiet bi,
  // khong de driver resample im lang.
  DWORD inBit=rateBitFor(config.sampleRate,(int)ic.wChannels);
  DWORD outBit=rateBitFor(config.sampleRate,2);
  if(inBit==0||outBit==0) return false;
  if(!(ic.dwFormats&inBit)) return false;
  if(!(oc.dwFormats&outBit)) return false;
  return true;
 }
 // N3: epoch moi + ghi lai dwUser moi header. Chi goi khi quiescent
 // (start sau stop da cho ring/inFlight rong, hoac open chua chay).
 uint32_t bumpEpoch(){
  // (2) KHONG ghi de dwUser: submit-epoch tung buffer giu epoch luc
  // submit, callback cu doc dung epoch cu va bi tu choi.
  uint32_t gen=(generation.fetch_add(1,std::memory_order_acq_rel)+1)&0xFFFFFFu;
  if(gen==0) gen=(generation.fetch_add(1,std::memory_order_acq_rel)+1)&0xFFFFFFu;
  return gen;
 }

 juce::Result startInternal(){
  if(std::this_thread::get_id()==workerId&&workerId!=std::thread::id())
   return juce::Result::fail(U("WinMM start() từ callback audio — không hỗ trợ"));
  std::lock_guard<std::mutex> lifecycle(lifecycleMutex);
  return startLocked();
 }
 juce::Result startLocked(){
  if(running.load(std::memory_order_acquire))
   return juce::Result::fail(U("WinMM đang chạy — dừng trước khi chạy lại"));
  if(!opened.load(std::memory_order_acquire)||!inHandle||!outHandle)
   return juce::Result::fail(U("WinMM chưa mở"));
  if(workerDone.load(std::memory_order_acquire))
   return juce::Result::fail(U("WinMM worker đã dừng — mở lại thiết bị"));
  if(inFlight.load(std::memory_order_acquire)>0)
   return juce::Result::fail(U("WinMM callback cũ chưa xong — chờ rồi chạy lại"));
  if(!inRing.isEmpty()||!outRing.isEmpty()
     ||workerBusy.load(std::memory_order_acquire)>0)
   return juce::Result::fail(U("WinMM hàng đợi cũ chưa rỗng — chờ rồi chạy lại"));
  // N4: lost latch toi dong/mo lai. Start lai tren handle/index cu
  // KHONG xoa lost/xrun/gap; caps lech cung giu lost.
  if(lostFlag.load(std::memory_order_acquire))
   return juce::Result::fail(U("WinMM đã mất thiết bị (deviceLost chốt) — "
                               "đóng rồi mở lại thiết bị, Start lại không xóa cờ mất"));
  if(!capsStillMatch()){
   markLost(4);
   setStatus(U("WinMM mất thiết bị: caps tại index thu/phát đã đổi "
               "(cắm/rút USB) — đóng/mở lại thiết bị"));
   return juce::Result::fail(U("WinMM thiết bị tại index đã đổi — "
                               "đóng/mở lại thiết bị, không Start trên index cũ"));
  }
  // N3: buffer phat cu con INQUEUE thi reset + cho, van con thi chan
  // start, khong dung lai header INQUEUE.
  for(auto& h:outHdr){
   if(h.dwFlags&WHDR_INQUEUE){
    waveOutReset(outHandle);
    waitInFlightZero(1000);
    break;
   }
  }
  for(auto& h:outHdr)
   if(h.dwFlags&WHDR_INQUEUE)
    return juce::Result::fail(U("WinMM buffer phát cũ còn xếp hàng (INQUEUE) — "
                                "chờ/đóng-mở lại, không dùng lại header"));
  // Buffer thu con INQUEUE tu luot cu mang submit-epoch cu: reset
  // tra ve roi xep lai epoch moi, khong de completion bi tu choi
  // roi mat buffer (2). Van INQUEUE sau reset thi chan start.
  bool anyInQueued=false;
  for(auto& h:inHdr) if(h.dwFlags&WHDR_INQUEUE) anyInQueued=true;
  if(anyInQueued){
   waveInReset(inHandle);
   waitInFlightZero(1000);
   for(auto& h:inHdr)
    if(h.dwFlags&WHDR_INQUEUE)
     return juce::Result::fail(U("WinMM buffer thu cũ còn xếp hàng (INQUEUE) — chờ/đóng-mở lại"));
   for(int i=0;i<numBuffers;++i) inState[i].store(0,std::memory_order_release);
  }
  bumpEpoch(); // callback epoch cu khong lot luot nay
  // Gap: luot chay sau timestamp reset ve 0 la dut quang that, giu
  // gapPending cho block dau; khong xoa gap/lost vo dieu kien (N4).
  if(startedOnce.load(std::memory_order_acquire))
   gapPending.store(true,std::memory_order_release);
  xrunCount.store(0,std::memory_order_release);
  consecutiveInErrors.store(0,std::memory_order_relaxed);
  consecutiveOutErrors.store(0,std::memory_order_relaxed);
  stallGapReported.store(false,std::memory_order_release);
  int queued=0;
  for(int i=0;i<numBuffers;++i){
   auto& h=inHdr[i];
   if(h.dwFlags&WHDR_PREPARED){
    if(queueInBuffer(i)){
     ++queued;
    }else{
     inState[i].store(0,std::memory_order_release);
     xrunCount.fetch_add(1,std::memory_order_relaxed);
     gapPending.store(true,std::memory_order_release);
    }
   }else{
    inState[i].store(0,std::memory_order_release);
   }
  }
  if(queued==0)
   return juce::Result::fail(U("WinMM không còn buffer thu xếp được — mở lại thiết bị"));
  if(queued<numBuffers)
   gapPending.store(true,std::memory_order_release);
  for(auto& f:outInUse) f.store(false,std::memory_order_release);
  for(auto& q:outQueuedFrames) q.store(0,std::memory_order_release);
  outIndex.store(0,std::memory_order_release);
  frameCounter.store(0,std::memory_order_release);
  { uint32_t t=(uint32_t)timeGetTime();
    // Stall tinh tu Start ke ca chua callback dau tien; moc 0 la
    // sentinel "chua co" nen timeGetTime==0 phai ghi 1 (lech 1 ms)
    // thay vi tat watchdog stall ca luot chay.
    lastInCallbackMs32.store(t==0?1:t,std::memory_order_relaxed); }
  exhaustionGap.store(false,std::memory_order_release);
  exhaustionReported.store(false,std::memory_order_release);
  pendingDroppedFrames.store(0,std::memory_order_release);
  closedClean.store(false,std::memory_order_release);
  lastPosXrunMs.store(0,std::memory_order_relaxed);
  {
   uint32_t pos=0; UINT unit=0;
   bool ok=driverPositionFrames(pos,unit);
   posUnit=unit; posLastRaw=pos; posUnwrapped=pos;
   posBaselineUnwrapped=pos;
   posBaseline.store(pos,std::memory_order_release);
   posBaselineValid.store(ok,std::memory_order_release);
  }
  lastWatchdogMs.store((uint64_t)GetTickCount64(),std::memory_order_relaxed);
  running.store(true,std::memory_order_release);
  accepting.store(true,std::memory_order_release);
  if(waveInStart(inHandle)!=MMSYSERR_NOERROR){
   accepting.store(false,std::memory_order_release);
   running.store(false,std::memory_order_release);
   bumpEpoch();
   return juce::Result::fail(U("WinMM Start lỗi"));
  }
  startedOnce.store(true,std::memory_order_release);
  return juce::Result::ok();
 }

 void stopInternal(){
  if(std::this_thread::get_id()==workerId&&workerId!=std::thread::id()){
   // stop() tu trong callback DSP (worker) khong the cho chinh minh;
   // chi ha co + dung thu, lan stop/close tu thread ngoai se don not.
   running.store(false,std::memory_order_release);
   accepting.store(false,std::memory_order_release);
   generation.fetch_add(1,std::memory_order_acq_rel);
   if(inHandle) waveInStop(inHandle);
   if(outHandle) waveOutReset(outHandle); // (6) stop tu worker reset output
   for(auto& q:outQueuedFrames) q.store(0,std::memory_order_release);
   return;
  }
  std::lock_guard<std::mutex> lifecycle(lifecycleMutex);
  stopLocked();
 }
 void stopLocked(){
  bool wasRunning=running.exchange(false,std::memory_order_acq_rel);
  accepting.store(false,std::memory_order_release);
  generation.fetch_add(1,std::memory_order_acq_rel); // N3: callback cu het epoch
  if(inHandle) waveInStop(inHandle);
  if(outHandle) waveOutReset(outHandle);
  if(!waitQuiescent(drainTimeoutMs)){
   markLost(5);
   setStatus(U("WinMM dừng bị kẹt: callback/worker chưa xong sau ")
             +juce::String(drainTimeoutMs)
             +U(" ms — giữ nguyên trạng thái, không hủy khi còn callback"));
  }
  // Diet block phat worker co the vua ghi trong luc stop.
  if(outHandle) waveOutReset(outHandle);
  // Mirror latency khong giu frame phat cu sau stop (output da
  // reset): latency sau stop chi con dem thu nhu luc chua phat.
  for(auto& q:outQueuedFrames) q.store(0,std::memory_order_release);
  (void)wasRunning;
 }

 // Tra true neu don sach; false neu ket (backend leak State, khong
 // unprepare/close khi worker/callback con cham vao buffer).
 bool closeInternal(){
  if(std::this_thread::get_id()==workerId&&workerId!=std::thread::id()){
   // close() tu trong callback DSP (worker): khong join chinh minh
   // duoc; ha co, dung thu, bao ket de backend leak State an toan.
   accepting.store(false,std::memory_order_release);
   running.store(false,std::memory_order_release);
   generation.fetch_add(1,std::memory_order_acq_rel);
   if(inHandle) waveInStop(inHandle);
   closeAborted.store(true,std::memory_order_release);
   markLost(7);
   setStatus(U("WinMM close() gọi từ callback audio — không hỗ trợ, "
               "giữ trạng thái, đóng lại từ thread ngoài để thử lại"));
   return false;
  }
  std::lock_guard<std::mutex> lifecycle(lifecycleMutex);
  return closeLocked();
 }
 // N5: close ket KHONG latch vinh vien: moi lan goi lai thu lai tu
 // trang thai hien tai (worker detached xong/inFlight ve 0 thi don
 // tiep duoc). Chi backend moi quyet leak khi bo State (mo thiet bi
 // khac/destructor), va khi leak giu lost/xrun qua weak_ptr.
 bool closeLocked(){
  if(!opened.load(std::memory_order_acquire)&&!inHandle&&!outHandle
     &&(workerDone.load(std::memory_order_acquire)||!worker.joinable())
     &&!closeAborted.load(std::memory_order_acquire))
   return true; // da dong sach truoc do
  closeAborted.store(false,std::memory_order_release);
  generation.fetch_add(1,std::memory_order_acq_rel);
  stopLocked();
  workerStop.store(true,std::memory_order_release);
  if(wakeEvent) SetEvent(wakeEvent);
  bool workerFinished=workerDone.load(std::memory_order_acquire);
  if(worker.joinable()||workerDetached){
   for(int waited=0;!workerDone.load(std::memory_order_acquire);++waited){
    if(waited>=drainTimeoutMs){ workerFinished=false; break; }
    Sleep(1);
   }
   workerFinished=workerDone.load(std::memory_order_acquire);
   if(workerFinished&&worker.joinable()) worker.join();
   else if(worker.joinable()){ worker.detach(); workerDetached=true; }
  }else{
   workerFinished=true;
  }
  if(!workerFinished||!waitInFlightZero(drainTimeoutMs)){
   closeAborted.store(true,std::memory_order_release);
   markLost(6);
   setStatus(U("WinMM đóng bị kẹt: worker/callback chưa xong — "
               "giữ trạng thái, thread/handle/thiết bị cũ còn bị chiếm — gọi đóng lại để thử lại khi đã xong, không unprepare/close"));
   return false;
  }
  if(inHandle){
   waveInReset(inHandle); // tra buffer dang xep, callback muon bi bo
   if(!waitInFlightZero(1000)){
    closeAborted.store(true,std::memory_order_release);
    markLost(6);
    setStatus(U("WinMM đóng bị kẹt sau waveInReset — giữ trạng thái, thread/handle còn bị chiếm — gọi đóng lại để thử lại, "
                "không unprepare/close"));
    return false;
   }
   for(auto& h:inHdr)
    if(h.dwFlags&WHDR_PREPARED)
     waveInUnprepareHeader(inHandle,&h,sizeof(WAVEHDR));
   waveInClose(inHandle);
   inHandle=nullptr;
  }
  if(outHandle){
   waveOutReset(outHandle);
   if(!waitInFlightZero(1000)){
    closeAborted.store(true,std::memory_order_release);
    markLost(6);
    setStatus(U("WinMM đóng bị kẹt sau waveOutReset — giữ trạng thái, thread/handle còn bị chiếm — gọi đóng lại để thử lại, "
                "không unprepare/close"));
    return false;
   }
   for(auto& h:outHdr)
    if(h.dwFlags&WHDR_PREPARED)
     waveOutUnprepareHeader(outHandle,&h,sizeof(WAVEHDR));
   waveOutClose(outHandle);
   outHandle=nullptr;
  }
  for(auto& q:outQueuedFrames) q.store(0,std::memory_order_release);
  opened.store(false,std::memory_order_release);
  closeAborted.store(false,std::memory_order_release);
  closedClean.store(true,std::memory_order_release);
  setStatus(U("WinMM đã đóng"));
  return true;
 }
};

// Doi chieu caps tai index voi cau hinh da khai. Lech identity/ten/
// kenh = index da doi (cam/rut) hoac cau hinh cu: loi ro, khong mo.
juce::Result checkCapsMatch(const StreamConfig& cfg,UINT inId,UINT outId){
 WAVEINCAPSW ic{};
 if(inId>=waveInGetNumDevs()
    ||waveInGetDevCapsW(inId,&ic,sizeof(ic))!=MMSYSERR_NOERROR)
  return juce::Result::fail(U("WinMM thiết bị thu tại index ")
                            +juce::String((int)inId)
                            +U(" không còn — Làm mới rồi chọn lại I-O"));
 WAVEOUTCAPSW oc{};
 if(outId>=waveOutGetNumDevs()
    ||waveOutGetDevCapsW(outId,&oc,sizeof(oc))!=MMSYSERR_NOERROR)
  return juce::Result::fail(U("WinMM thiết bị phát tại index ")
                            +juce::String((int)outId)
                            +U(" không còn — Làm mới rồi chọn lại I-O"));
 juce::String inName=capsName(ic.szPname),outName=capsName(oc.szPname);
 juce::String inIdentity=winMmIdentity(ic.wMid,ic.wPid,inName);
 juce::String outIdentity=winMmIdentity(oc.wMid,oc.wPid,outName);
 if(cfg.input.identity.isEmpty()||cfg.output.identity.isEmpty())
  return juce::Result::fail(U("WinMM cấu hình chưa có identity thiết bị — "
                              "Làm mới rồi chọn lại I-O, không mở theo index trần"));
 if(cfg.input.identity!=inIdentity||cfg.input.name!=inName
    ||cfg.input.inputChannels!=(int)ic.wChannels
    ||cfg.input.outputChannels!=0)
  return juce::Result::fail(U("Chặn WinMM: thiết bị thu tại index đã đổi "
                              "(cắm/rút làm đổi index) — khai: ")+cfg.input.name
                            +U(" / tại index: ")+inName
                            +U(" — Làm mới rồi chọn lại I-O, không mở nhầm"));
 if(cfg.output.identity!=outIdentity||cfg.output.name!=outName
    ||cfg.output.outputChannels!=(int)oc.wChannels
    ||cfg.output.inputChannels!=0)
  return juce::Result::fail(U("Chặn WinMM: thiết bị phát tại index đã đổi "
                              "(cắm/rút làm đổi index) — khai: ")+cfg.output.name
                            +U(" / tại index: ")+outName
                            +U(" — Làm mới rồi chọn lại I-O, không mở nhầm"));
 // dwFormats chung minh 16-bit dung kenh format (mono/stereo):
 // rate khong co bit tuong ung thi chan, khong de driver/ACM
 // resample im lang thanh rate/clock gia. Query/open exact kem
 // WAVE_FORMAT_DIRECT o openInternal la bang chung cuoi.
 DWORD inBit=rateBitFor(cfg.sampleRate,(int)ic.wChannels);
 DWORD outBit=rateBitFor(cfg.sampleRate,2);
 if(inBit==0||outBit==0)
  return juce::Result::fail(U("WinMM tốc độ lấy mẫu không hỗ trợ "
                              "(chỉ 44100/48000/96000): ")
                            +juce::String(cfg.sampleRate));
 if(!(ic.dwFormats&inBit))
  return juce::Result::fail(U("WinMM thiết bị thu không chứng minh 16-bit đúng kênh ở ")
                            +juce::String(cfg.sampleRate)+U(" Hz: ")+inName
                            +U(" — không mở để driver resample im lặng"));
 if(!(oc.dwFormats&outBit))
  return juce::Result::fail(U("WinMM thiết bị phát không chứng minh stereo 16-bit ở ")
                            +juce::String(cfg.sampleRate)+U(" Hz: ")+outName
                            +U(" — không mở để driver resample im lặng"));
 return juce::Result::ok();
}
} // namespace

class WinMmBackend final:public IAudioBackend{
public:
 ~WinMmBackend() override{
  close();
  if(snapshotState()) leakState();
 }
 BackendKind kind() const override{ return BackendKind::WinMM; }
 std::vector<DeviceInfo> listDevices() override{
  std::vector<DeviceInfo> out;
  for(UINT i=0;i<waveInGetNumDevs();++i){
   WAVEINCAPSW c{};
   if(waveInGetDevCapsW(i,&c,sizeof(c))!=MMSYSERR_NOERROR) continue;
   DeviceInfo d;
   d.backend=kind();
   d.id="winmm-in:"+juce::String((int)i);
   d.name=capsName(c.szPname);
   d.identity=winMmIdentity(c.wMid,c.wPid,d.name);
   d.inputChannels=(int)c.wChannels; // kenh that caps bao, khong cat
   d.sampleRates.clear();
   // Chi khai rate da chung minh: bit dwFormats dung kenh format
   // (mono theo bit mono, stereo theo bit stereo) VA query exact
   // QUERY|DIRECT thanh cong (ALLOCATED luc dang mo giu theo bit).
   if(d.inputChannels==1||d.inputChannels==2){
    for(int rate:{44100,48000,96000})
     if((c.dwFormats&rateBitFor(rate,d.inputChannels))
        &&queryFormatProven(true,i,rate,d.inputChannels))
      d.sampleRates.push_back(rate);
   }
   d.note=(d.inputChannels==0||d.inputChannels>64
             ?U("WinMM caps kênh vào bất thường (0 hoặc hơn 64) — không mở")
          :d.inputChannels>2?U("WinMM thu hơn 2 kênh: ánh xạ In1/In2 chưa "
                               "chứng minh (nguy cơ trộn kênh), cần ASIO")
          :(d.sampleRates.empty()?U("WinMM chưa chứng minh sample rate đúng kênh")
            :d.inputChannels==1?U("Thu WinMM mono In1 tuyệt đối")
            :U("Thu WinMM In1/In2 tuyệt đối, In1 không downmix")))
          +U(" | index có thể đổi khi cắm/rút, identity chỉ là model "
             "(wMid/wPid+tên cắt 32) không chứng minh cùng chiếc/clock; "
             "hai chiếc cùng model/tên là mơ hồ và bị chặn khi mở"
             " | In3-In8 cần ASIO");
   out.push_back(d);
  }
  for(UINT i=0;i<waveOutGetNumDevs();++i){
   WAVEOUTCAPSW c{};
   if(waveOutGetDevCapsW(i,&c,sizeof(c))!=MMSYSERR_NOERROR) continue;
   DeviceInfo d;
   d.backend=kind();
   d.id="winmm-out:"+juce::String((int)i);
   d.name=capsName(c.szPname);
   d.identity=winMmIdentity(c.wMid,c.wPid,d.name);
   d.outputChannels=(int)c.wChannels;
   d.sampleRates.clear();
   // Phat chi mo stereo Out1/Out2: mono/kenh bat thuong khong khai
   // rate; >=2 kenh khai rate stereo da chung minh bit+query exact.
   if(d.outputChannels>=2&&d.outputChannels<=64){
    for(int rate:{44100,48000,96000})
     if((c.dwFormats&rateBitFor(rate,2))
        &&queryFormatProven(false,i,rate,2))
      d.sampleRates.push_back(rate);
   }
   d.note=(d.outputChannels==0||d.outputChannels>64
             ?U("WinMM caps kênh ra bất thường (0 hoặc hơn 64) — không mở")
          :d.outputChannels==1?U("WinMM phát mono: cần stereo Out1/Out2, không mở")
          :(d.sampleRates.empty()?U("WinMM chưa chứng minh sample rate stereo")
            :U("Phát WinMM stereo Out1/Out2")))
          +U(" | index có thể đổi khi cắm/rút, identity chỉ là model "
             "(wMid/wPid+tên cắt 32) không chứng minh cùng chiếc/clock; "
             "hai chiếc cùng model/tên là mơ hồ và bị chặn khi mở");
   out.push_back(d);
  }
  return out;
 }
 juce::Result openMulti(const StreamConfig& cfg,AudioCallbackMulti cb) override{
  if(!cb) return juce::Result::fail(U("WinMM openMulti: chưa có callback đa kênh"));
  return openInternal(cfg,nullptr,std::move(cb));
 }
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  if(!cb) return juce::Result::fail(U("WinMM open: chưa có callback"));
  return openInternal(cfg,std::move(cb),nullptr);
 }
 juce::Result start() override{
  auto st=snapshotState();
  if(!st) return juce::Result::fail(U("WinMM chưa mở"));
  return st->startInternal();
 }
 void stop() override{ if(auto st=snapshotState()) st->stopInternal(); }
 void close() override{
  auto st=snapshotState(); if(!st) return;
  juce::String before=st->status();
  bool hadError=st->lostFlag.load(std::memory_order_acquire)
             ||st->xrunCount.load(std::memory_order_acquire)>0;
  if(st->closeInternal()){
   std::lock_guard<std::mutex> lock(backendMutex);
   if(state==st){
    state.reset(); // xruns/deviceLost/latency hien tai ve 0/false
    lastStatus=hadError?U("WinMM đã đóng | lỗi gần nhất: ")+before
                       :U("WinMM đã đóng");
   }
  }else{
   std::lock_guard<std::mutex> lock(backendMutex);
   if(state==st) lastStatus=st->status();
  }
 }
 juce::String status() const override{
  std::shared_ptr<WinMmState> st; juce::String base;
  std::vector<LeakRecord> leaks; int leakTruncated=0;
  { std::lock_guard<std::mutex> lock(backendMutex);
    st=state; base=lastStatus; leaks=leakHistory;
    leakTruncated=leakHistoryTruncated; }
  juce::String out=st?st->status():base;
  // (5) Lich su leak tach khoi trang thai hien tai, ke ca nhieu leak.
  if(leakTruncated>0)
   out+=U(" | leak cũ hơn đã rút gọn khỏi lịch sử: ")
       +juce::String(leakTruncated);
  for(size_t i=0;i<leaks.size();++i){
   auto& r=leaks[i];
   uint64_t x=r.xruns; bool lost=r.lost;
   if(auto alive=r.weak.lock()){
    x=alive->xrunCount.load(std::memory_order_acquire);
    lost=alive->lostFlag.load(std::memory_order_acquire);
   }
   out+=U(" | leak cũ #")+juce::String((int)i+1)
       +U(": xrun ")+juce::String((int64_t)x)
       +(lost?U(", đã mất thiết bị"):U(""))
       +U(" (lịch sử, không phải thiết bị hiện tại)");
  }
  return out;
 }
 int latencyFrames() const override{
  auto st=snapshotState(); return st?st->latencyFrames():0;
 }
 uint64_t xruns() const override{
  // (5) Chi xrun thiet bi hien tai; leak cu nam trong status lich su.
  auto st=snapshotState();
  return st?st->xrunCount.load(std::memory_order_acquire):0;
 }
 bool deviceLost() const override{
  auto st=snapshotState();
  return st?st->lostFlag.load(std::memory_order_acquire):false;
 }
private:
 struct LeakRecord{
  std::weak_ptr<WinMmState> weak;
  uint64_t xruns=0; bool lost=false;
 };
 std::shared_ptr<WinMmState> snapshotState() const{
  std::lock_guard<std::mutex> lock(backendMutex); return state;
 }
 bool calledFromWorker() const{
  auto id=std::this_thread::get_id();
  std::lock_guard<std::mutex> lock(backendMutex);
  if(state&&state->workerId==id) return true;
  for(auto& r:leakHistory)
   if(auto a=r.weak.lock();a&&a->workerId==id) return true;
  return false;
 }
 // N5: leak co chu y mot shared_ptr giu State song mai (callback
 // muon con cham vao), nhung backend giu weak_ptr + snapshot de
 // status/xruns/deviceLost van that sau leak, khong 0/false gia.
 void pushLeakLocked(const LeakRecord& r){
  leakHistory.push_back(r);
  while(leakHistory.size()>8){ // tran lich su, status khong phinh vo han
   leakHistory.erase(leakHistory.begin());
   ++leakHistoryTruncated;
  }
 }
 void leakState(){
  std::shared_ptr<WinMmState> st;
  { std::lock_guard<std::mutex> lock(backendMutex); st=state; state.reset(); }
  if(!st) return;
  LeakRecord r; r.weak=st;
  r.xruns=st->xrunCount.load(std::memory_order_acquire);
  r.lost=st->lostFlag.load(std::memory_order_acquire);
  { std::lock_guard<std::mutex> lock(backendMutex);
    pushLeakLocked(r);
    lastStatus=U("WinMM trạng thái cũ đã leak có chủ ý: thread/handle/"
                 "thiết bị cũ có thể vẫn bị chiếm tới khi tiến trình kết thúc");
  }
  (void)new std::shared_ptr<WinMmState>(st); // giu State song mai (2/5)
 }
 juce::Result openInternal(const StreamConfig& cfg,AudioCallback cb,
                           AudioCallbackMulti cbMulti){
  if(calledFromWorker()) // (6) open/openMulti tu worker bi chan
   return juce::Result::fail(U("WinMM open() từ callback audio — không hỗ trợ"));
  // Validate DU hop dong AudioTypes/Backends TRUOC khi dong stream
  // cu: openMulti ghi de khong bypass, Unknown/backend khac khong map.
  if(!isKnownBackend(cfg.input.backend)||!isKnownBackend(cfg.output.backend)
     ||cfg.input.backend!=kind()||cfg.output.backend!=kind())
   return juce::Result::fail(U("WinMM backend thu/phát chưa chọn hoặc không khớp WinMM (thu=")
                             +backendName(cfg.input.backend)+U(", phát=")
                             +backendName(cfg.output.backend)
                             +U(") — chọn lại I-O, không mở thay backend khác"));
  if(cfg.input.id.isEmpty()||cfg.output.id.isEmpty())
   return juce::Result::fail(U("WinMM chưa chọn đủ thiết bị thu/phát"));
  // ID/identity sai dinh dang chuan AudioTypes J (id co khoang
  // trang/so 0 dan dau, identity tien to wasapi:/asio:/dang hoa
  // WinMM:-WASAPI:-ASIO:, wMid/wPid ngoai 0..65535, ten identity
  // rong) chan ro TRUOC khi dong stream cu, khong de
  // parseWinMmId/checkCapsMatch doan thay. Identity rong/legacy
  // khong tien to da biet van qua duong doi chieu caps exact.
  // Them nhu WASAPI I: id/identity/ten dai bat thuong (>1024) va
  // ten/identity chua C1/bidi/BOM tho (validDeviceIdIdentity chi
  // chan C0/DEL) cung chan o day thay vi qua validate roi lech
  // caps da ve sinh o checkCapsMatch.
  // Vong M: ten/identity rong/toan khoang trang va dai hon tran
  // that szPname (ten >32, identity >50 = tien to toi da 18 + ten
  // caps toi da 32) khong the khop caps, chan o day thay vi lech
  // caps/samePhysicalDevice sau khi da qua validate.
  // Vong N: ten/id/identity chua khoang trang Unicode khong khop
  // ten caps da chuan hoa/id/identity that, chan o day; note chi
  // hien thi nen khong chan khoang trang Unicode.
  // Vong O: ten/identity khoang trang doi va dau to hop mo coi
  // (ke ca note/id) khong khop ten/identity da gop/ve sinh luc
  // open, chan o day; tieng Viet phan ra sau chu goc giu.
  // Vong P: ten/phan ten identity khoang trang dau/cuoi khong
  // khop ten caps da trim, chan o day.
  // Vong R: identity exact winmm:<mid>:<pid>:<ten cfg> + dau to
  // hop Hebrew/Arabic/Indic/Tibetan/kana mo coi (id chua dau to
  // hop bat ky) chan o day truoc khi dong stream cu.
  // Vong S: dau accent Hebrew/Arabic mo coi nhu tren; cfg
  // ten/id/identity/note con fullwidth chan o day.
  if(cfg.input.id.length()>1024||cfg.output.id.length()>1024
     ||cfg.input.name.trim().isEmpty()
     ||cfg.output.name.trim().isEmpty()
     ||cfg.input.identity.trim().isEmpty()
     ||cfg.output.identity.trim().isEmpty()
     ||cfg.input.identity.length()>50
     ||cfg.output.identity.length()>50
     ||cfg.input.name.length()>32||cfg.output.name.length()>32
     ||winMmIdentityNameTooLong(cfg.input.identity)
     ||winMmIdentityNameTooLong(cfg.output.identity)
     ||hasDeviceNameControl(cfg.input.name)
     ||hasDeviceNameControl(cfg.output.name)
     ||hasDeviceNameControl(cfg.input.identity)
     ||hasDeviceNameControl(cfg.output.identity)
     ||hasDeviceNameControl(cfg.input.id)
     ||hasDeviceNameControl(cfg.output.id)
     ||hasDeviceNameControl(cfg.input.note)
     ||hasDeviceNameControl(cfg.output.note)
     ||hasUnicodeSpaceChar(cfg.input.name)
     ||hasUnicodeSpaceChar(cfg.output.name)
     ||hasUnicodeSpaceChar(cfg.input.identity)
     ||hasUnicodeSpaceChar(cfg.output.identity)
     ||hasUnicodeSpaceChar(cfg.input.id)
     ||hasUnicodeSpaceChar(cfg.output.id)
     ||cfg.input.name.contains("  ")
     ||cfg.output.name.contains("  ")
     ||cfg.input.identity.contains("  ")
     ||cfg.output.identity.contains("  ")
     ||cfg.input.name.trim()!=cfg.input.name
     ||cfg.output.name.trim()!=cfg.output.name
     ||winMmIdentityNameUntrimmed(cfg.input.identity)
     ||winMmIdentityNameUntrimmed(cfg.output.identity)
     ||hasOrphanAnyCombiningMark(cfg.input.name)
     ||hasOrphanAnyCombiningMark(cfg.output.name)
     ||hasOrphanAnyCombiningMark(cfg.input.identity)
     ||hasOrphanAnyCombiningMark(cfg.output.identity)
     ||hasAnyCombiningMark(cfg.input.id)
     ||hasAnyCombiningMark(cfg.output.id)
     ||hasOrphanAnyCombiningMark(cfg.input.note)
     ||hasOrphanAnyCombiningMark(cfg.output.note)
     ||hasFullwidthChar(cfg.input.name)
     ||hasFullwidthChar(cfg.output.name)
     ||hasFullwidthChar(cfg.input.identity)
     ||hasFullwidthChar(cfg.output.identity)
     ||hasFullwidthChar(cfg.input.id)
     ||hasFullwidthChar(cfg.output.id)
     ||hasFullwidthChar(cfg.input.note)
     ||hasFullwidthChar(cfg.output.note)
     ||!winMmIdentityExact(cfg.input.identity,cfg.input.name)
     ||!winMmIdentityExact(cfg.output.identity,cfg.output.name)
     ||!validDeviceIdIdentity(cfg.input,true)
     ||!validDeviceIdIdentity(cfg.output,false))
   return juce::Result::fail(U("WinMM ID/identity thiết bị sai định dạng "
                               "chuẩn — Làm mới rồi chọn lại I-O"));
  if(cfg.input.id==cfg.output.id)
   return juce::Result::fail(U("WinMM thu/phát cùng một endpoint, không phải cặp vào/ra"));
  if(cfg.sampleRate!=44100&&cfg.sampleRate!=48000&&cfg.sampleRate!=96000)
   return juce::Result::fail(U("WinMM tốc độ lấy mẫu không hỗ trợ "
                               "(chỉ 44100/48000/96000): ")
                             +juce::String(cfg.sampleRate));
  // Rate cfg da khai phai chua rate chon (nhu WASAPI J):
  // listDevices chi hua rate exact da chung minh bit+query, cfg
  // khai danh sach khong rong ma rate chon nam ngoai, hoac danh
  // sach chua rate khong ho tro/trung lap/dai bat thuong la cfg
  // cu/lech danh sach that: chan ro o day TRUOC khi dong stream
  // cu thay vi de checkCapsMatch/validateDevicePair bao mo ho.
  // Danh sach rong khong chan o lop nay; validateDevicePair
  // exact voi danh sach that o duoi quyet dinh nhu truoc.
  {
   auto declaredRatesOk=[&](const DeviceInfo& d){
    if(d.sampleRates.size()>64) return false;
    bool containsChosen=d.sampleRates.empty();
    for(size_t i=0;i<d.sampleRates.size();++i){
     int r=d.sampleRates[i];
     if(r!=44100&&r!=48000&&r!=96000) return false;
     if(r==cfg.sampleRate) containsChosen=true;
     for(size_t j=0;j<i;++j)
      if(d.sampleRates[j]==r) return false;
    }
    return containsChosen;};
   if(!declaredRatesOk(cfg.input)||!declaredRatesOk(cfg.output))
    return juce::Result::fail(U("WinMM sample rate đã khai không chứa "
                                "rate chọn hoặc danh sách rate sai định "
                                "dạng — Làm mới rồi chọn lại I-O"));
  }
  if(cfg.input.outputChannels!=0||cfg.output.inputChannels!=0)
   return juce::Result::fail(U("WinMM kênh chéo thu/phát khai không hợp lệ "
                               "(thiết bị thu không có kênh ra, thiết bị "
                               "phát không có kênh vào) — Làm mới rồi "
                               "chọn lại I-O"));
  if(cfg.input.inputChannels>2)
   return juce::Result::fail(U("Chặn WinMM: thiết bị thu khai ")
                             +juce::String(cfg.input.inputChannels)
                             +U(" kênh, ánh xạ In1/In2 chưa chứng minh "
                                "(mở 2 kênh có thể trộn In3-In8) — cần ASIO: ")
                             +cfg.input.name);
  if(cfg.input.inputChannels<0||cfg.input.inputChannels>64
     ||cfg.output.outputChannels<0||cfg.output.outputChannels>64)
   return juce::Result::fail(U("WinMM số kênh khai không hợp lệ: ")
                             +cfg.input.name+" / "+cfg.output.name);
  if(cfg.output.outputChannels==0)
   return juce::Result::fail(U("WinMM chưa xác lập số kênh ra thật: ")
                             +cfg.output.name);
  if(!samePhysicalDevice(cfg.input,cfg.output))
   return juce::Result::fail(U("Chặn WinMM: thu/phát khác thiết bị, khác clock "
                               "(identity chỉ là model, tên phải khớp chặt): ")
                             +cfg.input.name+" / "+cfg.output.name);
  // Chan kenh/buffer TRUOC khi dong stream cu, khong giam/nang im lang.
  if(cfg.inputChannelCount>2)
   return juce::Result::fail(U("Chặn WinMM: yêu cầu In1..In")
                             +juce::String(cfg.inputChannelCount)
                             +U(" nhưng WinMM chưa chứng minh In3-In8, cần ASIO"
                                " — không cắt kênh im lặng"));
  if(cfg.inputChannelCount<1)
   return juce::Result::fail(U("WinMM số kênh vào yêu cầu không hợp lệ: ")
                             +juce::String(cfg.inputChannelCount));
  if(cfg.input.inputChannels<=0)
   return juce::Result::fail(U("WinMM chưa xác lập số kênh vào thật: ")
                             +cfg.input.name);
  if(cfg.inputChannelCount>cfg.input.inputChannels)
   return juce::Result::fail(U("Chặn WinMM: yêu cầu ")
                             +juce::String(cfg.inputChannelCount)
                             +U(" kênh vào nhưng thiết bị thu chỉ có ")
                             +juce::String(cfg.input.inputChannels)
                             +U(" kênh thật: ")+cfg.input.name);
  if(cfg.pairStart!=0)
   return juce::Result::fail(U("Chặn WinMM: chỉ chứng minh In1/In2 "
                               "(pairStart phải 0), cặp kênh khác cần ASIO"));
  if(cfg.output.outputChannels<2)
   return juce::Result::fail(U("Chặn WinMM: thiết bị phát không phải stereo "
                               "Out1/Out2: ")+cfg.output.name);
  if(cfg.bufferFrames<64||cfg.bufferFrames>8192
     ||(cfg.bufferFrames&(cfg.bufferFrames-1))!=0)
   return juce::Result::fail(U("WinMM bộ đệm không hợp lệ (64..8192, lũy thừa 2): ")
                             +juce::String(cfg.bufferFrames)
                             +U(" — không tự nâng đệm im lặng"));
  UINT inId=0,outId=0;
  if(!parseWinMmId(cfg.input.id,"winmm-in:",waveInGetNumDevs(),inId)
     ||!parseWinMmId(cfg.output.id,"winmm-out:",waveOutGetNumDevs(),outId))
   return juce::Result::fail(U("WinMM ID thiết bị không hợp lệ — Làm mới rồi chọn lại I-O"));
  if(auto r=checkCapsMatch(cfg,inId,outId);r.failed()) return r;
  {
   auto devs=listDevices();
   int inHits=0,outHits=0;
   for(auto& d:devs){
    if(d.backend==kind()&&d.id==cfg.input.id) ++inHits;
    if(d.backend==kind()&&d.id==cfg.output.id) ++outHits;
   }
   if(inHits!=1||outHits!=1||!validateDevicePair(devs,cfg.input,cfg.output))
    return juce::Result::fail(U("Chặn WinMM: cặp thu/phát mơ hồ hoặc khác clock "
                                "trong danh sách thật (hai chiếc cùng model/tên "
                                "không phân biệt được bằng identity model) — "
                                "Làm mới rồi chọn đúng một soundcard: ")
                              +cfg.input.name+" / "+cfg.output.name);
  }

  close(); // thu dong sach/retry dong ket truoc
  if(state) leakState(); // van ket: leak co khai roi moi mo state moi
  auto st=std::make_shared<WinMmState>();
  { std::lock_guard<std::mutex> lock(backendMutex); state=st; }
  st->config=cfg;
  st->callback=std::move(cb);
  st->callbackMulti=std::move(cbMulti);
  st->inId=inId;
  st->outId=outId;
  st->expectedInIdentity=cfg.input.identity;
  st->expectedOutIdentity=cfg.output.identity;
  st->expectedInName=cfg.input.name;
  st->expectedOutName=cfg.output.name;
  {
   // wMid/wPid thu/phat khac nhau: samePhysicalDevice AudioTypes J
   // da chan cung o validate tren (khac model chac chan), nen canh
   // bao nay chi con la lop phong thu neu identity legacy khong
   // parse duoc ma van qua doi chieu caps exact.
   int inMid=0,inPid=0,outMid=0,outPid=0;
   bool parsed=parseWinMmMidPid(cfg.input.identity,inMid,inPid)
            &&parseWinMmMidPid(cfg.output.identity,outMid,outPid);
   st->midPidMismatch.store(!parsed||inMid!=outMid||inPid!=outPid,
                            std::memory_order_release);
  }
  // Dem that dung cfg.bufferFrames, ke ca <256: khong nang 256 im lang.
  st->framesPerBuffer=cfg.bufferFrames;

  auto fail=[this,st](const juce::String& msg){
   st->setStatus(msg);
   if(!st->closeInternal()){
    bool isCurrent=false;
    { std::lock_guard<std::mutex> lock(backendMutex); isCurrent=(state==st); }
    if(isCurrent) leakState();
    else{
     LeakRecord r; r.weak=st;
     r.xruns=st->xrunCount.load(std::memory_order_acquire);
     r.lost=st->lostFlag.load(std::memory_order_acquire);
     { std::lock_guard<std::mutex> lock(backendMutex); pushLeakLocked(r); }
     (void)new std::shared_ptr<WinMmState>(st);
    }
   }else{
    st->setStatus(msg);
    std::lock_guard<std::mutex> lock(backendMutex);
    if(state==st){ state.reset(); lastStatus=msg; }
   }
   return juce::Result::fail(msg);
  };

  int nCh=cfg.inputChannelCount; // khai ngoai try: status sau catch con dung (CI278 C2065)
  int formatCh=cfg.input.inputChannels;
  try{
  st->wakeEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
  if(!st->wakeEvent)
   return fail(U("WinMM không tạo được event worker"));
  st->worker=std::thread([st]{ st->workerLoop(); });
  st->workerId=st->worker.get_id();
  SetThreadPriority(st->worker.native_handle(),THREAD_PRIORITY_HIGHEST);

  // Doi chieu lai ngay truoc khi mo, hep cua so index doi giua chung.
  if(auto r=checkCapsMatch(cfg,inId,outId);r.failed())
   return fail(r.getErrorMessage());

  nCh=cfg.inputChannelCount;
  // In1 tuyet doi: mo format theo kenh THAT cua thiet bi (stereo),
  // chi lay kenh 1 theo stride; mo mono tren thiet bi stereo co the
  // downmix L+R thanh In1 gia.
  formatCh=cfg.input.inputChannels;
  st->formatChannels=formatCh;
  WAVEFORMATEX fmt=pcm16Format(cfg.sampleRate,formatCh);
  // QUERY|DIRECT + open DIRECT: ACM khong duoc doi rate/kenh im lang.
  if(waveInOpen(nullptr,inId,&fmt,0,0,
                WAVE_FORMAT_QUERY|WAVE_FORMAT_DIRECT)!=MMSYSERR_NOERROR)
   return fail(U("WinMM không hỗ trợ format thu exact đã chọn "
                 "(không cho ACM đổi rate/kênh im lặng)"));
  WAVEFORMATEX fmtOut=pcm16Format(cfg.sampleRate,2);
  if(waveOutOpen(nullptr,outId,&fmtOut,0,0,
                 WAVE_FORMAT_QUERY|WAVE_FORMAT_DIRECT)!=MMSYSERR_NOERROR)
   return fail(U("WinMM không hỗ trợ format phát stereo exact đã chọn "
                 "(không cho ACM đổi rate/kênh im lặng)"));

  // StateRef leak co chu y (nho): callback muon lock weak_ptr (2).
  auto* stateRef=new WinMmState::StateRef{st};
  if(waveInOpen(&st->inHandle,inId,&fmt,(DWORD_PTR)&WinMmState::inProc,
                (DWORD_PTR)stateRef,
                CALLBACK_FUNCTION|WAVE_FORMAT_DIRECT)!=MMSYSERR_NOERROR)
   return fail(U("Không mở được WinMM thu: ")+cfg.input.name);
  if(waveOutOpen(&st->outHandle,outId,&fmtOut,(DWORD_PTR)&WinMmState::outProc,
                 (DWORD_PTR)stateRef,
                 CALLBACK_FUNCTION|WAVE_FORMAT_DIRECT)!=MMSYSERR_NOERROR)
   return fail(U("Không mở được WinMM phát: ")+cfg.output.name);

  for(auto& b:st->insBuf) b.assign((size_t)st->framesPerBuffer,0.0f);
  st->outL.assign((size_t)st->framesPerBuffer,0.0f);
  st->outR.assign((size_t)st->framesPerBuffer,0.0f);
  st->zeroR.assign((size_t)st->framesPerBuffer,0.0f);
  for(int i=0;i<WinMmState::numBuffers;++i){
   st->inData[i].assign((size_t)st->framesPerBuffer*(size_t)formatCh,0);
   st->outData[i].assign((size_t)st->framesPerBuffer*2,0);
   st->inHdr[i]={};
   st->inHdr[i].lpData=(LPSTR)st->inData[i].data();
   st->inHdr[i].dwBufferLength=(DWORD)(st->inData[i].size()*sizeof(int16_t));
   st->inHdr[i].dwUser=(DWORD_PTR)(uint32_t)i; // chi index (2)
   if(waveInPrepareHeader(st->inHandle,&st->inHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR
      ||!st->queueInBuffer(i))
    return fail(U("WinMM chuẩn bị buffer thu lỗi"));
   st->outHdr[i]={};
   st->outHdr[i].lpData=(LPSTR)st->outData[i].data();
   st->outHdr[i].dwBufferLength=(DWORD)(st->outData[i].size()*sizeof(int16_t));
   st->outHdr[i].dwUser=(DWORD_PTR)(uint32_t)i;
   if(waveOutPrepareHeader(st->outHandle,&st->outHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR)
    return fail(U("WinMM chuẩn bị buffer phát lỗi"));
  }
  }catch(...){
   // CI277: khong tao duoc worker thread / cap phat buffer loi
   // thanh loi mo ro, dong sach state vua tao, khong sap/treo.
   return fail(U("WinMM không tạo được worker thread/buffer — đã dừng an toàn, thử mở lại thiết bị"));
  }
  st->opened.store(true,std::memory_order_release);
  st->setStatus(U("WinMM đã mở ")+juce::String(cfg.sampleRate)+U(" Hz, ")
                +juce::String(nCh)+U(" kênh vào yêu cầu (format thu ")
                +juce::String(formatCh)+U(" kênh thật, In1 không downmix), đệm ")
                +juce::String(st->framesPerBuffer)+"x"
                +juce::String(WinMmState::numBuffers)
                +(st->framesPerBuffer<256
                  ?U(" | đệm nhỏ: nguy cơ gap/xrun WinMM cao, "
                     "gap sẽ được đánh dấu khi bỏ mẫu")
                  :juce::String()));
  return juce::Result::ok();
 }
 mutable std::mutex backendMutex; // (6) state/leakHistory/lastStatus
 std::shared_ptr<WinMmState> state;
 std::vector<LeakRecord> leakHistory;
 int leakHistoryTruncated=0;
 juce::String lastStatus{U("WinMM chưa mở")};
};
std::unique_ptr<IAudioBackend> makeWinMmBackend(){
 return std::make_unique<WinMmBackend>();
}
} // namespace mn
#else
namespace mn{std::unique_ptr<IAudioBackend> makeWinMmBackend(){return nullptr;}}
#endif
