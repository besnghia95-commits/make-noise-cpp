#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <cmath>
#include <functional>
#include <vector>
#include <set>
#include <algorithm>
namespace mn {
// Unknown = chua chon/chua xac lap backend (mac dinh an toan cua
// DeviceInfo/StreamConfig). Gia tri 0..3 giu nguyen de khong doi id
// combo Main (enum+1) va settings cu; Unknown=4 khong phai backend
// that: khong ghep cap, khong validate qua, khong mo duoc.
enum class BackendKind { WinMM, WasapiShared, WasapiExclusive, Asio, Unknown };
inline bool isKnownBackend(BackendKind k){
 return k==BackendKind::WinMM||k==BackendKind::WasapiShared
     ||k==BackendKind::WasapiExclusive||k==BackendKind::Asio;}
inline juce::String backendName(BackendKind k){
 switch(k){case BackendKind::WinMM:return "WinMM";case BackendKind::WasapiShared:return "WASAPI Shared";
 case BackendKind::WasapiExclusive:return "WASAPI Exclusive";case BackendKind::Asio:return "ASIO";
 case BackendKind::Unknown:return juce::String::fromUTF8("Chưa chọn backend");}
 return juce::String::fromUTF8("Backend không hợp lệ");}
// inputChannels/outputChannels la so kenh backend KHAI cho duong mo
// hien tai, khong nhat thiet la tong kenh vat ly: WASAPI capture mix
// >2 khai 0 (khong mo duoc kenh tuyet doi, can ASIO), WASAPI render
// mix >2 khai 2 (Out1/Out2 da chung minh, khong phai tong kenh);
// WinMM thu >2 khai kenh caps that nhung open() chan cung ly do tron
// kenh. 0 = chua xac lap/khong mo duoc, validate chan mo, khong gia
// dat. sampleRates rong = CHUA CHUNG MINH rate nao (vd WinMM mono
// khong co bang stereo, WASAPI capture mix >2): khong duoc hien nhu
// da ho tro; backend open phai chung minh format exact (QUERY/probe)
// va bao loi neu khong duoc, truoc khi start. Danh sach co the chua
// rate ngoai mien san pham (ASIO khai toan bo driver) nhung cap
// thu/phat chi ghep duoc khi hai phia co it nhat mot rate san pham
// chung (44,1/48/96 kHz), hoac mot phia chua khai rate nao.
struct DeviceInfo{ BackendKind backend=BackendKind::Unknown; juce::String id,name; int inputChannels=0,outputChannels=0;
 std::vector<int> sampleRates; juce::String note;
 // Danh tinh phan cung: WASAPI container/parent = manh (cung chiec/clock);
 // WinMM wMid/wPid chi la model (nhieu chiec cung model) nen khong du
 // chung minh cung chiec: van phai khop ten + khong mo ho trong danh sach.
 juce::String identity; };

inline bool isSupportedSampleRate(int rate){
 return rate==44100||rate==48000||rate==96000;}
// Danh sach rate DA KHAI phai la dang backend that ghi ra: toi da 64,
// khong trung, rate duong; ngoai ASIO chi rate san pham exact da
// probe/query (WASAPI/WinMM J chan cfg chua rate khong ho tro/trung/
// dai bat thuong o validate backend, AudioTypes chan cung chuan o
// ghep cap/validate truoc khi dong stream cu). ASIO duoc khai rate
// ngoai mien san pham cua driver (88,2/192...) nhung van khong
// trung/khong duong/dai bat thuong. Rong = chua chung minh, hop le.
inline bool validDeclaredRates(const DeviceInfo& d){
 if(d.sampleRates.size()>64) return false;
 for(size_t i=0;i<d.sampleRates.size();++i){
  int r=d.sampleRates[i];
  if(r<=0) return false;
  if(d.backend!=BackendKind::Asio&&!isSupportedSampleRate(r))
   return false;
  for(size_t j=0;j<i;++j) if(d.sampleRates[j]==r) return false;}
 return true;}
inline bool hasCommonDeclaredRate(const DeviceInfo& a,const DeviceInfo& b){
 // Khai rate ma khong rate nao dung duoc (chi 22,05/88,2/192 kHz)
 // la khong mo duoc o rate san pham: khong ghep cap ke ca khi phia
 // kia chua khai rate (rong = chua chung minh, backend open chung
 // minh exact; khai rac la da chung minh khong dung duoc).
 if(!validDeclaredRates(a)||!validDeclaredRates(b)) return false;
 auto usable=[](const DeviceInfo& d){
  for(int r:d.sampleRates) if(isSupportedSampleRate(r)) return true;
  return false;};
 if((!a.sampleRates.empty()&&!usable(a))
    ||(!b.sampleRates.empty()&&!usable(b))) return false;
 if(a.sampleRates.empty()||b.sampleRates.empty()) return true;
 for(int r:a.sampleRates)
  if(isSupportedSampleRate(r))
   for(int q:b.sampleRates) if(q==r) return true;
 return false;}
inline std::set<juce::String> deviceNameTokens(juce::String n){
 n=n.toLowerCase(); juce::String clean;
 for(auto c:n) clean+=juce::CharacterFunctions::isLetterOrDigit(c)?juce::String::charToString(c):" ";
 std::set<juce::String> out;
 for(auto& t:juce::StringArray::fromTokens(clean," ","")){
  static const char* genericTokens[]={"headset","input","output","line","mic","microphone","speakers","speaker","headphones","device","audio","wave","usb","hd","192k","192khz","96k","96khz","48k","48khz","44k","sound","card","interface","digital","analog","stereo","mono","pro","plus","mini","usb2","usb3","wasapi","winmm","asio"};
  bool bad=false; for(auto g:genericTokens) if(t==g) bad=true;
  if(t.length()>=2&&!bad) out.insert(t);}
 return out;
}
inline int findPairedDevice(const std::vector<DeviceInfo>&,int,bool);
// Thiet bi co the nam trong cap mo duoc hien tai: phat phai stereo
// Out1/Out2; thu ngoai ASIO chi 1..2 kenh tuyet doi (WinMM/WASAPI
// thu >2 chua chung minh anh xa, can ASIO). Ghep cap/uu tien khong
// duoc chon cap chac chan bi open() chan (phat mono, thu >2).
inline bool pairableInput(const DeviceInfo& d){
 // Kenh cheo cung phai trong mien that 0..64, WinMM thu khong co
 // kenh ra (khac 0 la cfg/list hong, WinMM L chan o validate
 // backend): ghep cap khong chon cap chac chan bi open() chan.
 // ASIO/WASAPI kenh cheo trong mien giu nguyen (ASIO cung driver
 // hai chieu, WASAPI L chi chan ngoai 0..64).
 return isKnownBackend(d.backend)&&d.inputChannels>0
  &&d.inputChannels<=64
  &&d.outputChannels>=0&&d.outputChannels<=64
  &&(d.backend!=BackendKind::WinMM||d.outputChannels==0)
  &&(d.backend==BackendKind::Asio||d.inputChannels<=2);}
inline bool pairableOutput(const DeviceInfo& d){
 return isKnownBackend(d.backend)&&d.outputChannels>=2
  &&d.outputChannels<=64
  &&d.inputChannels>=0&&d.inputChannels<=64
  &&(d.backend!=BackendKind::WinMM||d.inputChannels==0);}
inline bool sameDeviceName(const juce::String& a,const juce::String& b){
 // Ten giong het nhau chua du: ten rong/chung chung mot token
 // (Microphone, Behringer, SoundCard) giong het o hai endpoint van
 // khong chung minh cung chiec/clock. Chi token model/cover o duoi
 // moi quyet dinh; identity manh (WASAPI container) xet rieng.
 auto ta=deviceNameTokens(a),tb=deviceNameTokens(b);
 if(ta.empty()||tb.empty()) return false;
 // Mot token hang chung (Behringer, Focusrite...) khong chung minh cung
 // model/clock. Can >=2 token khop, hoac 1 token model co chu so
 // (UMC204HD). Ten WinMM cat: XS khop + SoundCar tien to SoundCard = 2.
 // Hai model khac nhau cung hang (Scarlett 2i2 / 4i4) khong ghep du
 // trung token hang+dong: token co chu so phai trung nhau.
 auto modelTokens=[](const std::set<juce::String>& ts){std::set<juce::String> m;
  for(auto& t:ts){bool d=false;for(auto c:t)if(juce::CharacterFunctions::isDigit(c))d=true;
   if(d)m.insert(t);}return m;};
 auto ma=modelTokens(ta),mb=modelTokens(tb);
 // Mot ben co model co chu so, ben kia khong co/khac: khong du chung
 // minh cung model (Focusrite Scarlett <-> Scarlett 2i2 van mo ho).
 if(ma.empty()!=mb.empty())return false;
 if(!ma.empty()){bool common=false;
  for(auto& t:ma)if(mb.count(t))common=true;
  if(!common)return false;}
 auto hitToken=[](const juce::String& t,const std::set<juce::String>& ts){
  if(ts.count(t))return true;
  for(auto& u:ts){auto sh=t.length()<u.length()?t:u;auto lo=t.length()<u.length()?u:t;
   if(sh.length()>=4&&lo.startsWith(sh))return true;}
  return false;};
 int matches=0; bool modelToken=false;
 for(auto& t:ta) if(hitToken(t,tb)){++matches;
   bool digit=false; for(auto c:t) if(juce::CharacterFunctions::isDigit(c)) digit=true;
   if(digit&&t.length()>=4) modelToken=true;}
 // Hai token hang/dong chung chua du: moi token cua ben ngan hon phai
 // khop (XS+SoundCar khop XS+SoundCard; Behringer+UMC khong khop
 // Behringer+Xenyx). Mot token model co chu so (UMC204HD) thi du.
 size_t shorter=ta.size()<tb.size()?ta.size():tb.size();
 int cover=0;
 for(auto& t:(ta.size()<=tb.size()?ta:tb)) if(hitToken(t,ta.size()<=tb.size()?tb:ta)) ++cover;
 return modelToken||(matches>=2&&cover==(int)shorter);
}
inline bool isZeroGuidIdentity(const juce::String& id){
 auto s=id.toLowerCase().removeCharacters("{}- ");
 return s.contains("00000000000000000000000000000000");}
// Ky tu khong duoc nam tho trong ten/id/identity/note thiet bi:
// C0/DEL, C1 (U+0080..U+009F), zero-width (U+200B..U+200F),
// word-joiner (U+2060), tach dong/doan (U+2028/U+2029), bidi
// override/isolate (U+202A..U+202E, U+2066..U+2069) gia mao ten
// khac tren UI/cfg, BOM (U+FEFF) giua chuoi, format vo hinh con
// sot soft hyphen (U+00AD), Arabic letter mark (U+061C),
// Mongolian vowel separator (U+180E), format cu (U+206A..U+206F),
// interlinear annotation (U+FFF9..U+FFFB) WASAPI/WinMM/Main L ve
// sinh/chan rieng o backend, va format Main/WASAPI/WinMM M con sot
// combining grapheme joiner (U+034F), Khmer inherent aq/aa
// (U+17B4/U+17B5), braille blank (U+2800), Hangul filler (U+3164),
// halfwidth Hangul filler (U+FFA0), shorthand format
// (U+1BCA0..U+1BCA3), musical begin/end beam/slur/phrase
// (U+1D173..U+1D17A), language tag (U+E0001), tag space..cancel
// tag (U+E0020..U+E007F) hai backend M ve sinh/chan rieng, va
// format Main/Menu/Config/WASAPI/WinMM N con sot variation
// selector (U+FE00..U+FE0F/U+E0100..U+E01EF), hangul filler
// (U+115F/U+1160), object replacement (U+FFFC), noncharacter
// (U+FDD0..U+FDEF va xFFFE/xFFFF moi mat phang), tag chua gan
// (U+E0080..U+E00FF) hai backend N ve sinh/chan rieng, va
// format Main/Menu/Config/Capture/WASAPI/WinMM O con sot
// Mongolian variation selector (U+180B..U+180D/U+180F), U+2065
// chua gan, specials (U+FFF0..U+FFF8) hai backend O ve sinh/chan
// rieng, va toan tu vo hinh Menu/Config/Main/WASAPI/WinMM P con
// sot (U+2061..U+2064 function application/invisible times/
// separator/plus) hai backend P ve sinh/chan rieng, va format Cf
// con sot Menu/Config/Stage7/Main/WASAPI/WinMM Q (U+0600..U+0605,
// U+06DD, U+070F, U+0890..U+0891, U+08E2, U+110BD, U+110CD,
// U+13430..U+1343F) + surrogate le (U+D800..U+DFFF)/codepoint qua
// U+10FFFF hai backend Q ve sinh/chan rieng: chuoi chua chung
// khong phai Unicode hop le/ten that da ve sinh.
// WASAPI/WinMM ve sinh ten tai nguon (WASAPI kep 256, WinMM
// szPname 32); AudioTypes gom cung mien o hasControlChar de ghep
// cap/validate/openMulti (ke ca ASIO) chan truoc khi dong stream
// cu, cfg/list con ky tu tho la dang cu/gia, Refresh chon lai
// thay vi hien ten gia mao roi lech doi chieu caps/endpoint da
// ve sinh luc open.
// CI279: toan bo Cf Unicode (bang sinh tu Unicode 15) + mien cu.
inline bool isFormatCfChar(int c){
 static const int kRanges[][2]={
  {173,173}, {1536,1541}, {1564,1564}, {1757,1757}, {1807,1807}, {2192,2193},
  {2274,2274}, {6158,6158}, {8203,8207}, {8234,8238}, {8288,8292}, {8294,8303},
  {65279,65279}, {65529,65531}, {69821,69821}, {69837,69837}, {78896,78911}, {113824,113827},
  {119155,119162}, {917505,917505}, {917536,917631},
 };
 int lo=0,hi=(int)(sizeof(kRanges)/sizeof(kRanges[0]))-1;
 while(lo<=hi){int mid=(lo+hi)/2;
  if(c<kRanges[mid][0])hi=mid-1;
  else if(c>kRanges[mid][1])lo=mid+1; else return true;}
 return false;}
inline bool isInvisibleOrControlChar(int c){
 return isFormatCfChar(c)||c<0x20||(c>=0x7F&&c<=0x9F)
  ||(c>=0x200B&&c<=0x200F)||c==0x2060
  ||c==0x2028||c==0x2029
  ||(c>=0x202A&&c<=0x202E)||(c>=0x2066&&c<=0x2069)
  ||c==0xFEFF
  ||c==0x00AD||c==0x061C||c==0x180E
  ||(c>=0x206A&&c<=0x206F)||(c>=0xFFF9&&c<=0xFFFB)
  ||c==0x034F||c==0x17B4||c==0x17B5||c==0x2800
  ||c==0x3164||c==0xFFA0
  ||(c>=0x1BCA0&&c<=0x1BCA3)||(c>=0x1D173&&c<=0x1D17A)
  ||c==0x115F||c==0x1160||c==0xFFFC
  ||(c>=0xFDD0&&c<=0xFDEF)
  ||(c<=0x10FFFF&&(c&0xFFFE)==0xFFFE)
  ||(c>=0xFE00&&c<=0xFE0F)||(c>=0xE0100&&c<=0xE01EF)
  ||(c>=0x180B&&c<=0x180D)||c==0x180F||c==0x2065
  ||(c>=0x2061&&c<=0x2064)
  ||(c>=0xFFF0&&c<=0xFFF8)
  ||(c>=0x0600&&c<=0x0605)||c==0x06DD||c==0x070F
  ||(c>=0x0890&&c<=0x0891)||c==0x08E2
  ||c==0x110BD||c==0x110CD
  // CI287: ca khoi Egyptian Hieroglyphs U+13000..U+1343F (gom
  // format control U+13430..U+1343F) coi la ky tu gia mao trong
  // ten/id/identity thiet bi: ten driver that khong chua tuong
  // hinh, listed ve sinh thanh khoang trang, cfg tho bi chan.
  // Danh doi: ten chua tuong hinh that cung thanh khoang trang.
  ||(c>=0x13000&&c<=0x1343F)
  ||(c>=0xD800&&c<=0xDFFF)||c>0x10FFFF
  ||c==0xFFFD
  ||c==0xE0001||(c>=0xE0020&&c<=0xE00FF);}
// Khoang trang Unicode (NBSP U+00A0, ogham U+1680,
// U+2000..U+200A, narrow U+202F, medium U+205F, ideographic
// U+3000) WASAPI/WinMM N chuan hoa thanh khoang trang thuong
// trong ten khi doc va chan tho trong cfg ten/id/identity:
// khong phai khoang trang thuong trong doi chieu exact, ten
// toan khoang trang Unicode la ten rong gia, suffix chi khoang
// trang Unicode khong thanh identity manh. Note chi hien thi
// van cho phep nhu hai backend N.
inline bool isUnicodeSpaceChar(int c){
 return c==0x00A0||c==0x1680
  ||(c>=0x2000&&c<=0x200A)
  ||c==0x202F||c==0x205F||c==0x3000;}
inline bool hasUnicodeSpaceChar(const juce::String& s){
 for(auto ch:s) if(isUnicodeSpaceChar((int)ch)) return true;
 return false;}
// Fullwidth U+FF01..U+FF5E (vong T, dong bo WASAPI/WinMM/
// AudioEngine S): ten friendly/caps/listed da chuan hoa ve
// ASCII khi doc, cfg ten/id/identity/note con fullwidth tho
// khong khop ten/id/identity that luc open, hai backend S chan
// o validate backend; AudioTypes chan cung chuan o ghep cap/
// validate truoc khi dong stream cu (ke ca ASIO: ten driver
// listed qua AudioEngine cleanText cung chuan hoa ASCII).
// Suffix chi fullwidth khong tinh ky tu that o hasIdSuffix/
// identity legacy/ten WinMM. Ngoai mien U+FF5F giu nguyen.
inline bool isFullwidthChar(int c){
 return c>=0xFF01&&c<=0xFF5E;}
inline bool hasFullwidthChar(const juce::String& s){
 for(auto ch:s) if(isFullwidthChar((int)ch)) return true;
 return false;}
// Dau to hop chinh (tieng Viet U+0300..U+036F + mien phu
// WASAPI/WinMM O): mo coi dau chuoi/sau khoang trang (WinMM ca
// sau dau hai cham phan ten identity) khong co chu goc de bam,
// hien nhu rong/dau cham vong ma van chon duoc, hai backend O ve
// sinh thanh khoang trang khi doc va chan tho o validate; sau chu
// goc la tieng Viet phan ra that, giu. Suffix chi dau to hop
// khong tinh ky tu that o hasIdSuffix/identity legacy/ten WinMM.
// CI279: toan bo dau to hop Mn/Me/Mc Unicode 15 (accent/stress/
// Greek/Arabic Extended/Indic...): mo coi sach, sau chu goc giu.
inline bool isUnicodeCombiningMarkChar(int c){
 static const int kRanges[][2]={
  {768,879}, {1155,1161}, {1425,1469}, {1471,1471}, {1473,1474}, {1476,1477},
  {1479,1479}, {1552,1562}, {1611,1631}, {1648,1648}, {1750,1756}, {1759,1764},
  {1767,1768}, {1770,1773}, {1809,1809}, {1840,1866}, {1958,1968}, {2027,2035},
  {2045,2045}, {2070,2073}, {2075,2083}, {2085,2087}, {2089,2093}, {2137,2139},
  {2200,2207}, {2250,2273}, {2275,2307}, {2362,2364}, {2366,2383}, {2385,2391},
  {2402,2403}, {2433,2435}, {2492,2492}, {2494,2500}, {2503,2504}, {2507,2509},
  {2519,2519}, {2530,2531}, {2558,2558}, {2561,2563}, {2620,2620}, {2622,2626},
  {2631,2632}, {2635,2637}, {2641,2641}, {2672,2673}, {2677,2677}, {2689,2691},
  {2748,2748}, {2750,2757}, {2759,2761}, {2763,2765}, {2786,2787}, {2810,2815},
  {2817,2819}, {2876,2876}, {2878,2884}, {2887,2888}, {2891,2893}, {2901,2903},
  {2914,2915}, {2946,2946}, {3006,3010}, {3014,3016}, {3018,3021}, {3031,3031},
  {3072,3076}, {3132,3132}, {3134,3140}, {3142,3144}, {3146,3149}, {3157,3158},
  {3170,3171}, {3201,3203}, {3260,3260}, {3262,3268}, {3270,3272}, {3274,3277},
  {3285,3286}, {3298,3299}, {3315,3315}, {3328,3331}, {3387,3388}, {3390,3396},
  {3398,3400}, {3402,3405}, {3415,3415}, {3426,3427}, {3457,3459}, {3530,3530},
  {3535,3540}, {3542,3542}, {3544,3551}, {3570,3571}, {3633,3633}, {3636,3642},
  {3655,3662}, {3761,3761}, {3764,3772}, {3784,3790}, {3864,3865}, {3893,3893},
  {3895,3895}, {3897,3897}, {3902,3903}, {3953,3972}, {3974,3975}, {3981,3991},
  {3993,4028}, {4038,4038}, {4139,4158}, {4182,4185}, {4190,4192}, {4194,4196},
  {4199,4205}, {4209,4212}, {4226,4237}, {4239,4239}, {4250,4253}, {4957,4959},
  {5906,5909}, {5938,5940}, {5970,5971}, {6002,6003}, {6068,6099}, {6109,6109},
  {6155,6157}, {6159,6159}, {6277,6278}, {6313,6313}, {6432,6443}, {6448,6459},
  {6679,6683}, {6741,6750}, {6752,6780}, {6783,6783}, {6832,6862}, {6912,6916},
  {6964,6980}, {7019,7027}, {7040,7042}, {7073,7085}, {7142,7155}, {7204,7223},
  {7376,7378}, {7380,7400}, {7405,7405}, {7412,7412}, {7415,7417}, {7616,7679},
  {8400,8432}, {11503,11505}, {11647,11647}, {11744,11775}, {12330,12335}, {12441,12442},
  {42607,42610}, {42612,42621}, {42654,42655}, {42736,42737}, {43010,43010}, {43014,43014},
  {43019,43019}, {43043,43047}, {43052,43052}, {43136,43137}, {43188,43205}, {43232,43249},
  {43263,43263}, {43302,43309}, {43335,43347}, {43392,43395}, {43443,43456}, {43493,43493},
  {43561,43574}, {43587,43587}, {43596,43597}, {43643,43645}, {43696,43696}, {43698,43700},
  {43703,43704}, {43710,43711}, {43713,43713}, {43755,43759}, {43765,43766}, {44003,44010},
  {44012,44013}, {64286,64286}, {65024,65039}, {65056,65071}, {66045,66045}, {66272,66272},
  {66422,66426}, {68097,68099}, {68101,68102}, {68108,68111}, {68152,68154}, {68159,68159},
  {68325,68326}, {68900,68903}, {69291,69292}, {69373,69375}, {69446,69456}, {69506,69509},
  {69632,69634}, {69688,69702}, {69744,69744}, {69747,69748}, {69759,69762}, {69808,69818},
  {69826,69826}, {69888,69890}, {69927,69940}, {69957,69958}, {70003,70003}, {70016,70018},
  {70067,70080}, {70089,70092}, {70094,70095}, {70188,70199}, {70206,70206}, {70209,70209},
  {70367,70378}, {70400,70403}, {70459,70460}, {70462,70468}, {70471,70472}, {70475,70477},
  {70487,70487}, {70498,70499}, {70502,70508}, {70512,70516}, {70709,70726}, {70750,70750},
  {70832,70851}, {71087,71093}, {71096,71104}, {71132,71133}, {71216,71232}, {71339,71351},
  {71453,71467}, {71724,71738}, {71984,71989}, {71991,71992}, {71995,71998}, {72000,72000},
  {72002,72003}, {72145,72151}, {72154,72160}, {72164,72164}, {72193,72202}, {72243,72249},
  {72251,72254}, {72263,72263}, {72273,72283}, {72330,72345}, {72751,72758}, {72760,72767},
  {72850,72871}, {72873,72886}, {73009,73014}, {73018,73018}, {73020,73021}, {73023,73029},
  {73031,73031}, {73098,73102}, {73104,73105}, {73107,73111}, {73459,73462}, {73472,73473},
  {73475,73475}, {73524,73530}, {73534,73538}, {78912,78912}, {78919,78933}, {92912,92916},
  {92976,92982}, {94031,94031}, {94033,94087}, {94095,94098}, {94180,94180}, {94192,94193},
  {113821,113822}, {118528,118573}, {118576,118598}, {119141,119145}, {119149,119154}, {119163,119170},
  {119173,119179}, {119210,119213}, {119362,119364}, {121344,121398}, {121403,121452}, {121461,121461},
  {121476,121476}, {121499,121503}, {121505,121519}, {122880,122886}, {122888,122904}, {122907,122913},
  {122915,122916}, {122918,122922}, {123023,123023}, {123184,123190}, {123566,123566}, {123628,123631},
  {124140,124143}, {125136,125142}, {125252,125258}, {917760,917999},
 };
 int lo=0,hi=(int)(sizeof(kRanges)/sizeof(kRanges[0]))-1;
 while(lo<=hi){int mid=(lo+hi)/2;
  if(c<kRanges[mid][0])hi=mid-1;
  else if(c>kRanges[mid][1])lo=mid+1; else return true;}
 return false;}
inline bool isCombiningMarkChar(int c){
 return isUnicodeCombiningMarkChar(c)||(c>=0x0300&&c<=0x036F)
  ||(c>=0x0483&&c<=0x0489)
  // Vong S: dau Hebrew/Arabic/Indic/Tibetan/kana dong bo
  // isCombiningMark Config/Stage7/Main/WASAPI/WinMM R (AudioTypes
  // R chua gom): mo coi dau ten/sau khoang trang chan o
  // hasOrphanCombiningMark, suffix chi cac dau nay khong thanh
  // ky tu that o hasIdSuffix/identity legacy/ten WinMM.
  // Vong T: dau accent Hebrew U+0591..U+05AF + Arabic
  // U+0610..U+061A (no vong R/S, Config/Stage7/Main/WASAPI/
  // WinMM S da xet) cung mien: mo coi chan, suffix chi dau
  // accent khong thanh ky tu that, endpoint WASAPI chua dau
  // accent bat ky chan nhu validEndpointId WASAPI S; sau chu
  // goc giu.
  // Vong U: dau Arabic Extended-B U+0898..U+089F/Extended-A
  // U+08CA..U+08E1/U+08E3..U+08FF (U+08E2 format Cf chan rieng)
  // + Indic stress Devanagari U+0951..U+0954/Bengali U+09FE/
  // Gurmukhi U+0A51/Oriya U+0B55/Vedic (tru U+1CE1 Mc chua
  // xet) + Devanagari Ext U+A8E0..U+A8F1 (Config/Stage7/Main/
  // WASAPI/WinMM T da xet) cung mien: mo coi chan, suffix chi
  // dau stress khong thanh ky tu that, endpoint WASAPI chua
  // dau stress bat ky chan nhu validEndpointId WASAPI T; sau
  // chu goc giu.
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
  ||(c>=0x1AB0&&c<=0x1AFF)
  ||(c>=0x1DC0&&c<=0x1DFF)
  ||(c>=0x20D0&&c<=0x20FF)
  ||(c>=0xFE20&&c<=0xFE2F);}
inline bool hasOrphanCombiningMark(const juce::String& s,
                                   bool colonSeparator=false){
 bool atStartOrSpace=true;
 for(auto ch:s){int c=(int)ch;
  if(isCombiningMarkChar(c)&&atStartOrSpace) return true;
  atStartOrSpace=c==' '||c=='\t'||c=='\r'||c=='\n'
   ||(colonSeparator&&c==':')
   ||isUnicodeSpaceChar(c)||isInvisibleOrControlChar(c);}
 return false;}
// Id/identity dang "<prefix>:<suffix>": suffix phai co ky tu that,
// khong chi khoang trang/ky tu vo hinh ("asio:", "wasapi-in: ",
// "asio:<zero-width>" la rong gia, khong thanh identity manh/
// cung chiec o samePhysicalDevice).
inline bool hasIdSuffix(const juce::String& s,const char* prefix){
 if(!s.startsWith(prefix)) return false;
 for(auto c:s.fromFirstOccurrenceOf(":",false,false))
  if(c>' '&&!isInvisibleOrControlChar((int)c)
     &&!isUnicodeSpaceChar((int)c)
     &&!isCombiningMarkChar((int)c)
     &&!isFullwidthChar((int)c)) return true;
 return false;}
inline bool validWinMmIdentity(const juce::String& identity);
// Identity manh phai dung backend cua chinh thiet bi: WinMM mang
// identity "wasapi:..." hay WASAPI mang "asio:..." khong thanh manh,
// suffix rong/GUID 0 cung khong manh. ContainerId WASAPI la GUID nen
// tien to/suffix khong phan biet hoa thuong khi so cung chiec
// (backend ghi thuong, cfg cu co the ghi hoa GUID); dang canonical
// de luu van la tien to thuong, validDeviceIdIdentity chan tien to
// hoa de Refresh chon lai thay vi hai dang cung mot identity.
// Vong S: suffix GUID WASAPI exact {8-4-4-4-12 hex} khac 0,
// cung chuan guidSuffixUsable WASAPI R phat/validate (hex hoa
// van nhan o so cung chiec, canonical luu thuong o
// validDeviceIdIdentity). Suffix la (wasapi:{container-A}),
// thieu ngoac/cut khong con thanh identity manh.
inline bool validWasapiGuidSuffix(const juce::String& suffix){
 if(suffix.length()!=38) return false;
 bool anyNonZero=false; int i=0;
 for(auto ch:suffix){int c=(int)ch;
  if(i==0||i==37){if(c!=(i==0?'{' : '}')) return false;}
  else if(i==9||i==14||i==19||i==24){if(c!='-') return false;}
  else{bool hex=(c>='0'&&c<='9')||(c>='a'&&c<='f')
        ||(c>='A'&&c<='F');
   if(!hex) return false;
   if(c!='0') anyNonZero=true;}
  ++i;}
 return i==38&&anyNonZero;}
inline bool strongIdentity(const DeviceInfo& d){
 if(d.backend==BackendKind::WasapiShared
    ||d.backend==BackendKind::WasapiExclusive){
  auto lower=d.identity.toLowerCase();
  return lower.startsWith("wasapi:")
      &&validWasapiGuidSuffix(d.identity.substring(7));}
 if(d.backend==BackendKind::Asio)
  return hasIdSuffix(d.identity,"asio:");
 return false;}
inline bool samePhysicalDevice(const DeviceInfo& a,const DeviceInfo& b){
 if(!isKnownBackend(a.backend)||!isKnownBackend(b.backend)) return false;
 if(a.backend!=b.backend) return false;
 if(a.backend==BackendKind::Asio)
  return hasIdSuffix(a.id,"asio:")&&a.id==b.id;
 if(strongIdentity(a)&&strongIdentity(b))
  return a.identity.toLowerCase()==b.identity.toLowerCase();
 // WinMM identity la model: giong wMid/wPid chua chung minh cung
 // chiec, nhung KHAC wMid/wPid la khac model chac chan, chan du ten
 // trung (hai hang/model trung ten endpoint khong ghep cheo clock).
 if(a.backend==BackendKind::WinMM
    &&validWinMmIdentity(a.identity)&&validWinMmIdentity(b.identity)){
  auto midPid=[](const juce::String& identity){
   auto rest=identity.substring(6);
   return rest.upToFirstOccurrenceOf(":",false,false)+":"
    +rest.fromFirstOccurrenceOf(":",false,false)
         .upToFirstOccurrenceOf(":",false,false);};
  if(midPid(a.identity)!=midPid(b.identity)) return false;}
 // Identity phan cung legacy khac (khong tien to da biet
 // wasapi:/winmm:/asio: o bat ky dang hoa thuong, khong GUID 0,
 // suffix sau dau ":" khong rong): khac nhau la khac chiec/clock,
 // chan du ten model trung. Tien to da biet xu ly o strongIdentity/
 // model WinMM o tren, khong di duong legacy.
 auto hwId=[](const DeviceInfo&d){auto lower=d.identity.toLowerCase();
  return d.identity.contains(":")
  &&!lower.startsWith("winmm:")
  &&!lower.startsWith("wasapi:")
  &&!lower.startsWith("asio:")
  &&!isZeroGuidIdentity(d.identity)
  &&[&]{for(auto c:d.identity.fromFirstOccurrenceOf(":",false,false)){
         if(c>' '&&!isInvisibleOrControlChar((int)c)
            &&!isUnicodeSpaceChar((int)c)
            &&!isCombiningMarkChar((int)c)
            &&!isFullwidthChar((int)c)) return true;}
        return false;}();};
 if(hwId(a)&&hwId(b)) return a.identity==b.identity;
 // WinMM khong con identity wMid/wPid (ba86420): chi khop ten chat +
 // kiem mo ho trong danh sach that (findPairedDevice/validateDevicePair).
 // Identity WASAPI GUID toan 0 = rong, khong chung minh cung chiec.
 if(strongIdentity(a)!=strongIdentity(b)) return sameDeviceName(a.name,b.name);
 return sameDeviceName(a.name,b.name);
}
inline bool validDeviceIdIdentity(const DeviceInfo& d,bool input);
// CI280: identity cfg doi chieu identity device that trong danh
// sach: GUID WASAPI khong phan biet hoa thuong (backend ghi
// thuong, cfg cu co the ghi hoa) va khoang trang dau/cuoi khong
// doi danh tinh; cfg chua khai identity (rong, settings cu) thi
// id exact trong danh sach la moc, khong chan oan. Identity khac
// that (GUID khac, WinMM khac mid/pid/ten) van chan nhu cu.
inline bool identityMatchesListed(const juce::String& cfgId,
                                  const juce::String& listedId){
 auto a=cfgId.trim(),b=listedId.trim();
 if(a.isEmpty()) return true;
 if(a.toLowerCase().startsWith("wasapi:")
    &&b.toLowerCase().startsWith("wasapi:"))
  return a.toLowerCase()==b.toLowerCase();
 return a==b;}
// Kiem tra cap chon tay trong danh sach that: mo ho (hai ung vien cung
// khop) hoac khac identity/clock deu bi chan ngay o open(), khong chi
// o ghep tu dong. Ca hai phia phai pairable that (phat stereo, thu
// ngoai ASIO 1..2) va id dung dinh dang; ASIO cung id nhung ngoai
// danh sach/trung id trong danh sach/phat mono deu khong qua.
inline bool validateDevicePair(const std::vector<DeviceInfo>& devs,
                               const DeviceInfo& in,const DeviceInfo& out){
 if(!isKnownBackend(in.backend)||in.backend!=out.backend) return false;
 if(!pairableInput(in)||!pairableOutput(out)) return false;
 if(!validDeviceIdIdentity(in,true)||!validDeviceIdIdentity(out,false))
  return false;
 if(in.backend==BackendKind::Asio){
  if(in.id!=out.id) return false;
  int hits=0; const DeviceInfo* listed=nullptr;
  for(auto& d:devs)
   if(d.backend==BackendKind::Asio&&d.id==in.id){++hits;listed=&d;}
  // Listed phai bang cfg (ten/identity) va co rate san pham dung
  // duoc nhu findPairedDevice: cfg cu lech ten/identity hoac driver
  // chi khai rate ngoai mien khong qua validate bang id dung.
  return hits==1&&pairableInput(*listed)&&pairableOutput(*listed)
   &&listed->name==in.name&&listed->name==out.name
   &&identityMatchesListed(in.identity,listed->identity)
   &&identityMatchesListed(out.identity,listed->identity)
   &&listed->inputChannels==in.inputChannels
   &&listed->outputChannels==in.outputChannels
   &&listed->inputChannels==out.inputChannels
   &&listed->outputChannels==out.outputChannels
   &&listed->sampleRates==in.sampleRates
   &&listed->sampleRates==out.sampleRates
   &&hasCommonDeclaredRate(*listed,*listed);}
 if(!samePhysicalDevice(in,out)) return false;
 int inIdx=-1,outIdx=-1,inHits=0,outHits=0;
 for(size_t i=0;i<devs.size();++i){
  if(devs[i].id==in.id&&devs[i].backend==in.backend){++inHits;inIdx=(int)i;}
  if(devs[i].id==out.id&&devs[i].backend==out.backend){++outHits;outIdx=(int)i;}}
 // Ngoai danh sach that hoac trung id (ke ca ban trung khong
 // pairable) la mo ho: khong bo qua bang cach lay ban cuoi cung.
 if(inHits!=1||outHits!=1) return false;
 // Cfg phai bang listed (ten/identity/kenh ca hai chieu/rate khai):
 // cfg cu lech danh sach that thi Refresh chon lai, khong ghep bang
 // id roi de backend doi chieu caps/endpoint chan sau, khong de
 // cfg khai stereo/rate ma listed mono/khac rate qua validate cap.
 if(devs[(size_t)inIdx].name!=in.name
    ||!identityMatchesListed(in.identity,devs[(size_t)inIdx].identity)
    ||devs[(size_t)inIdx].inputChannels!=in.inputChannels
    ||devs[(size_t)inIdx].outputChannels!=in.outputChannels
    ||devs[(size_t)inIdx].sampleRates!=in.sampleRates
    ||devs[(size_t)outIdx].name!=out.name
    ||!identityMatchesListed(out.identity,devs[(size_t)outIdx].identity)
    ||devs[(size_t)outIdx].inputChannels!=out.inputChannels
    ||devs[(size_t)outIdx].outputChannels!=out.outputChannels
    ||devs[(size_t)outIdx].sampleRates!=out.sampleRates) return false;
 return findPairedDevice(devs,inIdx,false)==outIdx
     && findPairedDevice(devs,outIdx,true)==inIdx;
}
// Ghep thu/phat CUNG mot soundcard/clock: ASIO cung driver; WinMM/WASAPI
// cung backend + ten khop (Line (UMC204HD) <-> Speakers (UMC204HD)).
inline int findPairedDevice(const std::vector<DeviceInfo>& devs,int idx,bool wantInput){
 if(idx<0||idx>=(int)devs.size()) return -1;
 auto& src=devs[(size_t)idx];
 if(!isKnownBackend(src.backend)) return -1; // chua chon backend: khong ghep cap
 if(wantInput?!pairableOutput(src):!pairableInput(src)) return -1;
 if(!validDeviceIdIdentity(src,!wantInput)) return -1;
 if(src.backend==BackendKind::Asio){
  // ASIO thu/phat cung mot driver: chi ghep khi CA hai phia pairable
  // (phat mono/thu 0 kenh khong thanh cap), id dung dang va khong
  // trung id trong danh sach (trung = mo ho, khong doan ban nao).
  if(!pairableInput(src)||!pairableOutput(src)
     ||!hasCommonDeclaredRate(src,src)
     ||!hasIdSuffix(src.id,"asio:")) return -1;
  int hits=0;
  for(auto& d:devs)
   if(d.backend==BackendKind::Asio&&d.id==src.id) ++hits;
  return hits==1?idx:-1;}
 // Dem MOI ung vien cung chiec/clock: hon mot ung vien (hai chiec cung
 // model/ten) la mo ho, chan thay vi doan. Identity model WinMM khong
 // duoc tinh la exact.
 int found=-1;
 for(size_t i=0;i<devs.size();++i){auto&d=devs[i];
  if(d.backend!=src.backend) continue;
  if(wantInput?!pairableInput(d):!pairableOutput(d)) continue;
  if(!validDeviceIdIdentity(d,wantInput)) continue;
  if(!hasCommonDeclaredRate(src,d)) continue;
  if(!samePhysicalDevice(src,d)) continue;
  if(found>=0) return -1;
  found=(int)i;}
 return found;
}
// Uu tien TF/delay I-O (Electro dinh chinh 2026-12-28):
// ASIO -> WASAPI Exclusive -> WASAPI Shared -> Wave/WinMM.
// Chi sap xep/uu tien: ghep cap cung soundcard/clock giu nguyen o tren.
inline int backendPriority(BackendKind k){
 switch(k){case BackendKind::Asio:return 0;
  case BackendKind::WasapiExclusive:return 1;
  case BackendKind::WasapiShared:return 2;
  case BackendKind::WinMM:return 3;
  case BackendKind::Unknown:return 4;} return 4;}
inline void sortDevicesByBackendPriority(std::vector<DeviceInfo>& devs){
 std::stable_sort(devs.begin(),devs.end(),[](const DeviceInfo& a,const DeviceInfo& b){
  return backendPriority(a.backend)<backendPriority(b.backend);});}
// Cap mac dinh trong mot backend: uu tien cap du TF (vao>=2 Mea/Ref va
// ra>=2) truoc cap 1/1, roi cap co mot phia >=2, cuoi cung moi cap bat ky.
// Trong cung muc, giu thu tu danh sach (on dinh).
inline bool preferredPairedInBackend(const std::vector<DeviceInfo>& devs,
                                     BackendKind backend,int& inIdx,int& outIdx){
 inIdx=-1;outIdx=-1;
 for(int pass=0;pass<3;++pass)
  for(size_t i=0;i<devs.size();++i){auto& d=devs[i];
   if(d.backend!=backend||!pairableInput(d))continue;
   int pr=findPairedDevice(devs,(int)i,false); if(pr<0)continue;
   int inCh=d.inputChannels,outCh=devs[(size_t)pr].outputChannels;
   bool ok=pass==0?(inCh>=2&&outCh>=2)
          :pass==1?(inCh>=2||outCh>=2):true;
   if(ok){inIdx=(int)i;outIdx=pr;return true;}}
 return false;}
// Cap thu/phat mac dinh: cap du TF 2/2 o backend thap hon thang cap 1/1
// o backend cao hon (TF can Mea+Ref); trong cung muc kenh thi ASIO ->
// WASAPI Exclusive -> WASAPI Shared -> Wave/WinMM. Khong ghep cheo backend.
inline bool preferredPairedDevice(const std::vector<DeviceInfo>& devs,int& inIdx,int& outIdx,
                                  int firstPriority=0){
 inIdx=-1;outIdx=-1;
 for(int pass=0;pass<3;++pass)
  for(int k=0;k<=3;++k){int pri=((firstPriority%4)+4+k)%4;
   for(size_t i=0;i<devs.size();++i){auto& d=devs[i];
    if(backendPriority(d.backend)!=pri||!pairableInput(d))continue;
    int pr=findPairedDevice(devs,(int)i,false); if(pr<0)continue;
    int inCh=d.inputChannels,outCh=devs[(size_t)pr].outputChannels;
    bool ok=pass==0?(inCh>=2&&outCh>=2)
           :pass==1?(inCh>=2||outCh>=2):true;
    if(ok){inIdx=(int)i;outIdx=pr;return true;}}}
 return false;}
// Khong co cap hoan chinh nao: backend mac dinh khong duoc trong khi con
// thiet bi o backend thap hon. Uu tien backend co ca thu+phat (du chua
// ghep duoc cung clock), roi backend co bat ky thiet bi nao, theo thu tu
// ASIO -> WASAPI Exclusive -> WASAPI Shared -> Wave/WinMM.
inline bool preferredBackendFallback(const std::vector<DeviceInfo>& devs,
                                     BackendKind& backend,
                                     int firstPriority=0){
 for(int pass=0;pass<2;++pass)
  for(int k=0;k<=3;++k){int pri=((firstPriority%4)+4+k)%4;
   bool hasIn=false,hasOut=false;
   // Chi dem thiet bi id/identity dung dang theo chieu va rate
   // dung duoc (rong = chua chung minh van dem, khai chi rate
   // ngoai mien san pham thi khong): backend chi co thiet bi rac
   // khong thang backend thap hon co thiet bi that khi chon
   // backend mac dinh fallback.
   for(auto& d:devs)if(backendPriority(d.backend)==pri){
    bool rateOk=hasCommonDeclaredRate(d,d);
    hasIn=hasIn||(rateOk&&pairableInput(d)&&validDeviceIdIdentity(d,true));
    hasOut=hasOut||(rateOk&&pairableOutput(d)&&validDeviceIdIdentity(d,false));}
   if(pass==0?(hasIn&&hasOut):(hasIn||hasOut)){
    for(auto& d:devs)if(backendPriority(d.backend)==pri){
     backend=d.backend;return true;}}}
 return false;}
// Khoa chon tay chi co hieu luc khi cap da khoa VAN ghep duoc cung
// soundcard/clock trong danh sach that. Cap khoa mat/rut USB thi
// fallback theo uu tien NGAY SAU backend da mat (ASIO mat ->
// Exclusive->Shared->Wave; backend da mat chi xet cuoi cung khi
// khong con cap nao khac, khong nhay sang driver ASIO khac trong
// khi con cap WASAPI/Wave), bao fellBack o UI, KHONG tu mo/phat
// (Refresh chi doi lua chon).
inline bool lockedPairStillPairable(const std::vector<DeviceInfo>& devs,
                                    BackendKind backend,
                                    const juce::String& inId,
                                    const juce::String& outId){
 if(inId.isEmpty()||outId.isEmpty())return false;
 int inHits=0,outHits=0,inIdx=-1;
 for(size_t i=0;i<devs.size();++i)if(devs[i].backend==backend){
  if(devs[i].id==inId){++inHits;inIdx=(int)i;}
  if(devs[i].id==outId)++outHits;}
 // Trung id trong danh sach la mo ho ke ca mot ban khong pairable:
 // khong giu khoa bang cach doan ban con lai la thiet bi da chon.
 if(inHits!=1||outHits!=1||!pairableInput(devs[(size_t)inIdx]))
  return false;
 int pr=findPairedDevice(devs,inIdx,false);
 return pr>=0&&devs[(size_t)pr].id==outId;}
inline bool resolveIoDefaultBackend(const std::vector<DeviceInfo>& devs,
                                    bool choiceLocked,BackendKind current,
                                    const juce::String& lockedInId,
                                    const juce::String& lockedOutId,
                                    BackendKind& wanted,int& inIdx,int& outIdx,
                                    bool& fellBack){
 wanted=current;inIdx=-1;outIdx=-1;fellBack=false;
 if(choiceLocked&&lockedPairStillPairable(devs,current,lockedInId,lockedOutId))
  return false; // cap khoa con ghep duoc: giu nguyen lua chon tay
 // Chi xoay uu tien khi co cap khoa cu the da mat; chua khai id
 // (settings cu/tick backend) thi uu tien chuan ASIO truoc.
 bool lockedLost=choiceLocked
  &&(lockedInId.isNotEmpty()||lockedOutId.isNotEmpty());
 // CI280: khoa theo device hien tai ma chua khai id (tick backend
 // /settings cu) thi uu tien dung loai hien tai truoc, khong nhay
 // sang ASIO; cap khoa cu the da mat moi xoay sang backend ke tiep.
 int firstPri=(choiceLocked&&isKnownBackend(current))
  ?(backendPriority(current)+(lockedLost?1:0))%4:0;
 if(preferredPairedDevice(devs,inIdx,outIdx,firstPri)){
  wanted=devs[(size_t)inIdx].backend;
  fellBack=choiceLocked;return true;}
 fellBack=choiceLocked;
 return preferredBackendFallback(devs,wanted,firstPri);}
// Settings cu: truong backend luon co (mac dinh/migrate dien 4) nen
// khong chung minh chon tay. Chi khoa khi co id thiet bi da khai hoac
// tick I-O (chon tay backend/thiet bi ghi tick); settings cu thieu ca
// hai thi uu tien ASIO->WASAPI->Wave + fallback quyet dinh.
inline bool settingsBackendChoiceLocked(bool hasInputId,bool hasOutputId,
                                        bool inTicked,bool outTicked){
 return hasInputId||hasOutputId||inTicked||outTicked;}
// Dinh dang id/identity theo backend (doi chieu WASAPI N c9abfbbd /
// WinMM N dc72790c / Backends O 5a7a6ded):
// WinMM id winmm-in:/winmm-out:<index so thuan chuan hoa> — chi chu
// so, khong khoang trang/dau/ten sau '|' (id synthetic cu
// "winmm-in:0|Ten" bi chan, Refresh chon lai), khong so 0 dan dau
// tru chinh "0" (01 va 1 la cung index, khong de hai id khac chuoi
// cung mo mot thiet bi), toi da 6 chu so nhu parseWinMmId backend.
// Identity WinMM neu mang tien to winmm: phai dung
// winmm:<wMid>:<wPid>[:<ten>] voi wMid/wPid so thuan 0..65535
// (WORD caps); identity rong/toan khoang trang chan o day nhu
// WinMM M (listed luon co identity), identity legacy khong rong
// khong tien to da biet o cfg cu khong chan o day vi backend doi
// chieu caps exact truoc khi dong stream cu, listed-vs-cfg cung
// bat lech khi co danh sach. Ten WinMM <=32, identity <=50.
// WASAPI Shared/Exclusive dung CHUNG tien to id
// wasapi-in:/wasapi-out:<endpoint> (kind phan biet che do, khong co
// tien to wasapi-ex- trong danh sach that), endpoint khong khoang
// trang/ky tu dieu khien; identity wasapi:<container> khong khoang
// trang hoac rong khi khong doc duoc ContainerId (ghep cap dua ten
// + mo ho bi chan, identity that doi chieu lai luc open).
// ASIO id asio:<driver>, ten driver duoc chua khoang trang o giua
// nhung khong khoang trang dau/cuoi/ky tu dieu khien. Identity mang
// tien to da biet wasapi:/winmm:/asio: ma sai backend hoac suffix
// rong deu la gia, chan thay vi coi nhu identity that; identity
// legacy khong tien to da biet (vd hw:...) giu duong doi chieu cu.
// Mien ky tu tho day du o isInvisibleOrControlChar (gom zero-width/
// tach dong/format vo hinh WASAPI/WinMM L chan rieng o backend):
// caller sanitize
// danh sach (AudioEngine) va validDeviceIdIdentity dung chung mot
// chuan, ten/note tieng Viet sach khong bi chan oan.
inline bool hasControlChar(const juce::String& s){
 for(auto ch:s) if(isInvisibleOrControlChar((int)ch)) return true;
 return false;}
inline bool canonicalWinMmIndex(const juce::String& s,const char* prefix){
 if(!s.startsWith(prefix)) return false;
 auto t=s.substring((int)juce::String(prefix).length());
 if(t.isEmpty()||t.length()>6||!t.containsOnly("0123456789"))
  return false;
 return t.length()==1||t[0]!='0';}
inline bool validWinMmIdentity(const juce::String& identity){
 if(!identity.startsWith("winmm:")) return false;
 if(hasControlChar(identity)||hasUnicodeSpaceChar(identity)
    ||hasFullwidthChar(identity)
    ||hasOrphanCombiningMark(identity,true)
    ||identity.contains("  ")) return false;
 auto rest=identity.substring(6);
 auto mid=rest.upToFirstOccurrenceOf(":",false,false);
 auto tail=rest.fromFirstOccurrenceOf(":",false,false);
 if(tail.isEmpty()&&!rest.contains(":")) return false;
 auto pid=tail.upToFirstOccurrenceOf(":",false,false);
 auto word=[](const juce::String& t){
  return t.isNotEmpty()&&t.length()<=5
   &&t.containsOnly("0123456789")
   &&(t.length()==1||t[0]!='0')
   &&t.getIntValue()<=65535;};
 // Phan ten sau dau ":" thu hai neu co phai co chu that: backend
 // luon ghi ten caps (fallback WinMM khi rong), "winmm:1:2:" va
 // ten toan khoang trang la dang gia khac chuoi cung model. Phan
 // ten khoang trang dau/cuoi cung chan nhu WinMM P trim ten caps
 // khi doc ("winmm:1:2: Line" khong gia mao "Line"); ten chua
 // ": " o giua van hop le.
 bool nameOk=!tail.contains(":")
  ||[&]{auto name=tail.fromFirstOccurrenceOf(":",false,false);
        if(name.trim()!=name) return false;
        for(auto c:name)
         if(c>' '&&!isInvisibleOrControlChar((int)c)
            &&!isUnicodeSpaceChar((int)c)
            &&!isCombiningMarkChar((int)c)
            &&!isFullwidthChar((int)c)) return true;
        return false;}();
 return word(mid)&&word(pid)&&nameOk;}
inline bool validDeviceIdIdentity(const DeviceInfo& d,bool input){
 // Dai bat thuong (>1024) va ten/note chua ky tu tho cung chan.
 // Tran rieng khop WASAPI M/WinMM M chan o validate backend: ten
 // WASAPI that kep 256 nen cfg ten >256 khong the khop; ten WinMM
 // that la szPname[MAXPNAMELEN] toi da 32 ky tu nen cfg ten >32,
 // identity WinMM >50 (tien to winmm:<mid>:<pid>: toi da 18 + ten
 // caps toi da 32) va phan ten identity WinMM >32 (mid/pid ngan
 // tong chua qua 50) deu khong the khop caps; ten ASIO chua co
 // tran backend chung minh, giu 1024. Endpoint suffix WASAPI
 // <=1000 kiem o nhanh WASAPI duoi. Ten rong/toan khoang trang
 // khong khop ten that/fallback backend phat ra; identity WinMM
 // rong/toan khoang trang cung chan (listed luon co
 // winmm:<mid>:<pid>:<ten>, identity legacy khong tien to da biet
 // khong rong van qua doi chieu caps exact o backend), identity
 // WASAPI rong van qua (khong doc duoc ContainerId).
 if(d.id.length()>1024||d.identity.length()>1024
    ||d.name.length()>1024||d.note.length()>1024) return false;
 if(d.name.trim().isEmpty()) return false;
 if(d.backend==BackendKind::WasapiShared
    ||d.backend==BackendKind::WasapiExclusive){
  if(d.name.length()>256) return false;}
 if(d.backend==BackendKind::WinMM){
  if(d.name.length()>32||d.identity.length()>50
     ||d.identity.trim().isEmpty()) return false;
  if(d.identity.startsWith("winmm:")){
   auto tail=d.identity.substring(6)
    .fromFirstOccurrenceOf(":",false,false);
   if(tail.contains(":")
      &&tail.fromFirstOccurrenceOf(":",false,false).length()>32)
    return false;}}
 if(hasControlChar(d.id)||hasControlChar(d.identity)
    ||hasControlChar(d.name)||hasControlChar(d.note)) return false;
 // Khoang trang Unicode tho trong ten/id/identity khong khop ten
 // da chuan hoa/id/identity that WASAPI/WinMM N phat ra (ke ca
 // ASIO: suffix chi khoang trang Unicode la rong gia); note chi
 // hien thi van cho phep nhu hai backend N.
 if(hasUnicodeSpaceChar(d.id)||hasUnicodeSpaceChar(d.identity)
    ||hasUnicodeSpaceChar(d.name)) return false;
 // Vong T: fullwidth tho trong ten/id/identity/note khong khop
 // ten friendly/caps/listed da chuan hoa ASCII WASAPI/WinMM/
 // AudioEngine S phat ra, hai backend S chan ca note o validate
 // backend; chan cung chuan o day truoc khi dong stream cu, ke
 // ca ASIO. Ngoai mien U+FF5F giu nguyen.
 if(hasFullwidthChar(d.id)||hasFullwidthChar(d.identity)
    ||hasFullwidthChar(d.name)||hasFullwidthChar(d.note))
  return false;
 // Dau to hop mo coi tho trong ten/id/identity/note khong khop
 // ten/identity da ve sinh WASAPI/WinMM O phat ra (ke ca ASIO:
 // suffix chi dau to hop la rong gia o hasIdSuffix); tieng Viet
 // phan ra sau chu goc van qua. WinMM ca sau dau hai cham phan
 // ten identity/ten caps.
 bool winMm=d.backend==BackendKind::WinMM;
 if(hasOrphanCombiningMark(d.id)||hasOrphanCombiningMark(d.note)
    ||hasOrphanCombiningMark(d.name,winMm)
    ||hasOrphanCombiningMark(d.identity,winMm)) return false;
 // Khoang trang lien tiep trong ten friendly/caps da gop mot dau
 // cach khi doc WASAPI/WinMM O (ke ca ASIO ten listed qua
 // AudioEngine cleanText cung chuan), cfg ten khoang trang doi
 // khong khop ten that; identity WinMM chua ten caps da gop nen
 // khoang trang doi cung chan, identity WASAPI da chan moi khoang
 // trang o nhanh duoi. Note chi hien thi van cho phep.
 if(d.name.contains("  ")) return false;
 if(winMm&&d.identity.contains("  ")) return false;
 // Khoang trang dau/cuoi trong ten moi backend khong khop ten
 // friendly/caps/driver da trim khi doc WASAPI/WinMM P va
 // AudioEngine Q cleanText trim ten listed ke ca ASIO
 // (" Line"/" Behringer" khong gia mao ten sach tren UI ma cfg
 // khac nhau), chan o day nhu hai backend P validate. Identity khoang
 // trang dau/cuoi chan moi backend: identity listed luon dang
 // canonical wasapi:{guid}/winmm:<mid>:<pid>:<ten>/asio:<driver>
 // hoac rong (WASAPI), identity legacy/toan khoang trang dau/cuoi
 // khong khop identity that luc open (phan ten identity WinMM
 // trim rieng o validWinMmIdentity). Note chi hien thi van cho
 // phep khoang trang dau/cuoi nhu hai backend P.
 if(d.name.trim()!=d.name) return false;
 if(d.identity.trim()!=d.identity) return false;
 // Tien to identity da biet phai o dang canonical chu thuong backend
 // ghi ra: "WASAPI:{guid}"/"WinMM:1:2:X" la dang cu/gia khac chuoi
 // cung identity, chan de Refresh chon lai (so cung chiec WASAPI o
 // samePhysicalDevice van khong phan biet hoa thuong GUID).
 for(auto p:{"wasapi:","winmm:","asio:"})
  if(d.identity.toLowerCase().startsWith(p)
     &&!d.identity.startsWith(p)) return false;
 // Tien to identity da biet phai dung backend cua chinh thiet bi.
 if(d.identity.startsWith("wasapi:")
    &&d.backend!=BackendKind::WasapiShared
    &&d.backend!=BackendKind::WasapiExclusive) return false;
 if(d.identity.startsWith("winmm:")
    &&d.backend!=BackendKind::WinMM) return false;
 if(d.identity.startsWith("asio:")
    &&d.backend!=BackendKind::Asio) return false;
 for(auto p:{"wasapi:","winmm:","asio:"})
  if(d.identity.startsWith(p)&&!hasIdSuffix(d.identity,p)) return false;
 switch(d.backend){
  case BackendKind::WinMM:{
   // Vong S identity exact nhu WinMM R validate: chi
   // winmm:<mid>:<pid>:<ten> voi phan ten bang ten cfg.
   // Legacy khong tien to, thieu phan ten (winmm:1:2) hay
   // phan ten lech ten cfg khong khop caps exact luc open,
   // chan truoc khi dong stream cu thay vi de backend chan.
   if(!validWinMmIdentity(d.identity)) return false;
   auto tail=d.identity.substring(6)
    .fromFirstOccurrenceOf(":",false,false);
   return canonicalWinMmIndex(d.id,input?"winmm-in:":"winmm-out:")
    &&tail.contains(":")
    &&tail.fromFirstOccurrenceOf(":",false,false)==d.name;}
  case BackendKind::WasapiShared: case BackendKind::WasapiExclusive:{
   // Identity WASAPI GUID toan 0 la rong gia, chan; identity legacy
   // dang khac de backend/listed doi chieu exact luc open.
   auto idSuffix=d.id.fromFirstOccurrenceOf(":",false,false);
   // WASAPI M: identity that ("wasapi:{guid}" hoac rong) khong
   // chua khoang trang o bat ky vi tri nao, identity legacy chua
   // khoang trang khong khop identity that luc open; endpoint id
   // listed luon co chu/so ASCII (validEndpointId), suffix toan
   // dau cau la cfg gia.
   bool suffixAlnum=false;
   for(auto c:idSuffix)
    if((c>='0'&&c<='9')||(c>='A'&&c<='Z')||(c>='a'&&c<='z'))
     suffixAlnum=true;
   // Vong S: identity khong rong chi wasapi:{GUID exact} nhu
   // WASAPI R validate (legacy/suffix la chan o day); endpoint
   // id ASCII that chua dau to hop bat ky (gom mien S) cung
   // chan nhu validEndpointId WASAPI R.
   bool suffixCombining=false;
   for(auto c:idSuffix)
    if(isCombiningMarkChar((int)c)) suffixCombining=true;
   // CI280: mot so danh sach ghi id Exclusive dang wasapi-ex-in:/
   // wasapi-ex-out: — chi Exclusive nhan tien to nay, Shared van
   // chi wasapi-in:/wasapi-out: (khep dung loai, khong tron che do).
   bool idOk=hasIdSuffix(d.id,input?"wasapi-in:":"wasapi-out:")
    ||(d.backend==BackendKind::WasapiExclusive
       &&hasIdSuffix(d.id,input?"wasapi-ex-in:":"wasapi-ex-out:"));
   return idOk
    &&suffixAlnum&&!suffixCombining
    &&idSuffix.length()<=1000
    &&!idSuffix.containsAnyOf(" \t\r\n")
    &&!d.identity.containsAnyOf(" \t\r\n")
    &&(d.identity.isEmpty()
       ||(d.identity.startsWith("wasapi:")
          &&validWasapiGuidSuffix(d.identity.substring(7))));}
  case BackendKind::Asio:{
   auto suffix=d.id.substring(5);
   auto identitySuffix=d.identity.startsWith("asio:")
    ?d.identity.substring(5):juce::String();
   return hasIdSuffix(d.id,"asio:")
    &&suffix.trim()==suffix
    &&identitySuffix.trim()==identitySuffix;}
  case BackendKind::Unknown: return false;}
 return false;}
struct StreamConfig{ DeviceInfo input,output; int sampleRate=48000; int bufferFrames=512;
 int inputChannelCount=2; int pairStart=0; }; // da kenh In1..In8, cap Mea/Ref
// Validate TOAN BO cap thu/phat TRUOC khi dong thiet bi cu (AudioEngine
// goi ham nay truoc close()): cung backend/clock, ASIO cung id driver,
// rate nam trong danh sach ho tro neu danh sach co, kenh vao/ra dung
// chieu, buffer hop le, cap khong mo ho trong danh sach that.
// devs rong = bo qua kiem tra "co trong danh sach/mo ho" (AudioEngine
// dung cho ASIO de khong probe lai driver dang chay; van kiem cung
// id/kenh/rate/buffer). Tra chuoi loi, rong = hop le.
inline juce::String validateStreamConfig(const StreamConfig& cfg,
                                         const std::vector<DeviceInfo>& devs){
 auto U=[](const char*t){return juce::String::fromUTF8(t);};
 if(cfg.inputChannelCount<1||cfg.inputChannelCount>8) return U("Số kênh vào không hợp lệ (1..8): ")+juce::String(cfg.inputChannelCount);
 if(cfg.pairStart<0||cfg.pairStart>6||(cfg.pairStart>=cfg.inputChannelCount||(cfg.inputChannelCount>=2&&cfg.pairStart+1>=cfg.inputChannelCount))) return U("Cặp Mea/Ref không hợp lệ: pairStart=")+juce::String(cfg.pairStart);
 // Gioi han san pham hien tai (ghi ro, chua mo rong): rate chi
 // 44,1/48/96 kHz (chua 88,2/192), buffer luy thua 2 64..8192
 // (driver ASIO ep buffer khac se bao loi o backend, khong tu doi).
 if(!isSupportedSampleRate(cfg.sampleRate))
  return U("Tốc độ lấy mẫu không hỗ trợ: ")+juce::String(cfg.sampleRate);
 if(cfg.bufferFrames<64||cfg.bufferFrames>8192
    ||(cfg.bufferFrames&(cfg.bufferFrames-1))!=0)
  return U("Bộ đệm không hợp lệ (64..8192, lũy thừa 2): ")
        +juce::String(cfg.bufferFrames);
 if(!isKnownBackend(cfg.input.backend)||!isKnownBackend(cfg.output.backend))
  return U("Chưa chọn backend thu/phát (chưa xác lập) — Làm mới rồi chọn I-O");
 if(cfg.input.id.isEmpty()||cfg.output.id.isEmpty())
  return U("Chưa chọn đủ thiết bị thu/phát");
 if(cfg.input.inputChannels==0)
  return U("Chưa xác lập số kênh vào thật của thiết bị thu (backend không đọc được): ")
        +cfg.input.name+U(" — Làm mới hoặc chọn backend/thiết bị khác, không mở khi chưa biết kênh");
 if(cfg.input.inputChannels<0||cfg.input.inputChannels>64)
  return U("Số kênh vào khai không hợp lệ: ")+cfg.input.name;
 // Kenh cheo (outputChannels cua thiet bi thu, inputChannels cua
 // thiet bi phat) cung phai trong mien that 0..64 ke ca khi khong co
 // danh sach doi chieu: khai am/khung la cfg hong, khong mo.
 if(cfg.input.outputChannels<0||cfg.input.outputChannels>64)
  return U("Số kênh ra khai của thiết bị thu không hợp lệ: ")+cfg.input.name;
 if(cfg.output.inputChannels<0||cfg.output.inputChannels>64)
  return U("Số kênh vào khai của thiết bị phát không hợp lệ: ")+cfg.output.name;
 // WinMM thu khong co kenh ra, phat khong co kenh vao: kenh cheo
 // khac 0 la cfg hong (WinMM L chan o validate backend sau khi
 // AudioEngine da dong stream cu neu chi dua backend), chan ngay
 // tai day truoc khi dong. WASAPI/ASIO kenh cheo trong 0..64 giu.
 if(cfg.input.backend==BackendKind::WinMM
    &&(cfg.input.outputChannels!=0||cfg.output.inputChannels!=0))
  return U("Chặn: kênh chéo WinMM không hợp lệ (thu khai ")
        +juce::String(cfg.input.outputChannels)
        +U(" kênh ra, phát khai ")
        +juce::String(cfg.output.inputChannels)
        +U(" kênh vào; WinMM thu/phát tách endpoint) — Làm mới rồi chọn lại I-O: ")
        +cfg.input.name+" / "+cfg.output.name;
 // Kenh yeu cau la tuyet doi In1..InN: phai <= kenh vao THAT cua
 // thiet bi, khong lay kenh khac thay im lang (pairStart Mea/Ref nam
 // trong mien yeu cau nay nen cung duoc bao phu).
 if(cfg.inputChannelCount>cfg.input.inputChannels)
  return U("Chặn: yêu cầu In1..In")+juce::String(cfg.inputChannelCount)
        +U(" (")+juce::String(cfg.inputChannelCount)
        +U(" kênh vào) nhưng thiết bị thu chỉ có ")
        +juce::String(cfg.input.inputChannels)
        +U(" kênh vào thật: ")+cfg.input.name
        +U(" — chọn lại số kênh/thiết bị, không lấy kênh khác thay");
 if(cfg.output.outputChannels==0)
  return U("Chưa xác lập số kênh ra thật của thiết bị phát (backend không đọc được): ")
        +cfg.output.name+U(" — Làm mới hoặc chọn backend/thiết bị khác, không mở khi chưa biết kênh");
 if(cfg.output.outputChannels<0||cfg.output.outputChannels>64)
  return U("Số kênh ra khai không hợp lệ: ")+cfg.output.name;
 // Duong phat hien tai la stereo tuyet doi Out1/Out2 (callback
 // outL/outR, Generator): phat mono khong co hop dong ro thi chan,
 // khong nhan doi/downmix im lang thanh stereo gia.
 if(cfg.output.outputChannels<2)
  return U("Chặn: thiết bị phát chỉ có 1 kênh ra (mono), đường phát hiện tại là stereo Out1/Out2: ")
        +cfg.output.name+U(" — chọn thiết bị phát stereo");
 if(cfg.input.backend!=cfg.output.backend)
  return U("Chặn: thu/phát khác backend/clock — chọn cùng một soundcard");
 if(!validDeviceIdIdentity(cfg.input,true)
    ||!validDeviceIdIdentity(cfg.output,false))
  return U("Chặn: id/identity thiết bị không đúng định dạng backend ")
        +backendName(cfg.input.backend)
        +U(" — Làm mới rồi chọn lại I-O: ")
        +cfg.input.name+" / "+cfg.output.name;
 if(!validDeclaredRates(cfg.input)||!validDeclaredRates(cfg.output))
  return U("Chặn: danh sách sample rate đã khai không hợp lệ (trùng/không hỗ trợ/dài bất thường) — Làm mới rồi chọn lại I-O: ")
        +cfg.input.name+" / "+cfg.output.name;
 // Ngoai ASIO chi chung minh In1/In2 tuyet doi pairStart=0: validate
 // chan ngay tai day (truoc khi dong stream cu) thay vi de backend
 // chan sau, va thiet bi thu khai >2 kenh (WinMM caps that) cung chan
 // vi mo 2 kenh co the tron In3-In8, can ASIO.
 if(cfg.input.backend!=BackendKind::Asio
    &&(cfg.inputChannelCount>2||cfg.pairStart!=0
       ||cfg.input.inputChannels>2))
  return U("Chặn: backend ")+backendName(cfg.input.backend)
        +U(" chỉ mở In1/In2, pairStart=0 (yêu cầu In1..In")
        +juce::String(cfg.inputChannelCount)+U(", pairStart=")
        +juce::String(cfg.pairStart)+U(", thiết bị thu khai ")
        +juce::String(cfg.input.inputChannels)
        +U(" kênh) — đa kênh/cặp khác cần ASIO, không cắt kênh/lấy cặp khác thay: ")
        +cfg.input.name;
 auto rateListed=[](const DeviceInfo& d,int rate){
  if(d.sampleRates.empty()) return true; // chua biet: backend se bao loi that
  for(int r:d.sampleRates) if(r==rate) return true;
  return false;};
 if(!rateListed(cfg.input,cfg.sampleRate))
  return U("Thiết bị thu không hỗ trợ ")+juce::String(cfg.sampleRate)
        +U(" Hz: ")+cfg.input.name;
 if(!rateListed(cfg.output,cfg.sampleRate))
  return U("Thiết bị phát không hỗ trợ ")+juce::String(cfg.sampleRate)
        +U(" Hz: ")+cfg.output.name;
 if(cfg.input.backend==BackendKind::Asio){
  if(cfg.input.id!=cfg.output.id)
   return U("Chặn: ASIO thu/phát phải cùng driver/clock");
  if(!cfg.input.id.startsWith("asio:")
     ||cfg.input.id.fromFirstOccurrenceOf(":",false,false).isEmpty())
   return U("ASIO id không hợp lệ: ")+cfg.input.id;
 }else{
  if(cfg.input.id==cfg.output.id)
   return U("Chặn: thu/phát cùng một endpoint, không phải cặp vào/ra");
  if(!samePhysicalDevice(cfg.input,cfg.output))
   return U("Chặn: thu/phát khác thiết bị, khác clock (loopback yêu cầu cùng soundcard): ")
         +cfg.input.name+" / "+cfg.output.name;
 }
 if(!devs.empty()){
  // Doi chieu danh sach THAT: id phai ton tai dung 1 lan (trung id =
  // mo ho), kenh/rate trong danh sach phai dap ung cau hinh (cfg cu
  // khai kenh/rate khong con dung thi chan truoc khi dong thiet bi cu).
  int inHits=0,outHits=0; const DeviceInfo* listedIn=nullptr;
  const DeviceInfo* listedOut=nullptr;
  for(auto& d:devs){
   if(d.backend==cfg.input.backend&&d.id==cfg.input.id){++inHits;listedIn=&d;}
   if(d.backend==cfg.output.backend&&d.id==cfg.output.id){++outHits;listedOut=&d;}}
  if(inHits!=1||outHits!=1)
   return U("Chặn: cặp thu/phát mơ hồ hoặc không còn trong danh sách thiết bị — Làm mới rồi chọn lại: ")
         +cfg.input.name+" / "+cfg.output.name;
  // Listed phai BANG cfg (ten/identity/kenh ca hai chieu), khong chi
  // "du kenh": cfg cu khai stereo ma danh sach that mono (hoac nguoc
  // lai) la mo sai su that, TF/Ref se dung kenh khong ton tai/nhan doi.
  if(listedIn->inputChannels!=cfg.input.inputChannels
     ||listedIn->outputChannels!=cfg.input.outputChannels
     ||listedOut->inputChannels!=cfg.output.inputChannels
     ||listedOut->outputChannels!=cfg.output.outputChannels
     ||listedIn->name!=cfg.input.name||listedOut->name!=cfg.output.name
     ||!identityMatchesListed(cfg.input.identity,listedIn->identity)
     ||!identityMatchesListed(cfg.output.identity,listedOut->identity)
     ||listedIn->sampleRates!=cfg.input.sampleRates
     ||listedOut->sampleRates!=cfg.output.sampleRates)
   return U("Chặn: cấu hình khai không khớp danh sách thiết bị thật (kênh/tên/identity/rate thu ")
         +juce::String(cfg.input.inputChannels)+"/"+juce::String(listedIn->inputChannels)
         +U(", phát ")+juce::String(cfg.output.outputChannels)+"/"
         +juce::String(listedOut->outputChannels)
         +U(") — Làm mới rồi chọn lại I-O: ")
         +cfg.input.name+" / "+cfg.output.name;
  if(!rateListed(*listedIn,cfg.sampleRate)||!rateListed(*listedOut,cfg.sampleRate))
   return U("Chặn: tốc độ ")+juce::String(cfg.sampleRate)
         +U(" Hz không được thiết bị hỗ trợ theo danh sách thật: ")
         +cfg.input.name+" / "+cfg.output.name;
  if(cfg.input.backend!=BackendKind::Asio
     &&!validateDevicePair(devs,cfg.input,cfg.output))
   return U("Chặn: cặp thu/phát mơ hồ hoặc khác clock — chọn đúng một soundcard trong I-O Config: ")
         +cfg.input.name+" / "+cfg.output.name;
 }
 return {};
}
// Sanitize mau o MOI bien backend/engine: NaN/inf thanh 0 (khong de
// lot vao meter/FFT/convert int la UB), gioi han cuoi +/-0.99 sau trim.
// CI284: mau huge-finite (1e30 float, 1e300/DBL_MAX double) kep
// +/-4 nhu clampInputSample o bien engine: meter/scope/Spectrum/
// TF huu han va bao muc tran that thay vi 0 gia lam mat tin hieu
// (nhan CI283 doi kep 4). NaN/Inf van thanh 0 (khong co dau/muc
// that de kep). Headroom that toi +/-4 giu nguyen.
inline float sanitizeSample(float v){
 return std::isfinite(v)?juce::jlimit(-4.0f,4.0f,v):0.0f;}
inline float sanitizeSample(double v){
 return std::isfinite(v)?(float)juce::jlimit(-4.0,4.0,v):0.0f;}
// Tran mau vao truoc FFT/meter: float huu han cuc lon (driver loi)
// kep +/-4 (+12 dBFS headroom float that), NaN/inf thanh 0. Backend
// sanitize o bien vao (WASAPI) hoac convert bao dam huu han (WinMM
// int16); caller van kep bang ham nay truoc FFT, khong tin backend.
inline constexpr float kMaxInputSample=4.0f;
inline float clampInputSample(float v){
 return std::isfinite(v)?juce::jlimit(-kMaxInputSample,kMaxInputSample,v):0.0f;}
inline float limitSample(float v){
 return std::isfinite(v)?juce::jlimit(-0.99f,0.99f,v):0.0f;}
// MeterState chi co L/R (In1/In2 + Out1/Out2): meter In3..In8 CHUA
// LAM trong hop dong nay, UI da kenh khong duoc hien meter gia.
// Peak/RMS la bien do tuyen tinh huu han >=0 cua block gan nhat
// (vao kep +/-kMaxInputSample, ra kep +/-0.99; mono thi R=0 that,
// khong nhan doi L), frames cong don theo luot chay, xruns la tong
// backend+timestamp hien tai. Doc atomic tu thread bat ky.
struct MeterState{ std::atomic<float> inPeakL{0},inPeakR{0},inRmsL{0},inRmsR{0},outPeakL{0},outPeakR{0};
 std::atomic<uint64_t> frames{0},xruns{0}; std::atomic<bool> running{false}; };
// CI283: RMS/peak meter la bien do tuyen tinh; doi sang dBFS dung
// 20log10 (bien do), san -120 dB cho 0/khong huu han/am, khong
// dung 10log10 cua cong suat cho bien do RMS/peak.
inline double meterLinearToDbfs(double v){
 return (std::isfinite(v)&&v>0.0)?juce::jmax(-120.0,20.0*std::log10(v)):-120.0;}
inline double meterCrestDb(double peak,double rms){
 return (std::isfinite(peak)&&std::isfinite(rms)&&peak>0.0&&rms>0.0)
  ?juce::jmax(0.0,20.0*std::log10(peak/rms)):0.0;}
// Callback: (inL,inR,outL,outR,frames,timestampSec,inputChannels).
// frames>0, inL/outL/outR khac null, outL!=outR ghi duoc frames mau,
// buffer vao/ra phan biet (out khong trung in: ghi ra khong duoc pha
// mau vao chua doc het). timestampSec don dieu trong mot luot chay,
// reset khi start lai, nhung KHONG phai dong ho phan cung thong nhat
// giua backend: WASAPI dem frame da giao callback, WinMM co the nhay
// frameCounter bang so frame bo uoc tinh khi gap. Caller khong suy
// do dai mat mau chi tu hieu timestamp; discontinuity la dau hieu
// mat mau that. Timestamp NaN/inf/am la block hong: backend/wrapper
// danh dau discontinuity, caller dem xrun/reset, khong noi mau.
// inputChannels = so kenh vao THAT da mo (1 = mono: inR la im lang,
// KHONG nhan doi inL; TF/Ref khong duoc dung kenh nhan doi lam du
// lieu gia).
// discontinuity=true: mat mau that (WASAPI DATA_DISCONTINUITY/TIMESTAMP_ERROR,
// render ghi thieu) -> AudioEngine reset TF/analyzer truoc khi push block.
using AudioCallback=std::function<void(const float*,const float*,float*,float*,int,double,int,bool)>;
// Da kenh: ins[0..inCount-1] la kenh vao THAT tuyet doi In1..In{inCount}
// (khong lay kenh khac thay), inCount khong vuot inputChannelCount da
// yeu cau. Backend khong mo du so kenh yeu cau phai tra loi o openMulti;
// chi khi da mo ma thiet bi bao it kenh hon thi inCount nho hon yeu cau
// va caller (AudioEngine/Main) phai bao thieu In{inCount+1}.. ro rang.
// Chi ins[0..inCount-1] la con tro khac null, phan biet, doc duoc
// frames mau. ins[inCount..] KHONG duoc doc ke ca con tro: WinMM chi
// khoi tao ptrs[0..nCh-1] (phan con lai chua khoi tao), duong mac
// dinh boc stereo cap im lang o ins[1] khi inCount<2 nhung caller
// khong duoc dua vao do. outL/outR khac null, phan biet, ghi duoc
// frames mau; frames>0.
using AudioCallbackMulti=std::function<void(const float* const*,int,float*,float*,int,double,bool)>;
class IAudioBackend{
public:
 virtual ~IAudioBackend()=default;
 virtual BackendKind kind() const=0;
 virtual std::vector<DeviceInfo> listDevices()=0;
 virtual juce::Result open(const StreamConfig&,AudioCallback)=0;
 virtual juce::Result openMulti(const StreamConfig& cfg,AudioCallbackMulti cb){
  // Mac dinh chi boc duoc callback stereo In1/In2. Yeu cau hon 2
  // kenh ma backend khong ghi de openMulti thi BAO LOI ngay luc mo,
  // khong cat im lang xuong 2 kenh, khong mo thiet bi.
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  if(!cb) return juce::Result::fail(U("openMulti: chưa có callback đa kênh"));
  if(cfg.inputChannelCount<1||cfg.inputChannelCount>8)
   return juce::Result::fail(U("openMulti: số kênh vào yêu cầu không hợp lệ (1..8): ")
                             +juce::String(cfg.inputChannelCount));
  // pairStart la cap Mea/Ref TUYET DOI trong mien kenh yeu cau: mono
  // chi pairStart=0 (chua co Ref), tu 2 kenh cap phai tron trong
  // In1..In{inputChannelCount}. Duong mac dinh chi mo In1/In2 nen cap
  // khac 0 bi chan o duoi thay vi mo In1/In2 thay im lang.
  if(cfg.pairStart<0||cfg.pairStart>6
     ||cfg.pairStart>=cfg.inputChannelCount
     ||(cfg.inputChannelCount>=2&&cfg.pairStart+1>=cfg.inputChannelCount))
   return juce::Result::fail(U("openMulti: cặp Mea/Ref không hợp lệ: pairStart=")
     +juce::String(cfg.pairStart)+U(", số kênh yêu cầu=")
     +juce::String(cfg.inputChannelCount));
  // Unknown/ngoai mien khong map sang backend nay (khong WinMM/ASIO
  // thay): cfg phai dung kind() cua chinh doi tuong backend duoc mo.
  if(!isKnownBackend(cfg.input.backend)||!isKnownBackend(cfg.output.backend)
     ||cfg.input.backend!=kind()||cfg.output.backend!=kind())
   return juce::Result::fail(U("openMulti: backend thu/phát chưa chọn hoặc không khớp backend ")
     +backendName(kind())+U(" (thu=")+backendName(cfg.input.backend)
     +U(", phát=")+backendName(cfg.output.backend)
     +U(") — chọn lại I-O, không mở thay bằng backend khác"));
  if(cfg.input.id.isEmpty()||cfg.output.id.isEmpty())
   return juce::Result::fail(U("openMulti: chưa chọn đủ thiết bị thu/phát"));
  if(cfg.input.inputChannels==0)
   return juce::Result::fail(U("openMulti: chưa xác lập số kênh vào thật của thiết bị thu: ")
                             +cfg.input.name);
  if(cfg.input.inputChannels<0||cfg.input.inputChannels>64)
   return juce::Result::fail(U("openMulti: số kênh vào khai không hợp lệ: ")
                             +cfg.input.name);
  if(cfg.inputChannelCount>cfg.input.inputChannels)
   return juce::Result::fail(U("openMulti: yêu cầu In1..In")
     +juce::String(cfg.inputChannelCount)
     +U(" nhưng thiết bị thu chỉ có ")+juce::String(cfg.input.inputChannels)
     +U(" kênh vào thật: ")+cfg.input.name);
  if(cfg.output.outputChannels==0)
   return juce::Result::fail(U("openMulti: chưa xác lập số kênh ra thật của thiết bị phát: ")
                             +cfg.output.name);
  if(cfg.output.outputChannels<2||cfg.output.outputChannels>64)
   return juce::Result::fail(U("openMulti: thiết bị phát phải có stereo Out1/Out2 thật: ")
                             +cfg.output.name);
  if(cfg.input.outputChannels<0||cfg.input.outputChannels>64
     ||cfg.output.inputChannels<0||cfg.output.inputChannels>64)
   return juce::Result::fail(U("openMulti: số kênh chéo khai không hợp lệ: ")
                             +cfg.input.name+" / "+cfg.output.name);
  // WinMM thu/phat tach endpoint: kenh cheo khac 0 chan nhu
  // validateStreamConfig, caller goi thang openMulti khong qua
  // validate cung khong mo cfg hong.
  if(cfg.input.backend==BackendKind::WinMM
     &&(cfg.input.outputChannels!=0||cfg.output.inputChannels!=0))
   return juce::Result::fail(U("openMulti: kênh chéo WinMM không hợp lệ (thu khai ")
     +juce::String(cfg.input.outputChannels)
     +U(" kênh ra, phát khai ")+juce::String(cfg.output.inputChannels)
     +U(" kênh vào) — Làm mới rồi chọn lại I-O: ")
     +cfg.input.name+" / "+cfg.output.name);
  if(!isSupportedSampleRate(cfg.sampleRate))
   return juce::Result::fail(U("openMulti: tốc độ lấy mẫu không hỗ trợ: ")
                             +juce::String(cfg.sampleRate));
  // Rate da khai trong danh sach thi phai khop, khong de open() tu
  // doi rate im lang; danh sach rong = chua chung minh, backend
  // open phai chung minh format exact nhu validateStreamConfig.
  auto rateListed=[&](const DeviceInfo& d){
   if(d.sampleRates.empty()) return true;
   for(int r:d.sampleRates) if(r==cfg.sampleRate) return true;
   return false;};
  if(!rateListed(cfg.input)||!rateListed(cfg.output))
   return juce::Result::fail(U("openMulti: tốc độ ")+juce::String(cfg.sampleRate)
     +U(" Hz không được thiết bị hỗ trợ theo danh sách đã khai: ")
     +cfg.input.name+" / "+cfg.output.name);
  if(!validDeclaredRates(cfg.input)||!validDeclaredRates(cfg.output))
   return juce::Result::fail(U("openMulti: danh sách sample rate đã khai không hợp lệ (trùng/không hỗ trợ/dài bất thường) — Làm mới rồi chọn lại I-O"));
  if(cfg.bufferFrames<64||cfg.bufferFrames>8192
     ||(cfg.bufferFrames&(cfg.bufferFrames-1))!=0)
   return juce::Result::fail(U("openMulti: bộ đệm không hợp lệ (64..8192, lũy thừa 2): ")
                             +juce::String(cfg.bufferFrames));
  // Ngoai ASIO thiet bi thu khai >2 kenh cung chan ngay o duong mac
  // dinh (khop validateStreamConfig): mo In1/In2 tren mix >2 co the
  // tron In3-In8, khong de backend ghi de moi bat duoc.
  if(kind()!=BackendKind::Asio&&cfg.input.inputChannels>2)
   return juce::Result::fail(U("openMulti: backend ")+backendName(kind())
     +U(" chỉ mở In1/In2 nhưng thiết bị thu khai ")
     +juce::String(cfg.input.inputChannels)
     +U(" kênh — đa kênh cần ASIO, không trộn/cắt kênh thay: ")
     +cfg.input.name);
  if(cfg.inputChannelCount>2||cfg.pairStart!=0)
   return juce::Result::fail(U("Backend ")+backendName(kind())
     +U(" chưa hỗ trợ đa kênh: yêu cầu In1..In")
     +juce::String(cfg.inputChannelCount)
     +U(", pairStart=")+juce::String(cfg.pairStart)
     +U(" nhưng đường mặc định chỉ mở tối đa In1/In2, cặp 0 — không cắt kênh/lấy cặp khác thay im lặng; chọn backend hỗ trợ đa kênh hoặc giảm số kênh yêu cầu"));
  // ASIO thu/phat cung mot driver nen id PHAI giong nhau; ngoai ASIO
  // id giong nhau la cung mot endpoint, khong phai cap vao/ra.
  if(kind()==BackendKind::Asio?cfg.input.id!=cfg.output.id
                               :cfg.input.id==cfg.output.id)
   return juce::Result::fail(kind()==BackendKind::Asio
     ?U("openMulti: ASIO thu/phát phải cùng driver/clock")
     :U("openMulti: thu/phát cùng một endpoint, không phải cặp vào/ra"));
  if(!validDeviceIdIdentity(cfg.input,true)
     ||!validDeviceIdIdentity(cfg.output,false))
   return juce::Result::fail(U("openMulti: id/identity thiết bị không đúng định dạng backend ")
                             +backendName(kind())+U(" — Làm mới rồi chọn lại I-O"));
  if(!samePhysicalDevice(cfg.input,cfg.output))
   return juce::Result::fail(U("openMulti: thu/phát khác thiết bị, khác clock (loopback yêu cầu cùng soundcard): ")
                             +cfg.input.name+" / "+cfg.output.name);
  const int requested=cfg.inputChannelCount;
  const double sampleRate=(double)cfg.sampleRate;
  return open(cfg,[cb,requested,sampleRate](const float*l,const float*r,
   float*ol,float*orr,int frames,double ts,int inCh,bool disc){
   if(frames<=0) return; // block rong/am: khong goi callback gia
   // Kep inCount theo so kenh yeu cau: backend stereo bao inCh=2 khi
   // chi yeu cau 1 kenh thi inCount=1; thiet bi thieu kenh giu so
   // that nho hon. Con tro kenh da khai ma null/trung nhau (nhan doi
   // mono thanh stereo gia) thi ha inCount xuong phan lien tuc that
   // tu In1 va danh dau discontinuity, khong dem im lang la kenh that.
   // Timestamp hong va buffer ra trung buffer vao cung la block
   // hong: danh dau discontinuity (giu nguyen ts de caller dem
   // xrun), output alias di scratch o duoi de khong pha mau vao.
   bool badBlock=inCh<0||inCh>2||(inCh>=1&&!l)||(inCh>=2&&!r)
     ||(inCh>=2&&l==r)||!ol||!orr||ol==orr
     ||!std::isfinite(ts)||ts<0
     ||(ol&&(ol==l||ol==r))||(orr&&(orr==l||orr==r));
   int n=inCh>=2?2:(inCh==1?1:0);
   if(n>requested) n=requested;
   if(!l) n=0; else if(n==2&&(!r||l==r)) n=1;
   // Silence/scratch du cho mot lat toi da 8192 frame; block dai hon
   // chia lat, timestamp cong dung offset. Khong cap phat trong
   // callback, khong doc/ghi vuot mang im lang 1 mau nhu ban cu.
   static const float silence[8192]={};
   static thread_local float scratchL[8192];
   static thread_local float scratchR[8192];
   for(int off=0;off<frames;off+=8192){
    const int m=frames-off<8192?frames-off:8192;
    const float* ins[2]={l?l+off:silence,r?r+off:silence};
    float* outL=(ol&&ol!=l&&ol!=r)?ol+off:scratchL;
    float* outR=(orr&&orr!=ol&&orr!=l&&orr!=r)?orr+off:scratchR;
    cb(ins,n,outL,outR,m,ts+(double)off/sampleRate,
       off==0&&(disc||badBlock));}});}
 // Lifecycle: start() hai lan/sau deviceLost tra loi, khong xoa
 // lost/xrun; stop()/close() lap lai an toan; khong goi lifecycle tu
 // audio callback (WinMM chan tu worker, WASAPI join thread capture).
 // xruns reset o moi start() duoc chuan bi, sau close() xruns=0,
 // deviceLost=false, latencyFrames=0, status chi con loi gan nhat/
 // lich su. status/xruns/deviceLost/latencyFrames doc snapshot/
 // atomic, goi duoc tu thread bat ky (latency WinMM doc mirror
 // atomic outQueuedFrames, khong doc WAVEHDR dwFlags cheo thread).
 // latencyFrames la uoc tinh, khong phai round-trip phan cung:
 // WASAPI moi phia max(buffer that, GetStreamLatency hop le doi
 // frame lam tron len, doc lai sau Start) + queue ra (khong cong
 // buffer+stream latency dem trung; stream latency khong bao/<=0/
 // >10s la chua xac lap, phia do chi tinh buffer), WinMM 4 buffer
 // thu + frame phat dang xep theo mirror atomic xoa ngay khi
 // stop/close (can duoi, khong gom dem driver/USB). Da mo chua chay van co the nonzero, 0 = chua
 // mo/chua xac lap; backend khong ghi de latency/xrun/deviceLost
 // thi 0/false la CHUA XAC LAP, khong phai da do bang 0. Validate
 // loi o open/openMulti thi stream cu giu nguyen; loi khoi tao
 // endpoint sau validate co the da dong stream cu (WASAPI), caller
 // khong hua stream cu con song khi open loi.
 virtual juce::Result start()=0; virtual void stop()=0; virtual void close()=0;
 virtual juce::String status() const=0;
 virtual int latencyFrames() const{return 0;} virtual uint64_t xruns() const{return 0;}
 virtual bool deviceLost() const{return false;}
};
}
