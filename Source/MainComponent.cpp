#include "MainComponent.h"
#include "GraphPaint.h"
#include "MenuBuilder.h"
#include "Stage6.h"
#include "Stage7.h"
#include "Stage8.h"
#include "Stage9.h"
#include <numeric>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <limits>
#include <cstring>
#include <cstdint>
static double clampFinite(double lo,double hi,double v){return std::isnan(v)?juce::jlimit(lo,hi,0.0):juce::jlimit(lo,hi,v);}
static int desiredRateId(juce::ComboBox&b){int id=b.getSelectedId();if(id<1||id>3){id=2;b.setSelectedId(id,juce::dontSendNotification);}return id;}
static int desiredBufferId(juce::ComboBox&b){int id=b.getSelectedId();if(id<1||id>4){id=3;b.setSelectedId(id,juce::dontSendNotification);}return id;}
static int desiredRate(juce::ComboBox&b){int id=desiredRateId(b);return id==1?44100:(id==3?96000:48000);}
static int desiredBuffer(juce::ComboBox&b){int id=desiredBufferId(b);return id==1?128:(id==2?256:(id==4?1024:512));}
static int selId(juce::ComboBox&b,int lo,int hi,int fb){int id=b.getSelectedId();if(id<lo||id>hi){id=fb;b.setSelectedId(id,juce::dontSendNotification);}return id;}
static bool feedbackGate(int mode){return mode==0;}
// Phim Capture: 0 khong lam, 1 chup TF don, 2 chup Spectrum don,
// 3 chup tat ca TF, 4 chup tat ca Spectrum. C va Space chup don
// theo view dang mo; chi Shift+Space chup tat ca, Shift+C van
// chup don. Ctrl/Alt/Command va TextEditor da chan truoc trong
// keyPressed nen Ctrl+C copy khong doi.
static int captureKeyAction(int code,bool shift,bool tfView){
 if(code=='C')return tfView?1:2;
 if(code==juce::KeyPress::spaceKey)return shift?(tfView?3:4):(tfView?1:2);
 return 0;}
// Hop Dat ten Capture: Enter/Luu tra 1 moi luu; Esc/Huy tra 0 va
// moi ket qua khac khong luu, khong tang dem capture.
static int captureDialogKeyResult(int code){
 if(code==juce::KeyPress::returnKey)return 1;
 if(code==juce::KeyPress::escapeKey)return 0;
 return -1;}
static bool captureNameDialogSaves(int r){return r==1;}

// Bom message Windows da post (callback modal JUCE) trong selftest:
// JUCE_MODAL_LOOPS_PERMITTED=0 nen khong co runDispatchLoopUntil
// (CI314 do C2039 dong 6061/6085). Khong bat modal loops toan app
// vi showMessageBoxAsync khong callback co the thanh dong bo.
// Chi khai bao toi thieu user32, khong include windows.h.
#if JUCE_WINDOWS
struct MnWinMsg{void*hwnd;unsigned int message;std::uintptr_t wParam;
 std::intptr_t lParam;unsigned long time;long x;long y;
 unsigned long lPrivate;};
extern "C"{
__declspec(dllimport) int __stdcall PeekMessageW(MnWinMsg*,void*,
 unsigned int,unsigned int,unsigned int);
__declspec(dllimport) int __stdcall TranslateMessage(const MnWinMsg*);
__declspec(dllimport) std::intptr_t __stdcall DispatchMessageW(
 const MnWinMsg*);
__declspec(dllimport) void __stdcall PostQuitMessage(int);
}
static void pumpPostedMessagesMn(){
 for(int i=0;i<1000;++i){MnWinMsg m{};
  if(!PeekMessageW(&m,nullptr,0,0,1))break;
  if(m.message==0x0012){PostQuitMessage((int)m.wParam);break;}
  TranslateMessage(&m);DispatchMessageW(&m);}}
#else
static void pumpPostedMessagesMn(){}
#endif
// Chong Capture khi thieu trace/engine/du lieu: tra thong bao
// nguyen van cu, rong nghia la du dieu kien chup. dataOk do noi
// goi tinh tu frame that cua engine dang chon.
static juce::String captureEngineGuardMsg(bool tf,int i,int count,
                                          bool running,bool dataOk){
 if(count<=0)return juce::String::fromUTF8(tf
  ?"Chưa khai TF Engine — bấm + TF Engine, khai cổng Mea/Ref rồi Chạy mới chụp được"
  :"Chưa khai Spectrum Engine — bấm + Spectrum Engine, khai cổng rồi Chạy mới chụp được");
 if(i<0||i>=count)return juce::String::fromUTF8(tf
  ?"TF Engine đang chọn không còn tồn tại"
  :"Spectrum Engine đang chọn không còn tồn tại");
 if(!running||!dataOk)return juce::String::fromUTF8(tf
  ?"Chưa chụp TF: chưa chạy đo hoặc chưa có TF hợp lệ — mở thiết bị, Chạy, phát Pink trước"
  :"Chưa chụp Spectrum: chưa chạy đo hoặc chưa có sóng RTA hợp lệ — mở thiết bị, bấm Chạy trước");
 return {};}
// Sweep/X-over dung chung production va selftest (hang 31-36).
// Wrapper giai chap: chan du lieu vao xau truoc khi goi sweepDeconv
// (ham goc con tra valid khi Mea/Ref chua NaN/inf), kiem ket qua
// huu han/cung do dai sau khi goi. coherencePct cua ham goc la ti
// so dieu hoa gia, khong dung: Capture ghi Coherence NaN (chua do).
struct SweepChecked{
 bool valid=false;mn::TFFrame frame;double peakMs=0;juce::String error;};
static SweepChecked sweepDeconvChecked(const std::vector<float>&mea,
                                       const std::vector<float>&ref,
                                       double sampleRate){
 SweepChecked r;
 auto bad=[&](const char*m){r.error=juce::String::fromUTF8(m);return r;};
 if(mea.empty()||ref.empty())return bad("bản ghi Mea/Ref rỗng");
 if(mea.size()!=ref.size())return bad("Mea/Ref lệch độ dài");
 if(!std::isfinite(sampleRate)||sampleRate<8000||sampleRate>384000)
  return bad("sampleRate ngoài 8000..384000");
 if(mea.size()>1048576)return bad("bản ghi vượt giới hạn FFT 1048576 mẫu");
 for(size_t i=0;i<mea.size();++i)
  if(!std::isfinite(mea[i])||!std::isfinite(ref[i]))
   return bad("Mea/Ref chứa mẫu NaN/inf");
 auto d=mn::sweepDeconv(mea,ref,(int)std::llround(sampleRate));
 if(!d.valid)return bad("giải chập Sweep không hợp lệ");
 const size_t n=d.centerHz.size();
 if(n==0||d.magDb.size()!=n||d.phaseDeg.size()!=n
    ||!std::isfinite(d.peakMs))
  return bad("kết quả giải chập thiếu/lệch mảng");
 for(size_t i=0;i<n;++i)
  if(!std::isfinite(d.centerHz[i])||d.centerHz[i]<=0
     ||!std::isfinite(d.magDb[i])||!std::isfinite(d.phaseDeg[i]))
   return bad("kết quả giải chập chứa số không hữu hạn");
 r.frame.centerHz=d.centerHz;r.frame.magDb=d.magDb;
 r.frame.phaseDeg=d.phaseDeg;
 r.frame.coherence.assign(n,std::numeric_limits<double>::quiet_NaN());
 r.frame.delayMs=d.peakMs;r.frame.valid=true;
 r.peakMs=d.peakMs;r.valid=true;return r;}
// Ket thuc Sweep: 0 chua xong, 1 stale (doi view/loai/Stop/xrun
// giua luot) bo ket qua cu, 2 ban ghi/giai chap loi khong Capture
// gia, 3 Capture TF truc tiep engine da khoa bat ke view hien tai
// la TF hay Spectrum.
static int sweepFinishAction(bool done,bool stale,bool recordValid,
                             bool deconvValid){
 if(!done)return 0;
 if(stale)return 1;
 if(!recordValid||!deconvValid)return 2;
 return 3;}
// Huy dat ten Capture Sweep: xoa fresh/accum/frozen, khong luu,
// luot sau khong ghep du lieu cu.
static void sweepNameCancel(bool&fresh,mn::TFFrame&accum,bool&frozen){
 fresh=false;accum=mn::TFFrame{};frozen=false;}

// Trace identity ordinal/reload (hang 11): ordinal dem ban trung
// hash truoc idx; reload chon dung ordinal, ordinal vuot so ban
// trung (ban truoc bi xoa) thi chon ban cung hash cuoi, hash 0/la
// tra -1.
static int traceOrdinalOf(const std::vector<std::uint64_t>&ids,int idx){
 if(idx<0||idx>=(int)ids.size())return -1;
 int ord=0;for(int i=0;i<idx;++i)if(ids[(size_t)i]==ids[(size_t)idx])++ord;
 return ord;}
static int traceReloadIndex(const std::vector<std::uint64_t>&ids,
                            std::uint64_t hash,int ordinal){
 if(hash==0)return -1;
 int last=-1;
 for(size_t i=0;i<ids.size();++i)if(ids[i]==hash){
  last=(int)i;
  if(traceOrdinalOf(ids,(int)i)==ordinal)return (int)i;}
 return last;}
// Sweep accum tung tick (hang 12/13): luot chi song khi dung
// generation/loai/view/mode va timestamp xrun khong doi; engine da
// khoa giu nguyen, chua khoa kep lua chon 0..3.
static bool sweepLiveOk(int runGen,int generation,int genType,
                        int sweepGenType,bool tfView,bool sweepViewTf,
                        int mode,int sweepMode,long long xruns,
                        long long xrunBase){
 return runGen!=0&&runGen==generation&&genType==sweepGenType
  &&tfView==sweepViewTf&&mode==sweepMode&&xruns==xrunBase;}
static int sweepEngineLock(int locked,int selected){
 return juce::jlimit(0,3,locked>=0?locked:selected);}
// Bo canh bao Generator (hang 14): 1 pending o muc giu an toan
// (lech <=0,01 dB), 2 giam xuong vung khong can canh bao, 0 giu
// pending/hop canh bao.
static int genWarnDropAction(bool pending,double wantLv,double curLv,
                             bool needsWarning){
 if(!pending)return 0;
 if(std::abs(wantLv-curLv)<=0.01)return 1;
 if(!needsWarning)return 2;
 return 0;}
// I-O In1-8 (hang 18/19/20): tick/name/cal dung chung production
// va selftest; name toi da 64 ky tu, cal kep -50..150, NaN ve 0.
static bool ioInTickSet(bool*use,int r,bool tick){
 if(r<0||r>=8)return false;use[r]=tick;return true;}
static bool ioInNameSet(juce::String*names,int r,const juce::String&name){
 if(r<0||r>=8||name.length()>64)return false;names[r]=name;return true;}
static bool ioInCalSet(double*cal,int r,double value){
 if(r<0||r>=8)return false;cal[r]=clampFinite(-50.0,150.0,value);return true;}
// X-over 3-way: chi tinh khi du hang va moi so huu han; NaN/thieu
// du lieu bi chan truoc xoverOptimize3.
static bool xover3RowsValid(const std::vector<mn::Xover3Row>&rows){
 if(rows.size()<10)return false;
 for(auto&r:rows){
  const double v[10]={r.f,r.subM,r.subP,r.subC,r.midM,r.midP,r.midC,
                      r.topM,r.topP,r.topC};
  for(double x:v)if(!std::isfinite(x))return false;
  if(r.f<=0)return false;}
 return true;}
static juce::String xover3ResultText(
    const std::vector<mn::Xover3Option>&opts3){
 juce::String t=juce::String::fromUTF8(
  "X-over 3-way v0636 (Sub/Mid/Treble, loa trần cùng vị trí mic):");
 int r3=1;
 for(auto&o:opts3)t+="\n3way #"+juce::String(r3++)
  +" Fc thấp "+juce::String(o.fcLow,0)+"Hz LR"+juce::String(o.codeLow)
  +" Fc cao "+juce::String(o.fcHigh,0)+"Hz LR"+juce::String(o.codeHigh)
  +" delay Mid "+juce::String(o.delayMidMs,2)+"ms"
  +(o.flipMid?juce::String::fromUTF8(" đảo"):"")
  +" Treble "+juce::String(o.delayTopMs,2)+"ms"
  +(o.flipTop?juce::String::fromUTF8(" đảo"):"")
  +" RMS "+juce::String(o.rmsDb,2)+"dB";
 return t;}
// Chi Copy khi co ket qua 3-way that; text loi/thieu du lieu
// khong co dong "3way #" nen bi chan.
static bool xover3CopyAllowed(const juce::String&text){
 return text.contains("3way #");}

// Dropdown khung TF dung chung production va selftest (hang 46/47).
// Khung giua (pane 1): Phase/RTA/Spectrograph/Magnitude type
// 1/5/6/2. Khung duoi (pane 2): Magnitude/RTA/Phase/Spectrograph
// type 2/5/1/6. Nap type sai ve mac dinh Phase (giua) hoac
// Magnitude (duoi), khong kep sang muc khac.
static int tfFrameTypeForIndex(int pane,int idx){
 static const int mid[4]={1,5,6,2};
 static const int bot[4]={2,5,1,6};
 idx=juce::jlimit(0,3,idx);
 return pane==1?mid[idx]:bot[idx];}
static int tfFrameIndexForType(int pane,int type){
 for(int i=0;i<4;++i)if(tfFrameTypeForIndex(pane,i)==type)return i;
 return 3;}
static int tfFrameTypeLoaded(int pane,int raw){
 if(raw==1||raw==2||raw==5||raw==6)return raw;
 return pane==1?1:2;}
static juce::String tfFrameLabel(int type){
 if(type==1)return "Phase";
 if(type==2)return "Magnitude";
 if(type==5)return "RTA";
 if(type==6)return "Spectrograph";
 return {};}
static juce::String tfFrameOrderLabel(int pane,int idx){
 return tfFrameLabel(tfFrameTypeForIndex(pane,idx));}
// Peak hold RTA (hang 60): chi len khi mau huu han cao hon, mau
// NaN/inf khong pha dinh dang giu. Thanh vang ve o GraphPaint.
static double peakHoldNext(double current,double sample){
 if(!std::isfinite(sample))return current;
 if(!std::isfinite(current))return sample;
 return juce::jmax(current,sample);}
// Phase wrap/step (hang 63): mien (-180,180], -180 va 540 deu ve
// 180; buoc qua bien 170 -> -170 la +20 do, nguoc lai -20 do.
static double phaseWrapDeg(double deg){
 if(!std::isfinite(deg))return deg;
 double y=std::fmod(deg+180.0,360.0);
 if(y<=0)y+=360.0;
 return y-180.0;}
static double phaseStepDeg(double from,double to){
 return phaseWrapDeg(to-from);}
// Auto Phase chon trace (hang 70): id 1 la chua chon, id>=2 map
// id-2 trong danh sach trace; ngoai danh sach tra -1.
static int autoPhaseTraceIndex(int id,int count){
 return id>=2&&id-2<count?id-2:-1;}
// Cong ap/Copy delay Auto Phase (hang 72/73): chi khi session hop
// le va do tin cay Coherence huu han >=35%.
static bool autoPhaseApplyAllowed(bool valid,double confidencePct){
 return valid&&std::isfinite(confidencePct)&&confidencePct>=35.0;}
static juce::String autoPhaseBlockedText(double confidencePct,bool copy){
 auto U=[](const char*t){return juce::String::fromUTF8(t);};
 double shown=std::isfinite(confidencePct)?confidencePct:0.0;
 if(copy)return U("Chặn Copy delay tối ưu: độ tin cậy Coherence chỉ ")
  +juce::String(shown,0)
  +U("% (cần ≥35%). Đo lại gần hơn/ít ồn hơn hoặc chọn dải khác, chưa nhập DSP từ dữ liệu yếu.");
 return U("Chặn áp ảo delay tối ưu: độ tin cậy Coherence chỉ ")
  +juce::String(shown,0)
  +U("% (cần ≥35%). Delay yếu không chốt/Copy/áp ảo; đo lại gần hơn/ít ồn hơn hoặc chọn dải khác.");}

// SubMap/Manage Config/Giao Thoa dung chung production va selftest
// (hang 74/75/77/79/80/82/84). Dau phay thap phan Viet duoc doc
// nhu dau cham; bien kep giu nguyen x/y +-30, z 0-12, delay 0-40,
// gain -12..+6. Ngoai vung ke ca NaN duoc dem de bao, khong kep
// im lang.
static double subMapParseNum(const juce::String&text){
 return text.trim().replaceCharacter(',','.').getDoubleValue();}
static double subMapFieldClamp(double lo,double hi,double v){
 return clampFinite(lo,hi,v);}
static bool subMapFieldOut(double v,double lo,double hi){
 return !std::isfinite(v)||v<lo||v>hi;}
static bool subMapDragHit(double distancePx){
 return std::isfinite(distancePx)&&distancePx<14.0;}
static void subMapDragPos(double px,double py,double width,double height,
                          double y1,double&x,double&y){
 if(!(width>0)||!(height>0)||!std::isfinite(px)||!std::isfinite(py)
    ||!std::isfinite(y1)){x=0;y=-12.0;return;}
 x=juce::jlimit(-15.0,15.0,-15.0+30.0*px/width);
 y=juce::jlimit(-12.0,y1,-12.0+(y1+12.0)*(height-py)/height);}
// Manage Config apply: du 6 nhom object moi qua cong truoc khi
// validate sau va dong thiet bi.
static bool configSnapshotGroupsOk(const juce::var&snap){
 return snap.getProperty("device",juce::var()).isObject()
  &&snap.getProperty("engines",juce::var()).isObject()
  &&snap.getProperty("tabs",juce::var()).isObject()
  &&snap.getProperty("ui",juce::var()).isObject()
  &&snap.getProperty("generator",juce::var()).isObject()
  &&snap.getProperty("spl",juce::var()).isObject();}
// Manage Config restore: 0 loi giu nguyen, 1 apply snapshot (ke ca
// o cuu tu file corrupt), 2 legacy mode/TF, 3 o trong.
static int configRestoreAction(bool restored,bool corrupt,
                               bool snapObject,bool configValid){
 if(!restored&&!(corrupt&&snapObject))return 0;
 if(snapObject)return 1;
 if(configValid)return 2;
 return 3;}
// Giao Thoa chon Full/Sub: 0 thieu/ngoai danh sach, 1 trung mot
// trace, 2 du hai trace khac nhau.
static int giaoThoaPickAction(int fullId,int subId,int count){
 int f=autoPhaseTraceIndex(fullId,count);
 int b=autoPhaseTraceIndex(subId,count);
 if(f<0||b<0)return 0;
 return f==b?1:2;}
// RMS Giao Thoa 50-250Hz quanh trung binh co trong so; loai Hz
// ngoai dai, tong NaN/inf va trong so khong duong/khong huu han.
struct GiaoThoaRms50250{double rmsDb=0;int cnt=0;};
static GiaoThoaRms50250 giaoThoaRms50250(
    const std::vector<std::array<double,3>>&points){
 GiaoThoaRms50250 r;double sum=0,sum2=0,wsum=0;
 for(auto&pt:points){
  double hz=pt[0],tot=pt[1],w=pt[2];
  if(!std::isfinite(hz)||hz<50.0||hz>250.0
     ||!std::isfinite(tot)||!std::isfinite(w)||w<=0)continue;
  sum+=w*tot;sum2+=w*tot*tot;wsum+=w;++r.cnt;}
 if(wsum>0){
  double mean=sum/wsum;
  r.rmsDb=std::sqrt(std::max(0.0,sum2/wsum-mean*mean));}
 return r;}
// RMS mo phong chinh tay (hang 100) dung chung cong thuc 50-250.
static GiaoThoaRms50250 xoverManualSimRms(
    const std::vector<std::array<double,3>>&points){
 return giaoThoaRms50250(points);}

// Thong ke vung chon dung chung TF/Spectrum va selftest. Mag TB
// theo cong suat, Flat/House RMS quanh Mag TB, slope hoi quy log2,
// dinh bang nhau giu Hz dau tien cho ca peakHz va pkIx tinh Q.
struct RegionStatsCalc{
 int n=0;double magAvg=0,flatRms=0,houseRms=0,slopeDbOct=0;
 int flatIn3Pct=0,houseIn3Pct=0;
 double peakHz=0,peakDb=-1e9,bwHz=0,qVal=0;};
static RegionStatsCalc calcRegionStats(const std::vector<double>&hzList,
                                       const std::vector<double>&mags){
 RegionStatsCalc r;const size_t n=juce::jmin(hzList.size(),mags.size());
 if(n==0)return r;
 double powSum=0;int pkIx=0;
 for(size_t i=0;i<n;++i){
  powSum+=std::pow(10.0,mags[i]/10.0);
  if(mags[i]>r.peakDb){r.peakDb=mags[i];r.peakHz=hzList[i];pkIx=(int)i;}}
 r.n=(int)n;r.magAvg=10*std::log10(powSum/(double)n);
 double tgtMean=0;std::vector<double>tgts;tgts.reserve(n);
 for(size_t i=0;i<n;++i){
  double tg=std::min(6.0,6.0*std::max(0.0,std::log2(200.0/hzList[i]))/3.0);
  tgts.push_back(tg);tgtMean+=tg;}
 tgtMean/=(double)n;
 const double tgtShift=r.magAvg-tgtMean;
 double flatVar=0,houseVar=0;int flatIn3=0,houseIn3=0;
 for(size_t i=0;i<n;++i){
  double d=mags[i]-r.magAvg;flatVar+=d*d;if(std::abs(d)<=3)++flatIn3;
  double hd=mags[i]-(tgts[i]+tgtShift);houseVar+=hd*hd;
  if(std::abs(hd)<=3)++houseIn3;}
 r.flatRms=std::sqrt(flatVar/(double)n);
 r.houseRms=std::sqrt(houseVar/(double)n);
 r.flatIn3Pct=(int)std::round(100.0*flatIn3/(double)n);
 r.houseIn3Pct=(int)std::round(100.0*houseIn3/(double)n);
 if(n>=2&&hzList[n-1]>hzList[0]){
  double mx=0,my=0;
  for(size_t i=0;i<n;++i){mx+=std::log2(hzList[i]);my+=mags[i];}
  mx/=(double)n;my/=(double)n;double num=0,den=0;
  for(size_t i=0;i<n;++i){double dx=std::log2(hzList[i])-mx;
   num+=dx*(mags[i]-my);den+=dx*dx;}
  r.slopeDbOct=den>0?num/den:0;}
 int loIx=pkIx,hiIx=pkIx;
 while(loIx>0&&mags[(size_t)loIx-1]>=r.peakDb-3)--loIx;
 while(hiIx+1<(int)n&&mags[(size_t)hiIx+1]>=r.peakDb-3)++hiIx;
 r.bwHz=hiIx>loIx?hzList[(size_t)hiIx]-hzList[(size_t)loIx]:0;
 r.qVal=r.bwHz>0?r.peakHz/r.bwHz:0;
 return r;}
// Group Delay tu cap Hz-Phase da ghep dung chi so; Phase thieu/NaN
// phai bi loai cung Hz cua no truoc khi goi, khong ghep lech cap.
static bool regionGroupDelayMs(const std::vector<double>&hzList,
                               const std::vector<double>&phases,double&gdMs){
 const size_t n=juce::jmin(hzList.size(),phases.size());
 if(n<3)return false;
 std::vector<double>unw(n);unw[0]=phases[0];
 for(size_t i=1;i<n;++i)unw[i]=unw[i-1]+phaseStepDeg(phases[i-1],phases[i]);
 double mx=0,my=0;
 for(size_t i=0;i<n;++i){mx+=hzList[i];my+=unw[i];}
 mx/=(double)n;my/=(double)n;double num=0,den=0;
 for(size_t i=0;i<n;++i){double dx=hzList[i]-mx;
  num+=dx*(unw[i]-my);den+=dx*dx;}
 if(den<=0)return false;
 gdMs=-(num/den)/360.0*1000.0;return true;}
static void dragRegionBounds(double startHz,double hz,double&lo,double&hi){
 lo=juce::jmin(startHz,hz);hi=juce::jmax(startHz,hz);}
// Keo mep vung trong 7px: neo la mep doi dien; vung khong hop le
// hoac bam xa mep thi false de noi goi tao vung moi.
static bool regionEdgeAnchor(int x,int loX,int hiX,
                             double loHz,double hiHz,double&anchorHz){
 if(!(loHz>0)||!(hiHz>loHz))return false;
 if(std::abs(x-loX)>7&&std::abs(x-hiX)>7)return false;
 anchorHz=std::abs(x-loX)<=std::abs(x-hiX)?hiHz:loHz;return true;}
// Ctrl+Shift+V nhap vung Hz: dau phay thap phan, 10<=dau<cuoi<=40000.
static bool parseRegionHzText(const juce::String&txt,double&lo,double&hi){
 auto parts=juce::StringArray::fromTokens(txt.trim(),"-",{});
 auto parseNum=[](juce::String t,double&v){
  t=t.trim().replaceCharacter(',','.');if(t.isEmpty())return false;
  int dots=0,digits=0;
  for(auto c:t){if(c=='.')++dots;
   else if(c>='0'&&c<='9')++digits;else return false;}
  if(dots>1||digits==0)return false;
  v=t.getDoubleValue();return std::isfinite(v);};
 return parts.size()==2&&parseNum(parts[0],lo)&&parseNum(parts[1],hi)
  &&lo>=10&&hi<=40000&&hi>lo;}
// Backend id hop le chi 1..4 (WinMM/WASAPI Shared/Exclusive/ASIO).
// Unknown (enum 4 -> id 5), 0, am, >5, bool/chuoi deu KHONG hop le:
// khong kep ve WinMM (1) hay ASIO (4) khi load/combo.
static bool validBackendIdValue(const juce::var&v,int&out){
 if(v.isBool()||v.isString()||v.isObject()||v.isArray()||v.isVoid()||v.isUndefined())return false;
 double d=(double)v; if(!std::isfinite(d)||d!=std::floor(d)||d<1||d>4)return false;
 out=(int)d; return true;}
static bool validBackendIdInt(int id){return id>=1&&id<=4;}

// Cong liet ke thiet bi (hang 49/50/56): dang chay cam probe
// driver (0), backend Unknown/ngoai mien khong map WinMM/ASIO (1),
// dung + id hop le 1..4 moi liet ke (2).
static int deviceListGate(bool running,int backendId){
 if(running)return 0;
 return validBackendIdInt(backendId)?2:1;}
// Cong ra san sang (hang 58/59): backend hop le va co kenh ra.
static bool outputPortReady(int backendId,int outputChannels){
 return validBackendIdInt(backendId)&&outputChannels>0;}
// Cap ASIO (hang 57): chi cap chan 0/2/4/6 du 2 kenh vao moi ap,
// con lai ve cap 0.
static int asioPairStartOk(bool isAsio,int pairStart,int inputChannels){
 return isAsio&&(pairStart==0||pairStart==2||pairStart==4||pairStart==6)
  &&pairStart+2<=inputChannels?pairStart:0;}
// Chong hu tu chay (hang 54): nguon live khi tick Use, kenh trong
// 0..7 va nho hon so kenh vao that; detector chi update o mode 0
// khi engine chay + nguon live + frame hop le, con lai tick mo dau.
static bool feedbackSrcLiveOk(int chan,bool use,int actual){
 return chan>=0&&chan<8&&use&&actual>0&&chan<actual;}
static int feedbackAutoAction(int mode,bool running,bool srcLive,
                              bool frameValid){
 return feedbackGate(mode)&&running&&srcLive&&frameValid?1:0;}
// SPL: dt chi tinh khi frame live that; pause/demo/dung thi baseline
// doi theo tick, khoang nghi khong cong vao Leq o tick tiep theo.
static double splLiveDtSec(double nowMs,double&lastMs,bool live){
 if(!live){lastMs=nowMs;return 0.0;}
 double dt=lastMs>0?(nowMs-lastMs)/1000.0:0.05; lastMs=nowMs;
 return std::isfinite(dt)&&dt>0?dt:0.0;}
static bool splSourceChanged(int sel,int chan,const juce::String&key,
                             int lastSel,int lastChan,const juce::String&lastKey){
 return sel!=lastSel||chan!=lastChan||key!=lastKey;}
static double notchStepDb(double g){if(!std::isfinite(g))return 0;double a=std::abs(g);return a>=10.5?-12.0:(a>=7.5?-9.0:-6.0);}
// Parse Cal strict: chi so (dau, dau phay/thap phan), tu choi
// rong/chu/NaN/Infinity; khoang -50..150, ngoai khoang bao loi,
// khong kep im lang, khong ap/luu khi sai.
static bool parseCalOffsetDb(const juce::String&in,double&v){
 // Hau to chi dung mot lan "dB" o cuoi (co the cach khoang trang);
 // "1d"/"1B"/"1Bd"/"1ddBB" deu sai, khong cat tung ky tu d/B.
 auto s=in.trim().replace(",",".");
 if(s.endsWith("dB"))s=s.dropLastCharacters(2).trim();
 else if(s.endsWithIgnoreCase("db"))return false;
 if(s.isEmpty()||!s.containsOnly("0123456789+-."))return false;
 int dots=0,digits=0;
 for(int i=0;i<s.length();++i){auto c=s[i];
  if(c=='.')++dots;else if(c>='0'&&c<='9')++digits;
  else if((c=='+'||c=='-')&&i!=0)return false;}
 if(dots>1||digits==0)return false;
 v=s.getDoubleValue();
 return std::isfinite(v)&&v>=-50.0&&v<=150.0;}
// Parse sua tay PEQ strict dung mien Stage6 (Hz 40..16000, gain
// -15..+15 dB, Q 0,4..10): chi so tron chuoi, tu choi rong/chu/
// NaN/Infinity/ngoai mien, khong kep im lang, khong ap khi sai.
static bool parsePeqStrict(const juce::String&in,double lo,double hi,double&v){
 auto t=in.trim().replace(",",".");
 if(t.isEmpty()||!t.containsOnly("0123456789+-."))return false;
 int dots=0,digits=0;
 for(int i=0;i<t.length();++i){auto c=t[i];
  if(c=='.')++dots;else if(c>='0'&&c<='9')++digits;
  else if((c=='+'||c=='-')&&i!=0)return false;}
 if(dots>1||digits==0)return false;
 v=t.getDoubleValue();
 return std::isfinite(v)&&v>=lo&&v<=hi;}

// Smart Sum/Auto PEQ/X-over dung chung production va selftest
// (hang 86/89/90/92/93/94/95). Giu nguyen nguong/cong thuc/nhan.
static int smartSumUsablePositions(const std::vector<int>&full,
                                   const std::vector<int>&sub){
 int n=0;size_t m=std::min(full.size(),sub.size());
 for(size_t i=0;i<m;++i)if(full[i]&&sub[i])++n;
 return n;}
static int smartSumApplyAction(bool reliable,bool invert){
 return reliable?(invert?2:1):0;}
static int smartSumRestoreAction(bool hasRestorePoint){
 return hasRestorePoint?1:0;}
static int autoPeqTargetFromId(int id){
 return id>=1&&id<=4?id-1:0;}
// Sua tay PEQ: 0 dung, 1 Hz sai, 2 gain sai, 3 Q sai; parse strict
// dau phay, khong kep im lang.
static int peqManualEditCode(const juce::String&hzText,
                             const juce::String&gainText,
                             const juce::String&qText,
                             double&hz,double&gain,double&q){
 if(!parsePeqStrict(hzText,40.0,16000.0,hz))return 1;
 if(!parsePeqStrict(gainText,-15.0,15.0,gain))return 2;
 if(!parsePeqStrict(qText,0.4,10.0,q))return 3;
 return 0;}
struct PeqExportChoice{const char*name;const char*ext;};
static PeqExportChoice peqExportChoice(bool csv){
 return csv?PeqExportChoice{"auto-peq.csv",".csv"}
           :PeqExportChoice{"auto-peq.txt",".txt"};}
static int peqTargetIdAfterLoad(int currentId,bool loadedOk){
 return loadedOk?4:currentId;}
static bool xover3SubReady(int subIdx,int midIdx,int topIdx){
 return subIdx>=0&&subIdx!=midIdx&&subIdx!=topIdx;}
static bool xover3FullReady(int topIdx,int subIdx,int midIdx){
 return topIdx>=0&&topIdx!=subIdx&&topIdx!=midIdx;}

// Capture Suite/dropdown dung chung production va selftest
// (hang 3/4/5/16/17/25/26). Giu nguyen mau/nhan/chu.
static juce::Colour sessionFolderColour(){
 return juce::Colour(0xfff2c94c);}
static bool sessionFolderIconVisible(bool showData,bool sessionVisible,
                                     bool treeVisible){
 return showData&&sessionVisible&&treeVisible;}
static juce::Colour captureIconColour(int colourIdx){
 return mn::CaptureStore::captureColour(colourIdx);}
static bool captureTraceVisible(const std::vector<bool>&histVisible,int idx){
 return idx<0||idx>=(int)histVisible.size()||histVisible[(size_t)idx];}
static bool captureHiddenXVisible(const std::vector<bool>&histVisible,int idx){
 return !captureTraceVisible(histVisible,idx);}
static int tfPaneTypeFromSelectedId(int pane,int selectedId){
 return tfFrameTypeForIndex(pane,juce::jlimit(1,4,selectedId)-1);}
static juce::String captureSearchIconText(){
 return juce::String::fromUTF8("\u2315");}
static bool captureSearchMatches(const juce::String&query,
                                 const juce::String&meta){
 auto q=query.trim().toLowerCase();
 return q.isEmpty()||meta.toLowerCase().contains(q);}
static juce::String defaultTabSessionLabel(){
 return juce::String::fromUTF8("Default Tab\nSession Data");}
static int defaultTabId(){return 1;}
static int tabIndexFromId(int id,int tabCount,int activeTab){
 int n=id-1;
 return n<0||n>=tabCount||n==activeTab?-1:n;}
// Canh bao theo loadStatus THAT cua lan nap gan nhat: partial/corrupt
// bao ro, missing/ok xoa canh bao. Dung chung luc mo app va sau moi
// lan luu thanh cong (nap lai file roi moi dat/xoa, khong xoa mu).
static juce::String splCalWarningFor(const mn::SplCalState&st,const juce::String&err){
 if(st.loadStatus==mn::SplCalLoadStatus::partial)
  return juce::String::fromUTF8("CẢNH BÁO: file hiệu chuẩn SPL hỏng một phần")
   +(err.isNotEmpty()?juce::String::fromUTF8(" (")+err+")":juce::String())
   +juce::String::fromUTF8("; kênh hỏng đã về chưa hiệu chuẩn, hiệu chuẩn lại kênh đó trước khi tin SPL tuyệt đối");
 if(st.loadStatus==mn::SplCalLoadStatus::corrupt)
  return juce::String::fromUTF8("CẢNH BÁO: file hiệu chuẩn SPL hỏng")
   +(err.isNotEmpty()?juce::String::fromUTF8(" (")+err+")":juce::String())
   +juce::String::fromUTF8("; chưa kênh nào được coi là đã hiệu chuẩn");
 return {};}
static juce::String gainBeforeFeedbackText(double before,double after,bool&ok){ok=std::isfinite(before)&&std::isfinite(after)&&before>=-60.0&&before<=60.0&&after>=-60.0&&after<=60.0; /* khoang gain hop ly -60..60 dB */ if(!ok)return {};double d=after-before;auto U=[](const char*s){return juce::String::fromUTF8(s);};return U("Gain Before Feedback: trước ")+juce::String(before,1)+U(" dB, sau notch ")+juce::String(after,1)+U(" dB, cải thiện ")+juce::String(d,1)+" dB ("+(d>=6?U("đạt tốt"):d>=3?U("đạt"):U("chưa đạt"))+U("), gain an toàn ")+juce::String(after-3,1)+" dB";}
static juce::File appDataFile(const char* n){auto d=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Make Noise");d.createDirectory();return d.getChildFile(n);}
static juce::File appDataOrLegacy(const char* n){auto f=appDataFile(n);return f.existsAsFile()?f:juce::File::getCurrentWorkingDirectory().getChildFile(n);}
static void runtimeLog(const juce::String&msg){auto f=appDataFile("runtime.log");if(f.getSize()>1048576){auto old=f.getSiblingFile("runtime.old.log");old.deleteFile();f.moveFileTo(old);}f.appendText(juce::Time::getCurrentTime().toISO8601(true)+" "+msg+"\n");}

// X-over chinh tay (hang 99): tick tat=0, ma/Fc sai=1, hop le=2.
// Ma LR 12/24/48, Butterworth 112/118/124/148, Bessel 212/218/224;
// Fc 20..500Hz ca Full lan Sub.
static int xoverManualAction(bool tick,int codeTop,double fcTop,
                             int codeSub,double fcSub){
 if(!tick)return 0;
 auto validCode=[](int c){return c==12||c==24||c==48||c==112
  ||c==118||c==124||c==148||c==212||c==218||c==224;};
 return validCode(codeTop)&&validCode(codeSub)
  &&std::isfinite(fcTop)&&fcTop>=20&&fcTop<=500
  &&std::isfinite(fcSub)&&fcSub>=20&&fcSub<=500?2:1;}
// Help (hang 132/133): chi huong dan nhanh tieng Viet co that (0);
// Help en (1) va ngon ngu khac CHUA LAM (1), khong dung gia.
static juce::String helpQuickGuideViText(){
 return juce::String::fromUTF8("Hướng dẫn nhanh: Config>I-O chọn thiết bị, +Engine tạo đo, Chạy, Generator Pink -48dB, Capture chụp trace, chuột phải trace để Info/Rename/Average/Recapture/Color/Save/Copy/Delete.");}
static int helpGuideAction(int lang){return lang==0?0:1;}
// Luu atomic (hang 142): ten file tam/old dung chung writeAtomicText.
static juce::String atomicTmpName(const juce::String&name){
 return name+".tmp";}
static juce::String atomicOldName(const juce::String&name){
 return name+".old";}
// Selftest summary trong app (hang 144): chi golden summary co
// that (1); Selftest/Preflight summary day du CHUA CO (0).
static int selftestSummaryAction(int kind){return kind==1?1:0;}
static bool writeAtomicText(const juce::File& f,const juce::String& txt){auto tmp=f.getSiblingFile(atomicTmpName(f.getFileName()));auto old=f.getSiblingFile(atomicOldName(f.getFileName()));try{if(!tmp.replaceWithText(txt)){tmp.deleteFile();return false;}old.deleteFile();if(f.existsAsFile()&&!f.moveFileTo(old)){tmp.deleteFile();return false;}if(!tmp.moveFileTo(f)){if(old.existsAsFile())old.moveFileTo(f);tmp.deleteFile();return false;}old.deleteFile();return true;}catch(...){if(!f.existsAsFile()&&old.existsAsFile())old.moveFileTo(f);tmp.deleteFile();return false;}}


// --- Nap them trace .trf/.srf/CSV (CaptureStore vong E) ---
// Parse vao scratch truoc, chi ap vao ban sao thu cua CaptureStore:
// file sai loai/hong thi Data Bar + folder/archive giu nguyen tuyet doi,
// khong nap do dang roi moi bao loi. Skipped do CaptureStore dem trong
// chuoi canh bao; khoi CSV hong rieng duoc Main dem them o day.
struct ImportedCaptureTrace{
 mn::TFFrame frame;juce::String meta;int kind=mn::CaptureStore::kindTF;
 int colour=0;double delayMs=std::numeric_limits<double>::quiet_NaN();
 double offset=0.0;bool visible=true;juce::String stamp;};
static void collectImportedTraces(const mn::CaptureStore&scratch,
    std::vector<ImportedCaptureTrace>&out){
 for(size_t i=0;i<scratch.history.size();++i){
  ImportedCaptureTrace t;t.frame=scratch.history[i];
  t.meta=i<scratch.histMeta.size()?scratch.histMeta[i]:juce::String();
  t.kind=scratch.kindAt((int)i);t.colour=scratch.colourAt((int)i);
  t.delayMs=i<scratch.histDelayMs.size()?scratch.histDelayMs[i]
   :std::numeric_limits<double>::quiet_NaN();
  t.offset=scratch.offsetAt((int)i);
  t.visible=i>=scratch.histVisible.size()||scratch.histVisible[i];
  t.stamp=i<scratch.histStamp.size()?scratch.histStamp[i]:juce::String();
  out.push_back(std::move(t));}}
static void appendCaptureWarning(juce::String&warning,const juce::String&part){
 if(part.isEmpty())return;
 if(warning.isNotEmpty())warning+="; ";
 warning+=part;}
static bool parseImportedCaptureFile(const juce::File&file,const juce::String&text,
    int fallbackKind,std::vector<ImportedCaptureTrace>&out,
    juce::String&warning,juce::String&error){
 out.clear();warning.clear();error.clear();
 const auto ext=file.getFileExtension().toLowerCase();
 if(ext==".trf"||ext==".srf"){
  const int expected=ext==".trf"?mn::CaptureStore::kindTF
                                :mn::CaptureStore::kindSpectrum;
  mn::CaptureStore scratch;juce::String err;
  if(!scratch.parseTraceFile(text,expected,&err)){error=err;return false;}
  collectImportedTraces(scratch,out);warning=err;return !out.empty();}
 if(ext!=".csv"&&ext!=".txt"){
  error=juce::String::fromUTF8("Chỉ nạp trace .trf (TF), .srf (Spectrum) hoặc .csv");
  return false;}
 // CSV export tat ca tron hai loai: moi khoi "# ten" tu nhan dien loai
 // theo nhan [TF]/[Spectrum] trong ten; CSV ngoai khong nhan thi theo
 // view hien tai. Khoi hong bi dem skipped, khoi tot van nap duoc.
 juce::String body=text;
 if(body.startsWithChar((juce::juce_wchar)0xFEFF))body=body.substring(1);
 struct Block{juce::String name;juce::String text;bool hasContent=false;};
 std::vector<Block> blocks;
 for(const auto&raw:juce::StringArray::fromLines(body)){
  const auto line=raw.trim();
  if(line.startsWith("#")){
   blocks.push_back(Block());blocks.back().name=line.substring(1).trim();
   blocks.back().text=raw+"\n";blocks.back().hasContent=true;continue;}
  if(blocks.empty())blocks.push_back(Block());
  blocks.back().text+=raw+"\n";
  if(line.isNotEmpty())blocks.back().hasContent=true;}
 int skippedBlocks=0;juce::String firstError;
 for(const auto&block:blocks){
  if(!block.hasContent)continue;
  int kind=fallbackKind;
  if(block.name.startsWith("[Spectrum]"))kind=mn::CaptureStore::kindSpectrum;
  else if(block.name.startsWith("[TF]"))kind=mn::CaptureStore::kindTF;
  mn::CaptureStore scratch;juce::String err;
  if(scratch.parseTraceCsv(block.text,kind,&err)){
   // CSV ngoai khong ten khoi: dat ten theo file thay vi "[TF] CSV" chung.
   if(block.name.isEmpty())
    for(size_t i=0;i<scratch.histMeta.size();++i)
     scratch.histMeta[i]=mn::CaptureStore::kindLabel(kind)
      +juce::String::fromUTF8(" Import CSV: ")+file.getFileName();
   collectImportedTraces(scratch,out);
   appendCaptureWarning(warning,err);}
  else{
   ++skippedBlocks;
   if(firstError.isEmpty())firstError=err;}}
 if(out.empty()){
  error=firstError.isNotEmpty()?firstError
   :juce::String::fromUTF8("File CSV không có trace hợp lệ - giữ nguyên Data Bar");
  return false;}
 if(skippedBlocks>0)
  appendCaptureWarning(warning,juce::String::fromUTF8("Đã bỏ qua ")
   +juce::String(skippedBlocks)
   +juce::String::fromUTF8(" khối CSV không có trace hợp lệ"));
 return true;}
static bool applyImportedCaptureTraces(mn::CaptureStore&capture,
    std::vector<int>&traceFolder,std::vector<bool>&traceArchived,
    const std::vector<ImportedCaptureTrace>&imported,int&evicted){
 evicted=0;
 mn::CaptureStore trial=capture;
 auto folders=traceFolder;auto archived=traceArchived;
 folders.resize(trial.history.size(),-1);
 archived.resize(trial.history.size(),false);
 for(const auto&t:imported){
  if(!trial.addToHistory(t.frame,t.meta,t.kind,t.colour,t.delayMs,t.stamp))
   return false; // ban sao thu bi bo, capture goc khong doi
  trial.setOffset((int)trial.history.size()-1,t.offset);
  trial.setVisible((int)trial.history.size()-1,t.visible);
  folders.push_back(-1);archived.push_back(false);
  while(folders.size()>trial.history.size()){
   folders.erase(folders.begin());archived.erase(archived.begin());
   ++evicted;}}
 capture=std::move(trial);
 traceFolder=std::move(folders);traceArchived=std::move(archived);
 return true;}

static void launchSaveText(std::shared_ptr<juce::FileChooser>& ch,const juce::String& name,const juce::String& ext,const juce::String& txt,juce::Label& info,const juce::String& suffix){
 ch=std::make_shared<juce::FileChooser>(juce::String::fromUTF8("Chọn nơi lưu file"),juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(name),"*"+ext);
 juce::Component::SafePointer<juce::Label> safe(&info);
 ch->launchAsync(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::warnAboutOverwriting,
  [safe,txt,ext,suffix,ch](const juce::FileChooser& fc){auto f=fc.getResult();(void)ch;
   if(f==juce::File()){if(safe)safe->setText(juce::String::fromUTF8("Chỉ sao chép clipboard, chưa xuất file"),juce::dontSendNotification);return;}
   if(!f.hasFileExtension(ext))f=f.withFileExtension(ext);
   bool ok=writeAtomicText(f,txt);
   if(safe)safe->setText(ok?juce::String::fromUTF8("Đã xuất ")+f.getFullPathName()+suffix:juce::String::fromUTF8("Chỉ sao chép clipboard, xuất file lỗi, giữ file cũ"),juce::dontSendNotification);});}



// CI321 hang 113/114 (P1 Auto EQ/Report, E-N01): target preset
// Make Noise v1 luu/nop strict + gop nhieu vi tri that da chon.
// Du lieu mau CI ghi [DU LIEU MAU], khong phai do may that.
struct TargetPreset321{juce::String name;int version=1;
 double toleranceDb=1.0;std::vector<std::pair<double,double>> points;};
static juce::String serializeTargetPreset321(const TargetPreset321&p){
 juce::String t="# Make Noise target v1\n# name: "+p.name
  +"\n# version: "+juce::String(p.version)
  +"\n# toleranceDb: "+juce::String(p.toleranceDb,2)
  +"\n# unit: Hz,dB\nhz,db\n";
 for(auto&pt:p.points)t+=juce::String(pt.first,2)+","
  +juce::String(pt.second,2)+"\n";
 return t;}
static bool parseTargetPreset321(const juce::String&text,
    TargetPreset321&out,juce::String&err){
 TargetPreset321 p;bool header=false,unit=false,cols=false,hasName=false,hasVersion=false,hasTol=false;
 double lastHz=0;
 for(auto raw:juce::StringArray::fromLines(text)){
  auto ln=raw.trim();if(ln.isEmpty())continue;
  if(ln.startsWith("#")){
   auto body=ln.substring(1).trim();
   if(body=="Make Noise target v1")header=true;
   else if(body.startsWith("name:")){if(hasName){err="metadata name trung";return false;}hasName=true;p.name=body.substring(5).trim();}
   else if(body.startsWith("version:")){
    if(hasVersion){err="metadata version trung";return false;}hasVersion=true;
    double v=0;if(!parsePeqStrict(body.substring(8),1,1,v)){
     err="version target khong phai 1";return false;}p.version=1;}
   else if(body.startsWith("toleranceDb:")){
    if(hasTol){err="metadata toleranceDb trung";return false;}hasTol=true;
    if(!parsePeqStrict(body.substring(12),0,6,p.toleranceDb)){
     err="toleranceDb ngoai 0..6 dB";return false;}}
   else if(body=="unit: Hz,dB"){if(unit){err="metadata unit trung";return false;}unit=true;}
   continue;}
  if(ln=="hz,db"){cols=true;continue;}
  if(!cols){err="thieu header hz,db";return false;}
  auto parts=juce::StringArray::fromTokens(ln,",","");
  if(parts.size()!=2){err="dong target khong phai Hz,dB";return false;}
  double hz=0,db=0;
  if(!parsePeqStrict(parts[0],20,20000,hz)
     ||!parsePeqStrict(parts[1],-24,24,db)){
   err="diem target sai mien/NaN";return false;}
  if(hz<=lastHz){err="Hz target khong tang dan/trung";return false;}
  lastHz=hz;p.points.push_back({hz,db});}
 if(!header||!unit||!cols||!hasName||!hasVersion||!hasTol||p.name.isEmpty()||p.points.size()<2){
  err="preset target thieu header/name/unit/diem";return false;}
 out=p;err.clear();return true;}
static bool saveTargetPreset321(const juce::File&f,
    const TargetPreset321&p){
 auto txt=serializeTargetPreset321(p);
 if(!writeAtomicText(f,txt))return false;
 TargetPreset321 back;juce::String err;
 return parseTargetPreset321(
   f.loadFileAsString().replace("\r\n","\n"),back,err)
  &&back.name==p.name&&back.version==p.version
  &&std::abs(back.toleranceDb-p.toleranceDb)<0.005
  &&back.points.size()==p.points.size()
  &&[&]{for(size_t i=0;i<p.points.size();++i)
    if(std::abs(back.points[i].first-p.points[i].first)>0.005
       ||std::abs(back.points[i].second-p.points[i].second)>0.005)
     return false;return true;}();}

static bool currentTargetPreset321(int targetType,double houseDb,
    double houseCorner,const mn::Curve&curve,
    const juce::String&curveName,double toleranceDb,
    TargetPreset321&out,juce::String&err){
 TargetPreset321 p;p.toleranceDb=toleranceDb;
 std::vector<double> hzList;
 for(int i=0;i<=104;++i)hzList.push_back(40.0*std::pow(2.0,i/12.0));
 if(targetType==0){p.name="Flat";
  for(double hz:hzList)p.points.push_back({hz,0});}
 else if(targetType==1){p.name="House +6 dB";
  for(double hz:hzList)p.points.push_back({hz,mn::peqTargetDb(hz,1)});}
 else if(targetType==2){p.name="House tuy bien";
  for(double hz:hzList)p.points.push_back(
   {hz,mn::houseTargetDb(hz,houseDb,houseCorner)});}
 else{if(curve.size()<2){err="chua nap target CSV/preset";return false;}
  p.name=curveName.isNotEmpty()?curveName:juce::String("Target CSV");
  for(auto&pt:curve)p.points.push_back({pt.hz,pt.db});}
 out=p;err.clear();return true;}
struct MultiPos321{juce::String label;bool repeat=false;
 double weight=1.0;mn::TFFrame frame;};
struct MultiPosResult321{bool valid=false;juce::String error;
 int usedPositions=0,repeatCount=0,excludedCount=0;
 double maxWeightSharePct=0,dispersionMedianDb=0,dispersionP90Db=0;
 bool warnDominant=false;int coveragePoints=0;
 juce::String worstLabel;double worstMaeDb=0;mn::TFFrame combined;
 juce::StringArray excluded;};
static bool interpFrame321(const mn::TFFrame&f,double hz,
    double&mag,double&coh){
 if(!f.valid||f.centerHz.size()<2
    ||f.magDb.size()!=f.centerHz.size()
    ||f.coherence.size()!=f.centerHz.size())return false;
 for(size_t i=1;i<f.centerHz.size();++i){
  double h0=f.centerHz[i-1],h1=f.centerHz[i];
  if(hz<h0||hz>h1)continue;
  double m0=f.magDb[i-1],m1=f.magDb[i];
  double c0=f.coherence[i-1],c1=f.coherence[i];
  if(!std::isfinite(m0)||!std::isfinite(m1)
     ||!std::isfinite(c0)||!std::isfinite(c1)
     ||c0<0||c0>1||c1<0||c1>1||h0<=0||h1<=h0)return false;
  double t=std::log(hz/h0)/std::log(h1/h0);
  mag=m0+(m1-m0)*t;coh=c0+(c1-c0)*t;return true;}
 return false;}

static bool anchorDb321(const mn::TFFrame&f,double&anchor){
 double sum=0;int n=0;
 for(size_t i=0;i<f.centerHz.size()&&i<f.magDb.size()
      &&i<f.coherence.size();++i){
  double hz=f.centerHz[i];
  if(hz<891.0||hz>1122.0)continue;
  if(!std::isfinite(f.magDb[i])||!std::isfinite(f.coherence[i])
     ||f.coherence[i]<0.5||f.coherence[i]>1)continue;
  sum+=std::pow(10.0,f.magDb[i]/10.0);++n;}
 if(n<3)return false;anchor=10.0*std::log10(sum/n);return true;}
static MultiPosResult321 combineMultiPos321(
    const std::vector<MultiPos321>&in){
 MultiPosResult321 r;std::vector<MultiPos321> used;
 for(auto&it:in){
  if(it.label.trim().isEmpty()){
   r.excluded.add("thieu nhan vi tri");++r.excludedCount;continue;}
  if(it.weight==0){r.excluded.add(it.label+" (trong so 0)");
   ++r.excludedCount;continue;}
  if(!std::isfinite(it.weight)||it.weight<0.25||it.weight>4.0){
   r.error=juce::String::fromUTF8("Trọng số vị trí ")
    +it.label+juce::String::fromUTF8(" ngoài 0,25..4,00");
   return r;}
  bool dup=false;for(auto&u:used)if(u.label==it.label)dup=true;
  if(dup||it.repeat){++r.repeatCount;
   r.excluded.add(it.label+" (repeat)");continue;}
  used.push_back(it);}
 {std::vector<MultiPos321> anchored;
  for(auto&u:used){double a=0;
   if(anchorDb321(u.frame,a))anchored.push_back(u);
   else{r.excluded.add(u.label+" (thieu anchor 1 kHz)");
    ++r.excludedCount;}}
  used=anchored;}
 r.usedPositions=(int)used.size();
 if(used.size()<2){r.error=juce::String::fromUTF8(
   "Cần tối thiểu 2 vị trí khác nhau có anchor 1 kHz");return r;}
 double wsum=0,wmax=0;
 for(auto&u:used){wsum+=u.weight;wmax=juce::jmax(wmax,u.weight);}
 r.maxWeightSharePct=100.0*wmax/wsum;
 r.warnDominant=r.maxWeightSharePct>70.0;
 std::vector<double> disp,effW(used.size(),0.0);
 r.combined.valid=true;
 for(int i=0;i<=240;++i){
  double hz=40.0*std::pow(400.0,i/240.0);
  double sw=0,sp=0,sm=0,sc=0;std::vector<double> mags,ws;
  for(size_t ui=0;ui<used.size();++ui){auto&u=used[ui];double mag=0,coh=0;
   if(!interpFrame321(u.frame,hz,mag,coh))continue;
   if(coh<0.5)continue;double ref=0;
   if(!anchorDb321(u.frame,ref))continue;
   mag-=ref;double w=u.weight*coh;if(w<=0)continue;
   sw+=w;sp+=w*std::pow(10.0,mag/10.0);sm+=w*mag;sc+=w*coh;
   mags.push_back(mag);ws.push_back(w);effW[ui]+=w;}
  if(mags.size()<2||sw<=0)continue;
  double mean=sm/sw,var=0;
  for(size_t k=0;k<mags.size();++k)
   var+=ws[k]*(mags[k]-mean)*(mags[k]-mean);
  disp.push_back(std::sqrt(var/sw));
  r.combined.centerHz.push_back(hz);
  r.combined.magDb.push_back(10.0*std::log10(sp/sw));
  r.combined.phaseDeg.push_back(std::numeric_limits<double>::quiet_NaN());
  r.combined.coherence.push_back(sc/sw);}
 if(r.combined.centerHz.size()<40){
  r.error=juce::String::fromUTF8(
   "Coverage chung dưới 40 điểm lưới");return r;}
 r.coveragePoints=(int)r.combined.centerHz.size();
 {double totalEff=0,maxEff=0;
  for(double e:effW){totalEff+=e;maxEff=std::max(maxEff,e);}
  r.maxWeightSharePct=totalEff>0?100.0*maxEff/totalEff:0;
  r.warnDominant=r.maxWeightSharePct>70.0;}
 for(auto&u:used){double sum=0;int n=0;
  for(size_t i=0;i<r.combined.centerHz.size();++i){
   double mag=0,coh=0,ref=0;
   if(!interpFrame321(u.frame,r.combined.centerHz[i],mag,coh)
      ||coh<0.5||!anchorDb321(u.frame,ref))continue;
   sum+=std::abs((mag-ref)-r.combined.magDb[i]);++n;}
  double mae=n?sum/n:0;
  if(mae>=r.worstMaeDb){r.worstMaeDb=mae;r.worstLabel=u.label;}}
 std::sort(disp.begin(),disp.end());
 r.dispersionMedianDb=disp[disp.size()/2];
 r.dispersionP90Db=disp[(size_t)(0.9*(double)(disp.size()-1))];
 r.valid=true;return r;}

// --- Hop Auto PEQ Giai doan 6: chon 1-8 trace Capture, target Flat/House,
// before/after du doan, sua/bat-tat tung diem, xuat text/CSV. Chi de xuat
// nhap tay DSP, khong tu ghi DSP. ---
namespace {
// Kep hop thoai trong WorkingArea (tru taskbar) o moi DPI: userArea
// JUCE da la logic theo global scale (run134 khong chia lai).
inline juce::Point<int> fitDialogSize(int wantW,int wantH){
 auto* d=juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
 juce::Rectangle<int> wa=d!=nullptr?d->userArea:juce::Rectangle<int>(0,0,1280,800);
 int maxW=juce::jmax(320,wa.getWidth()-16);
 int maxH=juce::jmax(280,wa.getHeight()-168); // run142: tru title+taskbar+le day, hop khong tran DPI150
 return {juce::jmin(wantW,maxW),juce::jmin(wantH,maxH)};
}
// NaN = khoang trong chuan TF: CSV/clipboard ghi o trong, UI ghi
// "—", khong bao gio in "nan"/"inf" cho Nguyen doc.
inline juce::String csvNum(double v,int dec){
 return std::isfinite(v)?juce::String(v,dec):juce::String();}
inline juce::String uiNum(double v,int dec){
 return std::isfinite(v)?juce::String(v,dec)
  :juce::String::fromUTF8("—");}
// Chia hang theo ti le: moi nut/oo luon thay du, khong tran khi hop hep.
inline void numLabel(juce::Label& l,const juce::String& t){
 l.setText(t,juce::dontSendNotification);
 l.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::bold));
 l.setJustificationType(juce::Justification::centred);}
inline void layoutRow(juce::Rectangle<int> row,
    std::initializer_list<std::pair<juce::Component*,int>> items){
 int total=0;for(auto&it:items)total+=it.second;
 int x=row.getX();int idx=0;
 for(auto&it:items){
  int w=(++idx==(int)items.size()) ? row.getRight()-x
        : row.getWidth()*it.second/juce::jmax(1,total);
  it.first->setBounds(juce::Rectangle<int>(x,row.getY(),juce::jmax(24,w),row.getHeight()).reduced(2));
  x+=w;}
}
struct PeqGraph final:juce::Component{
 mn::PeqResult* r=nullptr;
 void paint(juce::Graphics& g)override{
  auto a=getLocalBounds().toFloat();g.fillAll(juce::Colours::black);
  g.setColour(juce::Colours::white);g.drawRect(a,1.0f);
  if(!r||!r->valid){g.drawText(r&&r->error.isNotEmpty()?r->error
    :juce::String::fromUTF8("Chọn trace Capture rồi bấm Tính Auto PEQ"),
    getLocalBounds().reduced(8),juce::Justification::centred);return;}
  auto X=[&](double hz){return a.getX()+a.getWidth()*(float)(std::log2(hz/40.0)/std::log2(16000.0/40.0));};
  auto Y=[&](double db){return a.getY()+a.getHeight()*(float)((12.0-juce::jlimit(-12.0,12.0,db))/24.0);};
  g.setColour(juce::Colours::darkgrey);g.drawHorizontalLine((int)Y(0),a.getX(),a.getRight());
  auto line=[&](const std::vector<double>& v,juce::Colour c){
   juce::Path p;bool started=false;
   for(size_t i=0;i<r->gridHz.size()&&i<v.size();++i){
    // Ngat duong tai vung invalid/NaN, khong noi qua khoang trong
    // va khong ve 0 gia; kep Y chi la khung nhin +-12dB tuong doi.
    if(i>=r->validBand.size()||!r->validBand[i]
       ||!std::isfinite(r->gridHz[i])||r->gridHz[i]<=0
       ||!std::isfinite(v[i])){started=false;continue;}
    auto pt=juce::Point<float>(X(r->gridHz[i]),Y(v[i]));
    if(!started){p.startNewSubPath(pt);started=true;}else p.lineTo(pt);}
   g.setColour(c);g.strokePath(p,juce::PathStrokeType(1.8f));};
  line(r->targetDb,juce::Colours::orange);
  line(r->beforeDb,juce::Colours::white);
  line(r->afterDb,juce::Colours::limegreen);
  g.setColour(juce::Colours::white);
  g.drawText(juce::String::fromUTF8("dB tương đối Ref 1 kHz | Trắng: trước | Xanh: sau dự đoán | Cam: target"),
   getLocalBounds().removeFromTop(18),juce::Justification::centredLeft);
 }
};
// Ngan sach chieu cao hop Auto PEQ (M4): info duoc giu cho TRUOC,
// san 72px (4 dong font13 + le) o moi kich thuoc ke ca hop bi ep
// nho hon min resize boi man hinh/DPI; graph/hang PEQ co lai, info
// khong bao gio 12px/am. Info dai hon cho hien thi thi cuon that
// trong Viewport. Ham thuan so nguyen de stub kiem tra duoc.
struct PeqDlgLayout{int togRows,togRowH,rowH,ctrlRows,headH,graphH,pr,infoH;};
static PeqDlgLayout peqDlgLayout(int W,int H,int nTog,int infoDesired){
 int aW=juce::jmax(0,W-16),aH=juce::jmax(0,H-16);
 bool twoCol=aW<760||nTog>4;
 int togRows=twoCol?(nTog+1)/2:juce::jmax(1,nTog);
 int togRowH=H<460?21:24;
 int ctrlRows=aW<760?2:1;
 int rowH=H<460?28:(H<560?32:38);
 int R=aH-togRows*togRowH-ctrlRows*rowH; // cho graph+head+8 hang+info
 int headH=R<300?16:18;
 int infoH=juce::jlimit(72,190,infoDesired);
 // Chi nhuong info (van >=72) khi graph se <90 hoac hang PEQ <24:
 if(R-infoH<headH+8*24+90)infoH=juce::jmax(72,R-(headH+8*24+90));
 int rest=R-infoH-headH;
 int graphMin=R<240?24:36;
 int graphH=juce::jlimit(graphMin,170,rest-8*24); // graph>=90 truoc hang>24
 int pr=juce::jlimit(14,28,(rest-graphH)/8);
 int left=rest-graphH-8*pr;
 if(left>0){int add=juce::jmin(left,170-graphH);graphH+=add;left-=add;}
 if(left<0){ // hop ep rat thap: giu info, graph/hang co vua R
  graphH=juce::jmax(0,rest/4);pr=juce::jmax(0,(rest-graphH)/8);
  left=rest-graphH-8*pr;}
 infoH+=juce::jmax(0,left); // phan du vao info: tong dung aH
 return {togRows,togRowH,rowH,ctrlRows,headH,graphH,pr,infoH};}

// CI322 hang 115/116: validator boost/cut dung chung ap dung/xuat
// (E-N01 6.1-6.3). Tran tung bang -12..+3, tong -12..+3.5 tren luoi,
// boost bi cong coherence/null/dispersion/mep coverage.
static bool validateBoostCut322(
    const std::vector<mn::PeqPoint>&pts,
    const std::vector<mn::PeqTraceInput>&traces,
    juce::String&error,juce::String&warnings){
 error.clear();warnings.clear();
 for(size_t i=0;i<pts.size();++i){auto&p=pts[i];if(!p.enabled)continue;
  if(!std::isfinite(p.hz)||p.hz<40||p.hz>16000
     ||!std::isfinite(p.gainDb)||p.gainDb<-12.0||p.gainDb>3.0
     ||!std::isfinite(p.q)||p.q<0.4||p.q>10.0){
   error=juce::String::fromUTF8("PEQ")+juce::String((int)i+1)
    +juce::String::fromUTF8(" vượt trần boost/cut (gain -12..+3 dB, Hz 40-16000, Q 0,4-10), chưa áp dụng/xuất");
   return false;}
  for(size_t j=i+1;j<pts.size();++j)
   if(pts[j].enabled&&std::abs(pts[j].hz-p.hz)<1e-9){
    error=juce::String::fromUTF8("Hai băng trùng tâm Hz, chưa áp dụng/xuất");
    return false;}}
 for(size_t i=0;i<pts.size();++i){auto&p=pts[i];if(!p.enabled)continue;
  if(p.gainDb==0.0){
   if(warnings.isNotEmpty())warnings+="\n";
   warnings+=juce::String::fromUTF8("Cảnh báo PEQ")
    +juce::String((int)i+1)
    +juce::String::fromUTF8(" bật nhưng gain 0 dB: băng không có tác dụng, tắt hoặc sửa gain");}
  if(p.gainDb<-9.0){
   if(warnings.isNotEmpty())warnings+="\n";
   warnings+=juce::String::fromUTF8("Cảnh báo cut sâu PEQ")
    +juce::String((int)i+1)+" "+juce::String(p.gainDb,1)
    +juce::String::fromUTF8(" dB (sâu hơn -9 dB): kiểm predicted sau EQ trước khi nhập DSP");}
  for(size_t j=i+1;j<pts.size();++j){
   if(!pts[j].enabled)continue;
   double oct=std::abs(std::log2(pts[j].hz/p.hz));
   if(oct>1e-9&&oct<1.0/12.0){
    if(warnings.isNotEmpty())warnings+="\n";
    warnings+=juce::String::fromUTF8("Cảnh báo hai tâm PEQ")
     +juce::String((int)i+1)+"/PEQ"+juce::String((int)j+1)
     +juce::String::fromUTF8(" cách nhau dưới 1/12 octave: đáp ứng chồng lấn, kiểm predicted sau EQ");}}}
 for(int i=0;i<=240;++i){
  double hz=40.0*std::pow(400.0,i/240.0);
  double tot=mn::peqTotalResponseDb(hz,pts);
  if(!std::isfinite(tot)||tot>3.5||tot<-12.0){
   error=juce::String::fromUTF8("Đáp ứng tổng vượt trần an toàn (+3,5/-12 dB) tại ")
    +juce::String(hz,0)+juce::String::fromUTF8(" Hz, chưa áp dụng/xuất");
   return false;}}
 for(size_t i=0;i<pts.size();++i){auto&p=pts[i];
  if(!p.enabled||p.gainDb<=0)continue;
  double cohSum=0;int cohN=0;double magMin=1e9,magMax=-1e9;
  std::vector<std::vector<double>> covPer;
  for(auto&t:traces){auto&f=t.frame;covPer.emplace_back();
   for(size_t k=0;k<f.centerHz.size()&&k<f.coherence.size()
        &&k<f.magDb.size();++k){
    if(!std::isfinite(f.centerHz[k])||f.centerHz[k]<=0
       ||!std::isfinite(f.magDb[k])
       ||!std::isfinite(f.coherence[k])
       ||f.coherence[k]<0||f.coherence[k]>1)continue;
    if(f.coherence[k]>=0.5)covPer.back().push_back(f.centerHz[k]);
    if(std::abs(std::log2(f.centerHz[k]/p.hz))<=1.0/12.0){
     cohSum+=f.coherence[k];++cohN;}}
   double mag=0,coh=0,ref=0;
   if(interpFrame321(f,p.hz,mag,coh)&&anchorDb321(f,ref)){
    magMin=std::min(magMin,mag-ref);
    magMax=std::max(magMax,mag-ref);}}
  double cohAvg=cohN?cohSum/cohN:0;
  double cap=3.0;juce::String why;
  if(cohAvg<0.5){cap=0;why=cohN?juce::String::fromUTF8("coherence dưới 50%")
   :juce::String::fromUTF8("không có dữ liệu coherence");}
  else if(cohAvg<0.7){cap=1.5;why=juce::String::fromUTF8("coherence 50-70%");}
  if(magMin<-9.0||(magMax-magMin)>6.0){
   cap=std::min(cap,1.0);
   why=juce::String::fromUTF8("null/dispersion — không boost đầy");}
  std::vector<double> covHz;
  {int need=traces.size()>=2?2:1;
   for(auto&v:covPer)for(double hz:v){
    int cnt=0;
    for(auto&v2:covPer)for(double hz2:v2)
     if(std::abs(std::log2(hz2/hz))<=1.0/24.0){++cnt;break;}
    if(cnt>=need)covHz.push_back(hz);}}
  {std::sort(covHz.begin(),covHz.end());
   bool inCov=false;double lo=0,prev=0;
   for(size_t k=0;k<=covHz.size();++k){
    bool brk=k==covHz.size()
     ||(k>0&&std::log2(covHz[k]/prev)>0.09);
    if(k==0&&!covHz.empty())lo=covHz[0];
    if(brk&&k>0){
     if(p.hz>=lo*std::pow(2.0,1.0/12.0)
        &&p.hz<=prev/std::pow(2.0,1.0/12.0))inCov=true;
     if(k<covHz.size())lo=covHz[k];}
    if(k<covHz.size())prev=covHz[k];}
   if(!inCov){cap=0;
    why=juce::String::fromUTF8("mép/khoảng trống coverage");}}
  if(p.gainDb>cap+1e-9){
   error=juce::String::fromUTF8("PEQ")+juce::String((int)i+1)
    +juce::String::fromUTF8(" boost vượt trần an toàn (")+why
    +juce::String::fromUTF8(", tối đa +")+juce::String(cap,1)
    +juce::String::fromUTF8(" dB), chưa áp dụng/xuất");
   return false;}}
 for(size_t i=0;i<pts.size();++i){auto&p=pts[i];
  if(!p.enabled||p.gainDb>=0||traces.empty())continue;
  double cohSum=0;int cohN=0,excess=0;
  for(auto&t:traces){auto&f=t.frame;
   for(size_t k=0;k<f.centerHz.size()&&k<f.coherence.size()
        &&k<f.magDb.size();++k){
    if(!std::isfinite(f.centerHz[k])||f.centerHz[k]<=0
       ||!std::isfinite(f.magDb[k])
       ||!std::isfinite(f.coherence[k])
       ||f.coherence[k]<0||f.coherence[k]>1)continue;
    if(std::abs(std::log2(f.centerHz[k]/p.hz))<=1.0/12.0){
     cohSum+=f.coherence[k];++cohN;}}
   double mag=0,coh=0,ref=0;
   if(interpFrame321(f,p.hz,mag,coh)
      &&std::isfinite(coh)&&coh>=0&&coh<=1
      &&anchorDb321(f,ref)&&mag-ref>1.0)++excess;}
  double cohAvg=cohN?cohSum/cohN:0;
  if(cohAvg<0.5){
   if(p.q>1.0||excess<2){
    error=juce::String::fromUTF8("PEQ")+juce::String((int)i+1)
     +juce::String::fromUTF8(" cut tại coherence thấp chỉ được Q rộng (Q<=1) khi ít nhất 2 vị trí cùng thừa mức, chưa áp dụng/xuất");
    return false;}
   if(warnings.isNotEmpty())warnings+="\n";
   warnings+=juce::String::fromUTF8("Cảnh báo PEQ")
    +juce::String((int)i+1)
    +juce::String::fromUTF8(" cut coherence thấp, Q rộng, nhiều vị trí cùng thừa mức: đo lại sau khi nhập");}}
 return true;}
static juce::String predictedDipWarning322(const mn::PeqResult&r,
 double toleranceDb=1.0){
 double worst=0,worstHz=0;
 size_t n=std::min(r.gridHz.size(),
  std::min(r.beforeDb.size(),
   std::min(r.afterDb.size(),r.targetDb.size())));
 for(size_t i=0;i<n;++i){
  if(i<r.validBand.size()&&!r.validBand[i])continue;
  if(!std::isfinite(r.gridHz[i])||!std::isfinite(r.beforeDb[i])
     ||!std::isfinite(r.afterDb[i])||!std::isfinite(r.targetDb[i]))
   continue;
  double devB=r.beforeDb[i]-r.targetDb[i];
  double devA=r.afterDb[i]-r.targetDb[i];
  double tol=std::isfinite(toleranceDb)&&toleranceDb>=0?toleranceDb:1.0;
  if(devA<-tol&&devB>=-tol&&devA<devB&&devA<worst){
   worst=devA;worstHz=r.gridHz[i];}}
 if(worstHz<=0)return {};
 return juce::String::fromUTF8("Cảnh báo predicted tạo lõm mới ")
  +juce::String(worst,1)+juce::String::fromUTF8(" dB so target tại ")
  +juce::String(worstHz,0)
  +juce::String::fromUTF8(" Hz ở vùng kề bên: cân nhắc refit/loại băng, đo lại sau khi nhập");}

struct AutoPeqDialog final:juce::Component{
 std::vector<mn::PeqTraceInput> all;
 std::vector<mn::PeqTraceInput> chosen,validatorTraces322;
 mn::PeqResult result; int targetType=0;
 // Giai doan 9: House tuy bien + Target CSV
 juce::TextEditor houseDbEd,houseCornerEd;
 juce::Label houseDbLab,houseCornerLab,pointHead[4];
 juce::TextButton loadTargetButton,savePresetButton;
 TargetPreset321 targetPreset321;juce::String multiSummary321,lastWarn322;
 mn::Curve targetCurve; juce::String targetCurveName;
 std::shared_ptr<juce::FileChooser> targetChooser; std::shared_ptr<juce::FileChooser> exportChooser;
 std::function<double(double)> customFn;
 juce::ToggleButton traceToggles[8];juce::TextEditor weightEd[8];
 juce::ComboBox targetBox,maxPointsBox;
 juce::TextButton runButton,applyButton,exportTextButton,exportCsvButton,closeButton;
 juce::Label info; juce::Viewport infoViewport;
 double houseDbUsed=6.0,houseCornerUsed=60.0; bool houseUsedValid=false;
 PeqGraph graph;
 juce::ToggleButton pointEnable[8];
 juce::TextEditor hzEd[8],gainEd[8],qEd[8];
 explicit AutoPeqDialog(std::vector<mn::PeqTraceInput> traces):all(std::move(traces)){
  auto U=[](const char*s){return juce::String::fromUTF8(s);};
  for(size_t i=0;i<all.size()&&i<8;++i){
   traceToggles[i].setButtonText(all[i].name);
   traceToggles[i].setToggleState(true,juce::dontSendNotification);
   addAndMakeVisible(traceToggles[i]);
   weightEd[i].setText("1",juce::dontSendNotification);
   weightEd[i].setTooltip(U("Trọng số vị trí 0 hoặc 0,25-4,00"));
   addAndMakeVisible(weightEd[i]);}
  targetBox.addItemList({"Target Flat 0 dB","Target House +6 dB",
   juce::String::fromUTF8("Target House tùy biến"),
   juce::String::fromUTF8("Target CSV (nạp file)")},1);
  houseDbEd.setText("6",juce::dontSendNotification);
  numLabel(houseDbLab,U("House tăng (dB)"));numLabel(houseCornerLab,U("House dưới (Hz)"));
  addAndMakeVisible(houseDbLab);addAndMakeVisible(houseCornerLab);
  houseDbEd.setTextToShowWhenEmpty(U("Tăng dB"),juce::Colours::grey);
  houseCornerEd.setText("60",juce::dontSendNotification);
  houseCornerEd.setTextToShowWhenEmpty(U("Dưới Hz"),juce::Colours::grey);
  loadTargetButton.setButtonText(U("Nạp Target CSV"));
  savePresetButton.setButtonText(U("Lưu preset target"));
  addAndMakeVisible(houseDbEd);addAndMakeVisible(houseCornerEd);
  addAndMakeVisible(loadTargetButton);addAndMakeVisible(savePresetButton);
  loadTargetButton.onClick=[this]{
   targetChooser=std::make_shared<juce::FileChooser>(
    juce::String::fromUTF8("Chọn Target CSV (Hz,dB)"),juce::File(),"*.csv;*.txt");
   juce::Component::SafePointer<AutoPeqDialog> safe(this);
   targetChooser->launchAsync(
    juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,
    [safe,chooser=targetChooser](const juce::FileChooser& fc){auto f=fc.getResult();(void)chooser;
     if(!safe||!f.existsAsFile())return;
     juce::String err;TargetPreset321 preset;
     auto fileText=f.loadFileAsString().replace("\r\n","\n");
     if(parseTargetPreset321(fileText,preset,err)){
      safe->targetPreset321=preset;safe->targetCurve.clear();
      for(auto&pt:preset.points)safe->targetCurve.push_back({pt.first,pt.second});
      safe->targetCurveName=preset.name;
      safe->targetBox.setSelectedId(4,juce::dontSendNotification);
      safe->info.setText(juce::String::fromUTF8("Đã nạp preset target ")
       +preset.name+" v"+juce::String(preset.version)
       +juce::String::fromUTF8(" tolerance ±")+juce::String(preset.toleranceDb,2)
       +" dB ("+juce::String((int)preset.points.size())
       +juce::String::fromUTF8(" điểm). Bấm Tính Auto PEQ."),
       juce::dontSendNotification);safe->resized();}
     else if(fileText.contains("# Make Noise target")){
      safe->info.setText(juce::String::fromUTF8("Preset target lỗi, không nạp: ")+err,
       juce::dontSendNotification);safe->resized();}
     else if(mn::parseCurveCsv(fileText,safe->targetCurve,err)){
      safe->targetCurveName=f.getFileName();
      safe->targetBox.setSelectedId(peqTargetIdAfterLoad(safe->targetBox.getSelectedId(),true),juce::dontSendNotification);
      safe->info.setText(juce::String::fromUTF8("Đã nạp Target CSV ")
       +safe->targetCurveName+" ("+juce::String((int)safe->targetCurve.size())
       +juce::String::fromUTF8(" điểm). Bấm Tính Auto PEQ."),
       juce::dontSendNotification);safe->resized();}
     else{safe->targetBox.setSelectedId(peqTargetIdAfterLoad(safe->targetBox.getSelectedId(),false),juce::dontSendNotification);
      safe->info.setText(juce::String::fromUTF8("Target CSV lỗi: ")+err,
      juce::dontSendNotification);safe->resized();}});};
  savePresetButton.onClick=[this]{
   int tt=autoPeqTargetFromId(selId(targetBox,1,4,1));
   double hdb=6,corner=60;
   if(tt==2&&(!parsePeqStrict(houseDbEd.getText(),-12,12,hdb)
      ||!parsePeqStrict(houseCornerEd.getText(),25,500,corner))){
    info.setText(juce::String::fromUTF8(
     "House tùy biến nhập sai: chưa lưu preset"),juce::dontSendNotification);
    return;}
   TargetPreset321 p;juce::String err;
   if(!currentTargetPreset321(tt,hdb,corner,targetCurve,targetCurveName,
       targetPreset321.toleranceDb,p,err)){
    info.setText(juce::String::fromUTF8("Chưa lưu preset: ")+err,
     juce::dontSendNotification);return;}
   juce::SystemClipboard::copyTextToClipboard(serializeTargetPreset321(p));
   exportChooser=std::make_shared<juce::FileChooser>(
    juce::String::fromUTF8("Lưu preset target Make Noise v1"),
    juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
     .getChildFile("make-noise-target-v1.csv"),"*.csv");
   juce::Component::SafePointer<AutoPeqDialog> safe(this);
   exportChooser->launchAsync(
    juce::FileBrowserComponent::saveMode
     |juce::FileBrowserComponent::canSelectFiles
     |juce::FileBrowserComponent::warnAboutOverwriting,
    [safe,p,chooser=exportChooser](const juce::FileChooser&fc){
     auto f=fc.getResult();(void)chooser;if(!safe||f==juce::File())return;
     if(!f.hasFileExtension(".csv"))f=f.withFileExtension(".csv");
     bool ok=saveTargetPreset321(f,p);
     safe->info.setText(ok
      ?juce::String::fromUTF8("Đã lưu preset target ")+p.name
       +juce::String::fromUTF8(" + đọc lại khớp: ")+f.getFullPathName()
      :juce::String::fromUTF8("Lưu preset lỗi, giữ file cũ"),
      juce::dontSendNotification);safe->resized();});};
  targetBox.setSelectedId(1,juce::dontSendNotification);addAndMakeVisible(targetBox);
  for(int i=1;i<=8;++i)maxPointsBox.addItem(U("Tối đa ")+juce::String(i)+U(" điểm PEQ"),i);
  maxPointsBox.setSelectedId(8,juce::dontSendNotification);
  maxPointsBox.setTooltip(U("Số điểm PEQ tối đa 1-8"));
  addAndMakeVisible(maxPointsBox);
  runButton.setButtonText(U("Tính Auto PEQ"));applyButton.setButtonText(U("Áp dụng sửa điểm"));
  exportTextButton.setButtonText(U("Xuất text"));exportCsvButton.setButtonText(juce::String::fromUTF8("Xuất CSV"));
  closeButton.setButtonText(U("Đóng"));
  for(auto*b:{&runButton,&applyButton,&exportTextButton,&exportCsvButton,&closeButton})
   addAndMakeVisible(b);
  info.setJustificationType(juce::Justification::topLeft);info.setFont(juce::FontOptions("Segoe UI",15.0f,juce::Font::plain));infoViewport.setViewedComponent(&info,false);infoViewport.setScrollBarsShown(true,false);addAndMakeVisible(infoViewport); // info cuon that khi dai hon cho hien thi (M4)
  graph.r=&result;addAndMakeVisible(graph);
  for(int i=0;i<8;++i){
   pointEnable[i].setButtonText("PEQ"+juce::String(i+1));
   addAndMakeVisible(pointEnable[i]);
   for(auto*e:{&hzEd[i],&gainEd[i],&qEd[i]})addAndMakeVisible(e);
   hzEd[i].setTextToShowWhenEmpty("Hz",juce::Colours::grey);
   gainEd[i].setTextToShowWhenEmpty("dB",juce::Colours::grey);
   qEd[i].setTextToShowWhenEmpty("Q",juce::Colours::grey);
   for(auto*e:{&hzEd[i],&gainEd[i],&qEd[i]})
    e->setFont(juce::FontOptions("Segoe UI",13.5f,juce::Font::plain));}
  numLabel(pointHead[0],U("Điểm PEQ"));numLabel(pointHead[1],U("Tần số (Hz)"));
  numLabel(pointHead[2],U("Gain (dB)"));numLabel(pointHead[3],U("Độ rộng Q"));
  for(auto&l:pointHead)addAndMakeVisible(l);
  runButton.onClick=[this]{run();};
  applyButton.onClick=[this]{applyEdits();};
  exportTextButton.onClick=[this]{exportFile(false);};
  exportCsvButton.onClick=[this]{exportFile(true);};
  closeButton.onClick=[this]{
   if(auto*d=findParentComponentOfClass<juce::DialogWindow>())
    d->exitModalState(0);};
  info.setText(U("Chọn 1-8 trace Capture (vị trí mic khác nhau), chọn target, bấm Tính. Chỉ đề xuất nhập tay DSP, không tự ghi DSP."),
   juce::dontSendNotification);
  {auto fs=fitDialogSize(1100,700);setSize(fs.x,fs.y);}
 }
 void run(){
  chosen.clear();validatorTraces322.clear();lastWarn322.clear();
  for(size_t i=0;i<all.size()&&i<8;++i)
   if(traceToggles[i].getToggleState())chosen.push_back(all[i]);
  if(chosen.empty()){result={};multiSummary321.clear();
   info.setText(juce::String::fromUTF8(
    "Chưa tick trace Capture nào. Tick 1-8 vị trí mic rồi bấm Tính."),
    juce::dontSendNotification);resized();return;}
  {std::vector<MultiPos321> mp;juce::String weightErr;
   for(size_t i=0;i<all.size()&&i<8;++i)
    if(traceToggles[i].getToggleState()){
     double w=0;
     if(!parsePeqStrict(weightEd[i].getText(),0,4,w)
        ||(w>0&&w<0.25))weightErr=all[i].name;
     mp.push_back({all[i].name,false,w,all[i].frame});}
   if(weightErr.isNotEmpty()){
    multiSummary321=juce::String::fromUTF8(
     "\nNhiều vị trí: trọng số sai tại ")+weightErr
     +juce::String::fromUTF8(" (0 hoặc 0,25-4,00)");
    result={};result.error=multiSummary321;
    info.setText(result.error,juce::dontSendNotification);
    resized();return;}
   for(auto&it:mp){
    if(it.weight==0||it.label.trim().isEmpty())continue;
    bool dup=false;
    for(auto&c:validatorTraces322)if(c.name==it.label)dup=true;
    if(!dup)validatorTraces322.push_back({it.label,it.frame});}
   auto mr=combineMultiPos321(mp);
   if(mr.valid){ // chi trace that dang dung sau combine
    std::vector<mn::PeqTraceInput> used322;
    for(auto&c:validatorTraces322){
     double anch=0;
     if(anchorDb321(c.frame,anch))used322.push_back(c);}
    validatorTraces322=used322;}
   multiSummary321=mr.valid
    ?juce::String::fromUTF8("\nNhiều vị trí: dùng ")
     +juce::String(mr.usedPositions)
     +juce::String::fromUTF8(" vị trí, repeat ")
     +juce::String(mr.repeatCount)
     +juce::String::fromUTF8(", coverage chung ")
     +juce::String(mr.coveragePoints)
     +juce::String::fromUTF8(" điểm, max-share ")
     +uiNum(mr.maxWeightSharePct,1)+"%"
     +juce::String::fromUTF8(", dispersion median/p90 ")
     +uiNum(mr.dispersionMedianDb,2)+"/"+uiNum(mr.dispersionP90Db,2)
     +juce::String::fromUTF8(" dB, worst ")+mr.worstLabel
     +" ("+uiNum(mr.worstMaeDb,2)+" dB)"
     +(mr.excluded.isEmpty()?juce::String()
       :juce::String::fromUTF8(", loại: ")+mr.excluded.joinIntoString("; "))
     +(mr.warnDominant
       ?juce::String::fromUTF8(" — CẢNH BÁO một vị trí >70% trọng số")
       :juce::String())
    :juce::String::fromUTF8("\nNhiều vị trí: ")+mr.error
     +(mr.excluded.isEmpty()?juce::String()
       :juce::String::fromUTF8(", loại: ")+mr.excluded.joinIntoString("; "));
   // Trong so/repeat vao solver that: >=2 vi tri dung trace gop
   // (da theo trong so x coherence, chuan hoa anchor); 1 vi tri
   // dung trace dau tien weight>0, repeat/weight0 bi loai.
   std::vector<mn::PeqTraceInput> solver;
   if(mr.valid)solver.push_back(
    {juce::String::fromUTF8("Gộp ")+juce::String(mr.usedPositions)
     +juce::String::fromUTF8(" vị trí"),mr.combined});
   else for(auto&it:mp){
    if(it.weight==0)continue;
    bool dup=false;for(auto&c:solver)if(c.name==it.label)dup=true;
    if(!dup)solver.push_back({it.label,it.frame});}
   if(solver.empty()){result={};
    result.error=juce::String::fromUTF8(
     "Mọi vị trí đều trọng số 0/loại, chưa tính Auto PEQ.");
    info.setText(result.error+multiSummary321,
     juce::dontSendNotification);resized();return;}
   if(!mr.valid){ // fallback: dung tap solver, loc thieu anchor
    validatorTraces322.clear();
    for(auto&c:solver){double anch=0;
     if(anchorDb321(c.frame,anch))validatorTraces322.push_back(c);}}
   chosen=solver;}
  int maxPoints=selId(maxPointsBox,1,8,8);
  targetType=autoPeqTargetFromId(selId(targetBox,1,4,1));
  if(targetType==2){ // House tuy bien: parse strict nhu PEQ (M2),
   // sai mot o thi khong tinh, xoa result cu de khong xuat ban cu,
   // bao dung o/khoang, khong kep im lang, chu/rong khong thanh 0/25.
   double hdb=0,corner=0;
   auto houseBad=[this](const char*field,const char*range){
    result=mn::PeqResult{};houseUsedValid=false;
    result.error=juce::String::fromUTF8("House tùy biến: ô ")
     +juce::String::fromUTF8(field)
     +juce::String::fromUTF8(" nhập sai hoặc ngoài khoảng ")
     +juce::String::fromUTF8(range)
     +juce::String::fromUTF8(" — sửa ô rồi bấm Tính lại, chưa tính và không xuất kết quả cũ");
    refresh();graph.repaint();};
   if(!parsePeqStrict(houseDbEd.getText(),-12.0,12.0,hdb)){
    houseBad("House tăng (dB)","-12..+12 dB");return;}
   if(!parsePeqStrict(houseCornerEd.getText(),25.0,500.0,corner)){
    houseBad("House dưới (Hz)","25-500 Hz");return;}
   houseDbUsed=hdb;houseCornerUsed=corner;houseUsedValid=true;
   customFn=[hdb,corner](double hz){return mn::houseTargetDb(hz,hdb,corner);};
   result=mn::runAutoPeqCustom(chosen,customFn,
    "House "+juce::String(hdb>=0?"+":"")+juce::String(hdb,1)
    +"dB <"+juce::String(corner,0)+"Hz",maxPoints);}
  else if(targetType==3){ // Target CSV
   if(targetCurve.empty()){ // M3: nhu duong trung ten, xoa result
    // cu, dat error, refresh/repaint; xuat bi chan, khong ban cu.
    result=mn::PeqResult{};
    result.error=juce::String::fromUTF8(
     "Chưa nạp Target CSV: bấm Nạp Target CSV trước rồi tính lại");
    refresh();graph.repaint();return;}
   auto curve=targetCurve;
   customFn=[curve](double hz){return mn::curveDbAt(curve,hz);};
   result=mn::runAutoPeqCustom(chosen,customFn,"Target CSV "+targetCurveName,maxPoints);}
  else result=mn::runAutoPeq(chosen,targetType,maxPoints);
  if(result.valid){ // solver qua cung validator boost/cut (CI322)
   juce::String verr,vwarn;
   auto&vt=validatorTraces322.empty()?chosen:validatorTraces322;
   if(!validateBoostCut322(result.points,vt,verr,vwarn)){
    result.valid=false;
    result.error=juce::String::fromUTF8(
     "Kết quả solver bị validator boost/cut chặn: ")+verr;}
   else{lastWarn322=vwarn;
    auto dip=predictedDipWarning322(result,
     targetPreset321.toleranceDb);
    if(dip.isNotEmpty()){
     if(lastWarn322.isNotEmpty())lastWarn322+="\n";
     lastWarn322+=dip;}}}
  refresh(); // invalid cung refresh: hien error, metrics trong
  graph.repaint();
  if(result.valid&&lastWarn322.isNotEmpty()){
   info.setText(info.getText()+"\n"+lastWarn322,
    juce::dontSendNotification);resized();}
 }
 void refresh(){
  for(int i=0;i<8;++i){
   bool has=i<(int)result.points.size();
   pointEnable[i].setEnabled(has);hzEd[i].setEnabled(has);
   gainEd[i].setEnabled(has);qEd[i].setEnabled(has);
   if(has){auto&p=result.points[(size_t)i];
    pointEnable[i].setToggleState(p.enabled,juce::dontSendNotification);
    hzEd[i].setText(juce::String(p.hz,1),juce::dontSendNotification);
    gainEd[i].setText(juce::String(p.gainDb,2),juce::dontSendNotification);
    qEd[i].setText(juce::String(p.q,2),juce::dontSendNotification);}
   else{hzEd[i].clear();gainEd[i].clear();qEd[i].clear();}}
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  if(!result.valid){
   // Invalid: hien error, chi so de trong (—), khong in 0/NaN gia.
   juce::String s=U("Auto PEQ chưa hợp lệ: ")
    +(result.error.isNotEmpty()?result.error:U("chưa tính"))
    +U("\nĐộ phủ/MAE/RMS/lệch lớn nhất/trace xấu nhất: — (trống, không phải 0)");
   if(!result.excludedTraces.empty()){
    s+=U("\nTrace bị loại: ");
    for(size_t i=0;i<result.excludedTraces.size();++i)
     s+=(i?"; ":"")+result.excludedTraces[i];}
   for(auto&w:result.warnings)s+="\n"+w;
   s+=multiSummary321;
   info.setText(s,juce::dontSendNotification);resized();return;}
  juce::String s=U("Target ")+result.targetName+U(" | trace neo ")+result.anchorName
   +U(" | dB tương đối Ref 1 kHz (Ref neo ")+uiNum(result.anchorRefDb,1)+U(" dB)")
   +U(" | Độ phủ ")+uiNum(result.coveragePct,0)+"%\n"
   +U("MAE trước/sau dự đoán: ")+uiNum(result.maeBefore,2)+" -> "+uiNum(result.maeAfter,2)
   +U(" dB | RMS lệch target: ")+uiNum(result.rmsBefore,2)+" -> "+uiNum(result.rmsAfter,2)
   +U(" dB | lệch lớn nhất ")+uiNum(result.maxDevBefore,1)+" -> "+uiNum(result.maxDevAfter,1)+" dB\n"
   +U("Trace xấu nhất: ")+(result.worstTraceName.isNotEmpty()?result.worstTraceName:U("—"))
   +U(" (MAE sau ")+uiNum(result.worstTraceMaeAfter,2)+U(" dB) | boost tổng tối đa ")
   +uiNum(result.boostMaxDb,2)+" dB\n";
  for(size_t i=0;i<result.traceNames.size();++i){
   auto at=[](const std::vector<double>&v,size_t k){return k<v.size()?v[k]
    :std::numeric_limits<double>::quiet_NaN();};
   s+=result.traceNames[i]+U(": phủ ")+uiNum(at(result.traceCoveragePct,i),0)
     +U("% MAE ")+uiNum(at(result.traceMaeBefore,i),2)+" -> "+uiNum(at(result.traceMaeAfter,i),2)
     +U(" RMS ")+uiNum(at(result.traceRmsBefore,i),2)+" -> "+uiNum(at(result.traceRmsAfter,i),2)
     +U(" dB; ");}
  if(!result.traceNames.empty())s+="\n";
  if(!result.excludedTraces.empty()){
   s+=U("Trace bị loại: ");
   for(size_t i=0;i<result.excludedTraces.size();++i)
    s+=(i?"; ":"")+result.excludedTraces[i];
   s+="\n";}
  for(auto&w:result.warnings)s+=w+"\n";
  s+=multiSummary321+"\n";
  s+=U("Sửa Hz 40-16000/gain -15..+15 dB/Q 0,4-10 hoặc tắt từng điểm rồi bấm Áp dụng sửa điểm. Nhập tay vào DSP, đo lại sau khi nhập.");
  info.setText(s,juce::dontSendNotification);resized();
 }
 bool applyEdits(){
  if(!result.valid){ // chi invalid moi bao chua tinh (M1)
   info.setText(result.error.isNotEmpty()?result.error
    :juce::String::fromUTF8("Chưa tính Auto PEQ: bấm Tính Auto PEQ trước"),
    juce::dontSendNotification);return false;}
  if(autoPeqTargetFromId(selId(targetBox,1,4,1))!=targetType){ // doi target sau tinh: stale
   info.setText(juce::String::fromUTF8(
    "Target đã đổi sau lần tính: bấm Tính Auto PEQ lại trước khi áp dụng/xuất"),
    juce::dontSendNotification);return false;}
  if(targetType==2){ // House da sua sau khi tinh: strict + stale (M2)
   double hdb=0,corner=0;
   auto houseBad=[this](const char*field,const char*range){
    info.setText(juce::String::fromUTF8("House tùy biến: ô ")
     +juce::String::fromUTF8(field)
     +juce::String::fromUTF8(" nhập sai hoặc ngoài khoảng ")
     +juce::String::fromUTF8(range)
     +juce::String::fromUTF8(" — chưa áp dụng/xuất kết quả cũ, sửa ô rồi bấm Tính lại"),
     juce::dontSendNotification);};
   if(!parsePeqStrict(houseDbEd.getText(),-12.0,12.0,hdb)){
    houseBad("House tăng (dB)","-12..+12 dB");return false;}
   if(!parsePeqStrict(houseCornerEd.getText(),25.0,500.0,corner)){
    houseBad("House dưới (Hz)","25-500 Hz");return false;}
   if(!houseUsedValid||std::abs(hdb-houseDbUsed)>1e-9
      ||std::abs(corner-houseCornerUsed)>1e-9){
    info.setText(juce::String::fromUTF8(
     "House tùy biến đã đổi sau lần tính: bấm Tính Auto PEQ lại trước khi áp dụng/xuất"),
     juce::dontSendNotification);return false;}}
  if(result.points.empty()){ // valid 0 diem (trace phang): xuat duoc (M1)
   lastWarn322.clear();
   info.setText(juce::String::fromUTF8(
    "Kết quả hợp lệ với 0 điểm PEQ: không cần sửa điểm, xuất text/CSV được"),
    juce::dontSendNotification);return true;}
  // Parse strict toan bo truoc, chi ap khi moi diem dung mien Stage6;
  // sai mot o thi khong doi result, khong kep, bao dung o sai.
  std::vector<mn::PeqPoint> pts=result.points;
  for(size_t i=0;i<pts.size()&&i<8;++i){
   auto&p=pts[i];p.enabled=pointEnable[i].getToggleState();
   auto bad=[&](const char*field,const char*range){
    info.setText(juce::String::fromUTF8("PEQ")+juce::String((int)i+1)
     +juce::String::fromUTF8(": ")+juce::String::fromUTF8(field)
     +juce::String::fromUTF8(" nhập sai hoặc ngoài khoảng ")
     +juce::String::fromUTF8(range)
     +juce::String::fromUTF8(", chưa áp dụng điểm nào"),juce::dontSendNotification);};
   int editCode=peqManualEditCode(hzEd[i].getText(),gainEd[i].getText(),
                                  qEd[i].getText(),p.hz,p.gainDb,p.q);
   if(editCode==1){bad("Hz","40-16000 Hz");return false;}
   if(editCode==2){bad("gain","-15..+15 dB");return false;}
   if(editCode==3){bad("Q","0,4-10");return false;}}
  juce::String perr;
  if(!mn::peqPointsValid(pts,&perr)){
   info.setText(perr+juce::String::fromUTF8(", chưa áp dụng điểm nào"),
    juce::dontSendNotification);return false;}
  juce::String verr,vwarn;
  if(!validateBoostCut322(pts,
      validatorTraces322.empty()?chosen:validatorTraces322,
      verr,vwarn)){
   info.setText(verr,juce::dontSendNotification);return false;}
  lastWarn322=vwarn;
  result.points=pts;
  if(targetType>=2&&customFn)
   mn::recomputePeqPredictionCustom(result,chosen,customFn);
  else mn::recomputePeqPrediction(result,chosen,targetType);
  {auto dip=predictedDipWarning322(result,
     targetPreset321.toleranceDb);
   if(dip.isNotEmpty()){
    if(lastWarn322.isNotEmpty())lastWarn322+="\n";
    lastWarn322+=dip;}}
  refresh();graph.repaint();
  if(lastWarn322.isNotEmpty()){
   info.setText(info.getText()+"\n"+lastWarn322,
    juce::dontSendNotification);resized();}
  return result.valid;
 }
 void exportFile(bool csv){
  if(!result.valid){info.setText(result.error.isNotEmpty()?result.error
    :juce::String::fromUTF8("Chưa tính Auto PEQ"),juce::dontSendNotification);return;}
  if(!applyEdits())return; // sua sai/invalid: khong xuat ban cu
  auto txt=csv?mn::peqExportCsv(result):mn::peqExportText(result);
  juce::SystemClipboard::copyTextToClipboard(txt);
  auto choice=peqExportChoice(csv);
  launchSaveText(exportChooser,choice.name,choice.ext,txt,info,
   juce::String::fromUTF8(" và sao chép. Chỉ nhập tay DSP.")
   +(lastWarn322.isEmpty()?juce::String():"\n"+lastWarn322));
 }
 void resized()override{
  // Chan keo nho duoi muc hop ly (M4); man hinh/DPI ep nho hon thi
  // peqDlgLayout van giu info >=72px + cuon, graph/hang co lai.
  if(auto*d=findParentComponentOfClass<juce::DialogWindow>())
   d->setResizeLimits(800,580,10000,10000);
  auto a=getLocalBounds().reduced(8);
  int nTog=juce::jmin(8,(int)all.size());
  // Do text info that (uoc luong bao thu 0,55em/ky tu) de xin cho:
  int fontPt=getHeight()<520?13:14;
  int contentW=juce::jmax(120,a.getWidth()-14); // tru thanh cuon doc
  int cpl=juce::jmax(24,contentW*20/(fontPt*11));
  int lines=0;
  for(auto&ln:juce::StringArray::fromLines(info.getText()))
   lines+=juce::jmax(1,(ln.length()+cpl-1)/cpl);
  int infoDesired=lines*(fontPt+4)+8;
  auto L=peqDlgLayout(getWidth(),getHeight(),nTog,infoDesired);
  bool twoCol=a.getWidth()<760||nTog>4;
  auto top=a.removeFromTop(L.togRows*L.togRowH);
  for(int i=0;i<nTog;++i){
   int col=twoCol?i%2:0,row=twoCol?i/2:i;
   int cw=twoCol?top.getWidth()/2:top.getWidth();
   traceToggles[i].setBounds(top.getX()+col*cw,top.getY()+row*L.togRowH,cw*3/4-4,L.togRowH-2);weightEd[i].setBounds(top.getX()+col*cw+cw*3/4,top.getY()+row*L.togRowH,cw/4-4,L.togRowH-2);}
  if(L.ctrlRows==2){
   layoutRow(a.removeFromTop(L.rowH),{{&targetBox,3},{&houseDbLab,2},{&houseDbEd,1},{&houseCornerLab,2},{&houseCornerEd,1},{&loadTargetButton,2},{&savePresetButton,2}});
   layoutRow(a.removeFromTop(L.rowH),{{&maxPointsBox,2},{&runButton,2},{&applyButton,2},{&exportTextButton,1},{&exportCsvButton,1},{&closeButton,1}});
  }else{
   layoutRow(a.removeFromTop(L.rowH),{{&targetBox,15},{&houseDbLab,8},{&houseDbEd,5},
    {&houseCornerLab,8},{&houseCornerEd,5},{&loadTargetButton,9},{&savePresetButton,9},{&maxPointsBox,10},
    {&runButton,12},{&applyButton,14},{&exportTextButton,8},{&exportCsvButton,8},{&closeButton,7}});
  }
  // Info giu cho truoc tu day len: khong bi san hang PEQ/graph an mat.
  infoViewport.setBounds(a.removeFromBottom(L.infoH));
  info.setFont(juce::FontOptions("Segoe UI",(float)fontPt,juce::Font::plain));
  info.setBounds(0,0,contentW,juce::jmax(L.infoH,infoDesired));
  graph.setBounds(a.removeFromTop(L.graphH));
  layoutRow(a.removeFromTop(L.headH),{{&pointHead[0],2},{&pointHead[1],3},{&pointHead[2],3},{&pointHead[3],3}});
  for(int i=0;i<8;++i){
   auto r=a.removeFromTop(L.pr);
   layoutRow(r,{{&pointEnable[i],2},{&hzEd[i],3},{&gainEd[i],3},{&qEd[i],3}});}
 }
};
// --- Hop SubMap Giai doan 7: 2-8 sub, 5 bo cuc, keo tu do, heatmap/
// polar/3D, preset/so sanh, auto-optimization, xuat CSV/bao cao/PNG.
// Mo hinh diem nguon, chi de xuat nhap tay DSP, kiem chung TF sau nhap. ---
struct SubMapCanvas final:juce::Component{
 mn::SubMapConfig* cfg=nullptr; int mode=0; // 0 heat,1 polar,2 3D
 double yaw=0.6,pitch=0.9,zoom=1.0,phase=0; int dragIdx=-1;
 std::function<void()> onDragged;
 juce::Point<float> toPx(double x,double y,double x0,double x1,double y0,double y1)const{
  auto a=getLocalBounds().toFloat();
  return {a.getX()+a.getWidth()*(float)((x-x0)/(x1-x0)),
          a.getBottom()-a.getHeight()*(float)((y-y0)/(y1-y0))};}
 static juce::Colour heatColour(double rel){
  double t=juce::jlimit(0.0,1.0,(rel+12.0)/18.0);
  return juce::Colour::fromHSV((float)(0.66*(1-t)),0.9f,0.25f+0.75f*(float)t,1.0f);}
 void paint(juce::Graphics& g)override{
  auto a=getLocalBounds().toFloat();g.fillAll(juce::Colours::black);
  g.setColour(juce::Colours::white);g.drawRect(a,1.0f);
  if(!cfg||cfg->subs.empty())return;
  {juce::String cfgError;
   if(!mn::subMapConfigValid(*cfg,&cfgError)){
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions("Segoe UI",14.0f,juce::Font::bold));
    g.drawText(juce::String::fromUTF8("SubMap không hợp lệ: ")+cfgError,
     getLocalBounds().reduced(12),juce::Justification::centred,true);return;}}
  if(mode==1){ // Polar
   auto c=a.getCentre();float R=std::min(a.getWidth(),a.getHeight())*0.46f;
   g.setColour(juce::Colours::darkgrey);
   for(float f:{1.0f,0.66f,0.33f})g.drawEllipse(c.x-R*f,c.y-R*f,2*R*f,2*R*f,1.0f);
   g.setColour(juce::Colours::black.withAlpha(0.72f));
   g.fillRect(getLocalBounds().removeFromTop(32));
   g.setColour(juce::Colours::white);g.setFont(juce::FontOptions("Segoe UI",12.5f,juce::Font::bold));
   g.drawText(juce::String::fromUTF8("Polar 15m, 0° = trước (trên), vòng 0/-10/-20dB"),
    getLocalBounds().removeFromTop(32).reduced(6,2),juce::Justification::centredLeft,false); // run142 khong ellipsis cat chu
   auto pol=mn::subPolarDb(*cfg);juce::Path p;
   for(size_t i=0;i<=pol.size();++i){
    double ang=(double)(i%pol.size())*5.0*juce::MathConstants<double>::pi/180.0;
    float rr=R*(float)juce::jlimit(0.0,1.0,(pol[i%pol.size()]+30)/30);
    auto pt=juce::Point<float>(c.x+rr*(float)std::sin(ang),c.y-rr*(float)std::cos(ang));
    if(i==0)p.startNewSubPath(pt);else p.lineTo(pt);}
   g.setColour(juce::Colours::limegreen);g.strokePath(p,juce::PathStrokeType(2.0f));
   return;}
  if(mode==2){ // 3D xoay/zoom/vong song
   auto proj=[&](double x,double y,double z){
    double cy=std::cos(yaw),sy=std::sin(yaw),cp=std::cos(pitch),sp=std::sin(pitch);
    double rx=x*cy-y*sy,ry=x*sy+y*cy;
    double rz=z*cp-ry*sp,depth=z*sp+ry*cp;
    double s=zoom*std::min(a.getWidth(),a.getHeight())/46.0;
    return juce::Point<float>(a.getCentreX()+(float)(rx*s),
      a.getCentreY()+(float)((depth*0.35-rz)*s));};
   g.setColour(juce::Colour(0xff33404d));
   for(int gx=-15;gx<=15;gx+=5)g.drawLine(juce::Line<float>(proj(gx,-12,0),proj(gx,30,0)));
   for(int gy=-10;gy<=30;gy+=5)g.drawLine(juce::Line<float>(proj(-15,gy,0),proj(15,gy,0)));
   g.setColour(juce::Colours::orange);
   double hw=cfg->audWidth/2,y1=cfg->audDist,y2=cfg->audDist+cfg->audDepth;
   juce::Path aud;aud.startNewSubPath(proj(-hw,y1,0));aud.lineTo(proj(hw,y1,0));
   aud.lineTo(proj(hw,y2,0));aud.lineTo(proj(-hw,y2,0));aud.closeSubPath();
   g.strokePath(aud,juce::PathStrokeType(2.0f));
   for(size_t i=0;i<cfg->subs.size();++i){auto&s=cfg->subs[i];
    for(int ring=0;ring<3;++ring){double rr=2.0+ring*3.0+phase*3.0;
     juce::Path wp;for(int k=0;k<=36;++k){double ang=k*10.0*juce::MathConstants<double>::pi/180;
      auto pt=proj(s.x+rr*std::cos(ang),s.y+rr*std::sin(ang),s.z);
      if(k==0)wp.startNewSubPath(pt);else wp.lineTo(pt);}
     g.setColour(juce::Colours::cyan.withAlpha(0.35f));g.strokePath(wp,juce::PathStrokeType(1.0f));}
    auto pt=proj(s.x,s.y,s.z);g.setColour(juce::Colours::yellow);
    g.fillEllipse(pt.x-6,pt.y-6,12,12);g.setColour(juce::Colours::black);
    g.drawText(juce::String((int)i+1),(int)pt.x-6,(int)pt.y-6,12,12,juce::Justification::centred);}
   g.setColour(juce::Colours::black.withAlpha(0.72f));
   g.fillRect(getLocalBounds().removeFromTop(32));
   g.setColour(juce::Colours::white);g.setFont(juce::FontOptions("Segoe UI",12.5f,juce::Font::bold));
   g.drawText(juce::String::fromUTF8("3D: kéo để xoay, lăn chuột zoom, vòng sóng lan từ sub, khung cam = khán giả"),
    getLocalBounds().removeFromTop(32).reduced(6,2),juce::Justification::centredLeft,false); // run142 khong ellipsis cat chu
   return;}
  // Heatmap 2D + keo sub tu do
  double x0,x1,y0,y1;int nx=60,ny=45;
  auto hm=mn::subHeatmap(*cfg,nx,ny,x0,x1,y0,y1);
  auto med=mn::subAudienceMetrics(*cfg).medianDb;
  float cw=a.getWidth()/nx,ch=a.getHeight()/ny;
  for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
   g.setColour(heatColour(hm[(size_t)j*nx+i]-med));
   g.fillRect(a.getX()+i*cw,a.getBottom()-(j+1)*ch,cw+1,ch+1);}
  g.setColour(juce::Colours::white);
  auto a1=toPx(-cfg->audWidth/2,cfg->audDist,x0,x1,y0,y1);
  auto a2=toPx(cfg->audWidth/2,cfg->audDist+cfg->audDepth,x0,x1,y0,y1);
  g.drawRect(juce::Rectangle<float>(a1,a2),2.0f);
  g.setColour(juce::Colours::black.withAlpha(0.6f));
  g.fillRect((int)juce::jlimit(a.getX(),a.getRight()-94,a1.x+4),
             (int)juce::jlimit(a.getY(),a.getBottom()-52,a2.y+2),90,16);
  g.setColour(juce::Colours::white);
  g.drawText(juce::String::fromUTF8("Khán giả"),
   (int)juce::jlimit(a.getX(),a.getRight()-94,a1.x+4),
   (int)juce::jlimit(a.getY(),a.getBottom()-52,a2.y+2),90,16,
   juce::Justification::centredLeft);
  for(size_t i=0;i<cfg->subs.size();++i){auto&s=cfg->subs[i];
   auto pt=toPx(s.x,s.y,x0,x1,y0,y1);
   g.setColour(juce::Colours::yellow);g.fillEllipse(pt.x-8,pt.y-8,16,16);
   g.setColour(juce::Colours::black);
   g.drawText(juce::String((int)i+1),(int)pt.x-8,(int)pt.y-8,16,16,juce::Justification::centred);}
  {auto mp=toPx(cfg->micX,cfg->audDist,x0,x1,y0,y1);mp.x=juce::jlimit(a.getX()+7,a.getRight()-7,mp.x);mp.y=juce::jlimit(a.getY()+7,a.getBottom()-7,mp.y);g.setColour(juce::Colours::magenta);
   g.drawEllipse(mp.x-7,mp.y-7,14,14,2.0f);
   // Chu Mic nam ngoai vong tron: phai neu du cho, khong thi trai;
   // nen den mo de chu khong bi heatmap/vong de o DPI150.
   int micTx=(mp.x+10+32<=a.getRight())?(int)mp.x+10:(int)mp.x-42;
   micTx=(int)juce::jlimit(a.getX(),juce::jmax(a.getX(),a.getRight()-32),(float)micTx);
   int micTy=(int)juce::jlimit(a.getY(),juce::jmax(a.getY(),a.getBottom()-14),mp.y-7);
   g.setColour(juce::Colours::black.withAlpha(0.65f));g.fillRect(micTx,micTy,32,14);
   g.setColour(juce::Colours::white);
   g.drawText("Mic",micTx,micTy,32,14,juce::Justification::centred);}
  // run136b: chu thich Heatmap dai duoi 36px, xuong dong, khong cat
  g.setColour(juce::Colours::black.withAlpha(0.78f));
  g.fillRect(getLocalBounds().removeFromBottom(44));
  g.setColour(juce::Colours::white);g.setFont(juce::FontOptions("Segoe UI",12.5f,juce::Font::bold));
  g.drawFittedText(juce::String::fromUTF8("Heatmap: -12 dB xanh .. +6 dB đỏ so trung vị. Kéo sub để xếp tự do."),
   getLocalBounds().removeFromBottom(44).reduced(6,2),juce::Justification::centredLeft,3,0.85f); // run144 xuong dong tron cau
 }
 void mouseDown(const juce::MouseEvent& e)override{
  dragIdx=-1;if(!cfg||mode!=0)return;
  double x0=-15,x1=15,y0=-12,y1=cfg->audDist+cfg->audDepth+5;
  for(size_t i=0;i<cfg->subs.size();++i){
   auto pt=toPx(cfg->subs[i].x,cfg->subs[i].y,x0,x1,y0,y1);
   if(subMapDragHit(pt.getDistanceFrom(e.position)))dragIdx=(int)i;}}
 void mouseDrag(const juce::MouseEvent& e)override{
  if(!cfg)return;
  if(mode==2){yaw+=e.getDistanceFromDragStartX()*0.0002;
   pitch=juce::jlimit(0.15,1.45,pitch+e.getDistanceFromDragStartY()*0.0002);
   repaint();return;}
  if(mode!=0||dragIdx<0||dragIdx>=(int)cfg->subs.size())return;
  auto a=getLocalBounds().toFloat();
  double y1=cfg->audDist+cfg->audDepth+5;
  subMapDragPos(e.position.x-a.getX(),e.position.y-a.getY(),
   a.getWidth(),a.getHeight(),y1,
   cfg->subs[(size_t)dragIdx].x,cfg->subs[(size_t)dragIdx].y);
  cfg->layout=4;repaint();if(onDragged)onDragged();}
 void mouseWheelMove(const juce::MouseEvent&,
                     const juce::MouseWheelDetails& w)override{
  if(mode==2){zoom=juce::jlimit(0.4,3.0,zoom*(1.0+w.deltaY));repaint();}}
};
struct SubMapDialog final:juce::Component,juce::Timer{
 mn::SubMapConfig cfg; mn::SubMapMetrics metrics;
 // CI277 stage5: trang thai preset dung chung cua MainComponent;
 // nap loi/thiet bi loi khong ghi de preset dang mo.
 mn::PresetFileState* presetState=nullptr;
 std::function<bool()> deviceOkFn;
 bool hasA=false; mn::SubMapMetrics metricsA; juce::String nameA;
 int subMapClampedFields=0;
 SubMapCanvas canvas;
 juce::ComboBox countBox,layoutBox,objectiveBox;
 juce::TextEditor spacingEd,freqEd,tempEd,audWEd,audDEd,audDistEd;
 juce::TextButton layoutBtn,arcBtn,optBtn,heatBtn,polarBtn,view3dBtn;
 juce::TextButton savePresetBtn,loadPresetBtn,compareBtn,csvBtn,reportBtn,pngBtn,closeBtn;
 juce::Label info; std::shared_ptr<juce::FileChooser> exportChooser;
 juce::TextEditor xEd[16],yEd[16],zEd[16],delayEd[16],gainEd[16];
 juce::ToggleButton polTgl[16],stackTgl[16];
 juce::ToggleButton lrTgl,animTgl,wallTgl; juce::TextEditor micXEd,fcEd,wallDistEd; juce::Label totalLab;
 juce::TextEditor stackDelayEd[2],stackGainEd[2];
 juce::Label subHead[7],stackHead[3],topHead[8];
 juce::ToggleButton stackPolTgl[2];
 explicit SubMapDialog(int initialCount,
                       mn::PresetFileState* presetStateIn=nullptr,
                       std::function<bool()> deviceOkIn={})
  :presetState(presetStateIn),deviceOkFn(std::move(deviceOkIn)){
  auto U=[](const char*s){return juce::String::fromUTF8(s);};
  mn::applySubLayout(cfg,2,juce::jlimit(2,8,initialCount),1.0);
  canvas.cfg=&cfg;addAndMakeVisible(canvas);
  canvas.onDragged=[this]{subMapClampedFields=0;layoutBox.setSelectedId(5,juce::dontSendNotification);refreshRows();refreshInfo();};
  for(int n=2;n<=8;++n)countBox.addItem(juce::String(n)+U(" sub/chồng"),n);
  countBox.setSelectedId((int)cfg.subs.size(),juce::dontSendNotification);
  layoutBox.addItemList({U("End-Fired"),"Cardioid",U("Ngang"),U("Chồng"),U("Tự do (kéo)")},1);
  layoutBox.setSelectedId(3,juce::dontSendNotification);
  objectiveBox.addItemList({U("Phủ đều khán giả"),U("Giảm sau sân khấu"),U("Cân bằng")},1);
  objectiveBox.setSelectedId(1,juce::dontSendNotification);
  for(auto*c:{(juce::Component*)&countBox,(juce::Component*)&layoutBox,
              (juce::Component*)&objectiveBox})addAndMakeVisible(c);
  auto ed=[&](juce::TextEditor& e,juce::String ph){
   e.setTextToShowWhenEmpty(ph,juce::Colours::grey);addAndMakeVisible(e);};
  ed(spacingEd,U("Khoảng cách sub (m)"));ed(freqEd,juce::String::fromUTF8("Tần số Hz"));ed(tempEd,juce::String::fromUTF8("Nhiệt độ °C"));
  ed(audWEd,juce::String::fromUTF8("Khán giả rộng m"));ed(audDEd,juce::String::fromUTF8("Khán giả sâu m"));ed(audDistEd,juce::String::fromUTF8("Khán giả cách m"));
  layoutBtn.setButtonText(U("Áp bố cục"));arcBtn.setButtonText("Arc delay");
  optBtn.setButtonText(U("Tối ưu tự động"));heatBtn.setButtonText("Heatmap");
  polarBtn.setButtonText("Polar");view3dBtn.setButtonText("3D");
  savePresetBtn.setButtonText(U("Lưu preset"));loadPresetBtn.setButtonText(U("Nạp preset"));
  compareBtn.setButtonText(U("Chụp A / So sánh"));csvBtn.setButtonText(U("Xuất CSV"));
  reportBtn.setButtonText(U("Xuất báo cáo"));pngBtn.setButtonText(U("Xuất PNG"));
  closeBtn.setButtonText(U("Đóng"));
  for(auto*b:{&layoutBtn,&arcBtn,&optBtn,&heatBtn,&polarBtn,&view3dBtn,
              &savePresetBtn,&loadPresetBtn,&compareBtn,&csvBtn,&reportBtn,
              &pngBtn,&closeBtn})addAndMakeVisible(b);
  info.setJustificationType(juce::Justification::topLeft);
  info.setFont(juce::FontOptions("Segoe UI",15.0f,juce::Font::plain));
  addAndMakeVisible(info);
  lrTgl.setButtonText("LR");animTgl.setButtonText("Animation");
  wallTgl.setButtonText(U("Tường sau gương 0,7"));
  for(auto*t:{&lrTgl,&animTgl,&wallTgl})addAndMakeVisible(t);
  ed(micXEd,"Mic X (m)");ed(fcEd,"Fc (Hz)");ed(wallDistEd,U("Tường cách (m)"));
  addAndMakeVisible(totalLab);
  lrTgl.onClick=[this]{updateTotalLab();resized();};
  countBox.onChange=[this]{updateTotalLab();};layoutBox.onChange=[this]{updateTotalLab();};
  wallTgl.onClick=[this]{cfg.wallOn=wallTgl.getToggleState();cfg.wallDist=clampFinite(0.5,10.0,wallDistEd.getText().getDoubleValue());wallDistEd.setEnabled(cfg.wallOn);refreshInfo();canvas.repaint();};
  animTgl.onClick=[this]{cfg.anim=animTgl.getToggleState();};
  for(int i=0;i<16;++i){
   for(auto*e:{&xEd[i],&yEd[i],&zEd[i],&delayEd[i],&gainEd[i]})addAndMakeVisible(e);
   xEd[i].setTextToShowWhenEmpty(U("Ngang x (m)"),juce::Colours::grey);
   yEd[i].setTextToShowWhenEmpty(U("Sâu y (m)"),juce::Colours::grey);
   zEd[i].setTextToShowWhenEmpty(U("Cao z (m)"),juce::Colours::grey);
   delayEd[i].setTextToShowWhenEmpty(U("Delay (ms)"),juce::Colours::grey);
   gainEd[i].setTextToShowWhenEmpty(U("Gain (dB)"),juce::Colours::grey);
   polTgl[i].setButtonText("");stackTgl[i].setButtonText("R"); // run142 tieu de cot Dao/Stack, checkbox khong cat chu
   for(auto*e:{&xEd[i],&yEd[i],&zEd[i],&delayEd[i],&gainEd[i]})
    e->setFont(juce::FontOptions("Segoe UI",13.5f,juce::Font::plain));
   addAndMakeVisible(polTgl[i]);addAndMakeVisible(stackTgl[i]);}
  for(int i=0;i<2;++i){
   addAndMakeVisible(stackDelayEd[i]);addAndMakeVisible(stackGainEd[i]);
   stackDelayEd[i].setTextToShowWhenEmpty("ms",juce::Colours::grey);
   stackGainEd[i].setTextToShowWhenEmpty("dB",juce::Colours::grey);
   stackDelayEd[i].setFont(juce::FontOptions("Segoe UI",13.5f,juce::Font::plain));
   stackGainEd[i].setFont(juce::FontOptions("Segoe UI",13.5f,juce::Font::plain));
   stackPolTgl[i].setButtonText("");addAndMakeVisible(stackPolTgl[i]);} // run142 tieu de Dao stack o tren
  {const char* sh[7]={"X (m)","Y (m)","Z (m)","Delay","Gain","Đảo","Stack"}; // run140 rut gon khong cat
   for(int i=0;i<7;++i){numLabel(subHead[i],U(sh[i]));subHead[i].setFont(juce::FontOptions("Segoe UI",12.5f,juce::Font::bold));subHead[i].setMinimumHorizontalScale(0.55f);addAndMakeVisible(subHead[i]);}
   numLabel(stackHead[0],U("Stack delay (ms)"));numLabel(stackHead[1],U("Stack gain (dB)"));
   numLabel(stackHead[2],U("Đảo stack"));
   for(auto&l:stackHead)addAndMakeVisible(l);
   // run140: nhan thuong truc o tren, khong chi placeholder khi co so
   const char* th[8]={"Số sub","Bố cục","Khoảng cách (m)","Tần số (Hz)",
     "Nhiệt độ (°C)","Khán giả rộng (m)","Khán giả sâu (m)","Khán giả cách (m)"};
   for(int i=0;i<8;++i){numLabel(topHead[i],U(th[i]));
    topHead[i].setFont(juce::FontOptions("Segoe UI",12.0f,juce::Font::bold));
    topHead[i].setMinimumHorizontalScale(0.55f);addAndMakeVisible(topHead[i]);}}
  layoutBtn.onClick=[this]{subMapClampedFields=0;readGlobals();int lay=selId(layoutBox,1,5,1)-1;
   mn::applySubLayout(cfg,lay,lay==4?(int)cfg.subs.size():selId(countBox,2,8,2)*(lrTgl.getToggleState()?2:1),
                      clampFinite(0.2,5.0,spacingEd.getText().getDoubleValue()));
   refreshRows();refreshInfo();resized();canvas.repaint();};
  arcBtn.onClick=[this]{applyEditors();
   juce::String e;if(!mn::subMapConfigValid(cfg,&e)){refreshInfo();canvas.repaint();return;}
   mn::applyArcDelay(cfg);refreshRows();refreshInfo();canvas.repaint();};
  optBtn.onClick=[this]{applyEditors();
   juce::String e;if(!mn::subMapConfigValid(cfg,&e)){refreshInfo();canvas.repaint();return;}
   metrics=mn::optimizeSubMap(cfg,selId(objectiveBox,1,3,1)-1);
   refreshRows();refreshInfo();canvas.repaint();};
  heatBtn.onClick=[this]{canvas.mode=0;canvas.repaint();};
  polarBtn.onClick=[this]{canvas.mode=1;canvas.repaint();};
  view3dBtn.onClick=[this]{canvas.mode=2;canvas.repaint();};
  savePresetBtn.onClick=[this]{applyEditors();refreshInfo();
   auto f=appDataFile("submap-preset.txt");
   auto presetText=mn::subMapSerialize(cfg); // invalid -> rong
   bool ok=presetText.isNotEmpty()&&writeAtomicText(f,presetText);
   if(ok&&presetState)presetState->path=mn::resolvePresetPath(
    f.getParentDirectory().getFullPathName(),f.getFileName());
   info.setText(ok?juce::String::fromUTF8("Đã lưu preset ")+f.getFullPathName():juce::String::fromUTF8("Lưu preset lỗi/cấu hình không hợp lệ — chưa ghi file"),
    juce::dontSendNotification);};
  loadPresetBtn.onClick=[this]{
   // Duong dan tuong doi neo thu muc du lieu du an, ten file co
   // dau cham giu nguyen; ban legacy CWD chi dung khi ban chinh
   // chua co. Nap loi/thiet bi loi giu nguyen preset dang mo.
   auto anchored=juce::File(mn::resolvePresetPath(
    appDataFile("submap-preset.txt").getParentDirectory()
     .getFullPathName(),"submap-preset.txt"));
   auto f=anchored.existsAsFile()?anchored
                                 :appDataOrLegacy("submap-preset.txt");
   mn::SubMapConfig loaded;
   const bool loadOk=f.existsAsFile()
    &&mn::subMapParse(f.loadFileAsString(),loaded);
   const bool deviceOk=!deviceOkFn||deviceOkFn();
   if(loadOk&&presetState&&!presetState->loadPreset(
       f.getParentDirectory().getFullPathName(),
       f.getFullPathName(),true,deviceOk)){
    info.setText(juce::String::fromUTF8(
     "Thiết bị đang lỗi — giữ nguyên preset đang mở, chưa nạp preset mới"),
     juce::dontSendNotification);return;}
   if(!loadOk&&presetState)presetState->loadPreset(
    f.getParentDirectory().getFullPathName(),
    f.getFullPathName(),false,deviceOk); // loi: giu duong dan cu
   if(loadOk){
    subMapClampedFields=0;cfg=loaded;{int n=(int)cfg.subs.size();bool lr=n>8;lrTgl.setToggleState(lr,juce::dontSendNotification);
     countBox.setSelectedId(lr?(n+1)/2:n,juce::dontSendNotification);}
    layoutBox.setSelectedId((cfg.subs.size()>8&&cfg.subs.size()%2==1)?5:cfg.layout+1,juce::dontSendNotification);
    refreshRows();refreshInfo();canvas.repaint();}
   else info.setText(juce::String::fromUTF8("Chưa có preset hợp lệ submap-preset.txt"),
    juce::dontSendNotification);};
  compareBtn.onClick=[this]{applyEditors();
   if(!hasA){hasA=true;metricsA=metrics;nameA="A";
    info.setText(juce::String::fromUTF8("Đã chụp A. Đổi bố cục/delay rồi bấm So sánh lại."),
     juce::dontSendNotification);}
   else{refreshInfo(true);}};
  csvBtn.onClick=[this]{exportText(true);};
  reportBtn.onClick=[this]{exportText(false);};
  pngBtn.onClick=[this]{exportPng();};
  closeBtn.onClick=[this]{
   if(auto*d=findParentComponentOfClass<juce::DialogWindow>())d->exitModalState(0);};
  refreshRows();refreshInfo();{auto fs=fitDialogSize(1100,680);setSize(fs.x,fs.y);}startTimer(80);
 }
 ~SubMapDialog()override{stopTimer();}
 void timerCallback()override{
  if(canvas.mode==2&&cfg.anim){canvas.phase+=0.04;if(canvas.phase>1)canvas.phase=0;canvas.repaint();}}
 void readGlobals(){
  cfg.freq=clampFinite(20.0,200.0,freqEd.getText().getDoubleValue());
  cfg.tempC=clampFinite(-10.0,50.0,tempEd.getText().getDoubleValue());
  cfg.audWidth=clampFinite(2.0,80.0,audWEd.getText().getDoubleValue());
  cfg.audDepth=clampFinite(2.0,80.0,audDEd.getText().getDoubleValue());
  cfg.audDist=clampFinite(1.0,60.0,audDistEd.getText().getDoubleValue());
  cfg.micX=clampFinite(-15.0,15.0,micXEd.getText().getDoubleValue());
  cfg.anim=animTgl.getToggleState();
  cfg.fc=clampFinite(20.0,300.0,fcEd.getText().getDoubleValue());
  cfg.wallOn=wallTgl.getToggleState();
  cfg.wallDist=clampFinite(0.5,10.0,wallDistEd.getText().getDoubleValue());}
 void applyEditors(){
  readGlobals();subMapClampedFields=0;
  auto field=[this](juce::TextEditor&ed,double lo,double hi){
   double v=subMapParseNum(ed.getText());
   if(subMapFieldOut(v,lo,hi))++subMapClampedFields;
   return subMapFieldClamp(lo,hi,v);};
  for(size_t i=0;i<cfg.subs.size()&&i<16;++i){auto&s=cfg.subs[i];
   s.x=field(xEd[i],-30.0,30.0);
   s.y=field(yEd[i],-30.0,30.0);
   s.z=field(zEd[i],0.0,12.0);
   s.delayMs=field(delayEd[i],0.0,40.0);
   s.gainDb=field(gainEd[i],-12.0,6.0);
   s.polarity=polTgl[i].getToggleState()?-1:1;
   s.stack=stackTgl[i].getToggleState()?1:0;}
  for(int i=0;i<2;++i){
   cfg.stack[i].delayMs=field(stackDelayEd[i],0.0,40.0);
   cfg.stack[i].gainDb=field(stackGainEd[i],-12.0,6.0);
   cfg.stack[i].polarity=stackPolTgl[i].getToggleState()?-1:1;}
  metrics=mn::subAudienceMetrics(cfg);}
 void updateTotalLab(){int lay=selId(layoutBox,1,5,1)-1;int ap=lay==4?(int)cfg.subs.size():selId(countBox,2,8,2)*(lrTgl.getToggleState()?2:1);
  // Nhan ngan du nghia trong hang LR hep; cau day du o tooltip.
  totalLab.setFont(juce::FontOptions("Segoe UI",13.5f,juce::Font::bold));
  totalLab.setText(juce::String::fromUTF8("Hiện ")+juce::String((int)cfg.subs.size())+juce::String::fromUTF8(" • Áp ")+juce::String(ap)+" sub",juce::dontSendNotification);
  totalLab.setTooltip(juce::String::fromUTF8("Hiện ")+juce::String((int)cfg.subs.size())+juce::String::fromUTF8(" sub; khi Áp bố cục sẽ có ")+juce::String(ap)+juce::String::fromUTF8(" sub"));}
 void refreshRows(){
  spacingEd.setText(juce::String(cfg.spacing,2),juce::dontSendNotification);
  freqEd.setText(juce::String(cfg.freq,0),juce::dontSendNotification);
  tempEd.setText(juce::String(cfg.tempC,0),juce::dontSendNotification);
  audWEd.setText(juce::String(cfg.audWidth,1),juce::dontSendNotification);
  audDEd.setText(juce::String(cfg.audDepth,1),juce::dontSendNotification);
  audDistEd.setText(juce::String(cfg.audDist,1),juce::dontSendNotification);
  micXEd.setText(juce::String(cfg.micX,2),juce::dontSendNotification);
  animTgl.setToggleState(cfg.anim,juce::dontSendNotification);
  fcEd.setText(juce::String(cfg.fc,0),juce::dontSendNotification);
  wallTgl.setToggleState(cfg.wallOn,juce::dontSendNotification);
  wallDistEd.setText(juce::String(cfg.wallDist,2),juce::dontSendNotification);
  wallDistEd.setEnabled(cfg.wallOn);
  updateTotalLab();
  for(int i=0;i<16;++i){
   bool has=i<(int)cfg.subs.size();
   juce::TextEditor* eds[5]={&xEd[i],&yEd[i],&zEd[i],&delayEd[i],&gainEd[i]};for(auto*e:eds)e->setEnabled(has);
   polTgl[i].setEnabled(has);stackTgl[i].setEnabled(has);
   if(has){auto&s=cfg.subs[(size_t)i];
    xEd[i].setText(juce::String(s.x,2),juce::dontSendNotification);
    yEd[i].setText(juce::String(s.y,2),juce::dontSendNotification);
    zEd[i].setText(juce::String(s.z,2),juce::dontSendNotification);
    delayEd[i].setText(juce::String(s.delayMs,2),juce::dontSendNotification);
    gainEd[i].setText(juce::String(s.gainDb,1),juce::dontSendNotification);
    polTgl[i].setToggleState(s.polarity<0,juce::dontSendNotification);
    stackTgl[i].setToggleState(s.stack==1,juce::dontSendNotification);}}
  for(int i=0;i<2;++i){
   stackDelayEd[i].setText(juce::String(cfg.stack[i].delayMs,2),juce::dontSendNotification);
   stackGainEd[i].setText(juce::String(cfg.stack[i].gainDb,1),juce::dontSendNotification);
   stackPolTgl[i].setToggleState(cfg.stack[i].polarity<0,juce::dontSendNotification);}}
 void refreshInfo(bool compare=false){
  juce::String cfgError;
  if(!mn::subMapConfigValid(cfg,&cfgError)){
   metrics=mn::subAudienceMetrics(cfg); // NaN, khong so gia
   info.setText(juce::String::fromUTF8("Cấu hình SubMap không hợp lệ: ")+cfgError
    +juce::String::fromUTF8(" — sửa số rồi tính lại, chưa xuất/lưu preset"),
    juce::dontSendNotification);
   if(getWidth()>0&&getHeight()>0)resized();return;}
  metrics=mn::subAudienceMetrics(cfg);
  juce::String s=juce::String::fromUTF8("Trong ±3dB: ")+juce::String(metrics.pctWithin3,1)
   +"% | "+juce::String::fromUTF8("lệch chuẩn ")+juce::String(metrics.stdDb,2)
   +juce::String::fromUTF8("dB | sau sân khấu ")+juce::String(metrics.rearDb,1)
   +juce::String::fromUTF8("dB | đồng pha tâm ")+juce::String(metrics.coherenceCenter,2)
   +juce::String::fromUTF8(" | mic ")+juce::String(metrics.micDb,1)+juce::String::fromUTF8("dB tại MicX/MicFront=audDist")+" | c="+juce::String(mn::speedOfSound(cfg.tempC),1)+"m/s\n";
  if(compare&&hasA)
   s+=juce::String::fromUTF8("So A: ±3dB ")+juce::String(metricsA.pctWithin3,1)
     +"->"+juce::String(metrics.pctWithin3,1)+"% | std "
     +juce::String(metricsA.stdDb,2)+"->"+juce::String(metrics.stdDb,2)
     +juce::String::fromUTF8("dB | sau ")+juce::String(metricsA.rearDb,1)
     +"->"+juce::String(metrics.rearDb,1)+"dB\n";
  if(subMapClampedFields>0)
   s+=juce::String::fromUTF8("Đã kẹp ")+juce::String(subMapClampedFields)
    +juce::String::fromUTF8(" ô ngoài vùng về khoảng hợp lệ: x/y ±30m, z 0–12m, delay 0–40ms, gain −12..+6dB.\n");
  s+=juce::String::fromUTF8(
   "Đảo=cực ngược, Stack R=phải (không tick=L). Mô hình điểm nguồn; nhập tay DSP rồi kiểm chứng TF.");
  info.setText(s,juce::dontSendNotification);
  if(getWidth()>0&&getHeight()>0)resized();} // info doi dai -> chia lai, chua info truoc
 void exportText(bool csv){
  applyEditors();refreshInfo();
  juce::String cfgError;
  if(!mn::subMapConfigValid(cfg,&cfgError)){
   info.setText(juce::String::fromUTF8("Chưa xuất: cấu hình SubMap không hợp lệ: ")+cfgError,juce::dontSendNotification);return;}
  auto txt=csv?mn::subMapExportCsv(cfg):mn::subMapReport(cfg,metrics);
  juce::SystemClipboard::copyTextToClipboard(txt);
  launchSaveText(exportChooser,csv?"submap.csv":"submap-bao-cao.txt",csv?".csv":".txt",txt,info,juce::String::fromUTF8(" và sao chép. Chỉ nhập tay DSP, kiểm chứng TF sau nhập."));}
 void exportPng(){
  applyEditors();refreshInfo();
  juce::String cfgError;
  if(!mn::subMapConfigValid(cfg,&cfgError)){
   info.setText(juce::String::fromUTF8("Chưa xuất PNG: cấu hình SubMap không hợp lệ: ")+cfgError,juce::dontSendNotification);return;}
  juce::Image img(juce::Image::RGB,900,650,true);
  juce::Graphics g(img);g.fillAll(juce::Colours::black);
  double x0,x1,y0,y1;int nx=90,ny=60;
  auto hm=mn::subHeatmap(cfg,nx,ny,x0,x1,y0,y1);
  for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
   g.setColour(SubMapCanvas::heatColour(hm[(size_t)j*nx+i]-metrics.medianDb));
   g.fillRect(i*10,650-(j+1)*10,11,11);}
  g.setColour(juce::Colours::white);g.setFont(juce::FontOptions("Segoe UI",16.0f,juce::Font::bold));
  g.drawText("SubMap "+juce::String((int)cfg.subs.size())+" sub "
   +juce::String(cfg.freq,0)+"Hz "+juce::String::fromUTF8("trong ±3dB ")
   +juce::String(metrics.pctWithin3,1)+"%",10,8,880,24,juce::Justification::centredLeft);
  exportChooser=std::make_shared<juce::FileChooser>(juce::String::fromUTF8("Chọn nơi lưu PNG"),juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("submap.png"),"*.png");
  juce::Component::SafePointer<juce::Label> safe(&info);
  exportChooser->launchAsync(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::warnAboutOverwriting,
   [safe,img,chooser=exportChooser](const juce::FileChooser& fc){auto f=fc.getResult();(void)chooser;
    if(f==juce::File()){if(safe)safe->setText(juce::String::fromUTF8("Chưa xuất PNG"),juce::dontSendNotification);return;}
    if(!f.hasFileExtension(".png"))f=f.withFileExtension(".png");
    auto tmp=f.getSiblingFile(f.getFileName()+".tmp");tmp.deleteFile();
    bool ok=false;{juce::FileOutputStream out(tmp);juce::PNGImageFormat png;ok=out.openedOk()&&png.writeImageToStream(img,out);out.flush();ok=ok&&out.getStatus().wasOk();}
    if(ok){auto old=f.getSiblingFile(f.getFileName()+".old");old.deleteFile();if(f.existsAsFile())f.moveFileTo(old);ok=tmp.moveFileTo(f);if(ok)old.deleteFile();else if(old.existsAsFile())old.moveFileTo(f);}
    if(!ok)tmp.deleteFile();
    if(safe)safe->setText(ok?juce::String::fromUTF8("Đã xuất PNG ")+f.getFullPathName():juce::String::fromUTF8("Xuất PNG lỗi, giữ file cũ"),juce::dontSendNotification);});}
 void resized()override{
  auto a=getLocalBounds().reduced(8);
  int rowH=a.getHeight()<420?26:(a.getHeight()<520?30:38); // run140
  int labH=a.getHeight()<420?14:16;
  if(a.getWidth()<760){
   layoutRow(a.removeFromTop(labH),{{&topHead[0],1},{&topHead[1],2},{&topHead[2],2},{&topHead[3],1},{&topHead[4],1}});
   layoutRow(a.removeFromTop(rowH),{{&countBox,1},{&layoutBox,2},{&spacingEd,2},{&freqEd,1},{&tempEd,1}});
   layoutRow(a.removeFromTop(labH),{{&topHead[5],2},{&topHead[6],2},{&topHead[7],2}});
   layoutRow(a.removeFromTop(rowH),{{&audWEd,2},{&audDEd,2},{&audDistEd,2},{&layoutBtn,2}});
  }else{
   layoutRow(a.removeFromTop(labH),{{&topHead[0],9},{&topHead[1],15},{&topHead[2],12},
    {&topHead[3],10},{&topHead[4],10},{&topHead[5],12},{&topHead[6],12},{&topHead[7],12}});
   layoutRow(a.removeFromTop(rowH),{{&countBox,9},{&layoutBox,15},{&spacingEd,12},
    {&freqEd,10},{&tempEd,10},{&audWEd,12},{&audDEd,12},{&audDistEd,12},{&layoutBtn,14}});
  }
  if(a.getWidth()<760){
   layoutRow(a.removeFromTop(rowH),{{&arcBtn,2},{&objectiveBox,3},{&optBtn,2},{&heatBtn,2},{&polarBtn,1},{&view3dBtn,1}});
   layoutRow(a.removeFromTop(rowH),{{&savePresetBtn,2},{&loadPresetBtn,2},{&compareBtn,2},{&csvBtn,2},{&reportBtn,2},{&pngBtn,2},{&closeBtn,2}});
  }else{
   layoutRow(a.removeFromTop(rowH),{{&arcBtn,11},{&objectiveBox,17},{&optBtn,14},
    {&heatBtn,10},{&polarBtn,8},{&view3dBtn,6},{&savePresetBtn,11},
    {&loadPresetBtn,11},{&compareBtn,12}});
   layoutRow(a.removeFromTop(rowH),{{&csvBtn,11},{&reportBtn,13},{&pngBtn,11},{&closeBtn,10}});
  }
  layoutRow(a.removeFromTop(rowH),{{&lrTgl,6},{&totalLab,14},{&micXEd,10},
    {&animTgl,11},{&fcEd,10},{&wallTgl,15},{&wallDistEd,10}});
  auto body=a;
  int canvasW=juce::jlimit(190,520,body.getWidth()*42/100); // run142 right rong hon, checkbox khong cat
  canvas.setBounds(body.removeFromLeft(canvasW));
  auto right=body;
  // run140: chi hien hang sub dang dung (4 mac dinh), info du cho day
  int nRows=juce::jlimit(2,16,(int)cfg.subs.size());
  int stackH=nRows>4?20:24; // run142 o Stack khong cat doc
  // Chua info TRUOC theo so dong that (uoc luong xuong dong theo be
  // ngang cot phai, font 15/12.5) roi moi chia bang/stack; info
  // khong con nhan phan con lai bi cat day o DPI150.
  const float infoFontPt=getHeight()<420?12.5f:15.0f;
  const int infoLineH=(int)std::lround(infoFontPt*1.3f);
  const int charsPerLine=juce::jmax(24,right.getWidth()*2/(int)infoFontPt);
  int infoLines=0;
  for(auto&ln:juce::StringArray::fromLines(info.getText()))
   infoLines+=juce::jmax(1,(ln.length()+charsPerLine-1)/charsPerLine);
  const int infoH=juce::jmax(2*infoLineH+4,infoLines*infoLineH+4);
  // Info duoc GIU CHO that truoc: bang chi chia phan con lai sau info,
  // sr khong con san 14 de an vao info khi hop thap/16 hang. Hop co
  // kich thuoc keo nho nhat de sr>=14 o 16 hang (xem bang layout
  // trong RA-MAIN-SUA-5-DIEM.md); man hinh nho hon thi hang sub thap
  // lai nhung info khong bi cat/bien mat.
  if(auto*d=findParentComponentOfClass<juce::DialogWindow>())
   d->setResizeLimits(780,620,10000,10000);
  int sr=juce::jmax(1,juce::jmin(30,(right.getHeight()-18-18-2*stackH-infoH)/nRows));
  layoutRow(right.removeFromTop(18),{{&subHead[0],10},{&subHead[1],10},{&subHead[2],10},
   {&subHead[3],10},{&subHead[4],10},{&subHead[5],7},{&subHead[6],9}});
  for(int i=0;i<16;++i){
   bool vis=i<nRows;
   for(auto*e:{&xEd[i],&yEd[i],&zEd[i],&delayEd[i],&gainEd[i]})e->setVisible(vis);
   polTgl[i].setVisible(vis);stackTgl[i].setVisible(vis);
   if(!vis)continue;
   auto r=right.removeFromTop(sr);
   layoutRow(r,{{&xEd[i],10},{&yEd[i],10},{&zEd[i],10},{&delayEd[i],10},
                {&gainEd[i],10},{&polTgl[i],7},{&stackTgl[i],9}});}
  layoutRow(right.removeFromTop(18),{{&stackHead[0],2},{&stackHead[1],2},{&stackHead[2],2}});
  for(int i=0;i<2;++i){
   auto r=right.removeFromTop(stackH);
   layoutRow(r,{{&stackDelayEd[i],2},{&stackGainEd[i],2},{&stackPolTgl[i],2}});}
  info.setFont(juce::FontOptions("Segoe UI",infoFontPt,juce::Font::plain));
  info.setBounds(right.removeFromTop(juce::jmin(infoH,right.getHeight()))); // infoH da tru truoc khi chia bang: con du cho that
 }
};
// --- Hop Giao Thoa Giai doan 8: luot do Full/Sub/Total, 4 vi tri mic,
// Auto Phase uu tien delay nho, Auto X-over slope, preset/bao cao,
// chong hu tu chay ngoai hop. Chi de xuat nhap tay DSP, khong tu
// mute/ghi DSP/cat audio. ---
struct AlignGraph final:juce::Component{
 mn::AlignResult* r=nullptr;
 mn::SmartSumResult* smart=nullptr; // Predicted Sum A/B
 std::vector<double> manHz,manDb; // Tong mo phong chinh tay v0638 (hong dut)
 double bandLo=0,bandHi=0;                 // dai da chon (0 = chua chon)
 std::function<void(double,double)> onBandSelected;
 std::function<void()> onCreateAvg,onClearBand,onRemoveVirtual;
 double dragStartHz=0,dragCurHz=0; bool dragging=false;
 bool demoData=false; // chi anh demo CI: ghi ro du lieu mau tren do thi
 // Do thi bao tron 20-20000 Hz: keo chon dai bat ky, khong khoa
 // trong vung giao 40-250 Hz.
 double viewLo()const{return 20.0;}
 double viewHi()const{return 20000.0;}
 double xToHz(float x)const{
  auto a=getLocalBounds().toFloat();
  double f=juce::jlimit(0.0f,1.0f,(x-a.getX()-38.0f)
                         /juce::jmax(1.0f,a.getWidth()-46.0f));
  return viewLo()*std::pow(viewHi()/viewLo(),(double)f);}
 void mouseDown(const juce::MouseEvent& e)override{
  if(e.mods.isPopupMenu()){
   juce::PopupMenu m;
   auto U=[](const char*t){return juce::String::fromUTF8(t);};
   m.addItem(1,U("Chọn vết và tạo đường AVG…"));
   m.addItem(2,U("Bỏ chọn dải tần"));
   m.addItem(3,U("Bỏ áp dụng ảo"));
   m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
    [this](int id){
     if(id==1&&onCreateAvg)onCreateAvg();
     if(id==2&&onClearBand)onClearBand();
     if(id==3&&onRemoveVirtual)onRemoveVirtual();});
   return;}
  dragging=true;dragStartHz=dragCurHz=xToHz((float)e.x);repaint();}
 void mouseDrag(const juce::MouseEvent& e)override{
  if(!dragging)return;dragCurHz=xToHz((float)e.x);repaint();}
 void mouseUp(const juce::MouseEvent& e)override{
  if(!dragging)return;dragging=false;dragCurHz=xToHz((float)e.x);
  double lo=std::min(dragStartHz,dragCurHz),hi=std::max(dragStartHz,dragCurHz);
  if(hi>lo*1.08&&onBandSelected)onBandSelected(lo,hi);
  repaint();}
 void paint(juce::Graphics& g)override{
  auto a=getLocalBounds().toFloat();g.fillAll(juce::Colours::black);
  g.setColour(juce::Colours::white);g.drawRect(a,1.0f);
  bool hasR=r&&r->valid;
  bool hasS=smart&&smart->valid&&!smart->gridHz.empty();
  bool hasSmartAB=hasS&&mn::smartSumReliable(*smart)
    &&smart->predictedADb.size()==smart->gridHz.size()
    &&smart->predictedBDb.size()==smart->gridHz.size();
  if(!hasR&&!hasS){g.drawText(juce::String::fromUTF8(
    "Giữ lượt Full và Sub (tự tắt loa còn lại ở DSP) rồi bấm Phân tích Giao Thoa"),
    getLocalBounds(),juce::Justification::centred);return;}
  const double lo=viewLo(),hi=viewHi();
  // Chua truc trai/duoi de nhan dB/deg/Hz khong de duong cong.
  auto plot=a.reduced(38.0f,0.0f).withTrimmedTop(68.0f).withTrimmedBottom(20.0f);
  plot.setX(a.getX()+38.0f);plot.setWidth(a.getWidth()-46.0f);
  auto X=[&](double hz){return plot.getX()+plot.getWidth()*(float)
    (std::log(juce::jlimit(lo,hi,hz)/lo)/std::log(hi/lo));};
  // Hai khung: Magnitude tren 62%, Phase/DeltaPhase duoi 38%.
  auto magA=plot.withHeight(plot.getHeight()*0.62f);
  auto phA=plot.withTop(magA.getBottom()).withHeight(plot.getHeight()*0.38f);
  auto Y=[&](double db){return magA.getY()+magA.getHeight()*(float)
    ((12.0-juce::jlimit(-24.0,12.0,db))/36.0);};
  auto YP=[&](double deg){return phA.getY()+phA.getHeight()*(float)
    ((180.0-juce::jlimit(-180.0,180.0,deg))/360.0);};
  // Dai da chon / dang keo: nen vang mo + vien.
  double selLo=dragging?std::min(dragStartHz,dragCurHz):bandLo;
  double selHi=dragging?std::max(dragStartHz,dragCurHz):bandHi;
  if(selHi>selLo&&selLo>0){
   g.setColour(juce::Colours::yellow.withAlpha(0.16f));
   g.fillRect(X(selLo),plot.getY(),X(selHi)-X(selLo),plot.getHeight());
   g.setColour(juce::Colours::yellow);
   g.drawVerticalLine((int)X(selLo),plot.getY(),plot.getBottom());
   g.drawVerticalLine((int)X(selHi),plot.getY(),plot.getBottom());}
  g.setColour(juce::Colours::darkgrey);
  for(double db:{12.0,0.0,-12.0,-24.0})
   g.drawHorizontalLine((int)Y(db),plot.getX(),plot.getRight());
  for(double deg:{180.0,90.0,0.0,-90.0,-180.0})
   g.drawHorizontalLine((int)YP(deg),plot.getX(),plot.getRight());
  g.drawHorizontalLine((int)magA.getBottom(),plot.getX(),plot.getRight());
  g.drawRect(plot,1.0f);
  auto line=[&](const std::vector<double>& v,juce::Colour c,float w,
                const std::function<float(double)>& yy,bool dashed=false){
   juce::Path p;bool started=false;
   for(size_t i=0;i<r->gridHz.size()&&i<v.size();++i){
    auto pt=juce::Point<float>(X(r->gridHz[i]),yy(v[i]));
    if(!started){p.startNewSubPath(pt);started=true;}else p.lineTo(pt);}
   g.setColour(c);
   if(dashed){const float dashes[2]={6.0f,4.0f};
    juce::PathStrokeType(w).createDashedStroke(p,p,dashes,2);}
   g.strokePath(p,juce::PathStrokeType(w));};
  if(hasR){
   line(r->fullDb,juce::Colours::white,1.6f,Y);
   line(r->subDb,juce::Colours::orange,1.6f,Y);
   // Khi co Smart Sum, Tong hien tai/xem truoc ve tu tap mic phan
   // biet da gop; khong ve Tong truoc/sau cua rieng mic dang xem.
   if(!hasS){
    line(r->totalBeforeDb,juce::Colours::grey,1.2f,Y);
    line(r->totalAfterDb,juce::Colours::limegreen,2.0f,Y);}
   line(r->phaseBeforeGridDeg,juce::Colours::grey,1.4f,YP);
   line(r->phaseAfterGridDeg,juce::Colours::cyan,2.0f,YP,true);}
  if(hasS){ // Tong hien tai/A/B + DeltaPhase: doc lap slider/ap ao
   auto sline=[&](const std::vector<double>& v,juce::Colour c,
                  const std::function<float(double)>& yy,bool dashed){
    juce::Path path;bool started=false;
    for(size_t i=0;i<smart->gridHz.size()&&i<v.size();++i){
     auto pt=juce::Point<float>(X(smart->gridHz[i]),yy(v[i]));
     if(!started){path.startNewSubPath(pt);started=true;}else path.lineTo(pt);}
    g.setColour(c);
    if(dashed){const float dashes[2]={7.0f,4.0f};
     juce::PathStrokeType(1.8f).createDashedStroke(path,path,dashes,2);}
    g.strokePath(path,juce::PathStrokeType(1.8f));};
   sline(smart->predictedCurrentDb,juce::Colours::white,Y,true);
   sline(smart->predictedPreviewDb,juce::Colours::limegreen,Y,false);
   if(hasSmartAB){
    sline(smart->predictedADb,juce::Colours::magenta,Y,false);
    sline(smart->predictedBDb,juce::Colours::yellow,Y,true);}
   // DeltaPhase 0..180 do ve tren thang Phase (duong cam).
   sline(smart->deltaPhaseDeg,juce::Colours::orange,YP,false);}
  if(manHz.size()>=2&&manHz.size()==manDb.size()){
   juce::Path path;bool started=false;
   for(size_t i=0;i<manHz.size();++i){
    auto pt=juce::Point<float>(X(manHz[i]),Y(manDb[i]));
    if(!started){path.startNewSubPath(pt);started=true;}else path.lineTo(pt);}
   g.setColour(juce::Colour(0xffff69b4));
   const float dashes[2]={7.0f,4.0f};
   juce::PathStrokeType(2.0f).createDashedStroke(path,path,dashes,2);
   g.strokePath(path,juce::PathStrokeType(2.0f));}
  g.setColour(juce::Colours::yellow);
  double crossHz=hasS?smart->crossoverHz:(hasR?r->crossoverHz:0);
  if(crossHz>0)g.drawVerticalLine((int)X(crossHz),plot.getY(),plot.getBottom());
  // Legend chip co mau/net mau that, tu xuong dong theo be rong:
  // khong de len duong cong, khong chong chu o DPI100/125/150.
  {
   struct LegendItem{juce::String text;juce::Colour colour;bool dashed;};
   auto U=[](const char*t){return juce::String::fromUTF8(t);};
   std::vector<LegendItem> items;
   if(demoData)items.push_back({U("DỮ LIỆU MẪU — không phải đo thật"),juce::Colours::yellow,false});
   if(hasR){
    items.push_back({U("Vết 1"),juce::Colours::white,false});
    items.push_back({U("Vết 2"),juce::Colours::orange,false});
    if(!hasS){
     items.push_back({U("Tổng trước"),juce::Colours::grey,false});
     items.push_back({U("Tổng xem trước"),juce::Colours::limegreen,false});}
    items.push_back({U("Phase trước"),juce::Colours::grey,false});
    items.push_back({U("Phase sau áp ảo"),juce::Colours::cyan,true});
   }
   if(hasS){
    items.push_back({U("Tổng hiện tại"),juce::Colours::white,true});
    items.push_back({U("Tổng xem trước"),juce::Colours::limegreen,false});
    if(hasSmartAB){
     items.push_back({U("Smart A"),juce::Colours::magenta,false});
     items.push_back({U("Smart B"),juce::Colours::yellow,true});}
    items.push_back({U("ΔPhase hiện tại"),juce::Colours::orange,false});
   }
   items.push_back({U("Kéo chọn dải"),juce::Colours::yellow,false});
   juce::Font legendFont(juce::FontOptions("Segoe UI",9.5f,juce::Font::bold));
   g.setFont(legendFont);
   float lx=a.getX()+4.0f,ly=a.getY()+2.0f;
   const float rowH=17.0f;
   for(auto&it:items){
    float textW=juce::GlyphArrangement::getStringWidth(legendFont,it.text);
    float chipW=24.0f+textW+10.0f;
    if(lx+chipW>a.getRight()-4.0f&&lx>a.getX()+4.0f){
     lx=a.getX()+4.0f;ly+=rowH;
     if(ly+rowH>a.getY()+68.0f)break;
    }
    g.setColour(it.colour);
    float lineY=ly+rowH*0.5f;
    if(it.dashed){
     for(float dx=0;dx<18.0f;dx+=7.0f)
      g.drawLine(lx+dx,lineY,lx+juce::jmin(18.0f,dx+4.0f),lineY,2.0f);
    }else g.drawLine(lx,lineY,lx+18.0f,lineY,2.0f);
    g.setColour(juce::Colours::white);
    g.drawText(it.text,juce::Rectangle<float>(lx+22.0f,ly,textW+2.0f,rowH),
               juce::Justification::centredLeft);
    lx+=chipW;
   }
  }
  g.setFont(juce::FontOptions("Segoe UI",12.0f,juce::Font::plain));
  g.setColour(juce::Colours::white);
  for(double db:{12.0,0.0,-12.0,-24.0})
   g.drawText(juce::String(db,0),juce::Rectangle<int>(
     2,(int)Y(db)-8,34,16),juce::Justification::centredRight);
  for(double deg:{180.0,0.0,-180.0})
   g.drawText(juce::String(deg,0)+juce::String::fromUTF8("°"),
     juce::Rectangle<int>(2,(int)YP(deg)-8,34,16),
     juce::Justification::centredRight);
  if(getHeight()>=88)for(double hz:{20.0,50.0,100.0,200.0,500.0,1000.0,2000.0,5000.0,10000.0,20000.0}){
   juce::String lab=hz>=1000?juce::String(hz/1000.0,0)+"k":juce::String(hz,0);
   if(hz==20000)lab="20k";
   g.drawText(lab,juce::Rectangle<int>((int)X(hz)-24,
     getHeight()-19,48,16),juce::Justification::centred);}
 }
};
struct GiaoThoaDialog final:juce::Component{
 std::vector<mn::AlignTrace> traces;
 // CI277 stage5: trang thai preset dung chung cua MainComponent.
 mn::PresetFileState* presetState=nullptr;
 std::function<bool()> deviceOkFn;
 std::function<mn::TFFrame()> liveTf;
 std::function<std::vector<mn::FeedbackMark>()> marksFn;
 mn::AlignPosition positions[4];
 int curPos=0;
 mn::AlignConfig cfg;
 mn::AlignSessionResult session;
 mn::AlignResult preview;
 mn::XoverResult xover; bool hasXover=false;
 mn::SmartSumResult smart; bool hasSmart=false;
 int smartApplied=0; // 0 chua, 1=A giu cuc, 2=B dao cuc
 juce::ComboBox posBox,fullBox,subBox,totalBox,slopeBox,modeBox,sub3Box,mid3Box,top3Box; std::uint64_t selectedTraceIds[3]{0,0,0}; int selectedTraceOrdinals[3]{-1,-1,-1};
 juce::TextButton xover3Btn,copy3Btn; juce::String last3Text;
 juce::TextButton holdFullBtn,holdSubBtn,holdTotalBtn,analyzeBtn,xoverBtn,
   applyOptBtn,saveBtn,loadBtn,reportBtn,notchBtn,gbfBtn,closeBtn,
   clearVirtualBtn,restoreBtn,undoBtn,copyDelayBtn,verifyBtn,avgBtn,bandApplyBtn,
   smartBtn,applyABtn,applyBBtn,copyABtn,copyBBtn;
 juce::ToggleButton invertTgl;
 juce::Slider delaySlider;
 juce::TextEditor tempEd,bandLoEd,bandHiEd,dspTopEd,dspSubEd,manTopEd,manSubEd;
 juce::ToggleButton manTgl;
 juce::Label tempLab,delayLab,bandLab,cardLab,smartLab;
 juce::Label info; std::shared_ptr<juce::FileChooser> exportChooser;
 // Trang thai day du de Restore/Undo (khong ghi DSP): slider, cuc
 // tinh, che do, dai, o chon vet, vi tri mic, nhiet do/slope, trace.
 struct DialogState{
  double delayMs=0;bool invert=false;
  int modeId=1,curPos=0,posId=1,fullId=1,subId=1,totalId=1,slopeId=3;
  juce::String bandLo,bandHi,temp;
  mn::AlignConfig cfg;
  mn::AlignPosition positions[4];
  std::vector<mn::AlignTrace> traces;
  std::vector<int> avgSelected;
  mn::SmartSumResult smart; bool hasSmart=false; int smartApplied=0;
  bool virtualApplied=false;
  double committedDelayMs=0; bool committedInvert=false;
  bool hasCommitted=false;
  bool hasRestorePoint=false;
  std::shared_ptr<DialogState> restoreSnapshot;
  mn::XoverResult xover; bool hasXover=false;
  mn::AlignSessionResult session;
  mn::AlignResult preview;
 };
 std::vector<DialogState> undoStack;
 DialogState restorePoint; bool hasRestorePoint=false;
 bool virtualApplied=false; // da ap ao toi uu/A/B, Restore giu goc
 DialogState lastState; bool hasLastState=false;
 // Delay DA CHOT de Copy/kiem chung: toi uu tu phan tich gan nhat,
 // doc lap slider xem truoc.
 double committedDelayMs=0; bool committedInvert=false;
 bool hasCommitted=false;
 std::vector<int> avgSelected; // chi so trace da tick cho AVG
 AlignGraph graph;
 static std::uint64_t traceIdentity(const mn::AlignTrace&tr){
  std::uint64_t h=14695981039346656037ull;auto mix=[&](std::uint64_t v){h^=v;h*=1099511628211ull;};
  for(const char* s=tr.name.toRawUTF8();*s;++s)mix((std::uint8_t)*s);
  auto mixVec=[&](const std::vector<double>&v){mix(v.size());for(double d:v){std::uint64_t u;std::memcpy(&u,&d,8);mix(u);}};
  mixVec(tr.frame.centerHz);mixVec(tr.frame.magDb);mixVec(tr.frame.phaseDeg);mixVec(tr.frame.coherence);return h?h:1;}
 void reloadTraceSelectors(){
  juce::ComboBox* boxes[3]={&sub3Box,&mid3Box,&top3Box};
  std::vector<std::uint64_t> ids;ids.reserve(traces.size());
  for(auto&tr:traces)ids.push_back(traceIdentity(tr));
  for(int k=0;k<3;++k){auto*b=boxes[k];b->clear(juce::dontSendNotification);
   b->addItem(juce::String::fromUTF8("(chọn trace)"),1);
   for(size_t i=0;i<traces.size();++i)
    b->addItem(traces[i].name+" #"+juce::String((int)i+1),(int)i+2);
   int reloadIdx=traceReloadIndex(ids,selectedTraceIds[k],
                                  selectedTraceOrdinals[k]);
   b->setSelectedId(reloadIdx>=0?reloadIdx+2:1,
                    juce::dontSendNotification);
   b->onChange=[this,k,b]{int sel=b->getSelectedId();
    if(sel>=2&&sel-2<(int)traces.size()){
     std::vector<std::uint64_t> cur;cur.reserve(traces.size());
     for(auto&tr:traces)cur.push_back(traceIdentity(tr));
     selectedTraceIds[k]=cur[(size_t)sel-2];
     selectedTraceOrdinals[k]=traceOrdinalOf(cur,sel-2);}
    else{selectedTraceIds[k]=0;selectedTraceOrdinals[k]=-1;}};}}
 GiaoThoaDialog(std::vector<mn::AlignTrace> t,
                std::function<mn::TFFrame()> live,
                std::function<std::vector<mn::FeedbackMark>()> marks,
                mn::PresetFileState* presetStateIn=nullptr,
                std::function<bool()> deviceOkIn={})
   :traces(std::move(t)),presetState(presetStateIn),
    deviceOkFn(std::move(deviceOkIn)),
    liveTf(std::move(live)),marksFn(std::move(marks)){
  auto U=[](const char*s){return juce::String::fromUTF8(s);};
  for(int i=0;i<4;++i)positions[i].name=U("Vị trí ")+juce::String(i+1);
  for(int i=0;i<4;++i)posBox.addItem(U("Vị trí mic ")+juce::String(i+1),i+1);
  posBox.setSelectedId(1,juce::dontSendNotification);
  auto fillBox=[&](juce::ComboBox& b,juce::String label){
   b.addItem(label,1);
   for(size_t i=0;i<traces.size();++i)b.addItem(traces[i].name,(int)i+2);
   b.setSelectedId(1,juce::dontSendNotification);};
  fillBox(fullBox,juce::String::fromUTF8("Full: chọn trace Capture"));
  fillBox(subBox,juce::String::fromUTF8("Sub: chọn trace Capture"));
  fillBox(totalBox,juce::String::fromUTF8("Tổng: chọn trace Capture (kiểm chứng)"));
  slopeBox.addItemList({"Slope 12 dB/oct","Slope 18 dB/oct","Slope 24 dB/oct",
                        "Slope 36 dB/oct","Slope 48 dB/oct"},1);
  slopeBox.setSelectedId(3,juce::dontSendNotification);
  modeBox.addItem(U("Full–Sub tự tìm điểm giao"),1);
  modeBox.addItem(U("Hai vết TF bất kỳ (dải chọn tay)"),2);
  modeBox.setSelectedId(1,juce::dontSendNotification);
  bandLoEd.setText("80",juce::dontSendNotification);
  bandHiEd.setText("160",juce::dontSendNotification);
  bandLoEd.setTextToShowWhenEmpty(U("Thấp (Hz)"),juce::Colours::grey);
  bandHiEd.setTextToShowWhenEmpty(U("Cao (Hz)"),juce::Colours::grey);
  numLabel(bandLab,U("Dải căn (Hz)"));
  bandApplyBtn.setButtonText(U("Áp dải"));
  clearVirtualBtn.setButtonText(U("Bỏ áp dụng ảo"));
  restoreBtn.setButtonText("Restore");
  undoBtn.setButtonText("Undo");
  copyDelayBtn.setButtonText(U("Copy delay tối ưu"));
  verifyBtn.setButtonText(U("Kiểm chứng sau nhập DSP"));
  avgBtn.setButtonText(U("Chọn vết tạo AVG…"));
  smartBtn.setButtonText("Predicted / Smart Sum");
  applyABtn.setButtonText(U("Áp ảo A giữ cực"));
  applyBBtn.setButtonText(U("Áp ảo B đảo cực"));
  copyABtn.setButtonText("Copy A");
  copyBBtn.setButtonText("Copy B");
  copyDelayBtn.setEnabled(false);
  copyABtn.setEnabled(false);copyBBtn.setEnabled(false);
  applyABtn.setEnabled(false);applyBBtn.setEnabled(false);
  smartLab.setJustificationType(juce::Justification::topLeft); // CI210: xuong dong, khong cat chu mep phai
  smartLab.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::bold));
  smartLab.setMinimumHorizontalScale(0.75f);
  smartLab.setText(U("Smart Sum: bấm Predicted / Smart Sum để xem A/B"),
    juce::dontSendNotification);
  cardLab.setJustificationType(juce::Justification::topLeft); // CI210: xuong dong, khong cat chu mep phai
  cardLab.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::bold));
  cardLab.setMinimumHorizontalScale(0.75f);
  cardLab.setText(U("Thẻ kết quả: phân tích để xem delay/cực tính/Match/độ tin cậy/SUM"),
    juce::dontSendNotification);
  holdFullBtn.setButtonText(U("Đo/Giữ Full trực tiếp"));
  holdSubBtn.setButtonText(U("Đo/Giữ Sub trực tiếp"));
  holdTotalBtn.setButtonText(U("Đo/Giữ Tổng trực tiếp"));
  analyzeBtn.setButtonText(U("Phân tích + Auto Phase"));
  xoverBtn.setButtonText(U("Auto X-over"));
  xover3Btn.setButtonText(U("Tính X-over 3-way"));
  copy3Btn.setButtonText(U("Copy 3-way"));
  for(auto*b:{&sub3Box,&mid3Box,&top3Box})addAndMakeVisible(*b);
  reloadTraceSelectors(); // mo dialog: nap selector theo identity da chon
  addAndMakeVisible(xover3Btn);addAndMakeVisible(copy3Btn);
  xover3Btn.onClick=[this]{info.setText(runXover3(),juce::dontSendNotification);};
  copy3Btn.onClick=[this]{if(xover3CopyAllowed(last3Text))juce::SystemClipboard::copyTextToClipboard(last3Text);};
  applyOptBtn.setButtonText(U("Áp delay tối ưu xem trước"));
  saveBtn.setButtonText(U("Lưu preset"));
  loadBtn.setButtonText(U("Nạp preset"));
  reportBtn.setButtonText(U("Xuất báo cáo"));
  notchBtn.setButtonText(U("Xuất notch chống hú"));gbfBtn.setButtonText("Gain Before Feedback");
  gbfBtn.onClick=[this]{auto*aw=new juce::AlertWindow("Gain Before Feedback",juce::String::fromUTF8("Nhập gain bắt đầu hú trước và sau notch (dB)"),juce::MessageBoxIconType::QuestionIcon);aw->addTextEditor("before",{},juce::String::fromUTF8("Trước notch (dB):"));aw->addTextEditor("after",{},juce::String::fromUTF8("Sau notch (dB):"));aw->addButton(juce::String::fromUTF8("Tính"),1);aw->addButton(juce::String::fromUTF8("Hủy"),0);juce::Component::SafePointer<GiaoThoaDialog> safe(this);aw->enterModalState(true,juce::ModalCallbackFunction::create([safe,aw](int r){if(r==1&&safe){auto parse=[](juce::String s,double&v){s=s.trim().replace(",",".");if(s.isEmpty()||s.containsOnly("0123456789+-.")==false)return false;int dots=0,digits=0;for(int i=0;i<s.length();++i){auto c=s[i];if(c=='.')++dots;else if(c>='0'&&c<='9')++digits;else if((c=='+'||c=='-')&&i!=0)return false;}if(dots>1||digits==0)return false;v=s.getDoubleValue();return std::isfinite(v);};double b=0,a=0;bool ok=false;juce::String txt;if(parse(aw->getTextEditorContents("before"),b)&&parse(aw->getTextEditorContents("after"),a))txt=gainBeforeFeedbackText(b,a,ok);safe->info.setText(ok?txt:juce::String::fromUTF8("Gain Before Feedback: nhập sai hoặc ngoài khoảng -60 đến 60 dB, chưa chốt số"),juce::dontSendNotification);if(ok){juce::SystemClipboard::copyTextToClipboard(txt);runtimeLog(txt);}}delete aw;}),false);};
  closeBtn.setButtonText(U("Đóng"));
  invertTgl.setButtonText(U("Đảo cực Sub (xem trước)"));
  delaySlider.setRange(-20.0,20.0,0.01);
  delaySlider.setValue(0.0,juce::dontSendNotification);
  delaySlider.setTextBoxStyle(juce::Slider::TextBoxRight,false,80,22);
  tempEd.setText("25",juce::dontSendNotification);
  tempEd.setTextToShowWhenEmpty(U("Nhiệt độ (°C)"),juce::Colours::grey);
  dspTopEd.setTextToShowWhenEmpty(U("DSP Full: mã,Fc (vd 24,100)"),juce::Colours::grey);
  dspSubEd.setTextToShowWhenEmpty(U("DSP Sub: mã,Fc (vd 24,100)"),juce::Colours::grey);
  addAndMakeVisible(dspTopEd);addAndMakeVisible(dspSubEd);
  manTopEd.setTextToShowWhenEmpty(U("Chỉnh tay Full HPF mã,Fc"),juce::Colours::grey);
  manSubEd.setTextToShowWhenEmpty(U("Chỉnh tay Sub LPF mã,Fc"),juce::Colours::grey);
  manTgl.setButtonText(U("Bật chỉnh tay X-over"));
  addAndMakeVisible(manTopEd);addAndMakeVisible(manSubEd);addAndMakeVisible(manTgl);
  numLabel(tempLab,U("Nhiệt độ (°C)"));numLabel(delayLab,U("Delay Sub (ms)"));
  addAndMakeVisible(tempLab);addAndMakeVisible(delayLab);
  delaySlider.setTextValueSuffix(" ms");
  for(auto*c:{(juce::Component*)&posBox,(juce::Component*)&fullBox,
      (juce::Component*)&subBox,(juce::Component*)&totalBox,
      (juce::Component*)&slopeBox,(juce::Component*)&holdFullBtn,
      (juce::Component*)&holdSubBtn,(juce::Component*)&holdTotalBtn,
      (juce::Component*)&analyzeBtn,(juce::Component*)&xoverBtn,
      (juce::Component*)&applyOptBtn,(juce::Component*)&saveBtn,
      (juce::Component*)&loadBtn,(juce::Component*)&reportBtn,
      (juce::Component*)&notchBtn,(juce::Component*)&gbfBtn,(juce::Component*)&closeBtn,
      (juce::Component*)&invertTgl,(juce::Component*)&delaySlider,
      (juce::Component*)&tempEd,(juce::Component*)&info,
      (juce::Component*)&modeBox,(juce::Component*)&bandLab,
      (juce::Component*)&bandLoEd,(juce::Component*)&bandHiEd,
      (juce::Component*)&bandApplyBtn,(juce::Component*)&clearVirtualBtn,
      (juce::Component*)&restoreBtn,(juce::Component*)&undoBtn,
      (juce::Component*)&copyDelayBtn,(juce::Component*)&verifyBtn,
      (juce::Component*)&avgBtn,(juce::Component*)&cardLab,
      (juce::Component*)&smartBtn,(juce::Component*)&applyABtn,
      (juce::Component*)&applyBBtn,(juce::Component*)&copyABtn,
      (juce::Component*)&copyBBtn,(juce::Component*)&smartLab,
      (juce::Component*)&graph})addAndMakeVisible(c);
  info.setJustificationType(juce::Justification::topLeft);
  info.setFont(juce::FontOptions("Segoe UI",15.0f,juce::Font::plain));
  posBox.onChange=[this]{pushUndo();applyBoxes();curPos=selId(posBox,1,8,1)-1;syncBoxes();rememberState();};
  for(auto* b:{&fullBox,&subBox,&totalBox,&slopeBox})
   b->onChange=[this]{pushUndo();applyBoxes();previewCurrent();rememberState();};
  auto hold=[this](int which){
   auto fr=liveTf?liveTf():mn::TFFrame();
   auto U=[](const char*s){return juce::String::fromUTF8(s);};
   if(!fr.valid){info.setText(U("Chưa có TF trực tiếp hợp lệ: chạy engine, phát Pink, chờ Coherence ổn rồi Giữ."),
     juce::dontSendNotification);return;}
   pushUndo();
   auto& p=positions[curPos];
   juce::String nm=(which==0?"Full":(which==1?"Sub":U("Tổng")))
     +U(" trực tiếp vị trí ")+juce::String(curPos+1);
   if(which==0){p.full={nm,fr};p.hasFull=true;fullBox.setSelectedId(1,juce::dontSendNotification);}
   if(which==1){p.sub={nm,fr};p.hasSub=true;subBox.setSelectedId(1,juce::dontSendNotification);}
   if(which==2){p.total={nm,fr};p.hasTotal=true;totalBox.setSelectedId(1,juce::dontSendNotification);}
   info.setText(U("Đã giữ ")+nm+U(". Phần mềm không tự mute: tự tắt loa còn lại ở DSP khi đo từng loa."),
     juce::dontSendNotification);};
  holdFullBtn.onClick=[hold]{hold(0);};
  holdSubBtn.onClick=[hold]{hold(1);};
  holdTotalBtn.onClick=[hold]{hold(2);};
  analyzeBtn.onClick=[this]{analyze();};
  xoverBtn.onClick=[this]{runXover();};
  manTgl.onClick=[this]{runXover();};
  manTopEd.onTextChange=[this]{if(manTgl.getToggleState())runXover();};
  manSubEd.onTextChange=[this]{if(manTgl.getToggleState())runXover();};
  applyOptBtn.onClick=[this]{
   auto U=[](const char*t){return juce::String::fromUTF8(t);};
   if(!autoPhaseApplyAllowed(session.valid,session.consensus.confidencePct)){
    info.setText(autoPhaseBlockedText(
      session.valid?session.consensus.confidencePct:0.0,false),
      juce::dontSendNotification);return;}
   // Restore point = trang thai truoc khi ap toi uu (phan biet voi
   // Bo ap dung ao = ve 0/khong dao, giu nguyen dai/vet da chon).
   if(!virtualApplied){restorePoint=captureState();hasRestorePoint=true;}
   virtualApplied=true;
   committedDelayMs=session.consensus.addedDelaySubMs;
   committedInvert=session.consensus.invertSub;hasCommitted=true;
   setVirtual(committedDelayMs,committedInvert,true);};
  delaySlider.onDragStart=[this]{pushUndo();};
  delaySlider.onDragEnd=[this]{rememberState();};
  delaySlider.onValueChange=[this]{previewCurrent();};
  invertTgl.onClick=[this]{pushUndo();previewCurrent();rememberState();};
  modeBox.onChange=[this]{pushUndo();syncMode();analyze();};
  bandApplyBtn.onClick=[this]{applyBandFromEditors();};
  bandLoEd.onReturnKey=[this]{applyBandFromEditors();};
  bandHiEd.onReturnKey=[this]{applyBandFromEditors();};
  clearVirtualBtn.onClick=[this]{smartApplied=0;virtualApplied=false;hasRestorePoint=false;setVirtual(0.0,false,true);};
  restoreBtn.onClick=[this]{
   auto U=[](const char*t){return juce::String::fromUTF8(t);};
   if(smartSumRestoreAction(hasRestorePoint)==0){
    info.setText(U("Restore: chưa có điểm khôi phục. Bấm Phân tích hoặc Áp delay tối ưu trước; Bỏ áp dụng ảo là về 0/không đảo."),
      juce::dontSendNotification);return;}
   pushUndo();applyState(restorePoint);
   info.setText(U("Restore: đã về trạng thái gốc trước mọi áp dụng ảo (slider/cực tính/dải/vết). Bỏ áp dụng ảo chỉ về 0/giữ cực, Undo lùi một thao tác."),
     juce::dontSendNotification);};
  undoBtn.onClick=[this]{
   if(undoStack.empty())return;
   auto st=undoStack.back();undoStack.pop_back();
   applyState(st);};
  copyDelayBtn.onClick=[this]{
   auto U=[](const char*t){return juce::String::fromUTF8(t);};
   if(!session.valid||!hasCommitted){
    info.setText(U("Chưa có delay tối ưu đã chốt để copy. Bấm Phân tích trước."),
      juce::dontSendNotification);return;}
   auto& c=session.consensus;
   if(!autoPhaseApplyAllowed(true,c.confidencePct)){
    info.setText(autoPhaseBlockedText(c.confidencePct,true),
      juce::dontSendNotification);return;}
   juce::String txt=U("Delay tối ưu ")+c.speakerToDelay+" "
     +juce::String(c.delayMs,2)+" ms = "
     +juce::String(c.delayMetres,3)+" m"
     +(c.invertSub?U(", đảo cực vết 2"):U(", giữ cực tính"))
     +U(" (dải ")+juce::String(c.bandLowHz,0)+"-"
     +juce::String(c.bandHighHz,0)+U(" Hz, Match ")
     +juce::String(c.optimalMatchAfterPct,0)+"% )";
   juce::SystemClipboard::copyTextToClipboard(txt);
   info.setText(U("Đã copy delay TỐI ƯU (không phải slider xem trước ")
     +juce::String(delaySlider.getValue(),2)+U(" ms): ")+txt
     +U(". Nhập tay vào đúng kênh DSP rồi đo lại Tổng để kiểm chứng."),
     juce::dontSendNotification);};
  verifyBtn.onClick=[this]{verifyAfterDsp();};
  smartBtn.onClick=[this]{runSmartSum();};
  applyABtn.onClick=[this]{applySmart(false);};
  applyBBtn.onClick=[this]{applySmart(true);};
  copyABtn.onClick=[this]{copySmart(false);};
  copyBBtn.onClick=[this]{copySmart(true);};
  avgBtn.onClick=[this]{showAvgPicker();};
  graph.onBandSelected=[this](double lo,double hi){
   pushUndo();
   bandLoEd.setText(juce::String(lo,0),juce::dontSendNotification);
   bandHiEd.setText(juce::String(hi,0),juce::dontSendNotification);
   modeBox.setSelectedId(2,juce::dontSendNotification);
   applyBandFromEditors(false);};
  graph.onCreateAvg=[this]{showAvgPicker();};
  graph.onClearBand=[this]{
   pushUndo();
   modeBox.setSelectedId(1,juce::dontSendNotification);syncMode();analyze();};
  graph.onRemoveVirtual=[this]{smartApplied=0;virtualApplied=false;hasRestorePoint=false;setVirtual(0.0,false,true);};
  saveBtn.onClick=[this]{
   applyBoxes();readCfg();
   std::vector<mn::AlignPosition> all(positions,positions+4);
   auto f=appDataFile("giaothoa-preset.txt");
   bool ok=writeAtomicText(f,mn::alignSessionSerialize(all,cfg));
   if(ok&&presetState)presetState->path=mn::resolvePresetPath(
    f.getParentDirectory().getFullPathName(),f.getFileName());
   info.setText(ok?juce::String::fromUTF8("Đã lưu preset ")+f.getFullPathName():juce::String::fromUTF8("Lưu preset lỗi"),
     juce::dontSendNotification);};
  loadBtn.onClick=[this]{
   // Neo duong dan tuong doi vao thu muc du lieu du an nhu
   // SubMap; nap loi/thiet bi loi giu nguyen preset dang mo.
   auto anchored=juce::File(mn::resolvePresetPath(
    appDataFile("giaothoa-preset.txt").getParentDirectory()
     .getFullPathName(),"giaothoa-preset.txt"));
   auto f=anchored.existsAsFile()?anchored
                                 :appDataOrLegacy("giaothoa-preset.txt");
   std::vector<mn::AlignPosition> all;
   auto loadedCfg=cfg; // preset loi khong ghi de cau hinh dang mo
   const bool loadOk=f.existsAsFile()
    &&mn::alignSessionParse(f.loadFileAsString(),all,loadedCfg);
   const bool deviceOk=!deviceOkFn||deviceOkFn();
   if(loadOk&&presetState&&!presetState->loadPreset(
       f.getParentDirectory().getFullPathName(),
       f.getFullPathName(),true,deviceOk)){
    info.setText(juce::String::fromUTF8(
     "Thiết bị đang lỗi — giữ nguyên preset đang mở, chưa nạp preset mới"),
     juce::dontSendNotification);return;}
   if(!loadOk){
    if(presetState)presetState->loadPreset(
     f.getParentDirectory().getFullPathName(),
     f.getFullPathName(),false,deviceOk); // loi: giu duong dan cu
    info.setText(juce::String::fromUTF8("Không nạp được giaothoa-preset.txt"),
      juce::dontSendNotification);return;}
   cfg=loadedCfg;
   for(int i=0;i<4;++i)positions[i]=i<(int)all.size()?all[(size_t)i]:mn::AlignPosition();
   tempEd.setText(juce::String(cfg.tempC,1),juce::dontSendNotification);
   bandLoEd.setText(juce::String(cfg.bandLowHz,0),juce::dontSendNotification);
   bandHiEd.setText(juce::String(cfg.bandHighHz,0),juce::dontSendNotification);
   modeBox.setSelectedId(cfg.customBand?2:1,juce::dontSendNotification);
   syncBoxes();syncMode();analyze();};
  reportBtn.onClick=[this]{
   analyze();
   runSmartSum(false);
   auto txt=mn::alignReport(session,cfg,hasXover?&xover:nullptr,
                             marksFn?marksFn():std::vector<mn::FeedbackMark>(),
                             hasSmart?&smart:nullptr);
   juce::SystemClipboard::copyTextToClipboard(txt);
   launchSaveText(exportChooser,"giaothoa-bao-cao.txt",".txt",txt,info,juce::String::fromUTF8(" và sao chép. Chỉ nhập tay DSP, đo lại Tổng sau nhập."));};
  notchBtn.onClick=[this]{
   auto marks=marksFn?marksFn():std::vector<mn::FeedbackMark>();
   auto txt=mn::feedbackNotchCsv(marks);
   juce::SystemClipboard::copyTextToClipboard(txt);
   launchSaveText(exportChooser,"chong-hu-notch.csv",".csv",txt,info,juce::String::fromUTF8(" — chống hú hiện ")+juce::String((int)marks.size())+juce::String::fromUTF8(" notch. Không tự cắt audio/ghi DSP."));};
  closeBtn.onClick=[this]{
   if(auto*d=findParentComponentOfClass<juce::DialogWindow>())d->exitModalState(0);};
  info.setText(U("Lượt đo: tự tắt Sub ở DSP, Đo/Giữ Full; tự tắt Full, Đo/Giữ Sub; mở cả hai, Đo/Giữ Tổng kiểm chứng. "
                 "Lặp tối đa 4 vị trí mic. Hoặc chọn trace Capture đã chụp. "
                 "Chống hú tự chạy khi cột RTA nhảy; chỉ đỉnh hẹp bền đạt -18 dB (khung cố định 1/12 Oct Z, không đổi theo Oct/A-C/Avg hiển thị) mới báo đỏ Hz trên RTA/Spectrograph; dưới -18 dB hoặc tiếng rộng không tạo/gia hạn dấu; dấu đỏ giữ nguyên Hz 3 giây sau khi đỉnh tụt/mất rồi mới tắt, không cần bật/tắt. "
                 "Mọi đề xuất chỉ nhập tay DSP."),
    juce::dontSendNotification);
  {auto fs=fitDialogSize(1120,740);setSize(fs.x,fs.y);}
  rememberState();
 }
 void readCfg(){
  cfg.tempC=clampFinite(-10.0,50.0,tempEd.getText().getDoubleValue());
  const int slopes[5]={12,18,24,36,48};
  cfg.slopeDbOct=slopes[juce::jlimit(0,4,slopeBox.getSelectedId()-1)];
  cfg.customBand=modeBox.getSelectedId()==2;
  double lo=bandLoEd.getText().getDoubleValue();
  double hi=bandHiEd.getText().getDoubleValue();
  if(std::isfinite(lo)&&std::isfinite(hi)&&lo>=20&&hi<=20000&&hi>lo*1.05){cfg.bandLowHz=lo;cfg.bandHighHz=hi;}
  auto& p=positions[curPos];
  cfg.trace1Name=p.hasFull?p.full.name:juce::String("Full");
  cfg.trace2Name=p.hasSub?p.sub.name:juce::String("Sub");}
 void syncMode(){
  bool any=modeBox.getSelectedId()==2;
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  holdFullBtn.setButtonText(any?U("Đo/Giữ Vết 1 trực tiếp"):U("Đo/Giữ Full trực tiếp"));
  holdSubBtn.setButtonText(any?U("Đo/Giữ Vết 2 trực tiếp"):U("Đo/Giữ Sub trực tiếp"));
  invertTgl.setButtonText(any?U("Đảo cực Vết 2 (xem trước)"):U("Đảo cực Sub (xem trước)"));
  graph.bandLo=any?cfg.bandLowHz:0;graph.bandHi=any?cfg.bandHighHz:0;
  graph.repaint();}
 void sanitizeAvgSelection(){
  std::vector<int> clean;
  for(int idx:avgSelected){
   if(idx<0||idx>=(int)traces.size())continue;
   bool duplicate=false;
   for(int kept:clean)
    if(kept==idx||mn::sameAlignTraceContent(traces[(size_t)idx],traces[(size_t)kept]))
     duplicate=true;
   if(!duplicate&&clean.size()<4)clean.push_back(idx);
  }
  avgSelected=clean;}
 DialogState captureState(){
  DialogState st;
  st.delayMs=delaySlider.getValue();st.invert=invertTgl.getToggleState();
  st.modeId=selId(modeBox,1,2,1);st.curPos=curPos;
  st.posId=selId(posBox,1,8,1);st.fullId=juce::jmax(1,fullBox.getSelectedId());
  st.subId=juce::jmax(1,subBox.getSelectedId());st.totalId=juce::jmax(1,totalBox.getSelectedId());
  st.slopeId=selId(slopeBox,1,5,1);
  st.bandLo=bandLoEd.getText();st.bandHi=bandHiEd.getText();
  st.temp=tempEd.getText();st.cfg=cfg;
  for(int i=0;i<4;++i)st.positions[i]=positions[i];
  sanitizeAvgSelection();
  st.traces=traces;st.avgSelected=avgSelected;
  st.smart=smart;st.hasSmart=hasSmart;st.smartApplied=smartApplied;
  st.virtualApplied=virtualApplied;
  st.committedDelayMs=committedDelayMs;st.committedInvert=committedInvert;
  st.hasCommitted=hasCommitted;st.hasRestorePoint=hasRestorePoint;
  if(hasRestorePoint)
   st.restoreSnapshot=std::make_shared<DialogState>(restorePoint);
  st.xover=xover;st.hasXover=hasXover;
  st.session=session;st.preview=preview;
  return st;}
 void rememberState(){lastState=captureState();hasLastState=true;}
 void pushUndo(){
  // Day trang thai truoc thay doi: uu tien lastState (truoc thao tac
  // vua xay ra nhu doi combo/toggle), khong thi chup hien tai.
  undoStack.push_back(hasLastState?lastState:captureState());
  if(undoStack.size()>32)undoStack.erase(undoStack.begin());}
 void applyState(const DialogState& st){
  cfg=st.cfg;curPos=juce::jlimit(0,3,st.curPos);
  for(int i=0;i<4;++i)positions[i]=st.positions[i];
  traces=st.traces;avgSelected=st.avgSelected;sanitizeAvgSelection();
  smart=st.smart;hasSmart=st.hasSmart;smartApplied=st.smartApplied;
  virtualApplied=st.virtualApplied;
  committedDelayMs=st.committedDelayMs;committedInvert=st.committedInvert;
  hasCommitted=st.hasCommitted;hasRestorePoint=st.hasRestorePoint;
  if(st.restoreSnapshot)restorePoint=*st.restoreSnapshot;
  xover=st.xover;hasXover=st.hasXover;
  session=st.session;preview=st.preview;
  // Dung lai danh sach trace trong 3 o chon theo traces da khoi phuc.
  for(auto* b:{&fullBox,&subBox,&totalBox}){
   auto label=b->getItemText(0);b->clear(juce::dontSendNotification);
   b->addItem(label,1);
   for(size_t i=0;i<traces.size();++i)b->addItem(traces[i].name,(int)i+2);}
  reloadTraceSelectors(); // danh sach trace doi sau Undo/preset
  posBox.setSelectedId(st.posId,juce::dontSendNotification);
  modeBox.setSelectedId(st.modeId,juce::dontSendNotification);
  fullBox.setSelectedId(st.fullId,juce::dontSendNotification);
  subBox.setSelectedId(st.subId,juce::dontSendNotification);
  totalBox.setSelectedId(st.totalId,juce::dontSendNotification);
  slopeBox.setSelectedId(st.slopeId,juce::dontSendNotification);
  bandLoEd.setText(st.bandLo,juce::dontSendNotification);
  bandHiEd.setText(st.bandHi,juce::dontSendNotification);
  tempEd.setText(st.temp,juce::dontSendNotification);
  delaySlider.setValue(st.delayMs,juce::dontSendNotification);
  invertTgl.setToggleState(st.invert,juce::dontSendNotification);
  syncMode();
  // Khoi phuc dung snapshot ke ca co ap ao/khuyen nghi/tin cay trong
  // smart, committed, restore point va xover; khong phan tich lai
  // lam ghi de cac co trang thai vua Undo.
  graph.r=preview.valid?&preview:nullptr;
  graph.smart=hasSmart&&smart.valid?&smart:nullptr;
  graph.bandLo=cfg.customBand?cfg.bandLowHz:0;
  graph.bandHi=cfg.customBand?cfg.bandHighHz:0;
  graph.repaint();updateCard();rememberState();}
 void setVirtual(double delayMs,bool invert,bool record){
  if(record)pushUndo();
  delaySlider.setValue(delayMs,juce::dontSendNotification);
  invertTgl.setToggleState(invert,juce::dontSendNotification);
  previewCurrent();rememberState();}
 void applyBandFromEditors(bool record=true){
  double lo=bandLoEd.getText().getDoubleValue();
  double hi=bandHiEd.getText().getDoubleValue();
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  if(!std::isfinite(lo)||!std::isfinite(hi)||lo<20||hi<=lo*1.05||hi>20000){
   info.setText(U("Dải căn chưa hợp lệ: nhập thấp/cao Hz, cao lớn hơn thấp rõ ràng (20-20000 Hz)."),
     juce::dontSendNotification);return;}
  if(record)pushUndo();
  cfg.bandLowHz=lo;cfg.bandHighHz=hi;
  modeBox.setSelectedId(2,juce::dontSendNotification);
  syncMode();analyze();}
 void updateCard(){
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  if(!preview.valid){
   copyDelayBtn.setEnabled(false);
   cardLab.setText(U("Thẻ kết quả: chưa đủ hai vết để phân tích"),juce::dontSendNotification);
   updateSmartLab();return;}
  auto& r=preview;
  // Hai phan tach ro: TOI UU CHUNG (khop Copy/kiem chung, ke ca
  // nhieu vi tri mic) va XEM TRUOC slider o vi tri dang xem.
  const auto& o=session.valid?session.consensus:r;
  copyDelayBtn.setEnabled(hasCommitted
   &&autoPhaseApplyAllowed(session.valid,o.confidencePct));
  applyOptBtn.setEnabled(autoPhaseApplyAllowed(session.valid,o.confidencePct));
  cardLab.setText(U("Tối ưu chung: Delay ")+o.speakerToDelay+" "+juce::String(o.delayMs,2)
   +" ms = "+juce::String(o.delayMetres,3)+" m | "
   +(o.invertSub?U("Đảo cực vết 2"):U("Giữ cực tính"))
   +U(" | Lệch pha ")+juce::String(o.phaseBeforeDeg,0)+U("°→")
   +juce::String(o.optimalPhaseAfterDeg,0)+U("° | Match ")
   +juce::String(o.matchBeforePct,0)+"%→"+juce::String(o.optimalMatchAfterPct,0)
   +U("% | Tin cậy ")+juce::String(o.confidencePct,0)
   +U("% (cần ≥35% mới chốt/Copy/áp ảo")
   +(o.confidencePct>=35.0?U(" — đạt"):U(" — CHƯA ĐẠT, chặn chốt/Copy/áp ảo"))
   +U(") | SUM ")+(o.optimalSumGainDb>=0?"+":"")+juce::String(o.optimalSumGainDb,1)
   +U(" dB\nXem trước slider: ")+juce::String(r.previewDelayMs,2)
   +U(" ms ")+(r.previewInvert?U("đảo cực"):U("giữ cực"))
   +U(" | Match ")+juce::String(r.previewMatchAfterPct,0)
   +U("% | SUM ")+(r.previewSumGainDb>=0?"+":"")
   +juce::String(r.previewSumGainDb,1)+" dB",
   juce::dontSendNotification);
  updateSmartLab();}
 void updateSmartLab(){
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  bool reliable=hasSmart&&mn::smartSumReliable(smart);
  copyABtn.setEnabled(reliable);copyBBtn.setEnabled(reliable);
  applyABtn.setEnabled(reliable);applyBBtn.setEnabled(reliable);
  if(!hasSmart){
   smartLab.setText(U("Smart Sum: bấm Predicted / Smart Sum để xem A/B"),
     juce::dontSendNotification);return;}
  if(!smart.valid){
   smartLab.setText(U("Smart Sum: A/B bị chặn — ")
     +(smart.error.isNotEmpty()?smart.error
       :U("thiếu dữ liệu/Coherence yếu/vùng giao không tin cậy"))
     +U("\nCoherence ")+juce::String(smart.meanCoherencePct,0)
     +U("% (cần ≥50%) | Độ phủ ")+juce::String(smart.coveragePct,0)
     +U("% (cần ≥50%) | Tin cậy ")+juce::String(smart.confidencePct,0)
     +U("% (cần ≥35%) | Vùng giao ")
     +juce::String(smart.bandLowHz,0)+"-"+juce::String(smart.bandHighHz,0)+" Hz"
     +U("\nA/B: không tạo/hiện delay giả, chặn chốt/Copy/áp ảo | Không khuyến nghị"),
     juce::dontSendNotification);return;}
  auto cand=[&](const char* n,const mn::SmartSumCandidate& c){
   return juce::String(n)+" delay "+c.speakerToDelay+" "
    +juce::String(c.delayMs,2)+" ms | "
    +(c.invertSub?U("Đảo cực"):U("Giữ cực"))
    +" | Match "+juce::String(c.matchPct,0)
    +U("% | RMS ΔPhase ")+juce::String(c.rmsPhaseDeg,0)
    +U("° | SUM ")+(c.sumGainDb>=0?"+":"")
    +juce::String(c.sumGainDb,1)+U(" dB | Tin cậy ")
    +juce::String(c.confidencePct,0)+"%";};
  smartLab.setText(U("Predicted Sum ")+smart.verdictText
   +U(" | Vùng giao ")+juce::String(smart.bandLowHz,0)+"-"
   +juce::String(smart.bandHighHz,0)+" Hz ("
   +(smart.autoBand?U("tự nhận"):U("chọn tay"))
   +U(") | Mic ")+juce::String(smart.positionsUsed)+"/4"
   +(smart.duplicatesIgnored?U(" bỏ trùng ")+juce::String(smart.duplicatesIgnored):juce::String())
   +(smart.overLimitIgnored?U(" bỏ vượt 4 ")+juce::String(smart.overLimitIgnored):juce::String())
   +(smart.autoBand?U(" | Sàn magnitude ")+juce::String(smart.autoBandFloorDb,0)+U(" dB"):juce::String())
   +U("\nCoherence ")+juce::String(smart.meanCoherencePct,0)
   +U("% (≥50%) | Độ phủ ")+juce::String(smart.coveragePct,0)
   +U("% (≥50%) | Tin cậy ")+juce::String(smart.confidencePct,0)
   +U("% (≥35%) | Hiện tại Match ")+juce::String(smart.currentMatchPct,0)
   +U("% RMS ΔPhase ")+juce::String(smart.currentRmsPhaseDeg,0)+U("°\n")
   +(reliable&&smart.keepPolarity.valid?cand("A",smart.keepPolarity)
                              :U("A: bị chặn, không tạo/hiện delay giả, chặn Copy/áp ảo"))+"\n"
   +(reliable&&smart.invertSub.valid?cand("B",smart.invertSub)
                           :U("B: bị chặn, không tạo/hiện delay giả, chặn Copy/áp ảo"))
   +(reliable
      ?U(" | Khuyến nghị ")+(smart.recommendInvert?"B":"A")
      :U(" | Không khuyến nghị: Coherence chưa đủ"))
   +(smartApplied?U(" | Đang áp ảo ")+(smartApplied==2?"B":"A"):juce::String()),
   juce::dontSendNotification);}
 void runSmartSum(bool announce=true,bool remember=true){
  applyBoxes();readCfg();
  std::vector<mn::AlignPosition> all(positions,positions+4);
  smart=mn::analyzeSmartSum(all,cfg,delaySlider.getValue(),
                            invertTgl.getToggleState());
  hasSmart=true; // da phan tich ke ca khi A/B bi chan, de the/bao cao noi ro
  std::vector<int> fullFlags,subFlags;
  for(auto&pos:all){fullFlags.push_back(pos.hasFull?1:0);
   subFlags.push_back(pos.hasSub?1:0);}
  if(smartSumUsablePositions(fullFlags,subFlags)==0
     ||!mn::smartSumReliable(smart))smartApplied=0;
  graph.smart=smart.valid&&!smart.gridHz.empty()?&smart:nullptr;
  if(announce){
   auto U=[](const char*t){return juce::String::fromUTF8(t);};
   if(!smart.valid)info.setText(smart.error,juce::dontSendNotification);
   else info.setText(U("Predicted/Smart Sum: ")+smart.verdictText
     +U(", vùng giao ")+juce::String(smart.bandLowHz,0)+"-"
     +juce::String(smart.bandHighHz,0)+" Hz ("
     +(smart.autoBand?U("tự nhận theo magnitude + Coherence")
                    :U("dải chọn tay"))
     +(mn::smartSumReliable(smart)
        ?U("). Áp ảo A/B để xem đường Tổng dự đoán, Copy A/B để nhập tay DSP.")
        :U("). A/B bị chặn, không tạo/hiện delay giả; chặn Copy/áp ảo vì thiếu dữ liệu/Coherence/độ phủ/tin cậy chưa đủ; đo lại hoặc chọn dải khác.")),
     juce::dontSendNotification);}
  graph.repaint();updateSmartLab();if(remember)rememberState();}
 void copySmart(bool invert){
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  if(!hasSmart)runSmartSum(false);
  auto txt=mn::smartSumCopyText(smart,invert);
  if(txt.isEmpty()){
   info.setText(U("Chặn Copy Smart Sum ")+(invert?"B":"A")
     +U(": không có delay A/B để copy. ")
     +(smart.error.isNotEmpty()?smart.error+U(" "):juce::String())
     +U("Coherence ")+juce::String(smart.meanCoherencePct,0)
     +U("%, phủ ")+juce::String(smart.coveragePct,0)
     +U("%, tin cậy ")+juce::String(smart.confidencePct,0)
     +U("% (cần ≥50%/≥50%/≥35%) hoặc chưa đủ hai vết. Đo lại/chọn dải khác."),
     juce::dontSendNotification);return;}
  juce::SystemClipboard::copyTextToClipboard(txt);
  info.setText(U("Đã copy ")+txt
    +U(" (độc lập slider ")+juce::String(delaySlider.getValue(),2)
    +U(" ms và trạng thái áp ảo). Nhập tay đúng kênh DSP rồi đo lại Tổng."),
    juce::dontSendNotification);}
 void applySmart(bool invert){
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  if(!hasSmart)runSmartSum(false);
  if(smartSumApplyAction(mn::smartSumReliable(smart),invert)==0){
   info.setText(U("Chặn áp ảo Smart Sum, không có phương án A/B: ")
     +(smart.error.isNotEmpty()?smart.error+U(" "):juce::String())
     +U("Coherence trung bình ")
     +juce::String(smart.meanCoherencePct,0)+U("%, độ phủ ")
     +juce::String(smart.coveragePct,0)
     +U("% (cần ≥50%/≥50%). Đo lại hoặc chọn dải khác."),
     juce::dontSendNotification);return;}
  if(!virtualApplied){restorePoint=captureState();hasRestorePoint=true;}
  virtualApplied=true;
  auto& c=invert?smart.invertSub:smart.keepPolarity;
  smartApplied=smartSumApplyAction(true,invert);
  committedDelayMs=c.addedDelaySubMs;committedInvert=c.invertSub;
  hasCommitted=true;
  setVirtual(c.addedDelaySubMs,c.invertSub,true);
  info.setText(U("Đang áp dụng ảo Smart Sum ")+(invert?"B (đảo cực)":"A (giữ cực)")
   +U(": delay ")+c.speakerToDelay+" "+juce::String(c.delayMs,2)
   +U(" ms, Match ")+juce::String(c.matchPct,0)+U("%, SUM ")
   +(c.sumGainDb>=0?"+":"")+juce::String(c.sumGainDb,1)
   +U(" dB. Restore về gốc trước mọi áp ảo, Bỏ áp dụng ảo về 0, Copy A/B độc lập slider để nhập DSP."),
   juce::dontSendNotification);
  updateSmartLab();}
 void showAvgPicker(){
  sanitizeAvgSelection();
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  if(traces.empty()){
   info.setText(U("Tạo AVG: chưa có trace Capture nào. Chụp TF trước rồi chọn vết để gom AVG."),
     juce::dontSendNotification);return;}
  juce::PopupMenu m;
  m.addSectionHeader(U("Tick tối đa 4 vết phân biệt đưa vào AVG (trùng nội dung bị chặn)"));
  for(size_t i=0;i<traces.size();++i){
   bool ticked=std::find(avgSelected.begin(),avgSelected.end(),(int)i)
                !=avgSelected.end();
   m.addItem((int)i+1,traces[i].name,true,ticked);}
  m.addSeparator();
  m.addItem(10001,U("Tạo đường AVG từ vết đã tick"),
            avgSelected.size()>=2);
  m.addItem(10002,U("Bỏ tick tất cả"),!avgSelected.empty());
  m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&avgBtn),
   [this](int id){sanitizeAvgSelection();
    if(id>=1&&id<=(int)traces.size()){
     int idx=id-1;
     auto it=std::find(avgSelected.begin(),avgSelected.end(),idx);
     if(it!=avgSelected.end())avgSelected.erase(it);
     else {
      bool duplicate=false;
      for(int kept:avgSelected)
       if(kept>=0&&kept<(int)traces.size()&&mn::sameAlignTraceContent(traces[(size_t)idx],traces[(size_t)kept]))
        duplicate=true;
      auto U2=[](const char*t){return juce::String::fromUTF8(t);};
      if(duplicate)
       info.setText(U2("AVG chặn vết trùng nội dung với vết đã tick, chọn vết phân biệt khác."),
         juce::dontSendNotification);
      else if(avgSelected.size()<4)avgSelected.push_back(idx);
      else info.setText(U2("AVG tối đa 4 vết phân biệt, bỏ tick một vết trước."),
         juce::dontSendNotification);
     }
     rememberState();showAvgPicker();return;}
    if(id==10001)createAvg();
    if(id==10002){avgSelected.clear();rememberState();}});}
 void createAvg(){
  sanitizeAvgSelection();
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  std::vector<mn::AlignTrace> src;juce::StringArray names;
  for(int idx:avgSelected){
   if(src.size()>=4)break;
   src.push_back(traces[(size_t)idx]);
   names.add(traces[(size_t)idx].name);}
  if(src.size()<2){
   info.setText(U("Tạo AVG: tick ít nhất 2 vết phân biệt trong menu Chọn vết tạo AVG."),
     juce::dontSendNotification);return;}
  pushUndo();
  auto avg=mn::averageAlignTraces(src,U("AVG (")+names.joinIntoString(" + ")+")");
  if(!avg.frame.valid){
   info.setText(U("Tạo AVG chưa được: các vết đã tick trùng nội dung hoặc không chồng dải đo. Tick vết phân biệt khác."),
     juce::dontSendNotification);return;}
  traces.push_back(avg);
  for(auto* b:{&fullBox,&subBox,&totalBox})
   b->addItem(avg.name,(int)traces.size()+1);
  reloadTraceSelectors(); // danh sach trace doi khi them AVG
  info.setText(U("Đã tạo đường ")+avg.name
   +U(" từ vết đã tick: ")+names.joinIntoString(", ")
   +U(". Chọn nó ở ô Vết 1/Vết 2/Tổng để căn hoặc kiểm chứng."),
   juce::dontSendNotification);
  rememberState();}
 void verifyAfterDsp(){
  applyBoxes();readCfg();
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  auto& p=positions[curPos];
  if(!p.hasTotal){
   info.setText(U("Kiểm chứng: nhập delay tối ưu đã chốt vào DSP xong, mở cả hai loa, Đo/Giữ Tổng trực tiếp (hoặc chọn trace Tổng) rồi bấm lại nút này."),
     juce::dontSendNotification);return;}
  // Phan tich lai de chot delay toi uu hien tai; slider xem truoc
  // khong tham gia kiem chung va khong bi doi.
  std::vector<mn::AlignPosition> all(positions,positions+4);
  session=mn::analyzeAlignSession(all,cfg);
  if(!session.valid){
   info.setText(U("Kiểm chứng chưa đủ dữ liệu: ")+session.error,
     juce::dontSendNotification);return;}
  committedDelayMs=session.consensus.addedDelaySubMs;
  committedInvert=session.consensus.invertSub;hasCommitted=true;
  preview=mn::analyzeAlignment(p,cfg,delaySlider.getValue(),
                                invertTgl.getToggleState(),true);
  graph.r=preview.valid?&preview:nullptr;graph.repaint();updateCard();
  auto& c=session.consensus;
  if(!c.hasMeasuredTotal){
   info.setText(U("Kiểm chứng chưa đủ dữ liệu Tổng trong dải đã chọn."),
     juce::dontSendNotification);return;}
  info.setText(U("KIỂM CHỨNG SAU NHẬP DSP — delay đã chốt ")
   +juce::String(c.verifyDelayMs,2)+U(" ms thêm vào vết 2")
   +(c.verifyInvert?U(", đảo cực vết 2"):U(", giữ cực tính"))
   +U(" (slider xem trước ")+juce::String(delaySlider.getValue(),2)
   +U(" ms không ảnh hưởng) — dải ")
   +juce::String(c.bandLowHz,0)+"-"+juce::String(c.bandHighHz,0)
   +U(" Hz: Tổng thật lệch Tổng dự đoán RMS ")
   +juce::String(c.verifyRmsDb,2)+U(" dB, trung bình ")
   +juce::String(c.verifyMeanDb,2)+U(" dB -> ")
   +(c.verifyPass?U("ĐẠT (RMS ≤1,5 dB, |trung bình| ≤1,0 dB)")
                       :U("CHƯA ĐẠT: kiểm tra lại delay/cực tính/gain/giữ đúng vị trí mic rồi đo lại")),
   juce::dontSendNotification);}
 void applyBoxes(){
  auto& p=positions[curPos];
  auto pick=[&](juce::ComboBox& b,mn::AlignTrace& t,bool& has){
   int idx=autoPhaseTraceIndex(b.getSelectedId(),(int)traces.size());
   if(idx>=0){t=traces[(size_t)idx];has=true;}};
  pick(fullBox,p.full,p.hasFull);
  pick(subBox,p.sub,p.hasSub);
  pick(totalBox,p.total,p.hasTotal);}
 void syncBoxes(){
  fullBox.setSelectedId(1,juce::dontSendNotification);
  subBox.setSelectedId(1,juce::dontSendNotification);
  totalBox.setSelectedId(1,juce::dontSendNotification);}
 void analyze(){
  // Diem Restore: trang thai ngay truoc lan phan tich nay (slider/
  // cuc tinh/dai/vet nguoi dung dang co), khac Bo ap dung ao ve 0.
  if(!virtualApplied){restorePoint=captureState();hasRestorePoint=true;}
  applyBoxes();readCfg();
  if(giaoThoaPickAction(fullBox.getSelectedId(),subBox.getSelectedId(),
                        (int)traces.size())==1){
   session=mn::AlignSessionResult{};
   session.error=juce::String::fromUTF8(
    "Full và Sub đang chọn trùng một trace");
   info.setText(session.error+juce::String::fromUTF8(
    " — chọn hai trace khác nhau cho Full/Sub rồi phân tích lại."),
    juce::dontSendNotification);
   graph.r=nullptr;graph.smart=nullptr;hasSmart=false;smartApplied=0;
   graph.repaint();rememberState();return;}
  std::vector<mn::AlignPosition> all(positions,positions+4);
  session=mn::analyzeAlignSession(all,cfg);
  if(!session.valid){
   info.setText(session.error+juce::String::fromUTF8(
     ". Giữ Full/Sub trực tiếp hoặc chọn trace Capture cho ít nhất 1 vị trí."),
     juce::dontSendNotification);
   graph.r=nullptr;runSmartSum(false,false);graph.repaint();rememberState();return;}
  // Delay yeu (tin cay <35%) khong chot: khong Copy/ap ao, slider
  // giu nguyen de nguoi dung xem thu, khong tu ap delay gia.
  const bool delayReliable=session.consensus.confidencePct>=35.0;
  committedDelayMs=session.consensus.addedDelaySubMs;
  committedInvert=session.consensus.invertSub;hasCommitted=delayReliable;
  smartApplied=0;runSmartSum(false);virtualApplied=delayReliable;
  if(delayReliable){
   delaySlider.setValue(committedDelayMs,juce::dontSendNotification);
   invertTgl.setToggleState(committedInvert,juce::dontSendNotification);}
  syncMode();previewCurrent();rememberState();
  auto marks=marksFn?marksFn():std::vector<mn::FeedbackMark>();
  info.setText(mn::alignReport(session,cfg,hasXover?&xover:nullptr,marks),
    juce::dontSendNotification);}
 void previewCurrent(){
  if(!session.valid)return;
  applyBoxes();readCfg();
  preview=mn::analyzeAlignment(positions[curPos],cfg,delaySlider.getValue(),
                                invertTgl.getToggleState(),true);
  graph.r=preview.valid?&preview:nullptr;
  if(hasSmart)runSmartSum(false,false);
  graph.smart=hasSmart&&smart.valid&&!smart.gridHz.empty()?&smart:nullptr;
  graph.bandLo=cfg.customBand?cfg.bandLowHz:0;
  graph.bandHi=cfg.customBand?cfg.bandHighHz:0;
  graph.repaint();updateCard();}
 juce::String runXover3(){
    reloadTraceSelectors();
    const mn::AlignTrace *tSub=nullptr,*tMid=nullptr,*tTop=nullptr;
    auto pick=[this](juce::ComboBox&b)->const mn::AlignTrace*{
     int idx=autoPhaseTraceIndex(b.getSelectedId(),(int)traces.size());
     return idx>=0?&traces[(size_t)idx]:nullptr;};
    tSub=pick(sub3Box);tMid=pick(mid3Box);tTop=pick(top3Box);
    juce::String t;
    if(!tSub||!tMid||!tTop){
     t=juce::String::fromUTF8("X-over 3-way: chọn đủ 3 trace Sub/Mid/Treble ở 3 ô.");
     last3Text=t;return t;}
    int subIdx3=autoPhaseTraceIndex(sub3Box.getSelectedId(),(int)traces.size());
    int midIdx3=autoPhaseTraceIndex(mid3Box.getSelectedId(),(int)traces.size());
    int topIdx3=autoPhaseTraceIndex(top3Box.getSelectedId(),(int)traces.size());
    if(!xover3SubReady(subIdx3,midIdx3,topIdx3)
       ||!xover3FullReady(topIdx3,subIdx3,midIdx3)){
     t=juce::String::fromUTF8("X-over 3-way: 3 vai phải là 3 trace khác nhau, đang chọn trùng.");
     last3Text=t;return t;}
    {
     std::vector<mn::Xover3Row> rows3;
     const auto&S=tSub->frame;const auto&M=tMid->frame;const auto&T=tTop->frame;
     auto interp=[](const mn::TFFrame&f,double hz,double&mag,double&ph,double&co){
      mag=ph=co=0;if(f.centerHz.size()<2)return false;
      for(size_t i=1;i<f.centerHz.size();++i){
       if(hz<=f.centerHz[i]){
        double f0=f.centerHz[i-1],f1=f.centerHz[i];
        if(f1<=f0||hz<f0)return false;
        double t=std::log(hz/f0)/std::log(f1/f0);
        auto ok=[&](const std::vector<double>&v){return i<v.size()&&i-1<v.size()&&std::isfinite(v[i])&&std::isfinite(v[i-1]);};
        if(!ok(f.magDb)||!ok(f.phaseDeg)||!ok(f.coherence))return false;
        auto L=[&](const std::vector<double>&v){return v[i-1]+(v[i]-v[i-1])*t;};
        mag=L(f.magDb);co=L(f.coherence)*100.0;
        double p0=f.phaseDeg[i-1],p1=f.phaseDeg[i];
        double dp=p1-p0;while(dp>180)dp-=360;while(dp<=-180)dp+=360;
        ph=p0+dp*t;while(ph>180)ph-=360;while(ph<=-180)ph+=360;
        return true;}}
      return false;};
     for(int i=0;i<=240;++i){
      double hz=40.0*std::pow(400.0,i/240.0);
      double sM,sP,sC,mM,mP,mC,tM,tP,tC;
      if(!interp(S,hz,sM,sP,sC)||!interp(M,hz,mM,mP,mC)||!interp(T,hz,tM,tP,tC))continue;
      rows3.push_back({hz,sM,sP,sC,mM,mP,mC,tM,tP,tC});}
     auto opts3=xover3RowsValid(rows3)?mn::xoverOptimize3(rows3)
      :std::vector<mn::Xover3Option>{};
     t=xover3ResultText(opts3);
     if(!opts3.empty()&&!manTgl.getToggleState()){
      auto&o=opts3[0];graph.manHz.clear();graph.manDb.clear();
      for(auto&r:rows3){
       auto ls=mn::xoverFilterResponse(r.f,o.fcLow,o.codeLow,false);
       auto hm=mn::xoverFilterResponse(r.f,o.fcLow,o.codeLow,true);
       auto lm=mn::xoverFilterResponse(r.f,o.fcHigh,o.codeHigh,false);
       auto ht=mn::xoverFilterResponse(r.f,o.fcHigh,o.codeHigh,true);
       double aS=std::pow(10.0,(r.subM+ls.first)/20.0);
       double aM=std::pow(10.0,(r.midM+hm.first+lm.first)/20.0);
       double aT=std::pow(10.0,(r.topM+ht.first)/20.0);
       double pi=3.141592653589793;
       double pS=(r.subP+ls.second)*pi/180.0;
       double pM=(r.midP+hm.second+lm.second)*pi/180.0-2*pi*r.f*o.delayMidMs/1000.0+(o.flipMid?pi:0);
       double pT=(r.topP+ht.second)*pi/180.0-2*pi*r.f*o.delayTopMs/1000.0+(o.flipTop?pi:0);
       double re=aS*std::cos(pS)+aM*std::cos(pM)+aT*std::cos(pT);
       double im=aS*std::sin(pS)+aM*std::sin(pM)+aT*std::sin(pT);
       graph.manHz.push_back(r.f);
       graph.manDb.push_back(20*std::log10(std::max(1e-9,std::sqrt(re*re+im*im))));}
      graph.repaint();}
     if(opts3.empty())t+=juce::String::fromUTF8("\nChưa đủ dữ liệu 3-way.");
     last3Text=t;
    }
    return t;
 }
 void runXover(){
  applyBoxes();readCfg();
  if(giaoThoaPickAction(fullBox.getSelectedId(),subBox.getSelectedId(),
                        (int)traces.size())==1){
   info.setText(juce::String::fromUTF8(
    "Full và Sub đang chọn trùng một trace")
    +juce::String::fromUTF8(
    " — chọn hai trace khác nhau cho Full/Sub rồi phân tích lại."),
    juce::dontSendNotification);return;}
  xover=mn::autoCrossover(positions[curPos],cfg);
  hasXover=xover.valid;
  if(!xover.valid){info.setText(xover.error,juce::dontSendNotification);return;}
  const int slopes[5]={12,18,24,36,48};
  for(int i=0;i<5;++i)if(slopes[i]==xover.slopeDbOct)
   slopeBox.setSelectedId(i+1,juce::dontSendNotification);
  cfg.slopeDbOct=xover.slopeDbOct;
  analyze();
  // X-over mo phong v0632-v0634: quet Fc/slope rieng hai phia,
  // delay/dao cuc tren bands Full/Sub cac vi tri mic da khai.
  std::vector<std::vector<mn::XoverSimRow>> datasets;
  for(auto&pos:positions){if(!pos.hasFull||!pos.hasSub)continue;
   std::vector<mn::XoverSimRow> rows;
   const auto&F=pos.full.frame;const auto&S=pos.sub.frame;
   for(size_t k=0;k<F.centerHz.size()&&k<F.magDb.size()&&k<S.magDb.size()&&k<S.centerHz.size();++k){
    double hz=F.centerHz[k];if(hz<20||hz>20000)continue;
    if(std::abs(S.centerHz[k]-hz)>hz*0.01)continue; // luoi tan Full/Sub phai khop
    if(!std::isfinite(F.magDb[k])||!std::isfinite(S.magDb[k]))continue;
    double fPh=k<F.phaseDeg.size()?F.phaseDeg[k]:0,sPh=k<S.phaseDeg.size()?S.phaseDeg[k]:0;
    double fCoh=k<F.coherence.size()?F.coherence[k]:0,sCoh=k<S.coherence.size()?S.coherence[k]:0;
    if(!std::isfinite(fPh)||!std::isfinite(sPh)||!std::isfinite(fCoh)||!std::isfinite(sCoh))continue;
    rows.push_back({hz,F.magDb[k],fPh,fCoh*100.0,S.magDb[k],sPh,sCoh*100.0});}
   if(rows.size()>=8)datasets.push_back(std::move(rows));}
  if(!datasets.empty()){
   auto parseDsp=[](const juce::String&t,int&code,double&fc){
    auto parts=juce::StringArray::fromTokens(t,",; ",{});
    code=parts.size()>0?parts[0].getIntValue():0;
    {bool known=false;for(int k:{12,24,48,112,118,124,148,212,218,224})known=known||code==k;if(!known)code=0;}
    fc=parts.size()>1?parts[1].getDoubleValue():0;if(!std::isfinite(fc))fc=0;};
   int curTop=0,curSub=0;double curFcTop=0,curFcSub=0;
   parseDsp(dspTopEd.getText(),curTop,curFcTop);
   parseDsp(dspSubEd.getText(),curSub,curFcSub);
   std::vector<std::vector<mn::XoverSimRow>> datasetsOpt;
   for(auto&rows:datasets){std::vector<mn::XoverSimRow> o;
    for(auto&r:rows)if(r.f>=40&&r.f<=250)o.push_back(r);
    if(o.size()>=8)datasetsOpt.push_back(std::move(o));}
   auto opts=mn::xoverOptimize(datasetsOpt,curTop,curFcTop,curSub,curFcSub);
   if(xoverManualAction(manTgl.getToggleState(),0,0,0,0)==0){
    graph.manHz.clear();graph.manDb.clear();graph.repaint();}
   if(manTgl.getToggleState()){
    int mTop=0,mSub=0;double mFcTop=0,mFcSub=0;
    parseDsp(manTopEd.getText(),mTop,mFcTop);
    parseDsp(manSubEd.getText(),mSub,mFcSub);
    juce::String mt=info.getText();
    graph.manHz.clear();graph.manDb.clear();
    if(xoverManualAction(true,mTop,mFcTop,mSub,mFcSub)!=2){
     mt+=juce::String::fromUTF8("\nChỉnh tay X-over: ô mã,Fc chưa hợp lệ (mã LR 12/24/48, Butterworth 112/118/124/148, Bessel 212/218/224; Fc 20–500Hz), chưa mô phỏng.");
    }else{
     double delayMs=opts.empty()?0:opts[0].delayMs;
     int speaker=opts.empty()?1:opts[0].speaker;
     bool flip=!opts.empty()&&opts[0].flip;
     std::vector<std::array<double,3>> rmsPoints;
     bool firstSet=true;
     for(auto&rows:datasets){for(auto&r:rows){
      auto hf=mn::xoverFilterResponse(r.f,mFcTop,mTop,true);
      auto lf=mn::xoverFilterResponse(r.f,mFcSub,mSub,false);
      auto ch=mn::xoverFilterResponse(r.f,curFcTop,curTop,true);
      auto cl=mn::xoverFilterResponse(r.f,curFcSub,curSub,false);
      double a1=std::pow(10.0,(r.topMag-ch.first+hf.first)/20.0);
      double a2=std::pow(10.0,(r.subMag-cl.first+lf.first)/20.0);
      double dph=(r.topPhase-ch.second+hf.second)-(r.subPhase-cl.second+lf.second)
       +(speaker==0?-360.0*r.f*delayMs/1000.0:360.0*r.f*delayMs/1000.0)+(flip?180.0:0.0);
      double amp2=std::max(1e-24,a1*a1+a2*a2+2.0*a1*a2*std::cos(dph*3.141592653589793/180.0));
      double tot=10.0*std::log10(amp2);if(firstSet){graph.manHz.push_back(r.f);graph.manDb.push_back(tot);}double w=std::max(0.02,std::min(r.topCoh,r.subCoh)/100.0);rmsPoints.push_back({r.f,tot,w});}firstSet=false;}
     double rms=xoverManualSimRms(rmsPoints).rmsDb;
     mt+=juce::String::fromUTF8("\nChỉnh tay X-over mô phỏng thật: Full HPF mã ")+juce::String(mTop)
      +" Fc "+juce::String(mFcTop,0)+juce::String::fromUTF8("Hz / Sub LPF mã ")
      +juce::String(mSub)+" Fc "+juce::String(mFcSub,0)
      +juce::String::fromUTF8("Hz, RMS 50–250Hz ")+juce::String(rms,2)
      +juce::String::fromUTF8("dB, delay/đảo cực giữ phương án tốt nhất")
      +(curTop||curSub?juce::String::fromUTF8(", đã trừ DSP hiện tại."):juce::String::fromUTF8(", giả định loa trần."));}
    graph.repaint();info.setText(mt,juce::dontSendNotification);}
   juce::String t=info.getText();
   t+=juce::String::fromUTF8(curTop||curSub?"\nX-over mô phỏng v0634 (đã trừ DSP hiện tại nhập ở ô DSP Full/Sub):":"\nX-over mô phỏng v0634 (chưa nhập DSP hiện tại, giả định loa trần):");
   int rank=1;
   for(auto&o:opts){t+="\n#"+juce::String(rank++)
    +" Full Fc "+juce::String(o.fcTop,0)+"Hz mã "+juce::String(o.codeTop)
    +" / Sub Fc "+juce::String(o.fcSub,0)+"Hz mã "+juce::String(o.codeSub)
    +" delay "+juce::String(o.delayMs,2)+"ms "+(o.speaker==0?"Top":"Sub")
    +(o.flip?juce::String::fromUTF8(" đảo cực"):"")
    +" RMS "+juce::String(o.rmsDb,2)+"dB Coh "+juce::String(o.coh,0)+"%";}
   t+="\n"+runXover3();
   if(opts.empty())t+=juce::String::fromUTF8("\nChưa đủ dữ liệu mô phỏng.");
   info.setText(t,juce::dontSendNotification);
   if(getWidth()>0&&getHeight()>0)resized();}} // info dai ra -> graph nhuong cho
 // Du lieu mau chi de CI chup anh Giao Thoa/Auto Align co the ket
 // qua that (khong ghi settings, khong dung khi mo binh thuong).
 void seedDemoForScreenshot(){
  if(traces.size()<3)return;
  positions[0].full=traces[0];positions[0].hasFull=true;
  positions[0].sub=traces[1];positions[0].hasSub=true;
  positions[0].total=traces[2];positions[0].hasTotal=true;
  fullBox.setSelectedId(2,juce::dontSendNotification);
  subBox.setSelectedId(3,juce::dontSendNotification);
  totalBox.setSelectedId(4,juce::dontSendNotification);
  modeBox.setSelectedId(1,juce::dontSendNotification);
  bandLoEd.setText("50",juce::dontSendNotification);
  bandHiEd.setText("200",juce::dontSendNotification);
  avgSelected={0,1};graph.demoData=true;
  syncMode();analyze();runSmartSum(false,false);updateCard();
  // Nhan mau ngay tren the A/B: anh CI DPI150 co the cat dong info
  // duoi do thi, nhung khong duoc de A/B mau trong nhu ket qua do that.
  smartLab.setText(juce::String::fromUTF8("[DỮ LIỆU MẪU] ")+smartLab.getText(),
   juce::dontSendNotification);
  cardLab.setText(juce::String::fromUTF8("[DỮ LIỆU MẪU] ")+cardLab.getText(),
   juce::dontSendNotification);
  info.setText(juce::String::fromUTF8(
   "DỮ LIỆU MẪU cho ảnh kiểm tra — Full/Sub cắt tần mẫu quanh 100 Hz, "
   "Sub trễ 0,28 ms, Coherence mẫu 95%; không phải đo thật, không nhập DSP từ ảnh này.\n")
   +info.getText(),juce::dontSendNotification);}
 void resized()override{
  auto a=getLocalBounds().reduced(8);
  bool narrow=a.getWidth()<760;
  // CI200 DPI150: truoc day rh toi thieu 20 + the/Smart theo rh day
  // do thi/info xuong duoi day hop. Nay chừa truoc the A/B + do thi +
  // info roi moi chia hang nut; hop thap thi hang nut gon lai truoc.
  const int controlRows=narrow?13:6;
  int cardH=narrow?44:36;
  int smartH=narrow?84:72;
  // Info chua theo so dong that (xuong dong theo be ngang hop, font
  // 13/15) TRUOC graph; hop thap thi graph/the thu truoc, info sau.
  const float infoFontPt=getHeight()<420?13.0f:15.0f;
  const int infoLineH=(int)std::lround(infoFontPt*1.3f);
  const int charsPerLine=juce::jmax(24,a.getWidth()*2/(int)infoFontPt);
  int infoLines=0;
  for(auto&ln:juce::StringArray::fromLines(info.getText()))
   infoLines+=juce::jmax(1,(ln.length()+charsPerLine-1)/charsPerLine);
  int infoH=juce::jlimit(2*infoLineH+4,juce::jmax(2*infoLineH+4,a.getHeight()*2/5),
                         infoLines*infoLineH+4);
  int graphMinH=120;
  int rh=juce::jlimit(16,30,
   (a.getHeight()-cardH-smartH-infoH-graphMinH)/controlRows);
  int restH=a.getHeight()-rh*controlRows;
  if(restH<cardH+smartH+graphMinH+infoH){
   // Hop rat thap: thu gon the/do thi/info theo thu tu, giu moi phan
   // con thay duoc thay vi de phan cuoi tran khoi hop.
   graphMinH=juce::jmax(36,graphMinH-(cardH+smartH+graphMinH+infoH-restH));
   restH=a.getHeight()-rh*controlRows;
   if(restH<cardH+smartH+graphMinH+infoH){
    smartH=juce::jmax(44,smartH-(cardH+smartH+graphMinH+infoH-restH));
    restH=a.getHeight()-rh*controlRows;}
   if(restH<cardH+smartH+graphMinH+infoH){
    cardH=juce::jmax(24,cardH-(cardH+smartH+graphMinH+infoH-restH));
    restH=a.getHeight()-rh*controlRows;}
   if(restH<cardH+smartH+graphMinH+infoH)
    infoH=juce::jmax(2*infoLineH+4,infoH-(cardH+smartH+graphMinH+infoH-restH));}
  if(narrow){
   layoutRow(a.removeFromTop(rh),{{&posBox,2},{&tempLab,2},{&tempEd,1},{&slopeBox,2},{&closeBtn,1}});
   layoutRow(a.removeFromTop(rh),{{&modeBox,3},{&analyzeBtn,2}});
   layoutRow(a.removeFromTop(rh),{{&bandLab,2},{&bandLoEd,1},{&bandHiEd,1},{&bandApplyBtn,1},{&xoverBtn,1},{&dspTopEd,2},{&dspSubEd,2}});
   layoutRow(a.removeFromTop(rh),{{&fullBox,1},{&subBox,1}});
   layoutRow(a.removeFromTop(rh),{{&totalBox,1},{&holdFullBtn,1}});
   layoutRow(a.removeFromTop(rh),{{&holdSubBtn,1},{&holdTotalBtn,1}});
   layoutRow(a.removeFromTop(rh),{{&applyOptBtn,2},{&invertTgl,1}});
   layoutRow(a.removeFromTop(rh),{{&clearVirtualBtn,1},{&restoreBtn,1},{&undoBtn,1}});
   layoutRow(a.removeFromTop(rh),{{&verifyBtn,2},{&avgBtn,1}});
   layoutRow(a.removeFromTop(rh),{{&smartBtn,2},{&applyABtn,1},{&applyBBtn,1}});
   layoutRow(a.removeFromTop(rh),{{&copyABtn,1},{&copyBBtn,1},{&copyDelayBtn,1}});
   layoutRow(a.removeFromTop(rh),{{&saveBtn,1},{&loadBtn,1},{&reportBtn,1},{&notchBtn,1},{&gbfBtn,1}});
   layoutRow(a.removeFromTop(rh),{{&delayLab,2},{&delaySlider,5}});
  }else{
   layoutRow(a.removeFromTop(rh),{{&posBox,13},{&modeBox,24},{&tempLab,10},{&tempEd,7},
    {&slopeBox,15},{&analyzeBtn,17},{&xoverBtn,11},{&closeBtn,9}});
   layoutRow(a.removeFromTop(rh),{{&bandLab,11},{&bandLoEd,9},{&bandHiEd,9},
    {&bandApplyBtn,9},{&fullBox,16},{&subBox,16},{&totalBox,16},{&dspTopEd,10},{&dspSubEd,10},{&manTgl,12},{&manTopEd,10},{&manSubEd,10}});
   layoutRow(a.removeFromTop(rh),{{&holdFullBtn,18},{&holdSubBtn,18},{&holdTotalBtn,18},
    {&applyOptBtn,18},{&invertTgl,20}});
   layoutRow(a.removeFromTop(rh),{{&clearVirtualBtn,14},{&restoreBtn,10},{&undoBtn,9},
    {&copyDelayBtn,12},{&verifyBtn,22},{&avgBtn,14},{&delayLab,11}});
   layoutRow(a.removeFromTop(rh),{{&saveBtn,10},{&loadBtn,10},{&reportBtn,12},
    {&notchBtn,12},{&gbfBtn,14},{&delaySlider,40}});
   layoutRow(a.removeFromTop(rh),{{&sub3Box,18},{&mid3Box,18},{&top3Box,18},{&xover3Btn,16},{&copy3Btn,12},{&smartBtn,24},{&applyABtn,19},
    {&applyBBtn,19},{&copyABtn,12},{&copyBBtn,12}});
   layoutRow(a.removeFromTop(cardH),{{&cardLab,1}});
   layoutRow(a.removeFromTop(smartH),{{&smartLab,1}});
  }
  if(narrow){layoutRow(a.removeFromTop(cardH),{{&cardLab,1}});
   layoutRow(a.removeFromTop(smartH),{{&smartLab,1}});}
  // Graph chi lay phan con lai sau info da chua; khong dung jlimit
  // ep graphMinH de info bi cat day khi hop thap.
  int graphH=juce::jmax(36,juce::jmin(250,a.getHeight()-infoH));
  graph.setBounds(a.removeFromTop(juce::jmin(graphH,a.getHeight())));
  info.setFont(juce::FontOptions("Segoe UI",infoFontPt,juce::Font::plain));
  info.setBounds(a);}
};

struct SettingsDialog final:juce::Component{
 juce::TabbedComponent tabs{juce::TabbedButtonBar::TabsAtTop};
 juce::Component graphPage,measPage,splPage;
 juce::TextEditor dbTopEd,dbBottomEd,fMinEd,fMaxEd,avgEd,calEd,tfTopEd,tfBottomEd;
 juce::Label dbTopLab,dbBottomLab,fMinLab,fMaxLab,avgLab,calLab,octLab,weightLab,tfTopLab,tfBottomLab;
 juce::ComboBox octBox2,weightBox2;
 juce::TextButton okBtn,cancelBtn;
 std::function<void()> onOk;
 SettingsDialog(double dbTop,double dbBottom,double fMin,double fMax,int avg,double cal,double tfTop=18,double tfBottom=-18){
  auto U=[](const char*s){return juce::String::fromUTF8(s);};
  auto ed=[&](juce::Component&pg,juce::TextEditor&e,juce::String v,juce::String hint){
   e.setText(v,juce::dontSendNotification);e.setTextToShowWhenEmpty(hint,juce::Colours::grey);pg.addAndMakeVisible(e);};
  ed(graphPage,dbTopEd,juce::String(dbTop,0),U("Mức trên (dB)"));ed(graphPage,dbBottomEd,juce::String(dbBottom,0),U("Mức dưới (dB)"));
  ed(graphPage,fMinEd,juce::String(fMin,0),U("Tần số thấp (Hz)"));ed(graphPage,fMaxEd,juce::String(fMax,0),U("Tần số cao (Hz)"));
  ed(measPage,avgEd,juce::String(avg),U("Độ sâu trung bình"));
  ed(measPage,tfTopEd,juce::String(tfTop,1),U("Magnitude trên (dB)"));
  ed(measPage,tfBottomEd,juce::String(tfBottom,1),U("Magnitude dưới (dB)"));
  numLabel(dbTopLab,U("Mức trên (dB)"));numLabel(dbBottomLab,U("Mức dưới (dB)"));
  numLabel(fMinLab,U("Tần số thấp (Hz)"));numLabel(fMaxLab,U("Tần số cao (Hz)"));
  numLabel(avgLab,U("Độ sâu trung bình"));numLabel(calLab,U("Hiệu chỉnh Cal (dB)"));
  numLabel(tfTopLab,U("TF Magnitude trên (dB)"));numLabel(tfBottomLab,U("TF Magnitude dưới (dB)"));
  numLabel(octLab,U("Độ mịn Oct"));numLabel(weightLab,U("Trọng số SPL"));
  for(auto*l:{&dbTopLab,&dbBottomLab,&fMinLab,&fMaxLab})graphPage.addAndMakeVisible(l);
  measPage.addAndMakeVisible(avgLab);measPage.addAndMakeVisible(octLab);measPage.addAndMakeVisible(tfTopLab);measPage.addAndMakeVisible(tfBottomLab);
  splPage.addAndMakeVisible(calLab);splPage.addAndMakeVisible(weightLab);
  octBox2.addItemList({"1/48 Oct","1/24 Oct","1/12 Oct","1/6 Oct","1/3 Oct"},1);octBox2.setSelectedId(1,juce::dontSendNotification);measPage.addAndMakeVisible(octBox2);
  ed(splPage,calEd,juce::String(cal,1),U("Hiệu chỉnh Cal (dB)"));
  weightBox2.addItemList({"Z","A","C"},1);weightBox2.setSelectedId(2,juce::dontSendNotification);splPage.addAndMakeVisible(weightBox2);
  tabs.addTab("Spectrum",juce::Colours::darkgrey,&graphPage,false);
  tabs.addTab("TF",juce::Colours::darkgrey,&measPage,false);
  tabs.addTab("SPL",juce::Colours::darkgrey,&splPage,false);
  addAndMakeVisible(tabs);
  okBtn.setButtonText("OK");cancelBtn.setButtonText(U("Hủy"));
  okBtn.onClick=[this]{if(onOk)onOk();if(auto*d=findParentComponentOfClass<juce::DialogWindow>())d->exitModalState(1);};
  cancelBtn.onClick=[this]{if(auto*d=findParentComponentOfClass<juce::DialogWindow>())d->exitModalState(0);};
  addAndMakeVisible(okBtn);addAndMakeVisible(cancelBtn);{auto fs=fitDialogSize(520,360);setSize(fs.x,fs.y);} }
 void resized()override{auto a=getLocalBounds().reduced(8);auto row=a.removeFromBottom(42);
  okBtn.setBounds(row.removeFromRight(110).reduced(3));cancelBtn.setBounds(row.removeFromRight(110).reduced(3));
  tabs.setBounds(a);
  auto layout=[](juce::Component&pg,std::initializer_list<std::pair<juce::Component*,juce::Component*>> cs){
   auto r=pg.getLocalBounds().reduced(12);
   int rh=juce::jlimit(30,46,r.getHeight()/juce::jmax(1,(int)cs.size()));
   for(auto&pr:cs){auto row=r.removeFromTop(rh);
    pr.first->setBounds(row.removeFromLeft(row.getWidth()*46/100).reduced(3));
    pr.second->setBounds(row.reduced(3));}};
  layout(graphPage,{{&dbTopLab,&dbTopEd},{&dbBottomLab,&dbBottomEd},{&fMinLab,&fMinEd},{&fMaxLab,&fMaxEd}});
  layout(measPage,{{&avgLab,&avgEd},{&octLab,&octBox2},{&tfTopLab,&tfTopEd},{&tfBottomLab,&tfBottomEd}});
  layout(splPage,{{&calLab,&calEd},{&weightLab,&weightBox2}});}
};

struct SuiteConfigDialog final:juce::Component{
 struct Row{juce::String label;juce::StringArray items;int selected=1;std::function<void(int)> onChange;};
 std::vector<Row> rows;std::vector<std::unique_ptr<juce::Label>> labels;
 std::vector<std::unique_ptr<juce::ComboBox>> boxes;juce::TextButton closeBtn{"Close"};
 explicit SuiteConfigDialog(std::vector<Row> r):rows(std::move(r)){
  for(size_t i=0;i<rows.size();++i){
   labels.push_back(std::make_unique<juce::Label>(juce::String(),rows[i].label));
   labels.back()->setJustificationType(juce::Justification::centredRight);addAndMakeVisible(*labels.back());
   boxes.push_back(std::make_unique<juce::ComboBox>());boxes.back()->addItemList(rows[i].items,1);
   boxes.back()->setSelectedId(rows[i].selected,juce::dontSendNotification);addAndMakeVisible(*boxes.back());
   boxes.back()->onChange=[this,i]{if(rows[i].onChange)rows[i].onChange(boxes[i]->getSelectedId());};}
  addAndMakeVisible(closeBtn);
  closeBtn.onClick=[this]{if(auto*d=findParentComponentOfClass<juce::DialogWindow>())d->exitModalState(0);};
  auto fs=fitDialogSize(460,90+(int)rows.size()*42);setSize(fs.x,fs.y);}
 void resized()override{auto a=getLocalBounds().reduced(14);
  for(size_t i=0;i<rows.size();++i){auto r=a.removeFromTop(38);
   labels[i]->setBounds(r.removeFromLeft(r.getWidth()*46/100).reduced(3));boxes[i]->setBounds(r.reduced(3));}
  closeBtn.setBounds(a.removeFromBottom(38).removeFromRight(110).reduced(3));}
};
} // namespace


// Bang kieu Suite: header xam, dong trang, dong chon xanh nhat, tick that,
// bam doi tick/chon, nhap doi de sua o chu/so, cuon chuot.
struct SuiteTable final:juce::Component{
 std::vector<juce::String> headers; std::vector<double> frac;
 std::vector<std::vector<juce::String>> rows;
 std::vector<char> ticks; std::vector<float> meters; // -1 khong co meter
 int selected=-1,scroll=0; bool tickCol=true;
 std::function<void(int)> onTick,onSelect;
 std::function<void(int,int,juce::String)> onEdit;
 juce::TextEditor editor; int editRow=-1,editCol=-1;
 SuiteTable(){addChildComponent(editor);editor.setFont(juce::FontOptions("Segoe UI",14.0f,juce::Font::plain));
  editor.onReturnKey=[this]{commitEdit();};editor.onFocusLost=[this]{commitEdit();};}
 void commitEdit(){if(editRow>=0&&onEdit)onEdit(editRow,editCol,editor.getText());
  editRow=-1;editor.setVisible(false);repaint();}
 int rowH()const{return 22;}
 int visibleRows()const{return juce::jmax(1,(getHeight()-24)/rowH());}
 juce::Rectangle<int> cellRect(int r,int c)const{
  int x=0;for(int i=0;i<c;++i)x+=(int)(getWidth()*frac[(size_t)i]);
  int w=c==(int)frac.size()-1?getWidth()-x:(int)(getWidth()*frac[(size_t)c]);
  return {x,24+(r-scroll)*rowH(),w,rowH()};}
 void paint(juce::Graphics&g)override{
  auto a=getLocalBounds();g.setColour(juce::Colours::white);g.fillRect(a);
  g.setColour(juce::Colour(0xffb8bcc0));g.fillRect(a.removeFromTop(24));
  g.setColour(juce::Colours::black);g.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::bold));
  int x=0;for(size_t i=0;i<headers.size();++i){
   int w=i+1==headers.size()?getWidth()-x:(int)(getWidth()*frac[i]);
   g.drawText(headers[i],x+4,0,w-6,24,juce::Justification::centredLeft,false);
   g.setColour(juce::Colour(0xff8a8f94));g.drawVerticalLine(x+w-1,0.0f,(float)getHeight());
   g.setColour(juce::Colours::black);x+=w;}
  g.setFont(juce::FontOptions("Segoe UI",14.0f,juce::Font::plain));
  for(int r=scroll;r<(int)rows.size()&&r<scroll+visibleRows();++r){
   int y=24+(r-scroll)*rowH();
   if(r==selected){g.setColour(juce::Colour(0xffbfe3f2));g.fillRect(0,y,getWidth(),rowH());}
   g.setColour(juce::Colour(0xffd4d7da));g.drawHorizontalLine(y+rowH()-1,0.0f,(float)getWidth());
   int cx=0;
   for(size_t c=0;c<headers.size()&&c<rows[(size_t)r].size();++c){
    int w=c+1==headers.size()?getWidth()-cx:(int)(getWidth()*frac[c]);
    if(c==0&&tickCol){
     auto box=juce::Rectangle<int>(cx+5,y+4,14,14);
     g.setColour(juce::Colours::white);g.fillRect(box);
     g.setColour(juce::Colours::black);g.drawRect(box,1);
     if(r<(int)ticks.size()&&ticks[(size_t)r]){
      g.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::bold));
      g.drawText(juce::String::fromUTF8("\u2713"),box,juce::Justification::centred,false);
      g.setFont(juce::FontOptions("Segoe UI",14.0f,juce::Font::plain));}}
    else if(r<(int)meters.size()&&meters[(size_t)r]>=0.0f&&c+1==headers.size()){
     auto bar=juce::Rectangle<int>(cx+4,y+5,w-8,12);
     g.setColour(juce::Colours::black);g.fillRect(bar);
     float lv=juce::jlimit(0.0f,1.0f,meters[(size_t)r]);
     g.setColour(lv>0.89f?juce::Colours::red:(lv>0.5f?juce::Colours::yellow:juce::Colour(0xff39ff14)));
     g.fillRect(bar.withWidth((int)(bar.getWidth()*lv)));}
    else{g.setColour(juce::Colours::black);
     g.drawText(rows[(size_t)r][c],cx+4,y,w-6,rowH(),juce::Justification::centredLeft,false);}
    cx+=w;}}
  if((int)rows.size()>visibleRows()){ // thanh cuon ro khi bang dai hon khung (preset 9 hang)
   int trackH=getHeight()-24;int thumbH=juce::jmax(18,trackH*visibleRows()/(int)rows.size());
   int maxScroll=juce::jmax(1,(int)rows.size()-visibleRows());
   int thumbY=24+(trackH-thumbH)*juce::jlimit(0,maxScroll,scroll)/maxScroll;
   g.setColour(juce::Colour(0xffc9ccd0));g.fillRect(getWidth()-9,24,9,trackH);
   g.setColour(juce::Colour(0xff646b70));g.fillRect(getWidth()-8,thumbY,7,thumbH);}
  g.setColour(juce::Colour(0xff8a8f94));g.drawRect(getLocalBounds(),1);}
 void mouseDown(const juce::MouseEvent&e)override{
  if(e.y<24)return;int r=scroll+(e.y-24)/rowH();
  if(r<0||r>=(int)rows.size())return;
  selected=r;if(onSelect)onSelect(r);
  int cx=0,col=0;for(size_t i=0;i<frac.size();++i){int w=(int)(getWidth()*frac[i]);
   if(e.x<cx+w){col=(int)i;break;}cx+=w;col=(int)i;}
  if(tickCol&&col==0&&e.x<28){if(r<(int)ticks.size())ticks[(size_t)r]=!ticks[(size_t)r];
   if(onTick)onTick(r);}
  else if(e.getNumberOfClicks()>=2&&!(tickCol&&col==0)){
   editRow=r;editCol=col;editor.setText(rows[(size_t)r][(size_t)col],juce::dontSendNotification);
   editor.setBounds(cellRect(r,col).reduced(1));editor.setVisible(true);
   editor.grabKeyboardFocus();editor.selectAll();}
  repaint();}
 void mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails&wd)override{
  scroll=juce::jlimit(0,juce::jmax(0,(int)rows.size()-visibleRows()),
   scroll+(wd.deltaY<0?1:-1));repaint();}
};
struct IoState{
 std::vector<mn::DeviceInfo> devices;
 int backendId=4,inIdx=-1,outIdx=-1,rateId=2,bufferId=3;
 bool inTicked=false,outTicked=false; // tick o dung tab moi hien cong duoi
 bool running=false,micCorrOn=false,loopback=false;
 float inPeak[2]{0,0};
 juce::String friendlyIn,friendlyOut,inChanName[8],outChanName[2];
 double cal[8]{0,0,0,0,0,0,0,0},trim[2]{0,0};
 bool inUse[8]{true,true,true,true,true,true,true,true},outUse[2]{true,true};
 juce::String presetNames[9];int activePreset=0;
};
struct IoConfigDialog final:juce::Component,juce::Timer{
 IoState st;
 std::function<void(const IoState&)> onApply;
 std::function<IoState()> onRefresh;
 std::function<void()> onCalibrate,onMicCorrToggle;
 std::function<std::pair<float,float>()> onPollMeters;
 juce::TabbedComponent tabs{juce::TabbedButtonBar::TabsAtTop};
 juce::Component inPage,outPage;
 SuiteTable inDev,outDev,inChan,outChan,presetTable;
 juce::Label inDevTitle,outDevTitle,note;
 juce::TextButton inRefresh{"Refresh"},inRemove{"Remove"},outRefresh{"Refresh"},outRemove{"Remove"};
 juce::TextButton clearIn{"Clear Settings"},calibrateBtn{"Calibrate"},closeBtn{"Close"};
 juce::TextButton clearOut{"Clear Settings"},resetTrims{"Reset Trims"};
 juce::TextButton presetDelete{"Delete"},presetActive{"Make Active"},presetStore{"Store"};
 juce::ToggleButton loopbackTgl;
 juce::ComboBox backendBox,rateBox,bufferBox;
 int selPreset=0;
 explicit IoConfigDialog(IoState s):st(std::move(s)){
  auto U=[](const char* t){return juce::String::fromUTF8(t);};
  loopbackTgl.setButtonText(U("Enable Make Noise Loopback"));
  backendBox.addItem("ASIO",4);backendBox.addItem("WASAPI Exclusive",3);backendBox.addItem("WASAPI Shared",2);backendBox.addItem("Wave/WinMM",1); // TF/delay: ASIO->Exclusive->Shared->Wave, id giu enum+1
  rateBox.addItemList({"44100 Hz","48000 Hz","96000 Hz"},1);
  bufferBox.addItemList({"128","256","512","1024"},1);
  for(auto*b:{&backendBox,&rateBox,&bufferBox})addAndMakeVisible(b);
  backendBox.setTooltip(U("Đường âm thanh (API/driver)"));
  rateBox.setTooltip(U("Tốc độ lấy mẫu"));bufferBox.setTooltip(U("Bộ đệm (mẫu)"));
  backendBox.onChange=[this,U]{int bid=backendBox.getSelectedId();
   if(!validBackendIdInt(bid)){ // Unknown/ngoai mien: khong map ASIO/WinMM, giu lua chon cu
    backendBox.setSelectedId(validBackendIdInt(st.backendId)?st.backendId:0,juce::dontSendNotification);
    note.setText(U("Đường âm thanh chưa rõ (Unknown) — giữ đường đang chọn, không tự đổi ASIO/Wave"),juce::dontSendNotification);return;}
   st.backendId=bid;
   auto want=(mn::BackendKind)(st.backendId-1);
   if(st.inIdx<0||st.inIdx>=(int)st.devices.size()||st.devices[(size_t)st.inIdx].backend!=want){
    st.inIdx=-1;st.outIdx=-1;st.inTicked=false;st.outTicked=false;}
   apply();rebuild();};
  rateBox.onChange=[this]{st.rateId=rateBox.getSelectedId();apply();};
  bufferBox.onChange=[this]{st.bufferId=bufferBox.getSelectedId();apply();};
  for(auto*c:{(juce::Component*)&inDev,(juce::Component*)&inChan,(juce::Component*)&inDevTitle,
              (juce::Component*)&inRefresh,(juce::Component*)&inRemove,(juce::Component*)&clearIn,
              (juce::Component*)&calibrateBtn})inPage.addAndMakeVisible(c);
  for(auto*c:{(juce::Component*)&outDev,(juce::Component*)&outChan,(juce::Component*)&presetTable,
              (juce::Component*)&outDevTitle,(juce::Component*)&outRefresh,(juce::Component*)&outRemove,
              (juce::Component*)&clearOut,(juce::Component*)&resetTrims,(juce::Component*)&presetDelete,
              (juce::Component*)&presetActive,(juce::Component*)&presetStore,(juce::Component*)&loopbackTgl})
   outPage.addAndMakeVisible(c);
  tabs.addTab("Input",juce::Colour(0xff2a2e33),&inPage,false);
  tabs.addTab("Output",juce::Colour(0xff2a2e33),&outPage,false);
  addAndMakeVisible(tabs);addAndMakeVisible(note);addAndMakeVisible(closeBtn);
  note.setText(U("Một thiết bị chung • nhấp đôi ô để sửa"),
   juce::dontSendNotification);
  note.setFont(juce::FontOptions("Segoe UI",12.0f,juce::Font::plain));note.setJustificationType(juce::Justification::centredLeft);note.setMinimumHorizontalScale(0.7f);
  auto refresh=[this]{if(!onRefresh)return;
   // Refresh/rut-cam: giu tick theo id thiet bi, thiet bi mat thi bo
   // tick + an cong duoi, khong tu tick thiet bi mac dinh khac.
   auto idOf=[this](int idx){return idx>=0&&idx<(int)st.devices.size()
    ?st.devices[(size_t)idx].id:juce::String();};
   juce::String inId=idOf(st.inIdx),outId=idOf(st.outIdx);
   bool wasIn=st.inTicked,wasOut=st.outTicked;
   st=onRefresh();
   auto findId=[this](const juce::String& id){int f=-1;
    if(id.isNotEmpty())for(size_t i=0;i<st.devices.size();++i)
     if(st.devices[i].id==id)f=(int)i; return f;};
   int ni=findId(inId),no=findId(outId);
   // Fallback (ASIO mat): onRefresh da chon cap uu tien + tick Use dong
   // bo hai tab; giu trang thai moi, khong ep ve id cu da mat.
   bool fellBack=wasIn&&ni<0&&st.inTicked&&st.inIdx>=0;
   if(!fellBack){
    st.inTicked=wasIn&&ni>=0; st.outTicked=wasOut&&no>=0;
    if(ni>=0)st.inIdx=ni; else if(wasIn)st.inIdx=-1;
    if(no>=0)st.outIdx=no; else if(wasOut)st.outIdx=-1;}
   rebuild();};
  inRefresh.onClick=refresh;outRefresh.onClick=refresh;
  inRemove.onClick=[this]{if(inDev.selected>=0){auto idx=devIndex(true,inDev.selected);
    if(idx==st.inIdx){ioTickDevice(true,false,-1,-1,st.inIdx,st.outIdx,st.inTicked,st.outTicked);
     for(int i=0;i<8;++i)st.inUse[i]=true;apply();rebuild();}}};
  outRemove.onClick=[this]{if(outDev.selected>=0){auto idx=devIndex(false,outDev.selected);
    if(idx==st.outIdx){ioTickDevice(false,false,-1,-1,st.inIdx,st.outIdx,st.inTicked,st.outTicked);
     st.outUse[0]=st.outUse[1]=true;apply();rebuild();}}};
  clearIn.onClick=[this]{st.friendlyIn={};
   for(int i=0;i<8;++i){st.inChanName[i]=i==0?"Left":(i==1?"Right":"Ch "+juce::String(i+1));st.cal[i]=0;st.inUse[i]=true;}
   apply();rebuild();};
  clearOut.onClick=[this]{st.friendlyOut={};st.outChanName[0]="Left";st.outChanName[1]="Right";
   st.trim[0]=st.trim[1]=0;st.outUse[0]=st.outUse[1]=true;apply();rebuild();};
  resetTrims.onClick=[this]{st.trim[0]=st.trim[1]=0;apply();rebuild();};
  calibrateBtn.onClick=[this]{if(onCalibrate)onCalibrate();};
  loopbackTgl.onClick=[this]{st.loopback=loopbackTgl.getToggleState();apply();};
  presetDelete.onClick=[this]{st.presetNames[selPreset]={};apply();rebuild();};
  presetActive.onClick=[this]{st.activePreset=selPreset;apply();rebuild();};
  presetStore.onClick=[this]{if(st.presetNames[selPreset].isEmpty())
    st.presetNames[selPreset]=juce::String::fromUTF8("Preset ")+juce::String(selPreset);
   st.activePreset=selPreset;apply();rebuild();};
  closeBtn.onClick=[this]{apply();
   if(auto*d=findParentComponentOfClass<juce::DialogWindow>())d->exitModalState(0);};
  inDev.onTick=[this,U](int r){int idx=devIndex(true,r);if(idx<0)return;
   bool ticked=inDev.ticks[(size_t)r]!=0;
   // Ghep phat cung soundcard/clock o idx, nhung cong Output chi hien
   // khi tick o tab Output; bo tick thi cong Input an lai ngay.
   int paired=ticked?mn::findPairedDevice(st.devices,idx,false):-1;
   if(!ticked||idx!=st.inIdx)for(int i=0;i<8;++i)st.inUse[i]=true; // bo/doi thiet bi: khong giu chon kenh cu
   ioTickDevice(true,ticked,idx,paired,st.inIdx,st.outIdx,st.inTicked,st.outTicked);
   // Unknown=4 khong map combo id 5 (combo chi 1..4): giu backend cu,
   // bao ro thiet bi chua ro duong am thanh, khong tu chon duong khac.
   bool unknownBackend=ticked&&!mn::isKnownBackend(st.devices[(size_t)idx].backend);
   if(ticked&&!unknownBackend)st.backendId=(int)st.devices[(size_t)idx].backend+1;
   apply();rebuild();
   if(unknownBackend)note.setText(U("Thiết bị chưa rõ đường âm thanh (Unknown) — giữ đường đang chọn, không mở được bằng thiết bị này"),juce::dontSendNotification);};
  outDev.onTick=[this,U](int r){int idx=devIndex(false,r);if(idx<0)return;
   bool ticked=outDev.ticks[(size_t)r]!=0;
   int paired=ticked?mn::findPairedDevice(st.devices,idx,true):-1;
   if(!ticked||idx!=st.outIdx)st.outUse[0]=st.outUse[1]=true;
   ioTickDevice(false,ticked,idx,paired,st.inIdx,st.outIdx,st.inTicked,st.outTicked);
   // Unknown=4 khong map combo id 5 (combo chi 1..4): giu backend cu,
   // bao ro thiet bi chua ro duong am thanh, khong tu chon duong khac.
   bool unknownBackend=ticked&&!mn::isKnownBackend(st.devices[(size_t)idx].backend);
   if(ticked&&!unknownBackend)st.backendId=(int)st.devices[(size_t)idx].backend+1;
   apply();rebuild();
   if(unknownBackend)note.setText(U("Thiết bị chưa rõ đường âm thanh (Unknown) — giữ đường đang chọn, không mở được bằng thiết bị này"),juce::dontSendNotification);};
  inDev.onEdit=[this](int,int c,juce::String t){if(c==2){st.friendlyIn=t;apply();rebuild();}};
  outDev.onEdit=[this](int,int c,juce::String t){if(c==2){st.friendlyOut=t;apply();rebuild();}};
  inChan.onTick=[this](int r){
   if(r>=0&&r<8&&ioInTickSet(st.inUse,r,inChan.ticks[(size_t)r]!=0))apply();
   else rebuild();};
  outChan.onTick=[this](int r){if(r>=0&&r<2){st.outUse[r]=outChan.ticks[(size_t)r]!=0;apply();}
   else rebuild();};
  inChan.onEdit=[this](int r,int c,juce::String t){
   if(r<0||r>=8){rebuild();return;}
   if(c==3)ioInNameSet(st.inChanName,r,t);
   else if(c==4)ioInCalSet(st.cal,r,t.getDoubleValue());
   else if(c==5){if(onMicCorrToggle)onMicCorrToggle();st.micCorrOn=!st.micCorrOn;}
   apply();rebuild();};
  outChan.onEdit=[this](int r,int c,juce::String t){
   if(r<0||r>=2){rebuild();return;}
   if(c==3&&t.length()<=64)st.outChanName[r]=t;else if(c==4)st.trim[r]=clampFinite(-60.0,12.0,t.getDoubleValue());
   apply();rebuild();};
  presetTable.onSelect=[this](int r){selPreset=r;};
  presetTable.onEdit=[this](int r,int c,juce::String t){if(c==1){st.presetNames[r]=t;apply();rebuild();}};
  rebuild();startTimerHz(10);
  auto fs=fitDialogSize(860,620);setSize(fs.x,fs.y);}
 void apply(){if(onApply)onApply(st);}
 int devIndex(bool input,int row)const{
  int n=-1;for(size_t i=0;i<st.devices.size();++i){
   auto&d=st.devices[i];
   if(input?d.inputChannels>0:d.outputChannels>0){if(++n==row)return (int)i;}}
  return -1;}
 void fillDev(SuiteTable&t,bool input){
  t.headers={"Use","API : Driver Name","Friendly Name","Status"};
  t.frac={0.07,0.46,0.36,0.11};t.rows.clear();t.ticks.clear();t.meters.clear();t.selected=-1;
  for(size_t i=0;i<st.devices.size();++i){auto&d=st.devices[i];
   if(input?d.inputChannels<=0:d.outputChannels<=0)continue;
   juce::String api=d.backend==mn::BackendKind::WinMM?"Wave/WinMM":
    mn::backendName(d.backend); // ASIO / WASAPI Exclusive / WASAPI Shared ro rang
   bool used=(input?st.inTicked:st.outTicked)&&(int)i==(input?st.inIdx:st.outIdx);
   juce::String friendly=used?(input?st.friendlyIn:st.friendlyOut):juce::String();
   t.rows.push_back({"",api+": "+d.name,friendly.isNotEmpty()?friendly:d.name,
    used?(st.running?"Running":"OK"):"OK"});
   t.ticks.push_back(used?1:0);t.meters.push_back(-1.0f);
   if(used)t.selected=(int)t.rows.size()-1;}
  if(t.rows.empty()){t.rows.push_back({"",juce::String::fromUTF8("Chưa thấy thiết bị — kiểm tra USB/driver"),"","--"});
   t.ticks.push_back(0);t.meters.push_back(-1.0f);}
  t.repaint();}
 void rebuild(){
  backendBox.setSelectedId(validBackendIdInt(st.backendId)?st.backendId:0,juce::dontSendNotification);
  rateBox.setSelectedId(st.rateId,juce::dontSendNotification);
  bufferBox.setSelectedId(st.bufferId,juce::dontSendNotification);
  loopbackTgl.setToggleState(st.loopback,juce::dontSendNotification);
  fillDev(inDev,true);fillDev(outDev,false);
  auto devName=[this](bool input,int idx){bool ticked=input?st.inTicked:st.outTicked;
   if(!ticked||idx<0||idx>=(int)st.devices.size())
    return juce::String::fromUTF8(input
     ?"Tick chọn thiết bị ở trên để hiện cổng vào"
     :"Tick chọn thiết bị ở trên để hiện cổng ra");
   return st.devices[(size_t)idx].name;};
  inDevTitle.setText(devName(true,st.inIdx),juce::dontSendNotification);
  outDevTitle.setText(devName(false,st.outIdx),juce::dontSendNotification);
  auto chanCount=[this](bool input){int idx=input?st.inIdx:st.outIdx;
   int ch=(idx>=0&&idx<(int)st.devices.size())
    ?(input?st.devices[(size_t)idx].inputChannels
           :st.devices[(size_t)idx].outputChannels):0;
   return ioVisibleChannelCount(input?st.inTicked:st.outTicked,ch);};
  auto chanName=[](int i){return i==0?juce::String("Left")
   :(i==1?juce::String("Right"):juce::String("Ch ")+juce::String(i+1));};
  inChan.headers={"Use","Ch","Channel Name","Friendly Name","Cal. Offset","Mic Correction Curve","Level"};
  inChan.frac={0.06,0.06,0.20,0.20,0.13,0.20,0.15};inChan.rows.clear();inChan.ticks.clear();inChan.meters.clear();
  inChan.selected=-1;inChan.scroll=0;
  for(int i=0;i<juce::jmin(8,chanCount(true));++i){
   inChan.rows.push_back({"",juce::String(i+1),chanName(i),
    st.inChanName[i].isNotEmpty()?st.inChanName[i]:chanName(i),
    juce::String(st.cal[i],1),
    st.micCorrOn?"mic-correction.csv":"None",""});
   inChan.ticks.push_back(st.inUse[i]?1:0);
   inChan.meters.push_back(i<2?st.inPeak[i]:-1.0f);}
  outChan.headers={"Use","Ch","Channel Name","Friendly Name","Trim"};
  outChan.frac={0.08,0.08,0.34,0.34,0.16};outChan.rows.clear();outChan.ticks.clear();outChan.meters.clear();
  outChan.selected=-1;outChan.scroll=0;
  for(int i=0;i<chanCount(false);++i){
   outChan.rows.push_back({"",juce::String(i+1),chanName(i),
    i<2?st.outChanName[i]:chanName(i),
    i<2?juce::String(st.trim[i],1)+" dB":juce::String("--")});
   outChan.ticks.push_back(i<2?(st.outUse[i]?1:0):1);
   outChan.meters.push_back(-1.0f);}
  presetTable.headers={"Slot","Preset Name"};presetTable.frac={0.18,0.82};
  presetTable.tickCol=false;presetTable.rows.clear();presetTable.ticks.clear();presetTable.meters.clear();
  for(int i=0;i<9;++i){
   presetTable.rows.push_back({juce::String(i)+(i==st.activePreset?" *":""),
    st.presetNames[i].isNotEmpty()?st.presetNames[i]:"-- -- --"});
   presetTable.ticks.push_back(0);presetTable.meters.push_back(-1.0f);}
  presetTable.selected=selPreset;
  for(auto*t:{&inDev,&outDev,&inChan,&outChan,&presetTable})t->repaint();
  inPage.repaint();outPage.repaint();repaint();}
 void timerCallback()override{
  if(onPollMeters){auto lv=onPollMeters();st.inPeak[0]=lv.first;st.inPeak[1]=lv.second;}
  if(st.inTicked&&inChan.rows.size()>=1){
   inChan.meters.assign(inChan.rows.size(),-1.0f);
   inChan.meters[0]=st.inPeak[0];
   if(inChan.rows.size()>=2)inChan.meters[1]=st.inPeak[1];
   inChan.repaint();}}
 void resized()override{
  auto a=getLocalBounds().reduced(10);
  auto top=a.removeFromTop(30);
  backendBox.setBounds(top.removeFromLeft(juce::jmin(170,top.getWidth()*26/100)).reduced(2));
  rateBox.setBounds(top.removeFromLeft(juce::jmin(112,top.getWidth()*20/100)).reduced(2));
  bufferBox.setBounds(top.removeFromLeft(juce::jmin(88,top.getWidth()*16/100)).reduced(2));
  note.setBounds(top.reduced(4,2));
  auto bottom=a.removeFromBottom(38);
  closeBtn.setBounds(bottom.removeFromRight(110).reduced(3));
  tabs.setBounds(a);
  auto layoutPage=[this](juce::Component&pg,bool input){
   // run159: ngan sach co dinh, bang kenh dung header+2 hang (68),
   // nut luon nam trong trang, khong de bang o DPI150/man thap.
   auto r=pg.getLocalBounds().reduced(8);
   auto&dev=input?inDev:outDev;auto&chan=input?inChan:outChan;
   auto&title=input?inDevTitle:outDevTitle;
   // run161: trang DPI150 chi cao ~210 (dialog kep WorkingArea), ngan
   // sach cu 228 tran trang nen Loopback nam ngoai khung anh. Nay bang
   // thiet bi co toi header+1 hang (46, cuon chuot xem tiep), phan duoi
   // Input can 68+36=104, Output can max(104, preset 46+32+32=110).
   const int lowerNeed=input?104:110;
   int devH=juce::jlimit(46,140,r.getHeight()-32-20-lowerNeed);
   dev.setBounds(r.removeFromTop(devH));
   auto btnRow=r.removeFromTop(32);
   (input?inRemove:outRemove).setBounds(btnRow.removeFromRight(96).reduced(2));
   (input?inRefresh:outRefresh).setBounds(btnRow.removeFromRight(96).reduced(2));
   title.setBounds(r.removeFromTop(20));
   title.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::bold));
   if(input){
    chan.setBounds(r.removeFromTop(68));
    auto br=r.removeFromTop(36);
    clearIn.setBounds(br.removeFromLeft(140).reduced(3));
    calibrateBtn.setBounds(br.removeFromLeft(140).reduced(3));}
   else{
    auto lower=r;auto presetArea=lower.removeFromRight(juce::jmax(230,lower.getWidth()*38/100));
    chan.setBounds(lower.removeFromTop(68));
    auto br=lower.removeFromTop(36);
    clearOut.setBounds(br.removeFromLeft(140).reduced(3));
    resetTrims.setBounds(br.removeFromLeft(120).reduced(3));
    // Loopback neo day trang preset + hang nut preset ngay tren, bang
    // preset lay phan con lai tron hang: Loopback luon trong khung anh
    // o moi chieu cao trang, keo gian dialog thi bang hien them hang.
    loopbackTgl.setBounds(presetArea.removeFromBottom(32).reduced(2));
    auto pr=presetArea.removeFromBottom(32);
    presetDelete.setBounds(pr.removeFromLeft(pr.getWidth()/3).reduced(2));
    presetActive.setBounds(pr.removeFromLeft(pr.getWidth()/2).reduced(2));
    presetStore.setBounds(pr.reduced(2));
    int presetRows=juce::jlimit(1,9,(presetArea.getHeight()-24)/22);
    presetTable.setBounds(presetArea.removeFromTop(24+presetRows*22));}};
  layoutPage(inPage,true);layoutPage(outPage,false);}
};
struct NewMeasurementDialog final:juce::Component{
 juce::Label nameLab{"Name:","Name:"},devLab{"Device:","Device:"};
 juce::Label chLab,meaLab{"Mea Ch:","Mea Ch:"},refLab{"Ref Ch:","Ref Ch:"};
 juce::TextEditor nameEd;juce::ComboBox devBox,chBox,meaBox,refBox;
 juce::TextButton createBtn{"Create +"},createCloseBtn{"Create & Close"};
 bool isTf=false; std::vector<mn::DeviceInfo> devices;
 std::function<bool(juce::String,mn::DeviceInfo,int,int)> onCreate;
 NewMeasurementDialog(bool tf,const std::vector<mn::DeviceInfo>&devs,int selDev):devices(devs){
  isTf=tf;chLab.setText("Ch:",juce::dontSendNotification);
  for(auto*l:{&nameLab,&devLab,&chLab,&meaLab,&refLab}){
   l->setJustificationType(juce::Justification::centredRight);addAndMakeVisible(l);}
  addAndMakeVisible(nameEd);addAndMakeVisible(devBox);
  for(size_t i=0;i<devices.size();++i)if(devices[i].inputChannels>0)
   devBox.addItem(mn::backendName(devices[i].backend)+": "+devices[i].name,(int)i+1);
  if(devBox.getNumItems()==0)devBox.addItem(juce::String::fromUTF8("Chưa thấy thiết bị thu"),999);
  devBox.setSelectedId(selDev>=0&&selDev<(int)devices.size()&&devices[(size_t)selDev].inputChannels>0?selDev+1:devBox.getItemId(0),juce::dontSendNotification);
  for(auto*b:{&chBox,&meaBox,&refBox}){for(int k=1;k<=8;++k)b->addItem("In"+juce::String(k),k);addAndMakeVisible(b);}
  chBox.setSelectedId(1,juce::dontSendNotification);
  meaBox.setSelectedId(1,juce::dontSendNotification);
  refBox.setSelectedId(2,juce::dontSendNotification);
  chLab.setVisible(!isTf);chBox.setVisible(!isTf);
  meaLab.setVisible(isTf);meaBox.setVisible(isTf);
  refLab.setVisible(isTf);refBox.setVisible(isTf);
  addAndMakeVisible(createBtn);addAndMakeVisible(createCloseBtn);
  auto create=[this](bool close){
   int devIdx=devBox.getSelectedId()-1;
   if(devIdx<0||devIdx>=(int)devices.size()||devices[(size_t)devIdx].inputChannels<=0){
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
     juce::String::fromUTF8("Chưa có thiết bị thu"),
     juce::String::fromUTF8("Chưa thấy thiết bị thu hợp lệ, chưa tạo engine."));
    return;}
   int ch1=isTf?meaBox.getSelectedId()-1:chBox.getSelectedId()-1;
   int ch2=isTf?refBox.getSelectedId()-1:1;
   if(ch1<0||ch1>=devices[(size_t)devIdx].inputChannels||(isTf&&(ch2<0||ch2>=devices[(size_t)devIdx].inputChannels))){
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
     juce::String::fromUTF8("Kênh không tồn tại"),
     juce::String::fromUTF8("Thiết bị đã chọn không có kênh này, chưa tạo engine."));
    return;}
   if(isTf&&meaBox.getSelectedId()==refBox.getSelectedId()){
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
     juce::String::fromUTF8("Mea và Ref trùng kênh"),
     juce::String::fromUTF8("TF cần Mea và Ref hai kênh khác nhau (Mea1/Ref2 hoặc Mea2/Ref1)."));
    return;}
   if(!mn::isKnownBackend(devices[(size_t)devIdx].backend)){
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
     juce::String::fromUTF8("Thiết bị chưa rõ đường âm thanh"),
     juce::String::fromUTF8("Thiết bị Unknown không mở được — chọn thiết bị ASIO/WASAPI/Wave khác, chưa tạo engine."));
    return;}
   bool created=onCreate&&onCreate(nameEd.getText().trim(),devices[(size_t)devIdx],ch1,ch2);
   if(created&&close)if(auto*d=findParentComponentOfClass<juce::DialogWindow>())d->exitModalState(1);};
  createBtn.onClick=[create]{create(false);};
  createCloseBtn.onClick=[create]{create(true);};
  nameEd.onReturnKey=[create]{create(true);};
  auto fs=fitDialogSize(360,isTf?250:210);setSize(fs.x,fs.y);
  juce::MessageManager::callAsync([this]{nameEd.grabKeyboardFocus();});}
 void resized()override{
  auto a=getLocalBounds().reduced(16);
  auto row=[&](juce::Component&l,juce::Component&c){
   auto r=a.removeFromTop(34);l.setBounds(r.removeFromLeft(84));c.setBounds(r.reduced(3));};
  row(nameLab,nameEd);row(devLab,devBox);
  if(isTf){row(meaLab,meaBox);row(refLab,refBox);}else row(chLab,chBox);
  a.removeFromTop(6);
  createBtn.setBounds(a.removeFromTop(32).removeFromRight(150).reduced(2));
  createCloseBtn.setBounds(a.removeFromTop(32).removeFromRight(150).reduced(2));}
};
MainComponent::MainComponent(int skinOverride,juce::String view)
 :forcedSkinOverride(skinOverride),initialView(view){
 juce::LookAndFeel::setDefaultLookAndFeel(&suiteLaf);
 setLookAndFeel(&suiteLaf); setWantsKeyboardFocus(true);
 // Nhan nut tieng Viet dat bang fromUTF8 (khai bao trong .h gay mojibake run93).
 {auto U=[](const char*s){return juce::String::fromUTF8(s);};
  peakResetButton.setButtonText(U("Xóa Peak"));
  captureClearButton.setButtonText(U("Xóa trace đã chụp"));
  captureLastButton.setButtonText(U("Xóa trace"));captureLastButton.setTooltip(U("Xóa trace đang chọn"));
  captureHideButton.setButtonText(U("Ẩn/Hiện trace"));
  tfEnableButton.setButtonText(U("TF bật/tắt"));
  giaoThoaButton.setButtonText(U("Giao Thoa"));giaoThoaButton.setTooltip(U("Giao Thoa / Chống hú (Alt+X)"));
  subMapButton.setButtonText(U("SubMap tính delay"));
  polarityButton.setButtonText(U("Kiểm tra cực tính"));
  captureAllButton.setButtonText(U("Chụp tất cả TF"));
  findDelayButton.setButtonText(U("Tìm độ trễ TF"));
  captureTFButton.setButtonText(U("Chụp TF"));
  refreshButton.setButtonText(U("Làm mới thiết bị"));
  openButton.setButtonText(U("Mở thiết bị"));
  startButton.setButtonText(U("Chạy"));
  stopButton.setButtonText(U("Dừng"));
  pinkButton.setButtonText(U("Bật Pink"));
  pink24Button.setButtonText(U("Loopback Pink -24 dBFS (ngắt loa!)"));
  analyzeButton.setButtonText(U("Phân tích loopback"));
  goldenButton.setButtonText(U("Tự kiểm tra đo"));}
 title.setText("MAKE NOISE 0.9.0",juce::dontSendNotification);
 title.setFont(juce::FontOptions("Segoe UI",17.0f,juce::Font::bold)); addAndMakeVisible(title);
 for(auto* c:{(juce::Component*)&backendBox,(juce::Component*)&inputBox,(juce::Component*)&outputBox,
              (juce::Component*)&rateBox,(juce::Component*)&bufferBox,(juce::Component*)&refreshButton,
              (juce::Component*)&openButton,(juce::Component*)&startButton,(juce::Component*)&stopButton,
              (juce::Component*)&pinkButton,(juce::Component*)&pink24Button,(juce::Component*)&analyzeButton,(juce::Component*)&goldenButton,
              (juce::Component*)&status,(juce::Component*)&result,(juce::Component*)&octBox,(juce::Component*)&cursorLabel,(juce::Component*)&splLabel,(juce::Component*)&peakResetButton,(juce::Component*)&findDelayButton,(juce::Component*)&captureTFButton,(juce::Component*)&tfLabel,(juce::Component*)&engineBox,(juce::Component*)&captureAllButton,(juce::Component*)&genBox,(juce::Component*)&polarityButton,(juce::Component*)&genLabel,(juce::Component*)&autoPeqButton,(juce::Component*)&subMapButton,(juce::Component*)&subBox,(juce::Component*)&giaoThoaButton,(juce::Component*)&tfSelBox,(juce::Component*)&tfAvgBox,(juce::Component*)&tfEnableButton,(juce::Component*)&tfDelayBox,(juce::Component*)&tfDelaySlider,(juce::Component*)&tfNameEditor,(juce::Component*)&specNameEditor,(juce::Component*)&tfColorBox,(juce::Component*)&captureClearButton,(juce::Component*)&captureLastButton,(juce::Component*)&captureIdxBox,(juce::Component*)&captureHideButton,(juce::Component*)&tfDeviceBox,(juce::Component*)&specWeightBox,(juce::Component*)&tfOctBox,(juce::Component*)&tfPhaseOctBox,(juce::Component*)&specChanBox,(juce::Component*)&specAvgBox,(juce::Component*)&fftBox,(juce::Component*)&tfChanBox}) addAndMakeVisible(c);
 backendBox.addItem("ASIO",4);backendBox.addItem("WASAPI Exclusive",3);
 backendBox.addItem("WASAPI Shared",2);backendBox.addItem("Wave/WinMM",1);
 // Hien thi ASIO->WASAPI->Wave, id giu enum+1; mac dinh ASIO (id 4).
 backendBox.setSelectedId(4,juce::dontSendNotification);
 rateBox.addItemList({"44100 Hz","48000 Hz","96000 Hz"},1); rateBox.setSelectedId(2);
 bufferBox.addItemList({"128","256","512","1024"},1); bufferBox.setSelectedId(3);
 octBox.addItemList({"1/48 Oct","1/24 Oct","1/12 Oct","1/6 Oct","1/3 Oct"},1); octBox.setSelectedId(1); octBox.setTooltip(juce::String::fromUTF8("Độ mịn Oct của RTA"));
 specWeightBox.addItemList({"None","A","C","InvA","InvC"},1); specWeightBox.setTooltip(juce::String::fromUTF8("Trọng số phổ: None = Z, A, C")); specWeightBox.setSelectedId(1,juce::dontSendNotification);
 specWeightBox.onChange=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);engine.tfSettings[i].specWeight=selId(specWeightBox,1,5,1)-1;specSmooth[i].clear();saveSettings();};
 specNameEditor.setTextToShowWhenEmpty(juce::String::fromUTF8("Tên Spectrum"),juce::Colours::grey); specNameEditor.onReturnKey=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);engine.tfSettings[i].specName=specNameEditor.getText();saveSettings();repaint();};
 cursorLabel.setText("",juce::dontSendNotification);
 splLabel.setText(juce::String::fromUTF8("SPL tương đối (A): -- dB (chưa có calibrator)"),juce::dontSendNotification);
 peakResetButton.onClick=[this]{engine.resetSpectrumPeak(selId(tfSelBox,1,4,1)-1);readoutPeakMax=0;};
 tfLabel.setText(juce::String::fromUTF8("TF: Trễ 0.00 ms"),juce::dontSendNotification);
 engineBox.addItemList({"1 engine","2 engine","3 engine","4 engine"},1); engineBox.setSelectedId(1);
 engineBox.onChange=[this]{syncEngineCount();}; // khong tu tao the: chi + Spectrum/+ TF Engine moi khai
 tfSelBox.addItemList({"TF1 xanh","TF2 cam",juce::String::fromUTF8("TF3 hồng"),juce::String::fromUTF8("TF4 trắng")},1); tfSelBox.setSelectedId(1);
 tfAvgBox.addItemList({"0","1","2","4","6","8","16","32","64"},1); tfAvgBox.setSelectedId(5);
 tfAvgBox.onChange=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1); int vals[]={0,1,2,4,6,8,16,32,64}; engine.tfSettings[i].avgDepth=vals[juce::jlimit(0,8,tfAvgBox.getSelectedId()-1)];
  saveSettings();};
 tfDelayBox.addItemList({juce::String::fromUTF8("Trễ -5ms"),juce::String::fromUTF8("Trễ -2ms"),juce::String::fromUTF8("Trễ -1ms"),juce::String::fromUTF8("Trễ -0.5ms"),juce::String::fromUTF8("Trễ 0ms"),juce::String::fromUTF8("Trễ +0.5ms"),juce::String::fromUTF8("Trễ +1ms"),juce::String::fromUTF8("Trễ +2ms"),juce::String::fromUTF8("Trễ +5ms"),juce::String::fromUTF8("Trễ +10ms")},1); tfDelayBox.setSelectedId(5); tfDelaySlider.setRange(-100,100,0.01); tfDelaySlider.setValue(0,juce::dontSendNotification);
 captureLastButton.onClick=[this]{confirmDeleteTrace(captureIdxBox.getSelectedId()-1);}; captureIdxBox.onChange=[this]{traceBox.setSelectedId(captureIdxBox.getSelectedId(),juce::dontSendNotification);int idx=captureIdxBox.getSelectedId()-1; if(idx>=0)result.setText("Trace "+juce::String(idx+1)+": "+(idx<(int)capture.histMeta.size()?capture.histMeta[idx]:capture.meta[idx%4]),juce::dontSendNotification);}; captureClearButton.onClick=[this]{showDataMenu();}; tfColorBox.addItemList({"Xanh","Cam",juce::String::fromUTF8("Hồng"),juce::String::fromUTF8("Trắng")},1); tfColorBox.setSelectedId(1,juce::dontSendNotification); tfColorBox.onChange=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1); tfColors[i]=selId(tfColorBox,1,4,1)-1; engine.tfSettings[i].specColor=tfColors[i]; saveSettings(); repaint();}; tfNameEditor.onReturnKey=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1); tfNames[i]=tfNameEditor.getText(); if(engine.tfSettings[i].specName.isEmpty())engine.tfSettings[i].specName=tfNames[i]+" Spectrum"; saveSettings();}; tfDelaySlider.onValueChange=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1); engine.tfSettings[i].delayMs=tfDelaySlider.getValue(); tfDelayStatus[i]=0; refreshEngineCards(); if(!tfDelaySlider.isMouseButtonDown())saveSettings();}; tfDelaySlider.onDragEnd=[this]{saveSettings();};
 tfDelayBox.onChange=[this]{int i=selId(tfSelBox,1,4,1)-1; double vals[]={-5,-2,-1,-0.5,0,0.5,1,2,5,10};
  engine.tfSettings[i].delayMs=vals[selId(tfDelayBox,1,10,5)-1]; saveSettings();};
 tfSelBox.onChange=[this]{if(tfSelBox.getSelectedId()>engineCount){tfSelBox.setSelectedId(engineCount,juce::dontSendNotification);} int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1); auto&st=engine.tfSettings[i]; specWeightBox.setSelectedId(st.specWeight+1,juce::dontSendNotification); tfOctBox.setSelectedId(st.bandsPerOctave<=3?1:(st.bandsPerOctave<=6?2:(st.bandsPerOctave<=12?3:(st.bandsPerOctave<=24?4:5))),juce::dontSendNotification); tfPhaseOctBox.setSelectedId(st.phaseBandsPerOctave<=3?1:(st.phaseBandsPerOctave<=6?2:(st.phaseBandsPerOctave<=12?3:(st.phaseBandsPerOctave<=24?4:5))),juce::dontSendNotification); specChanBox.setSelectedId(st.specChan+1,juce::dontSendNotification); specAvgBox.setSelectedId(st.specAvg<0?1:(st.specAvg<=1?2:(st.specAvg<=2?3:(st.specAvg<=4?4:(st.specAvg<=8?5:(st.specAvg<=16?6:(st.specAvg<=32?7:8)))))),juce::dontSendNotification); octBox.setSelectedId(st.specBands>=48?1:(st.specBands>=24?2:(st.specBands>=12?3:(st.specBands>=6?4:5))),juce::dontSendNotification);
  tfAvgBox.setSelectedId(st.avgDepth<=0?1:(st.avgDepth<=1?2:(st.avgDepth<=2?3:(st.avgDepth<=4?4:(st.avgDepth<=6?5:(st.avgDepth<=8?6:(st.avgDepth<=16?7:(st.avgDepth<=32?8:9))))))),juce::dontSendNotification);
  {double dv[]={-5,-2,-1,-0.5,0,0.5,1,2,5,10};int di=5;for(int k=0;k<10;++k)if(st.delayMs<=dv[k]){di=k+1;break;}tfDelayBox.setSelectedId(di,juce::dontSendNotification); tfDelaySlider.setValue(st.delayMs,juce::dontSendNotification);}
  tfChanBox.setSelectedId(st.meaCh>=0&&st.meaCh<8&&st.refCh>=0&&st.refCh<8&&st.meaCh!=st.refCh?st.meaCh*8+st.refCh+1:2,juce::dontSendNotification);
  octBox.setSelectedId(st.specBands>=48?1:(st.specBands>=24?2:(st.specBands>=12?3:(st.specBands>=6?4:5))),juce::dontSendNotification);
  tfNameEditor.setText(tfNames[i],juce::dontSendNotification); specNameEditor.setText(engine.tfSettings[i].specName,juce::dontSendNotification); fftBox.setSelectedId(engine.tfSettings[i].specFft<=4096?1:(engine.tfSettings[i].specFft<=8192?2:(engine.tfSettings[i].specFft<=16384?3:4)),juce::dontSendNotification);
  tfColorBox.setSelectedId(tfColors[i]+1,juce::dontSendNotification);
  tfFrameType[0]=st.tfTopMode==0?0:(st.tfTopMode==1?3:4);
  tfFrameBox[0].setSelectedId(juce::jlimit(0,2,st.tfTopMode)+1,juce::dontSendNotification);
  tfFrameBox[1].setSelectedId(tfFrameIndexForType(1,tfFrameType[1])+1,juce::dontSendNotification);
  tfFrameBox[2].setSelectedId(tfFrameIndexForType(2,tfFrameType[2])+1,juce::dontSendNotification);
  splMeter.calOffset=calOffsetCh[splChannel()];
  calOffsetEditor.setText(juce::String(splMeter.calOffset,1),juce::dontSendNotification);
  tfLabel.setText(juce::StringArray{"TF1 xanh","TF2 cam",juce::String::fromUTF8("TF3 hồng"),juce::String::fromUTF8("TF4 trắng")}[i]+" Mea"+juce::String(st.meaCh+1)+"/Ref"+juce::String(st.refCh+1)+juce::String::fromUTF8(" Trễ ")+juce::String(st.delayMs,1)+"ms Avg"+juce::String(st.avgDepth)+(st.enabled?juce::String::fromUTF8(" bật"):juce::String::fromUTF8(" tắt")),juce::dontSendNotification);};
 for(int mea=0;mea<8;++mea)for(int ref=0;ref<8;++ref)if(mea!=ref)tfChanBox.addItem("Mea"+juce::String(mea+1)+"/Ref"+juce::String(ref+1),mea*8+ref+1);
 tfChanBox.setSelectedId(2);
 tfChanBox.onChange=[this]{int i=tfSelBox.getSelectedId()-1; int c=tfChanBox.getSelectedId()-1;
  int mea=c/8,ref=c%8;
  auto syncBox=[this,i]{auto&st=engine.tfSettings[i];tfChanBox.setSelectedId(st.meaCh>=0&&st.meaCh<8&&st.refCh>=0&&st.refCh<8&&st.meaCh!=st.refCh?st.meaCh*8+st.refCh+1:2,juce::dontSendNotification);};
  if(i<0||i>=4||c<0||mea<0||mea>7||ref<0||ref>7||mea==ref){if(i>=0&&i<4)syncBox();return;}
  engine.setTfChannels(i,mea,ref);engine.resetTfAverage(i);lastTFs[i]={};
  inChanUse[mea]=true;inChanUse[ref]=true;{int mm=0;for(int k=0;k<8;++k)if(inChanUse[k])mm|=1<<k;engine.setChannelUseMask8(mm,(outChanUse[0]?1:0)|(outChanUse[1]?2:0));}
  tfDelayStatus[i]=2; refreshEngineCards(); saveSettings();};
 tfDeviceBox.setEnabled(false); tfDeviceBox.setTextWhenNothingSelected(juce::String::fromUTF8("Thiết bị chung"));
 tfEnableButton.onClick=[this]{int i=selId(tfSelBox,1,4,1)-1; engine.tfSettings[i].enabled=!engine.tfSettings[i].enabled;
  tfCardRunning[i]=engine.tfSettings[i].enabled; // cong tac TF dong bo the, khong lech trang thai
  tfLabel.setText("TF"+juce::String(i+1)+(engine.tfSettings[i].enabled?juce::String::fromUTF8(" bật"):juce::String::fromUTF8(" tắt")),juce::dontSendNotification);
  refreshEngineCards(); saveSettings();};
 // run161: ten ngan vua o chon Ctrl hep (khong con "..."), chi tiet o tooltip.
 genBox.addItemList({"Noise","White","Sine",juce::String::fromUTF8("Vuông"),juce::String::fromUTF8("Quét 1 lượt 10s"),"WAV",juce::String::fromUTF8("Quét nhiễu hồng 1 lượt 10s"),"SMPTE"},1); genBox.setSelectedId(1);
 genBox.setTooltip(juce::String::fromUTF8("Loại tín hiệu phát: Noise/White/Sine/Vuông (cảnh báo)/Quét 1 lượt 10s/WAV/Quét nhiễu hồng 1 lượt 10s/SMPTE 60Hz+7kHz"));
 auto applyGen=[this]{
  double fRaw=genFreqEditor.getText().getDoubleValue();
  double f=(fRaw>0&&std::isfinite(fRaw))?juce::jlimit(10.0,20000.0,fRaw):1000.0;
  int wantType=juce::jlimit(0,7,genBox.getSelectedId()-1);
  // Mac dinh -48, tu tang dan toi muc yeu cau 0. O trong/sai -> -48;
  // "0" hop le. O hien muc yeu cau, nhan hien RMS that sau crest.
  double wantLv=-48.0;
  if(!mn::parseGenLevelDb(genLevelEditor.getText(),wantLv))wantLv=-48.0;
  int curType=engine.generatorType();
  double curLv=engine.generatorRequestedLevelDb();
  double trimDb=juce::jmax(engine.outputTrimDb(0),engine.outputTrimDb(1));
  auto showGen=[this](double req,int gt){
   genLevelEditor.setText(juce::String(req,std::abs(req-std::round(req))<0.05?0:1)+" dB",
                          juce::dontSendNotification);
   double rms=engine.generatorLevelDb();
   double crest=engine.generatorTrimCrestDbForType(gt); // tran Trim cached+loai hien
   double peakCrest=engine.crestDbForType(gt); // nhan peak theo loai dich that
   bool cappedByCrest=engine.levelCappedByCrest(); // wrapper AudioEngine, khong tu tinh lai o UI
   double trimRaw=juce::jmax(engine.outputTrimDb(0),engine.outputTrimDb(1));
   double trim=mn::effectiveTrimDbForActualRmsCapped(rms,crest,trimRaw,
     engine.generatorHoldOutputDb()); // hold khoa dau ra (Electro v10)
   genLabel.setText(juce::String::fromUTF8("Yêu cầu ")+juce::String(req,1)
     +juce::String::fromUTF8(" dB • RMS thật ")+juce::String(rms,1)
     +juce::String::fromUTF8(" dBFS • peak ")+juce::String(rms+peakCrest+trim,1)
     +juce::String::fromUTF8(" • Trim hiệu dụng ")+juce::String(trim,1)+" dB"
     +(cappedByCrest?juce::String::fromUTF8(" • kẹp crest: RMS tối đa ")+juce::String(-0.1-peakCrest,1)+juce::String::fromUTF8(" dBFS"):juce::String()),
     juce::dontSendNotification);};
  // Pending canh bao ma giam muc xuong vung an toan: huy pending/seq
  // ngay, hop cu mo sau khong duoc tang lai muc da bo.
  // Crest canh bao = crest DICH that (Electro v9): Play lai trong
  // fade ban cu crest cao/callback dung khong duoc tinh dau ra theo
  // crest Trim max cached+dich roi bo canh bao WAV crest thap.
  // Crest ban dang nghe (cached) chi xet dau ra hien tai/crosses;
  // crest Trim max van dung rieng cho tran Trim/nhan peak.
  double curCrest=engine.generatorActiveCrestDb();
  double wantCrest=engine.generatorWarningCrestDbForType(wantType);
  // Doi tan so/loai/muc that khi dang pending Trim: hop Trim cu khoa
  // phien cu phai huy, khong de xac nhan ap Trim len phien moi.
  if(genTrimWarnPending&&(std::abs(f-engine.generatorFreq())>0.01
       ||wantType!=curType||std::abs(wantLv-curLv)>0.01)){
   genTrimWarnPending=false;
   genPendingTrim[0]=engine.outputTrimDb(0);
   genPendingTrim[1]=engine.outputTrimDb(1);}
  // Dang pending canh bao/Trim hoac hold RMS ma chi doi tan so (muc
  // yeu cau + loai giu nguyen, ke ca focus roi o tan so): chi doi tan
  // so, giu nguyen pending/hold, KHONG tao lai pending nguy hiem muc
  // yeu cau cu (WAV hold yeu cau 0 RMS giu thap, doi freq khong phai
  // xac nhan tang len 0; pending 0 dang cho cung khong bi tao lai).
  if(engine.pinkEnabled()
     &&mn::genFreqOnlyWhilePendingOrHold(
         genWarnPending||genTrimWarnPending||engine.generatorHoldActive(),
         wantLv,curLv,wantType,curType)){
   // Chi doi freq thi pending nguy hiem (0) khong duoc song tiep:
   // huy hop cu, giu muc an toan dang phat, chi tan so doi.
   // Freq-only huy CA pending Trim (Electro v7), ke ca tan so ghi
   // lai cung gia tri qua focus-lost: hop Trim cu khong ap sau.
   if(genWarnPending){++genPlaySeq;genWarnPending=false;
    genPendingLevel=curLv;genPendingType=-1;}
   if(mn::genFreqOnlyCancelsTrimPending(genTrimWarnPending,
        wantLv,curLv,wantType,curType)){
    genTrimWarnPending=false;
    genPendingTrim[0]=engine.outputTrimDb(0);
    genPendingTrim[1]=engine.outputTrimDb(1);}
   engine.setGenerator(curType,f,curLv,true); // keepHold: RMS giu nguyen
   genBox.setSelectedId(curType+1,juce::dontSendNotification);
   showGen(curLv,curType); return curLv;}
  // Dang cho canh bao ma chi doi tan so/loai (o muc dang hien muc
  // giu an toan): cap nhat pending moi nhat, khong huy pending, tieng
  // giu nguyen tran hold. Giam muc xuong vung an toan that thi huy.
  if(genWarnDropAction(genWarnPending,wantLv,curLv,true)==1){
   // Chi doi loai/tan so o muc an toan dang giu: huy pending nguy
   // hiem cu (0), khong giu 0 cho hop cu ap lai sau. Loai moi neu
   // Vuong se qua canh bao rieng o duoi voi muc an toan hien tai.
   ++genPlaySeq;genWarnPending=false;genPendingLevel=curLv;genPendingType=-1;
   if(!mn::genNeedsWarningCrest(curLv,wantType,wantCrest,trimDb)
      ||mn::genConfirmedAllows(curLv,wantType,wantCrest,trimDb,genConfirmedOutDb,genConfirmedSquareOutDb)){
    engine.setGenerator(wantType,f,curLv,true);
    genBox.setSelectedId(wantType+1,juce::dontSendNotification);
    showGen(curLv,wantType); return curLv;}}
  if(genWarnDropAction(genWarnPending,wantLv,curLv,
       mn::genNeedsWarningCrest(wantLv,wantType,wantCrest,trimDb))==2){
   ++genPlaySeq;genWarnPending=false;genPendingLevel=wantLv;genPendingType=-1;}
  genConfirmedOutDb=-1e9;genConfirmedSquareOutDb=-1e9;
  engine.setGenerator(wantType,f,wantLv);
  showGen(wantLv,wantType); return wantLv;};
 genBox.onChange=[this,applyGen]{
  int gt=selId(genBox,1,8,1)-1;
  if(sweepRunGen!=0&&gt!=sweepGenType)cancelSweepRun(true);
  applyGen();repaintPanels();};
 genFreqEditor.setText("1000",juce::dontSendNotification);
 genFreqEditor.setTextToShowWhenEmpty(juce::String::fromUTF8("Tần số phát (Hz)"),juce::Colours::grey); genFreqEditor.setTooltip(juce::String::fromUTF8("Tần số bộ phát (Hz)"));
 genFreqEditor.onReturnKey=applyGen; genFreqEditor.onFocusLost=applyGen;
 genLevelEditor.setText("-48 dB",juce::dontSendNotification);
 // run163: o muc la TextEditor sua duoc that (khong read-only), chu can
 // giua va le nho de "-48 dB" khong bi cat o DPI100/125/150.
 genLevelEditor.setReadOnly(false);
 genLevelEditor.setJustification(juce::Justification::centred);
 genLevelEditor.setIndents(2,2);
 genLevelEditor.setFont(juce::FontOptions("Segoe UI",14.0f,juce::Font::bold));
 genLevelEditor.setTextToShowWhenEmpty(juce::String::fromUTF8("-48 dB"),juce::Colours::grey); genLevelEditor.setTooltip(juce::String::fromUTF8("Mức phát RMS (dBFS): bấm vào sửa số, Enter áp dụng, mặc định -48 dB, tự tăng dần, giới hạn mức yêu cầu -60 đến 0 dB; nhãn dưới hiện RMS thật sau crest để peak không xén"));
 genLevelEditor.onReturnKey=applyGen; genLevelEditor.onFocusLost=applyGen;
 genTrimEditor.setText("0 dB",juce::dontSendNotification);genTrimEditor.setTooltip(juce::String::fromUTF8("Trim đầu ra (dB): sửa số, Enter áp ngay cả hai kênh"));
 auto applyTrim=[this]{double v=genTrimEditor.getText().getDoubleValue();if(!std::isfinite(v))v=0;v=clampFinite(-60.0,12.0,v);for(int i=0;i<2;++i)engine.setOutputTrimDb(i,v);genTrimEditor.setText(juce::String(v,1)+" dB",juce::dontSendNotification);};
 genTrimEditor.onReturnKey=applyTrim;genTrimEditor.onFocusLost=applyTrim;
 genPlayButton.setButtonText(juce::String::fromUTF8("Phát bộ phát"));
 genPlayButton.onClick=[this,applyGen]{invalidateGenPending();
  if(engine.pinkEnabled()){invalidateGenPending();cancelSweepRun(true);engine.setPinkEnabled(false,engine.pinkLevelDbfs());updateButtons();repaintPanels();return;}
  if(!engine.meters().running.load()){result.setText(juce::String::fromUTF8("Chưa chạy engine: khai I-O rồi bấm Chạy trước khi phát"),juce::dontSendNotification);cursorLabel.setText(result.getText(),juce::dontSendNotification);return;}
  double lv=applyGen(); int gt=selId(genBox,1,8,1)-1;
  uint64_t seq=genPlaySeq,epoch=engine.generatorEpoch(),wavGen=engine.wavGeneration();
  auto inId=engine.openConfig().input.id,outId=engine.openConfig().output.id;
  double trim0=engine.outputTrimDb(0),trim1=engine.outputTrimDb(1);
  double freq0=engine.generatorFreq(); int gt0=gt;
  int outMask=engine.generatorOutputMask();
  int inUse=engine.channelUseInMask(),outUse=engine.channelUseOutMask();
  auto start=[this,lv,seq,epoch,wavGen,inId,outId,trim0,trim1,freq0,gt0,outMask,inUse,outUse]{
   // Khoa Play theo phien: thiet bi/Trim/WAV/epoch/muc/loai/tan so/
   // mask/Use/mat thiet bi doi sau khi hop mo thi hop cu khong phat
   // tren phien moi.
   if(seq!=genPlaySeq||epoch!=engine.generatorEpoch()
      ||wavGen!=engine.wavGeneration()
      ||inId!=engine.openConfig().input.id||outId!=engine.openConfig().output.id
      ||trim0!=engine.outputTrimDb(0)||trim1!=engine.outputTrimDb(1)
      ||outMask!=engine.generatorOutputMask()
      ||inUse!=engine.channelUseInMask()||outUse!=engine.channelUseOutMask()
      ||freq0!=engine.generatorFreq()||engine.deviceLost()
      ||!engine.meters().running.load()
      ||[this,lv]{double v=-48;return !mn::parseGenLevelDb(genLevelEditor.getText(),v)||std::abs(v-lv)>0.01;}()
      ||genBox.getSelectedId()-1!=gt0)return;
   if(mn::genNeedsWarningCrest(lv,gt0,engine.generatorWarningCrestDbForType(gt0),juce::jmax(trim0,trim1))){
     genConfirmedOutDb=mn::genOutputDbCrest(lv,engine.generatorWarningCrestDbForType(gt0),juce::jmax(trim0,trim1));
     genConfirmedSquareOutDb=(gt0==3)?genConfirmedOutDb:-1e9;}
   else{genConfirmedOutDb=-1e9;genConfirmedSquareOutDb=-1e9;}
   if(gt0==4||gt0==6){int se=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);sweepEngine=se;lastSweepRecord=mn::AudioEngine::SweepRecord{};
     sweepRunGen=++sweepGeneration;sweepGenType=gt0;sweepViewTf=tfView;
     sweepMode=mode;sweepXrunBase=engine.timestampXruns();sweepAccumActive=false;
     if(!engine.startSweepRecord(se)){sweepRunGen=0;sweepEngine=-1;result.setText(juce::String::fromUTF8("Không ghi được Mea/Ref: thiếu cặp kênh/sample rate — không phát quét"),juce::dontSendNotification);return;}}
   engine.setPinkEnabled(true,lv);updateButtons();};
  start();};
 genWavButton.setButtonText(juce::String::fromUTF8("Nạp WAV phát"));
 genWavButton.onClick=[this]{wavChooser=std::make_shared<juce::FileChooser>(
   juce::String::fromUTF8("Chọn file WAV"),juce::File(),"*.wav");
  wavChooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,
   [this,chooser=wavChooser](const juce::FileChooser& fc){auto f=fc.getResult();(void)chooser; if(!f.existsAsFile())return;
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(f));
    if(!rd){result.setText(juce::String::fromUTF8("Không đọc được WAV"),juce::dontSendNotification);return;}
    juce::AudioBuffer<float> buf((int)rd->numChannels,(int)juce::jmin<juce::int64>(rd->lengthInSamples,48000*60));
    rd->read(&buf,0,buf.getNumSamples(),0,true,true);
    std::vector<float> mono((size_t)buf.getNumSamples());
    for(int i=0;i<buf.getNumSamples();++i){double s=0;for(int ch=0;ch<buf.getNumChannels();++ch)s+=buf.getSample(ch,i);
     mono[(size_t)i]=(float)(s/juce::jmax(1,buf.getNumChannels()));}
    double dstRate=rateBox.getText().getDoubleValue();
    if(!std::isfinite(dstRate)||dstRate<=0)dstRate=48000;
    auto resampled=mn::resampleAudio(mono,rd->sampleRate,dstRate);
    bool wasPlaying=engine.pinkEnabled();
    invalidateGenPending(); // WAV moi huy hop canh bao/Play phien cu
    engine.setWav(std::move(resampled),dstRate); genWavPath=f.getFullPathName();
    genBox.setSelectedId(6); // applyGen: dang phat giu tran RMS phien cu
    result.setText(juce::String::fromUTF8("Đã nạp WAV ")+f.getFileName()
     +" "+juce::String((int)rd->sampleRate)+"Hz"
     +(std::abs(rd->sampleRate-dstRate)>0.5
       ?juce::String::fromUTF8(" resample về ")+juce::String((int)dstRate)+"Hz"
       :juce::String())
     +juce::String::fromUTF8(" • crest ")+juce::String(engine.crestDbForType(5),1)
     +juce::String::fromUTF8(" dB • RMS thật ")+juce::String(engine.generatorLevelDb(),1)
     +" dBFS"+(wasPlaying?juce::String::fromUTF8(" (giữ mức phiên đang phát, không tự tăng)")
                         :juce::String()),juce::dontSendNotification);});};
 splWeightBox.addItemList({"SPL Z","SPL A","SPL C"},1); splWeightBox.setSelectedId(2,juce::dontSendNotification);
 splWeightBox.onChange=[this]{splMeter.weight=selId(splWeightBox,1,3,2)-1;};
 splSpeedBox.addItemList({"Fast 125ms","Slow 1s"},1); splSpeedBox.setSelectedId(1,juce::dontSendNotification);
 splSpeedBox.onChange=[this]{splMeter.fast=splSpeedBox.getSelectedId()==1;};
 calOffsetEditor.setText("0",juce::dontSendNotification);
 calOffsetEditor.setTextToShowWhenEmpty(juce::String::fromUTF8("Hiệu chỉnh Cal (dB)"),juce::Colours::grey); calOffsetEditor.setTooltip(juce::String::fromUTF8("Hiệu chỉnh Cal Offset (dB) cộng vào SPL"));
 calOffsetEditor.onReturnKey=[this]{double calV=0;
  if(!parseCalOffsetDb(calOffsetEditor.getText(),calV)){
   result.setText(juce::String::fromUTF8("Cal Offset nhập sai (cần số -50 đến 150 dB) — giữ nguyên ")+juce::String(splMeter.calOffset,1)+juce::String::fromUTF8(" dB, không áp, không lưu"),juce::dontSendNotification);
   calOffsetEditor.setText(juce::String(splMeter.calOffset,1),juce::dontSendNotification);return;}
  splMeter.calOffset=calV;calOffsetCh[splChannel()]=splMeter.calOffset;splCalState.calibrated[splChannel()]=false;bool calSaved=splCalState.save(mn::SplCalState::defaultFile());
  if(calSaved){juce::String splErr;splCalState.load(mn::SplCalState::defaultFile(),&splErr);
   splCalLoadWarning=splCalWarningFor(splCalState,splErr);} // nap lai: canh bao theo file that sau luu
  saveSettings();
  result.setText(juce::String::fromUTF8("Cal Offset ")+juce::String(splMeter.calOffset,1)+juce::String::fromUTF8(" dB cộng thật vào SPL")+(calSaved?juce::String():juce::String::fromUTF8(" — không lưu được trạng thái chưa hiệu chuẩn, mở lại có thể thấy calibrated cũ")),juce::dontSendNotification);};
 calOffsetEditor.onFocusLost=calOffsetEditor.onReturnKey;
 splResetButton.setButtonText(juce::String::fromUTF8("Đặt lại SPL/Leq"));
 splResetButton.onClick=[this]{double co=splMeter.calOffset;int w=splMeter.weight;bool fa=splMeter.fast;
  splMeter.reset();splMeter.calOffset=co;splMeter.weight=w;splMeter.fast=fa;splLeqEnergy=0;splLeqTimeSec=0;splLeqCount=0;splPeakA=-120;};
 splExportButton.setButtonText(juce::String::fromUTF8("Xuất log SPL"));
 splExportButton.onClick=[this]{auto txt=splMeter.summary()+splCalLabel();
  juce::SystemClipboard::copyTextToClipboard(txt);
  auto splFile=appDataFile("spl-log.txt");bool ok=splFile.appendText(
   juce::Time::getCurrentTime().toString(true,true)+" "+txt+"\n");
  result.setText(ok?juce::String::fromUTF8("Đã xuất ")+splFile.getFullPathName()+juce::String::fromUTF8(" + sao chép: ")+txt:juce::String::fromUTF8("Chỉ sao chép clipboard, ghi spl-log.txt lỗi: ")+txt,juce::dontSendNotification);};
 scopeTimeBox.addItemList({juce::String::fromUTF8("Scope 5ms"),juce::String::fromUTF8("Scope 20ms"),juce::String::fromUTF8("Scope 100ms")},1);
 scopeTimeBox.setSelectedId(2,juce::dontSendNotification);
 scopeVoltBox.addItemList({juce::String::fromUTF8("Scope ±0.1"),juce::String::fromUTF8("Scope ±0.5"),juce::String::fromUTF8("Scope ±1.0")},1);
 scopeVoltBox.setSelectedId(3,juce::dontSendNotification);
 scopeTrigEditor.setText("0",juce::dontSendNotification);
 scopeTrigEditor.setTextToShowWhenEmpty(juce::String::fromUTF8("Mức kích Scope"),juce::Colours::grey); scopeTrigEditor.setTooltip(juce::String::fromUTF8("Mức kích (trigger) Oscilloscope"));
 scopeFreezeButton.setButtonText(juce::String::fromUTF8("Đóng băng Scope"));
 scopeFreezeButton.setClickingTogglesState(true);
 scopeFreezeButton.onClick=[this]{scopeFrozen=scopeFreezeButton.getToggleState();
  if(scopeFrozen)frozenScope=engine.scopeRing().window(2048,clampFinite(-1.0,1.0,scopeTrigEditor.getText().getDoubleValue()),true);};
 genLabel.setText(juce::String::fromUTF8("Bộ phát RMS -48 dBFS, không tự phát"),juce::dontSendNotification);
 giaoThoaButton.onClick=[this]{
  std::vector<mn::AlignTrace> traces;
  const bool demo=initialView=="giaothoa-demo"||initialView=="giaothoa-smartsum";
  if(demo){
   // Du lieu MAU ghi ro: Full cat thap/Sub cat cao quanh 100 Hz de
   // vung giao tu nhan chat ~50-200 Hz, Sub tre 0,28 ms.
   auto synth=[](int kind,double delayMs){
    mn::TFFrame f;f.valid=true;
    for(int i=0;i<=240;++i){
     double hz=20.0*std::pow(1000.0,i/240.0);
     double fullMag=-10.0*std::log10(1.0+std::pow(100.0/hz,4.0));
     double subMag=-10.0*std::log10(1.0+std::pow(hz/100.0,4.0));
     double mag=kind==0?fullMag:(kind==1?subMag:0.0);
     if(kind==2){double a=std::pow(10.0,fullMag/20.0);
      double b=std::pow(10.0,subMag/20.0);
      double dph=-2.0*3.141592653589793*hz*0.28/1000.0;
      mag=20.0*std::log10(std::max(1e-9,std::sqrt(
       a*a+b*b+2.0*a*b*std::cos(dph))));}
     double ph=-360.0*hz*delayMs/1000.0;
     while(ph>180.0)ph-=360.0;while(ph<=-180.0)ph+=360.0;
     f.centerHz.push_back(hz);f.magDb.push_back(mag);
     f.phaseDeg.push_back(ph);f.coherence.push_back(0.95);}
    return f;};
   traces.push_back({juce::String::fromUTF8("Full mẫu (demo)"),synth(0,0.0)});
   traces.push_back({juce::String::fromUTF8("Sub mẫu (demo)"),synth(1,0.28)});
   traces.push_back({juce::String::fromUTF8("Tổng mẫu (demo)"),synth(2,0.14)});
  }else for(size_t i=0;i<capture.history.size();++i){
   if(capture.kindAt((int)i)!=mn::CaptureStore::kindTF)continue;
   juce::String name=i<capture.histMeta.size()&&capture.histMeta[i].isNotEmpty()
    ?capture.histMeta[i]:juce::String::fromUTF8("Trace ")+juce::String((int)i+1);
   traces.push_back({name,capture.history[i]});}
  juce::DialogWindow::LaunchOptions opts;
  auto* dialog=new GiaoThoaDialog(std::move(traces),
   [this]{return lastTF;},
   [this]{auto ms=feedbackDetector.marks();for(auto&mk:ms)mk.notchGainDb=notchStepDb(mk.notchGainDb);return ms;},
   &presetFileState,[this]{return !engine.deviceLost();});
  if(demo)dialog->seedDemoForScreenshot();
  mn::ui::applySkinToTree(*dialog,lightSkin,nullptr);
  opts.content.setOwned(dialog);
  opts.dialogTitle=juce::String::fromUTF8(demo?"[DỮ LIỆU MẪU] Giao Thoa Smart Sum — ảnh kiểm tra, không phải đo thật":"Giao Thoa Sub–Full / Auto Phase / Auto X-over / Chống hú — chỉ nhập tay DSP");
  opts.dialogBackgroundColour=lightSkin?juce::Colour(0xffe8eaec):juce::Colour(0xff202326);
  opts.escapeKeyTriggersCloseButton=true;
  opts.useNativeTitleBar=true;
  opts.resizable=true;
  opts.componentToCentreAround=this;opts.launchAsync();};
 for(int n=2;n<=8;++n)subBox.addItem(juce::String(n)+" sub",n); subBox.setSelectedId(4);
 subMapButton.setButtonText(juce::String::fromUTF8("SubMap"));subMapButton.setTooltip(juce::String::fromUTF8("SubMap 2D/3D (Alt+M)"));
 subMapButton.onClick=[this]{
  juce::DialogWindow::LaunchOptions opts;
  opts.content.setOwned(new SubMapDialog(selId(subBox,2,8,4),
   &presetFileState,[this]{return !engine.deviceLost();}));
  opts.dialogTitle=juce::String::fromUTF8("SubMap — mô hình điểm nguồn, nhập tay DSP, kiểm chứng TF");
  opts.dialogBackgroundColour=lightSkin?juce::Colour(0xffe8eaec):juce::Colour(0xff202326);
  opts.escapeKeyTriggersCloseButton=true;
  opts.useNativeTitleBar=true;
  opts.resizable=true;
  opts.componentToCentreAround=this;opts.launchAsync();};
 xover3TopButton.setButtonText(juce::String::fromUTF8("X-over 3-way"));xover3TopButton.onClick=[this]{giaoThoaButton.triggerClick();};
  autoXoverTopButton.setButtonText(juce::String::fromUTF8("Auto X-over"));autoXoverTopButton.onClick=[this]{giaoThoaButton.triggerClick();};
  chongHuTopButton.setButtonText(juce::String::fromUTF8("Chống hú"));chongHuTopButton.onClick=[this]{giaoThoaButton.triggerClick();};
  for(auto*b:{&autoPeqButton,&subMapButton,&autoXoverTopButton,&giaoThoaButton,&chongHuTopButton,&xover3TopButton}){addAndMakeVisible(b);b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff202326));b->setColour(juce::TextButton::textColourOffId,juce::Colours::white);}
  autoPeqButton.setButtonText(juce::String::fromUTF8("Auto PEQ"));autoPeqButton.setTooltip(juce::String::fromUTF8("Auto PEQ (Alt+P)"));
 autoPeqButton.onClick=[this]{
  if(capture.countKind(mn::CaptureStore::kindTF)==0){
   result.setText(juce::String::fromUTF8("Auto PEQ: chưa có Capture TF. Chụp TF ở 1-8 vị trí mic trước (không dùng TF live, không dùng Capture Spectrum)"),
    juce::dontSendNotification);return;}
  std::vector<mn::PeqTraceInput> traces;
  for(size_t i=0;i<capture.history.size();++i){
   if(capture.kindAt((int)i)!=mn::CaptureStore::kindTF)continue;
   juce::String name=i<capture.histMeta.size()&&capture.histMeta[i].isNotEmpty()
    ?capture.histMeta[i]:juce::String::fromUTF8("Trace ")+juce::String((int)i+1);
   traces.push_back({name,capture.history[i]});}
  if(traces.empty()){
   result.setText(juce::String::fromUTF8("Auto PEQ: chưa có Capture TF. Chụp TF ở 1-8 vị trí mic trước (không dùng TF live, không dùng Capture Spectrum)"),
    juce::dontSendNotification);return;}
  if(traces.size()>8)traces.erase(traces.begin(),traces.end()-8);
  juce::DialogWindow::LaunchOptions opts;
  opts.content.setOwned(new AutoPeqDialog(std::move(traces)));
  opts.dialogTitle=juce::String::fromUTF8("Auto PEQ — chỉ đề xuất nhập tay DSP");
  opts.dialogBackgroundColour=lightSkin?juce::Colour(0xffe8eaec):juce::Colour(0xff202326);
  opts.escapeKeyTriggersCloseButton=true;
  opts.useNativeTitleBar=true;
  opts.resizable=true;
  opts.componentToCentreAround=this;opts.launchAsync();};
 polarityButton.onClick=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
  auto w=engine.scopeRing().window(8192,0.0,false);
  auto pr=mn::polarityCheck(w.first,w.second,engine.tfSettings[i].delayMs,48000);
  genLabel.setText(juce::String::fromUTF8("Cực tính bù trễ ")+juce::String(engine.tfSettings[i].delayMs,2)
   +juce::String::fromUTF8("ms: tương quan ")+juce::String(pr.corr,2)
   +juce::String::fromUTF8(" chất lượng ")+juce::String(pr.quality*100,0)+"%"
   +(pr.verdict>0?juce::String::fromUTF8(" — cùng cực"):(pr.verdict<0?juce::String::fromUTF8(" — NGƯỢC CỰC")
     :juce::String::fromUTF8(" — chưa rõ (cổng chất lượng chưa đạt, phát Pink + Tìm độ trễ trước)"))),
   juce::dontSendNotification);};
 captureAllButton.onClick=[this]{captureCurrentView(true);};
 findDelayButton.onClick=[this]{
  findDelayForEngine(juce::jlimit(0,3,tfSelBox.getSelectedId()-1));};
 captureTFButton.onClick=[this]{captureCurrentView(false);};
 captureHideButton.onClick=[this]{int idx=captureIdxBox.getSelectedId()-1;if(capture.toggleVisible(idx)){result.setText("Trace "+juce::String(idx+1)+(capture.histVisible[idx]?juce::String::fromUTF8(" hiện"):juce::String::fromUTF8(" ẩn")),juce::dontSendNotification);saveSettings();repaint();}};
 status.setText(juce::String::fromUTF8("Chưa mở thiết bị. Pink không tự phát."),juce::dontSendNotification);
 result.setText(juce::String::fromUTF8("Loopback: Out L -> In1 Mea, Out R -> In2 Ref. Ngắt loa trước Pink -24 dBFS."),juce::dontSendNotification);
 result.setJustificationType(juce::Justification::centredLeft);
 result.setFont(juce::FontOptions("Segoe UI",14.5f,juce::Font::bold));
 status.setJustificationType(juce::Justification::topLeft);
 status.setFont(juce::FontOptions("Segoe UI",14.5f,juce::Font::bold));
 status.setMinimumHorizontalScale(0.65f);result.setMinimumHorizontalScale(0.65f);
 refreshButton.onClick=[this]{refreshDevices();};
 backendBox.onChange=[this]{int bid=backendBox.getSelectedId();
  if(!validBackendIdInt(bid)){ // combo Unknown/ngoai mien: khong mutation, khong map
   result.setText(juce::String::fromUTF8("Đường âm thanh chưa rõ (Unknown) — chưa đổi thiết bị/backend"),juce::dontSendNotification);return;}
  backendChoiceLocked=true;
  // Doi backend tay: bo id thiet bi backend cu de Refresh dien cap cua
  // backend moi, khong coi id cu la thiet bi mat tren backend moi.
  persistedInputId={};persistedOutputId={};ioInTicked=false;ioOutTicked=false;
  ioIncompleteDeclared=false;
  inputBox.setSelectedId(0,juce::dontSendNotification);
  outputBox.setSelectedId(0,juce::dontSendNotification);
  invalidateTfDelayLocks(3); refreshDevices();
  // Ghi tick de lan mo sau biet day la chon tay backend, khong phai
  // backend mac dinh settings tu luu (settings cu khong khoa).
  {int ii=inputBox.getSelectedId()-1,oo=outputBox.getSelectedId()-1;
   bool pairOk=ii>=0&&oo>=0&&ii<(int)devices.size()&&oo<(int)devices.size()
    &&mn::findPairedDevice(devices,ii,false)==oo;
   ioInTicked=pairOk;ioOutTicked=pairOk; // tick Use chi khi cap ghep duoc
   if(pairOk){persistedInputId=devices[(size_t)ii].id;
    persistedOutputId=devices[(size_t)oo].id;}}
  saveSettings();};
 // Chon tay thiet bi thu/phat o Ctrl: khoa lua chon ngay. Refresh/rut
 // USB khong tu nhay backend/cap khac; cam lai thi ve dung id da chon.
 inputBox.onChange=[this]{int i=inputBox.getSelectedId()-1;
  if(i<0||i>=(int)devices.size())return;
  if(!mn::isKnownBackend(devices[(size_t)i].backend)){inputBox.setSelectedId(0,juce::dontSendNotification);
   result.setText(juce::String::fromUTF8("Thiết bị thu Unknown — không chọn, không map sang ASIO/Wave"),juce::dontSendNotification);return;}
  backendChoiceLocked=true;ioInTicked=true;
  persistedInputId=devices[(size_t)i].id;saveSettings();};
 outputBox.onChange=[this]{int i=outputBox.getSelectedId()-1;
  if(i<0||i>=(int)devices.size())return;
  if(!mn::isKnownBackend(devices[(size_t)i].backend)){outputBox.setSelectedId(0,juce::dontSendNotification);
   result.setText(juce::String::fromUTF8("Thiết bị phát Unknown — không chọn, không map sang ASIO/Wave"),juce::dontSendNotification);return;}
  backendChoiceLocked=true;ioOutTicked=true;
  persistedOutputId=devices[(size_t)i].id;saveSettings();}; octBox.onChange=[this]{int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1); int vals[]={48,24,12,6,3}; engine.tfSettings[i].specBands=vals[juce::jlimit(0,4,octBox.getSelectedId()-1)]; specSmooth[i].clear(); saveSettings();};
 tfOctBox.addItemList({"1/3 Oct","1/6 Oct","1/12 Oct","1/24 Oct","1/48 Oct"},1); tfOctBox.setSelectedId(2,juce::dontSendNotification);
 tfOctBox.setTooltip(juce::String::fromUTF8("Độ mịn Oct của Magnitude"));
 tfOctBox.onChange=[this]{int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1);int vals[]={3,6,12,24,48};engine.tfSettings[i].bandsPerOctave=vals[juce::jlimit(0,4,tfOctBox.getSelectedId()-1)];saveSettings();repaint();};
 tfPhaseOctBox.addItemList({"1/3 Oct","1/6 Oct","1/12 Oct","1/24 Oct","1/48 Oct"},1); tfPhaseOctBox.setSelectedId(3,juce::dontSendNotification);
 tfPhaseOctBox.setTooltip(juce::String::fromUTF8("Độ mịn Oct của Phase, độc lập Magnitude"));
 tfPhaseOctBox.onChange=[this]{int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1);int vals[]={3,6,12,24,48};engine.tfSettings[i].phaseBandsPerOctave=vals[juce::jlimit(0,4,tfPhaseOctBox.getSelectedId()-1)];saveSettings();repaint();};
 specChanBox.addItemList({"In1","In2","In3","In4","In5","In6","In7","In8"},1); specChanBox.setSelectedId(1,juce::dontSendNotification);
 specChanBox.onChange=[this]{int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1);engine.tfSettings[i].specChan=selId(specChanBox,1,8,1)-1;specSmooth[i].clear();splMeter.calOffset=calOffsetCh[splChannel()];calOffsetEditor.setText(juce::String(splMeter.calOffset,1),juce::dontSendNotification);
  int sc=engine.tfSettings[i].specChan,ac=engine.inputChannelsActual();
  if(ac>0&&sc>=ac){juce::String m=juce::String::fromUTF8("Thiếu In")+juce::String(sc+1)+juce::String::fromUTF8(": thiết bị chỉ có ")+juce::String(ac)+juce::String::fromUTF8(" kênh vào");
   status.setText(m,juce::dontSendNotification);result.setText(m,juce::dontSendNotification);}
  else if(ac>0){status.setText(engine.status(),juce::dontSendNotification);result.setText(engine.status(),juce::dontSendNotification);}
  saveSettings();};
 fftBox.addItemList({"FFT4096","FFT8192","FFT16384","FFT32768"},1); fftBox.setSelectedId(2,juce::dontSendNotification); fftBox.onChange=[this]{int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1);int vals[]={4096,8192,16384,32768};engine.tfSettings[i].specFft=vals[juce::jlimit(0,3,fftBox.getSelectedId()-1)];specSmooth[i].clear();saveSettings();};
 specAvgBox.addItemList({"-1","1","2","4","8","16","32","64"},1); specAvgBox.setSelectedId(1,juce::dontSendNotification); specAvgBox.setTooltip(juce::String::fromUTF8("Averaging Depth: None = không trung bình"));
 specAvgBox.onChange=[this]{int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1);{int vals[]={-1,1,2,4,8,16,32,64};engine.tfSettings[i].specAvg=vals[juce::jlimit(0,7,specAvgBox.getSelectedId()-1)];}specSmooth[i].clear();saveSettings();}; rateBox.onChange=[this]{saveSettings();}; bufferBox.onChange=[this]{saveSettings();};
 openButton.onClick=[this]{openSelected();};
 startButton.onClick=[this]{startEngineFromUi();};
 stopButton.onClick=[this]{stopEngineFromUi();};
 pinkButton.onClick=[this]{if(engine.pinkEnabled()){invalidateGenPending();cancelSweepRun(true);engine.setPinkEnabled(false,engine.pinkLevelDbfs());updateButtons();repaintPanels();}else genPlayButton.triggerClick();};
 pink24Button.onClick=[this]{invalidateGenPending();
  if(engine.deviceLost()||!engine.meters().running.load()){result.setText(engine.status(),juce::dontSendNotification);updateButtons();return;}
  genConfirmedOutDb=-1e9;genConfirmedSquareOutDb=-1e9;genBox.setSelectedId(1,juce::dontSendNotification);genLevelEditor.setText("-24 dB",juce::dontSendNotification);
  engine.setGeneratorAndReleaseHold(0,1000,-24.0);
  engine.setPinkEnabled(true,-24.0);updateButtons();};
 analyzeButton.onClick=[this]{ if(analyzing.exchange(true)) return; result.setText(juce::String::fromUTF8("Đang phân tích..."),juce::dontSendNotification); updateButtons();
  // analyzeLoopbackAsync: thread chi giu shared_ptr analyzer, khong
  // cham this/engine sau khi khoi dong; done chay tren thread phan
  // tich nen chi marshal summary ve UI qua SafePointer (component
  // huy giua chung thi bo ket qua, khong UAF). analyzing la atomic
  // member: chi reset tren UI thread khi con component; neu component
  // da huy thi khong con ai doc no.
  juce::Component::SafePointer<MainComponent> safe(this);
  bool started=engine.analyzeLoopbackAsync([safe](mn::LoopbackResult r){
   auto summary=r.summary;
   juce::MessageManager::callAsync([safe,summary]{
    if(!safe)return;
    safe->analyzing=false;safe->result.setText(summary,juce::dontSendNotification);safe->updateButtons();});});
  if(!started){analyzing=false;
   result.setText(juce::String::fromUTF8("Phân tích: chưa khởi động được thread phân tích"),juce::dontSendNotification);
   updateButtons();} };
 goldenButton.onClick=[this]{ if(selftestSummaryAction(1)!=1)return; if(analyzing.exchange(true)) return; result.setText(juce::String::fromUTF8("Đang chạy golden..."),juce::dontSendNotification); updateButtons();
  // Golden dung analyzer/engine cuc bo ngay trong thread, khong
  // capture this/engine; ket qua marshal ve UI qua SafePointer.
  juce::Component::SafePointer<MainComponent> safe(this);
  juce::Thread::launch([safe]{
   mn::LoopbackAnalyzer la; mn::SpectrumEngine se; se.prepare(48000);
   mn::TFEngine te; te.prepare(48000);
   auto summary=la.goldenSelfTest().summary+"\n"+juce::String(se.goldenSelfTest())+"\n"+juce::String(te.goldenSelfTest());
   juce::MessageManager::callAsync([safe,summary]{
    if(!safe)return;
    safe->analyzing=false;safe->result.setText(summary,juce::dontSendNotification);safe->updateButtons();});}); };
 // Khung chuan Suite: menu/tab, Data 10%, centre, Ctrl 10%, Command 10 nut.
 const char* menuNames[7]={"File","Config","Options","View","Command","Window","Help"}; for(int i=0;i<7;++i){menuButtons[i].setButtonText(menuNames[i]);addAndMakeVisible(menuButtons[i]);menuButtons[i].setColour(juce::TextButton::buttonColourId,juce::Colour(0xffa5a5a5));menuButtons[i].setColour(juce::TextButton::textColourOffId,juce::Colours::black);menuButtons[i].onClick=[this,i]{showMenu(i);};}
 addAndMakeVisible(tabButton);tabButton.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff202326));tabButton.setColour(juce::TextButton::textColourOffId,juce::Colours::white);
 tabButton.setButtonText("Default Tab");
 tabButton.onClick=[this]{if(tabs.size()>1){int n=(activeTab+1)%(int)tabs.size();
  selectTabFromUi(n);}else{tfView=false;resized();repaint();}};
 // CI283: Start/Stop + Preset ngay tren thanh tab, dung chung handler
 // that voi nut Ctrl va menu Command/View (khong trang thai rieng).
 tabStartButton.setName("tabStartButton");tabStopButton.setName("tabStopButton");
 tabPresetBox.setName("tabPresetBox");tabBox.setName("tabBox");
 tabStartButton.setButtonText(juce::String::fromUTF8("\u25b6 Chạy"));
 tabStopButton.setButtonText(juce::String::fromUTF8("\u25a0 Dừng"));
 tabStartButton.setTooltip(juce::String::fromUTF8("Chạy engine đo (Start)"));
 tabStopButton.setTooltip(juce::String::fromUTF8("Dừng engine đo (Stop)"));
 tabStartButton.onClick=[this]{startEngineFromUi();};
 tabStopButton.onClick=[this]{stopEngineFromUi();};
 for(int i=0;i<9;++i)tabPresetBox.addItem(juce::String::fromUTF8("Preset ")+juce::String(i+1),i+1);
 tabPresetBox.setTextWhenNothingSelected(juce::String::fromUTF8("Preset xem"));
 tabPresetBox.setTooltip(juce::String::fromUTF8("Gọi Preset xem 1-9 (đồng bộ menu View > Gọi Preset, phím 1-9)"));
 tabPresetBox.onChange=[this]{int n=tabPresetBox.getSelectedId()-1;
  if(n>=0&&n<9)applyPreset(n,false);};
 addAndMakeVisible(tabStartButton);addAndMakeVisible(tabStopButton);
 addAndMakeVisible(tabPresetBox);
 for(auto*b:{&tabStartButton,&tabStopButton}){
  b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff646b70));
  b->setColour(juce::TextButton::textColourOffId,juce::Colours::white);}
 tabPresetBox.setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff282d31));
 tabPresetBox.setColour(juce::ComboBox::textColourId,juce::Colours::white);
 addAndMakeVisible(commandBar);
 commandBar.buttons[0].onClick=[this]{showData=!showData;resized();repaint();};
 commandBar.buttons[1].onClick=[this]{captureTFButton.triggerClick();};
 commandBar.buttons[2].onClick=[this]{captureAllButton.triggerClick();};
 commandBar.buttons[3].onClick=[this]{for(auto&v:specSmooth)v.clear();spectroHistory.clear();engine.resetSpectrumPeak();result.setText(juce::String::fromUTF8("Đã đặt lại trung bình phổ/Peak"),juce::dontSendNotification);repaint();};
 commandBar.buttons[4].onClick=[this]{tfView=false;resized();repaint();};
 commandBar.buttons[5].onClick=[this]{tfView=true;resized();repaint();};
 commandBar.buttons[6].onClick=[this]{for(auto&v:traceDbOffset)v=0;
  int idx=captureIdxBox.getSelectedId()-1;
  if(capture.isValidIndex(idx))capture.setOffset(idx,0);
  result.setText(juce::String::fromUTF8("Đã xóa độ lệch dB trace/capture đang chọn"),juce::dontSendNotification);
  saveSettings();repaint();};
 auto offsetStep=[this](double step){
  int idx=captureIdxBox.getSelectedId()-1;
  if(capture.isValidIndex(idx)
     &&capture.kindAt(idx)==(tfView?mn::CaptureStore::kindTF
                                   :mn::CaptureStore::kindSpectrum)){
   capture.setOffset(idx,capture.offsetAt(idx)+step);
   result.setText(juce::String::fromUTF8("Capture ")+juce::String(idx+1)
    +juce::String::fromUTF8(" lệch dB ")+juce::String(capture.offsetAt(idx),1),
    juce::dontSendNotification);saveSettings();}
  else{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);traceDbOffset[i]+=step;
   result.setText(tfNames[i]+juce::String::fromUTF8(" lệch dB ")
    +juce::String(traceDbOffset[i],1),juce::dontSendNotification);}
  repaint();};
 commandBar.buttons[7].onClick=[this,offsetStep]{offsetStep(1);};
 commandBar.buttons[8].onClick=[this,offsetStep]{offsetStep(-1);};
 commandBar.buttons[9].onClick=[this]{showCtrl=!showCtrl;resized();repaint();};
 startButton.setTooltip(juce::String::fromUTF8("Chạy engine đo"));stopButton.setTooltip(juce::String::fromUTF8("Dừng engine đo"));
 pinkButton.setTooltip(juce::String::fromUTF8("Bật/tắt Pink -48 dBFS (G), không tự phát"));
 findDelayButton.setTooltip(juce::String::fromUTF8("Tìm độ trễ TF đang chọn (L)"));
 addAndMakeVisible(dataViewport);addAndMakeVisible(ctrlViewport);
 dataViewport.setViewedComponent(&dataContent,false);ctrlViewport.setViewedComponent(&ctrlContent,false);
 dataViewport.setScrollBarsShown(true,false);ctrlViewport.setScrollBarsShown(true,false);
 for(auto*vp:{&dataViewport,&ctrlViewport}){vp->setScrollBarThickness(14);
  vp->getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId,juce::Colour(0xffff8a00));
  vp->getVerticalScrollBar().setColour(juce::ScrollBar::trackColourId,juce::Colour(0xff3a4147));} // run136: thanh cuon doc ro, khong cuon ngang
 dataTitle.setText("Data",juce::dontSendNotification);ctrlTitle.setText("Ctrl",juce::dontSendNotification);
 for(auto*c:{(juce::Component*)&dataTitle,(juce::Component*)&captureIdxBox,(juce::Component*)&captureHideButton,(juce::Component*)&captureLastButton,(juce::Component*)&captureClearButton,(juce::Component*)&status})dataContent.addAndMakeVisible(c);
 for(auto*c:{(juce::Component*)&ctrlTitle,(juce::Component*)&backendBox,(juce::Component*)&inputBox,(juce::Component*)&outputBox,(juce::Component*)&rateBox,(juce::Component*)&bufferBox,(juce::Component*)&refreshButton,(juce::Component*)&openButton,(juce::Component*)&startButton,(juce::Component*)&stopButton,(juce::Component*)&pinkButton,(juce::Component*)&pink24Button,(juce::Component*)&analyzeButton,(juce::Component*)&goldenButton,(juce::Component*)&peakResetButton,(juce::Component*)&findDelayButton,(juce::Component*)&captureTFButton,(juce::Component*)&captureAllButton,(juce::Component*)&engineBox,(juce::Component*)&tfSelBox,(juce::Component*)&tfAvgBox,(juce::Component*)&tfEnableButton,(juce::Component*)&tfDelayBox,(juce::Component*)&tfDelaySlider,(juce::Component*)&tfNameEditor,(juce::Component*)&specNameEditor,(juce::Component*)&tfColorBox,(juce::Component*)&tfDeviceBox,(juce::Component*)&specWeightBox,(juce::Component*)&specAvgBox,(juce::Component*)&fftBox,(juce::Component*)&tfChanBox,(juce::Component*)&genBox,(juce::Component*)&genFreqEditor,(juce::Component*)&genLevelEditor,(juce::Component*)&genTrimEditor,(juce::Component*)&genPlayButton,(juce::Component*)&genWavButton,(juce::Component*)&genLabel,(juce::Component*)&polarityButton,(juce::Component*)&subBox,(juce::Component*)&tfLabel,(juce::Component*)&splLabel})ctrlContent.addAndMakeVisible(c);
 for(auto*parent:{&dataContent,&ctrlContent})for(int i=0;i<parent->getNumChildComponents();++i){auto*c=parent->getChildComponent(i);
  if(auto*b=dynamic_cast<juce::TextButton*>(c)){b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff646b70));b->setColour(juce::TextButton::textColourOffId,juce::Colours::white);}
  if(auto*l=dynamic_cast<juce::Label*>(c)){l->setColour(juce::Label::textColourId,juce::Colours::white);l->setJustificationType(juce::Justification::centredLeft);l->setMinimumHorizontalScale(0.6f);}
  if(auto*b=dynamic_cast<juce::ComboBox*>(c)){b->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff282d31));b->setColour(juce::ComboBox::textColourId,juce::Colours::white);}}
 title.setColour(juce::Label::textColourId,juce::Colours::white);result.setColour(juce::Label::textColourId,juce::Colours::white);
 cursorLabel.setColour(juce::Label::backgroundColourId,juce::Colour(0xffffa300));cursorLabel.setColour(juce::Label::textColourId,juce::Colours::black);cursorLabel.setJustificationType(juce::Justification::centred);cursorLabel.setFont(juce::FontOptions("Segoe UI",22.0f,juce::Font::bold));
 // --- Chuc nang bo sung ---
 gearButton.setButtonText(juce::String::fromUTF8("\u2699")); dataMenuButton.setButtonText(juce::String::fromUTF8("\u2630"));
 gearButton.setTooltip(juce::String::fromUTF8("Graph Settings: thang dB/tần số (Alt+S)"));
 dataMenuButton.setTooltip(juce::String::fromUTF8("Menu Data Bar: sắp xếp/ẩn/hiện trace"));
 addTabButton.setTooltip(juce::String::fromUTF8("Thêm tab mới")); closeTfButton.setTooltip(juce::String::fromUTF8("Đóng/hiện khung TF"));
 peakHoldButton.setTooltip(juce::String::fromUTF8("Giữ đỉnh RTA (P)")); peakHoldButton.setClickingTogglesState(true); peakHoldButton.setToggleState(true,juce::dontSendNotification);
 const char* modeNames[3]={"Real Time","Impulse","SPL"}; for(int i=0;i<3;++i){modeButtons[i].setButtonText(modeNames[i]);addAndMakeVisible(modeButtons[i]);modeButtons[i].setClickingTogglesState(true);
  modeButtons[i].onClick=[this,i]{setMode(i);};}
 modeButtons[0].setToggleState(true,juce::dontSendNotification);
 modeButtons[1].setTooltip(juce::String::fromUTF8("Impulse Mode (I): Live IR từ TF phức, đỉnh trực tiếp ms/m"));
 modeButtons[2].setTooltip(juce::String::fromUTF8("SPL Mode (Alt+H): SPL lớn A/C/Z tương đối"));
 peakHoldButton.onClick=[this]{peakHoldOn=peakHoldButton.getToggleState();if(peakHoldOn)engine.resetSpectrumPeak();repaint();};
 gearButton.onClick=[this]{showGraphSettings();};
 closeTfButton.onClick=[this]{showTfFrame=true;tfSlotVisible[0]=tfSlotVisible[1]=tfSlotVisible[2]=true;resized();repaint();saveSettings();};
 addTabButton.onClick=[this]{tabs[activeTab]={tabs[activeTab].name,tfView,showData,showCtrl,mode};
  TabState nt;nt.name="Tab "+juce::String((int)tabs.size()+1);tabs.push_back(nt);activeTab=(int)tabs.size()-1;
  tabBox.addItem(nt.name,(int)tabs.size());tabBox.setSelectedId((int)tabs.size(),juce::dontSendNotification);
  tfView=false;showData=true;showCtrl=true;setMode(0);resized();repaint();saveSettings();};
 tabBox.addItem("Default Tab",defaultTabId());tabBox.setSelectedId(defaultTabId(),juce::dontSendNotification);
 tabBox.onChange=[this]{int n=tabIndexFromId(tabBox.getSelectedId(),(int)tabs.size(),activeTab);if(n<0)return;
  tabs[activeTab]={tabs[activeTab].name,tfView,showData,showCtrl,mode};activeTab=n;
  tfView=tabs[n].tfView;showData=tabs[n].showData;showCtrl=tabs[n].showCtrl;setMode(tabs[n].mode);resized();repaint();saveSettings();};
 searchEditor.setTextToShowWhenEmpty(juce::String::fromUTF8("Tìm capture"),juce::Colours::grey);searchEditor.setTooltip(juce::String::fromUTF8("Tìm trace trong Session Data"));
 searchEditor.setFont(juce::FontOptions("Segoe UI",14.5f,juce::Font::plain));
 searchEditor.onTextChange=[this]{rebuildTraceList();};
 dataMenuButton.onClick=[this]{showDataMenu();};
 addAndMakeVisible(gearButton);addAndMakeVisible(closeTfButton);
 dataContent.addAndMakeVisible(dataMenuButton);dataContent.addAndMakeVisible(searchEditor);dataContent.addAndMakeVisible(searchLabel);
 ctrlContent.addAndMakeVisible(peakHoldButton);
 for(auto&b:modeButtons)ctrlContent.addAndMakeVisible(b);
 addAndMakeVisible(tabBox);addAndMakeVisible(addTabButton);
 for(auto*b:{&modeButtons[0],&modeButtons[1],&modeButtons[2],&peakHoldButton,&dataMenuButton,&gearButton,&closeTfButton,&addTabButton}){
  b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff646b70));b->setColour(juce::TextButton::textColourOffId,juce::Colours::white);}
 searchLabel.setColour(juce::Label::textColourId,juce::Colours::white);

 // --- Giai doan 9: Mic Correction / Import CSV / blanking / GD / unwrap /
 // Delay Tracking / MTW. Tat ca nut chay that, khong nut gia. ---
 {auto U=[](const char*s){return juce::String::fromUTF8(s);};
  micCorrButton.setButtonText(U("Nạp Mic Correction CSV"));
  micCorrButton.setTooltip(U("Nạp đường cong hiệu chuẩn mic Hz,dB, áp vào Spectrum + TF Magnitude"));
  micCorrClearButton.setButtonText(U("Tắt Mic Correction"));
  importCsvButton.setButtonText(U("Import trace (.trf/.srf/.csv)"));
  importCsvButton.setTooltip(U("Nạp thêm trace: .trf đúng TF, .srf đúng Spectrum, CSV theo nhãn [TF]/[Spectrum] hoặc view hiện tại; lỗi giữ nguyên Data Bar"));
  cohBlankBox.addItemList({U("Coherence blanking tắt"),"Blanking <50%",
   "Blanking <70%","Blanking <90%"},1);
  cohBlankBox.setSelectedId(1,juce::dontSendNotification);
  cohBlankBox.onChange=[this]{repaint();};
  gdButton.setButtonText("Group Delay");
  gdButton.setClickingTogglesState(true);
  gdButton.setTooltip(U("Group Delay từ Phase unwrap; đúng khi trễ dư nhỏ sau Tìm độ trễ, trễ lớn bị alias pha dải Oct"));
  gdButton.onClick=[this]{repaint();};
  unwrapButton.setButtonText("Phase Unwrap");
  unwrapButton.setClickingTogglesState(true);
  unwrapButton.onClick=[this]{repaint();};
  delayTrackButton.setButtonText(U("Delay Tracking"));
  delayTrackButton.setClickingTogglesState(true);
  delayTrackButton.setTooltip(U("Bám độ trễ TF liên tục (cổng Coherence), chỉnh delay từng bước nhỏ"));
  delayTrackButton.onClick=[this,U]{delayTracking=delayTrackButton.getToggleState();
   trackButton.setToggleState(delayTracking,juce::dontSendNotification);
   delayTracker.reset();irTracker.reset();trackTick=0;
   result.setText(delayTracking
    ?U("Delay Tracking bật: bám khi Coherence đủ, nhảy đơn lẻ bị giữ")
    :U("Delay Tracking tắt"),juce::dontSendNotification);};
  applyIrButton.setButtonText(U("Áp delay IR"));
  applyIrButton.setTooltip(U("Áp đỉnh trực tiếp Live IR làm reference delay TF đang chọn"));
  applyIrButton.onClick=[this,U]{findDelayButton.triggerClick();};
  mtwStartEditor.setText("-1",juce::dontSendNotification);
  mtwStartEditor.setTextToShowWhenEmpty(U("MTW bắt đầu (ms)"),juce::Colours::grey); mtwStartEditor.setTooltip(U("MTW bắt đầu (ms)"));
  mtwLenEditor.setText("5",juce::dontSendNotification);
  mtwLenEditor.setTextToShowWhenEmpty(U("MTW độ dài (ms)"),juce::Colours::grey); mtwLenEditor.setTooltip(U("MTW độ dài (ms)"));
  mtwButton.setButtonText(U("Tính MTW từ TF"));
  mtwButton.setTooltip(U("Cửa sổ thời gian trên IR suy từ TF, vẽ magenta trên khung TF"));
  mtwButton.onClick=[this,U]{
   if(!lastTF.valid||lastTF.centerHz.empty()){
    result.setText(U("MTW: chưa có TF hợp lệ, chạy đo TF trước"),
     juce::dontSendNotification);return;}
   auto lir=engine.liveIr(juce::jlimit(0,3,tfSelBox.getSelectedId()-1));
   if(lir.valid)liveIr=lir;
   if(!liveIr.valid){result.setText(U("MTW: chưa có Live IR hợp lệ"),
     juce::dontSendNotification);return;}
   const std::vector<double>& ir=liveIr.samples;
   int zeroIdx=(int)std::lround(-liveIr.startMs/1000.0*liveIr.sampleRate);
   double startMs=clampFinite(-5.0,20.0,mtwStartEditor.getText().getDoubleValue());
   double lenMs=clampFinite(0.5,50.0,mtwLenEditor.getText().getDoubleValue());
   mtw=mn::mtwSpectrum(ir,liveIr.sampleRate,zeroIdx,startMs,lenMs);
   tfView=true;resized();repaint();
   result.setText(U("MTW cửa sổ ")+juce::String(startMs,1)+".."
    +juce::String(startMs+lenMs,1)
    +U("ms vẽ magenta trên TF (Live IR từ TF phức)"),
    juce::dontSendNotification);};
  micCorrButton.onClick=[this]{
   micChooser=std::make_shared<juce::FileChooser>(
    juce::String::fromUTF8("Chọn Mic Correction CSV (Hz,dB)"),
    juce::File(),"*.csv;*.txt");
   micChooser->launchAsync(
    juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,
    [this,chooser=micChooser](const juce::FileChooser& fc){auto f=fc.getResult();(void)chooser;
     if(!f.existsAsFile())return;
     juce::String err;mn::Curve curve;
     if(mn::parseCurveCsv(f.loadFileAsString(),curve,err)){
      micCurve=curve;micCorrOn=true;
      bool saved=writeAtomicText(appDataFile("mic-correction.csv"),f.loadFileAsString());
      result.setText(juce::String::fromUTF8("Mic Correction bật: ")
       +f.getFileName()+" ("+juce::String((int)micCurve.size())
       +juce::String::fromUTF8(" điểm) áp Spectrum + TF Magnitude")
       +(saved?juce::String():juce::String::fromUTF8(" — không lưu được mic-correction.csv, mở lại sẽ mất")),
       juce::dontSendNotification);}
     else result.setText(juce::String::fromUTF8("Mic Correction lỗi: ")+err,
      juce::dontSendNotification);});};
  micCorrClearButton.onClick=[this]{micCorrOn=false;
   auto appMic=appDataFile("mic-correction.csv");auto cwdMic=juce::File::getCurrentWorkingDirectory().getChildFile("mic-correction.csv");
   appMic.deleteFile();cwdMic.deleteFile();
   bool gone=!appMic.existsAsFile()&&!cwdMic.existsAsFile();
   result.setText(gone?juce::String::fromUTF8("Mic Correction tắt"):juce::String::fromUTF8("Mic Correction phiên này đã tắt nhưng không xóa được file, mở lại có thể tự bật lại"),
    juce::dontSendNotification);};
  importCsvButton.onClick=[this]{
   importChooser=std::make_shared<juce::FileChooser>(
    juce::String::fromUTF8("Chọn trace .trf (TF), .srf (Spectrum) hoặc CSV"),
    juce::File(),"*.trf;*.srf;*.csv;*.txt");
   importChooser->launchAsync(
    juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,
    [this,chooser=importChooser](const juce::FileChooser& fc){auto f=fc.getResult();(void)chooser;
     if(f==juce::File())return; // huy chon: giu nguyen, khong bao loi
     auto fail=[this](const juce::String&err){
      result.setText(juce::String::fromUTF8("Import trace lỗi: ")+err,
       juce::dontSendNotification);};
     if(!f.existsAsFile()){
      fail(juce::String::fromUTF8("không thấy file ")+f.getFullPathName()
       +juce::String::fromUTF8(" - giữ nguyên Data Bar"));return;}
     if(f.getSize()>64*1024*1024){
      fail(juce::String::fromUTF8("file quá lớn (>64 MB) - giữ nguyên Data Bar"));
      return;}
     std::vector<ImportedCaptureTrace> imported;
     juce::String warning,err;
     const int fallbackKind=tfView?mn::CaptureStore::kindTF
                                  :mn::CaptureStore::kindSpectrum;
     if(!parseImportedCaptureFile(f,f.loadFileAsString(),fallbackKind,
                                  imported,warning,err)){
      fail(err.isNotEmpty()?err
       :juce::String::fromUTF8("file không có trace hợp lệ - giữ nguyên Data Bar"));
      return;}
     syncTraceMeta();int evicted=0;
     if(!applyImportedCaptureTraces(capture,traceFolder,traceArchived,
                                    imported,evicted)){
      fail(juce::String::fromUTF8("trace trong file không hợp lệ - giữ nguyên Data Bar"));
      return;}
     int tfCount=0,specCount=0;bool noCoh=true;
     for(const auto&t:imported){
      if(t.kind==mn::CaptureStore::kindTF)++tfCount;else ++specCount;
      for(double v:t.frame.coherence)
       if(std::isfinite(v)&&v>0)noCoh=false;}
     rebuildTraceList();saveSettings();repaint();
     result.setText(juce::String::fromUTF8("Đã nạp thêm ")
      +juce::String((int)imported.size())
      +juce::String::fromUTF8(" trace từ ")+f.getFileName()
      +" (TF "+juce::String(tfCount)+", Spectrum "+juce::String(specCount)
      +juce::String::fromUTF8("); tổng ")
      +juce::String((int)capture.history.size())+" trace"
      +(evicted>0?juce::String::fromUTF8("; lịch sử tối đa 32 nên ")
        +juce::String(evicted)
        +juce::String::fromUTF8(" trace cũ nhất đã bị đẩy ra"):juce::String())
      +(warning.isNotEmpty()?juce::String::fromUTF8(" — cảnh báo: ")+warning
                            :juce::String())
      +(noCoh?juce::String::fromUTF8("; không có Coherence hợp lệ, Auto PEQ/Giao Thoa sẽ loại vùng này")
             :juce::String()),juce::dontSendNotification);});};
  for(auto*c:{(juce::Component*)&micCorrButton,(juce::Component*)&micCorrClearButton,
              (juce::Component*)&importCsvButton,(juce::Component*)&cohBlankBox,
              (juce::Component*)&gdButton,(juce::Component*)&unwrapButton,
              (juce::Component*)&delayTrackButton,(juce::Component*)&applyIrButton,(juce::Component*)&mtwStartEditor,
              (juce::Component*)&mtwLenEditor,(juce::Component*)&mtwButton})
   ctrlContent.addAndMakeVisible(c);
  for(auto*b:{&micCorrButton,&micCorrClearButton,&importCsvButton,
              &gdButton,&unwrapButton,&delayTrackButton,&applyIrButton,&mtwButton}){
   b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff646b70));
   b->setColour(juce::TextButton::textColourOffId,juce::Colours::white);}
 }
 {auto U=[](const char*s){return juce::String::fromUTF8(s);};
  const char* groups[8]={"Trace đã chụp","Chế độ đo","Thiết bị / I-O",
   "Bộ phát / Cực tính","Công cụ","Transfer Function","SPL / Oscilloscope",
   "Nâng cao"};
  for(int i=0;i<8;++i){groupLabels[i].setText(U(groups[i]),
    juce::dontSendNotification);
   groupLabels[i].setFont(juce::FontOptions("Segoe UI",15.0f,juce::Font::bold));
   groupLabels[i].setJustificationType(juce::Justification::centredLeft);
   if(i==0)dataContent.addAndMakeVisible(groupLabels[i]);
   else ctrlContent.addAndMakeVisible(groupLabels[i]);}
  scopeButton.setButtonText("Oscilloscope");
  scopeButton.setClickingTogglesState(true);
  scopeButton.setTooltip(U("Hiện/ẩn Oscilloscope riêng trên TF View; tắt thì TF đủ 3 khung Lin/Log/ETC, Phase, Magnitude"));
  scopeButton.onClick=[this]{showScope=scopeButton.getToggleState();
   tfView=true;resized();repaint();};
  ctrlContent.addAndMakeVisible(scopeButton);}
 {auto U=[](const char*s){return juce::String::fromUTF8(s);};
  for(int i=0;i<2;++i){specFrameBox[i].addItemList({"RTA","Spectrograph"},1);
   specFrameBox[i].setSelectedId(spectrumFrameType[i]+1,juce::dontSendNotification);
   specFrameBox[i].setTooltip(U("Đổi loại khung này: RTA / Spectrograph"));
   specFrameBox[i].onChange=[this,i]{spectrumFrameType[i]=selId(specFrameBox[i],1,2,1)-1;resized();repaint();saveSettings();};
   addAndMakeVisible(specFrameBox[i]);}
  // Nguyen 2026-12-28: hop khung tren TF chi Lin/Log/ETC; Phase giua
  // va Magnitude duoi giu nguyen, khong doi cho lam mat chuan Suite.
  tfFrameBox[0].addItemList({"Lin","Log","ETC"},1);
  tfFrameBox[1].addItemList({tfFrameOrderLabel(1,0),tfFrameOrderLabel(1,1),
   tfFrameOrderLabel(1,2),tfFrameOrderLabel(1,3)},1);
  tfFrameBox[2].addItemList({tfFrameOrderLabel(2,0),tfFrameOrderLabel(2,1),
   tfFrameOrderLabel(2,2),tfFrameOrderLabel(2,3)},1);
  for(int i=0;i<3;++i){
   tfFrameBox[i].setSelectedId(1,juce::dontSendNotification);
   tfFrameBox[i].setTooltip(U(i==0?"Khung trên TF: Lin % / Log dB / ETC dB từ Live IR thật"
                                  :(i==1?"Khung giữa TF: Phase":"Khung dưới TF: Magnitude")));
   addAndMakeVisible(tfFrameBox[i]);}
  tfFrameBox[1].onChange=[this]{tfFrameType[1]=tfPaneTypeFromSelectedId(1,tfFrameBox[1].getSelectedId());saveSettings();repaint();};
  tfFrameBox[2].onChange=[this]{tfFrameType[2]=tfPaneTypeFromSelectedId(2,tfFrameBox[2].getSelectedId());saveSettings();repaint();};
  tfFrameBox[0].onChange=[this]{
   int sel=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
   int m=juce::jlimit(0,2,tfFrameBox[0].getSelectedId()-1);
   engine.tfSettings[sel].tfTopMode=m; // doi thang ve, khong reset do
   tfFrameType[0]=m==0?0:(m==1?3:4);
   repaint();saveSettings();};
  ctrlReadout.setText(U("0.0 dBFS Peak"),juce::dontSendNotification);
  ctrlReadout.setColour(juce::Label::backgroundColourId,juce::Colours::black);
  ctrlReadout.setColour(juce::Label::textColourId,juce::Colour(0xff39ff14));
  ctrlReadout.setFont(juce::FontOptions("Segoe UI",24.0f,juce::Font::bold));
  ctrlReadout.setJustificationType(juce::Justification::centred);
  ctrlContent.addAndMakeVisible(ctrlReadout);
  sessionLabel.setText(defaultTabSessionLabel(),juce::dontSendNotification);
  sessionLabel.setFont(juce::FontOptions("Segoe UI",15.0f,juce::Font::bold));
  // Cot icon rieng 28px logic (icon 20 + le 2 + khe 6): chu bat dau
  // sau icon o moi DPI 100/125/150, sang/toi; khong dem khoang trang.
  sessionLabel.setBorderSize(juce::BorderSize<int>(0,28,0,0));
  sessionLabel.setJustificationType(juce::Justification::centredLeft);
  traceTreeLabel.setText(U("Chưa có trace"),juce::dontSendNotification);
  traceTreeLabel.setJustificationType(juce::Justification::topLeft);
  dataContent.addAndMakeVisible(sessionLabel);dataContent.addAndMakeVisible(traceTreeLabel);
  captureIdxBox.addMouseListener(this,false);
  closeSpecButton.setTooltip(U("Thêm/đóng khung Spectrograph dưới RTA"));
  closeSpecButton.onClick=[this]{showSpectroFrame=!showSpectroFrame;resized();repaint();};
  addAndMakeVisible(closeSpecButton);
  for(int i=0;i<3;++i){closeTfSlotButton[i].setButtonText("X");
   closeTfSlotButton[i].setTooltip(U("Đóng khung TF này (View > Khung TF để mở lại)"));
   closeTfSlotButton[i].onClick=[this,i]{tfSlotVisible[i]=false;resized();repaint();saveSettings();};
   addAndMakeVisible(closeTfSlotButton[i]);}
  traceBox.setTooltip(U("Trace Capture đang chọn trên đồ thị"));
  traceBox.onChange=[this]{int id=traceBox.getSelectedId();
   if(id>0&&id-1<(int)capture.histMeta.size())
    traceBox.setTooltip(capture.histMeta[id-1]);
   if(id>0)captureIdxBox.setSelectedId(id);};
  addAndMakeVisible(traceBox);
  traceTreeLabel.addMouseListener(this,false);traceBox.addMouseListener(this,false);
  sessionLabel.addMouseListener(this,false);searchIcon.addMouseListener(this,false);
  startButton.setButtonText(U("\u25b6 Chạy"));stopButton.setButtonText(U("\u25a0 Dừng"));
  peakResetButton.setButtonText(U("\u21ba Peak"));findDelayButton.setButtonText(U("\u23f1 Delay"));
 }
 {auto U=[](const char*s){return juce::String::fromUTF8(s);};
  pauseButton.setButtonText(U("\u275a\u275a"));pauseButton.setClickingTogglesState(true);
  pauseButton.setTooltip(U("Tạm dừng hiển thị đo (engine vẫn chạy, bấm lại để tiếp tục)"));
  pauseButton.onClick=[this]{displayPaused=pauseButton.getToggleState();repaint();};
  timerButton.setButtonText(U("\u23f1"));timerButton.setClickingTogglesState(true);
  timerButton.setTooltip(U("Hẹn giờ đo: bật/tắt đồng hồ đo ở Ctrl Bar"));
  timerButton.onClick=[this]{showTimer=timerButton.getToggleState();
   timerViewButton.setToggleState(showTimer,juce::dontSendNotification);
   if(showTimer){timerStartSec=juce::Time::getMillisecondCounterHiRes()/1000.0;timerElapsedSec=0;}
   resized();repaint();};
  ctrlGearButton.setButtonText(U("\u2699"));
  ctrlGearButton.setTooltip(U("Cài đặt Spectrum: thang dB/tần số/Oct"));
  ctrlGearButton.onClick=[this]{showGraphSettings();};
  addEngineButton.setButtonText(U("+ Spectrum Engine"));
  addEngineButton.setTooltip(U("Thêm Spectrum Engine (tối đa 4)"));
  addEngineButton.onClick=[this]{if(tfView)showNewTf(false);else showNewSpectrum(false);};
  trackButton.setTooltip(U("Delay Tracking: tự bám độ trễ TF khi loa/mic dịch chuyển"));
  trackButton.setClickingTogglesState(true);
  trackButton.onClick=[this]{delayTracking=trackButton.getToggleState();
   delayTrackButton.setToggleState(delayTracking,juce::dontSendNotification);
   delayTracker.reset();trackTick=0;saveSettings();};
  ctrlContent.addAndMakeVisible(trackButton);
  for(int i=0;i<4;++i){
   specCards[i].onSelect=[this,i]{tfSelBox.setSelectedId(i+1);refreshEngineCards();repaint();};
   specCards[i].onMenu=[this,i]{juce::PopupMenu m;m.addItem(1,juce::String::fromUTF8("Đổi tên"));m.addItem(2,juce::String::fromUTF8("Xóa engine"));
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&specCards[i]),[this,i](int id){
     if(id==1){tfSelBox.setSelectedId(i+1);specNameEditor.setText(engine.tfSettings[i].specName,juce::dontSendNotification);refreshEngineCards();specNameEditor.grabKeyboardFocus();}
     else if(id==2)deleteEngine(i,false);});};
   tfCards[i].onSelect=[this,i]{tfSelBox.setSelectedId(i+1);refreshEngineCards();repaint();};
   tfCards[i].onMenu=[this,i]{juce::PopupMenu m;m.addItem(1,juce::String::fromUTF8("Đổi tên"));m.addItem(2,juce::String::fromUTF8("Xóa engine"));
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&tfCards[i]),[this,i](int id){
     if(id==1){tfSelBox.setSelectedId(i+1);tfNameEditor.setText(tfNames[i],juce::dontSendNotification);refreshEngineCards();tfNameEditor.grabKeyboardFocus();}
     else if(id==2)deleteEngine(i,true);});};
   specCards[i].onPlay=[this,i]{
    // Engine moi tao dat cardRunning=true nhung chua chay: bam Play lan
    // dau phai Chay ngay, khong toggle tat. Chi toggle khi dang chay that.
    // Start loi thi tra the ve tat, khong hien dang chay gia.
    if(!engine.meters().running.load()){specCardRunning[i]=true;
     if(!startEngineFromUi())specCardRunning[i]=false;}
    else{specCardRunning[i]=!specCardRunning[i];
     bool any=false;for(int k=0;k<4;++k)any=any||specCardRunning[k]||tfCardRunning[k];
     if(!any)stopEngineFromUi();} // tat the cuoi = tat engine that
    refreshEngineCards();updateButtons();};
   tfCards[i].onFindDelay=[this,i]{tfSelBox.setSelectedId(i+1);findDelayForEngine(i);};
   tfCards[i].onPlay=[this,i]{
    if(!engine.meters().running.load()){tfCardRunning[i]=true;engine.tfSettings[i].enabled=true;
     if(!startEngineFromUi()){tfCardRunning[i]=false;engine.tfSettings[i].enabled=false;}}
    else{tfCardRunning[i]=!tfCardRunning[i];engine.tfSettings[i].enabled=tfCardRunning[i];
     bool any=false;for(int k=0;k<4;++k)any=any||specCardRunning[k]||tfCardRunning[k];
     if(!any)stopEngineFromUi();}
    refreshEngineCards();updateButtons();saveSettings();};
   ctrlContent.addAndMakeVisible(specCards[i]);
   ctrlContent.addAndMakeVisible(tfCards[i]);}
  viewButton.setButtonText("View");viewButton.setTooltip(U("Hiện/ẩn Data Bar"));
  viewButton.onClick=[this]{commandBar.buttons[0].triggerClick();};
  timerViewButton.setButtonText("Timer");timerViewButton.setClickingTogglesState(true);
  timerViewButton.setTooltip(U("Hiện/ẩn đồng hồ đo"));
  timerViewButton.onClick=[this]{showTimer=timerViewButton.getToggleState();
   timerButton.setToggleState(showTimer,juce::dontSendNotification);
   if(showTimer){timerStartSec=juce::Time::getMillisecondCounterHiRes()/1000.0;timerElapsedSec=0;}
   resized();repaint();};
  genMinusButton.setButtonText(juce::String::fromUTF8("\u2212"));genPlusButton.setButtonText("+");
  genMinusButton.setTooltip(U("Giảm mức phát 1 dB"));genPlusButton.setTooltip(U("Tăng mức phát 1 dB"));
  auto stepLevel=[this,applyGen](double d){
   // Muc dang cho canh bao thi +/- tiep tuc tu muc yeu cau, khong tu
   // muc an toan dang giu; con lai tu o hien thi/engine that.
   double cur=genPendingLevel;
   if(!genWarnPending&&!mn::parseGenLevelDb(genLevelEditor.getText(),cur))
    cur=engine.generatorRequestedLevelDb();
   double lv=mn::clampGenLevelDb(cur+d);
   genLevelEditor.setText(juce::String(lv,0)+" dB",juce::dontSendNotification);
   // applyGen la cua duy nhat: dang phat fade mem, vuot nguong chua
   // xac nhan thi giu muc an toan + canh bao khong dung tieng; sweep
   // xong (pinkEnabled=false) chi doi muc, KHONG tu phat lai.
   applyGen();
   if(!engine.pinkEnabled()&&!genWarnPending)++genPlaySeq;
   updateButtons();repaintPanels();};
  genMinusButton.onClick=[stepLevel]{stepLevel(-1);};
  genPlusButton.onClick=[stepLevel]{stepLevel(1);};
  genOutputBox.addItemList({"Output","Output L","Output R"},1);
  genOutputBox.setSelectedId(1,juce::dontSendNotification);
  genOutputBox.setTooltip(U("Kênh phát Generator: cả hai / trái / phải"));
  genOutputBox.onChange=[this]{int id=genOutputBox.getSelectedId();
   int mask=id==2?1:(id==3?2:3);
   if(mask!=engine.generatorOutputMask())invalidateGenPending();
   engine.setGeneratorOutputMask(mask);repaintPanels();};
  dataInfoButton.setButtonText(U("\u24d8"));dataInfoButton.setTooltip(U("Thông tin trace đang chọn"));
  dataInfoButton.onClick=[this]{int idx=captureIdxBox.getSelectedId()-1;
   cursorLabel.setText(idx>=0&&idx<(int)capture.histMeta.size()?capture.histMeta[(size_t)idx]
    :juce::String::fromUTF8("Chưa có trace"),juce::dontSendNotification);};
  readoutUnit.setText("dBFS Peak",juce::dontSendNotification);
  readoutMax.setText("Max 0.0",juce::dontSendNotification);
  avgLabel.setText("Averaging Depth:",juce::dontSendNotification);
  engineEmptyHint.setJustificationType(juce::Justification::centred);
  engineEmptyHint.setFont(juce::FontOptions("Segoe UI",12.0f,juce::Font::plain));
  engineEmptyHint.setMinimumHorizontalScale(0.7f);
  ctrlContent.addAndMakeVisible(engineEmptyHint);
  genTitle.setText("Signal Generator",juce::dontSendNotification);
  // CI280: nut Stage5 mo popup Main/Advanced (panel non-modal trong
  // Stage5.h); muc bam vao di dung handler menu that handleMenuId.
  stage5PopupButton.onItem=[this](int id){handleMenuId(id);};
  ctrlContent.addAndMakeVisible(stage5PopupButton);
  timerLabel.setText("00:00",juce::dontSendNotification);
  searchIcon.setText(captureSearchIconText(),juce::dontSendNotification);
  for(auto*l:{&readoutUnit,&readoutMax,&avgLabel,&genTitle,&timerLabel})
   l->setJustificationType(juce::Justification::centred);
  for(auto*c:{(juce::Component*)&pauseButton,(juce::Component*)&timerButton,
              (juce::Component*)&ctrlGearButton,(juce::Component*)&addEngineButton,
              (juce::Component*)&viewButton,(juce::Component*)&timerViewButton,
              (juce::Component*)&genMinusButton,(juce::Component*)&genPlusButton,
              (juce::Component*)&genOutputBox,(juce::Component*)&readoutUnit,
              (juce::Component*)&readoutMax,(juce::Component*)&avgLabel,
              (juce::Component*)&genTitle,(juce::Component*)&timerLabel})
   ctrlContent.addAndMakeVisible(c);
  for(auto*l:{&readoutUnit,&readoutMax}){
  l->setColour(juce::Label::backgroundColourId,juce::Colours::black);
  l->setColour(juce::Label::textColourId,juce::Colours::white);}
 traceTreeLabel.setFont(juce::FontOptions("Segoe UI",14.0f,juce::Font::plain));
 dataContent.addAndMakeVisible(dataInfoButton);
  dataContent.addAndMakeVisible(searchIcon);
  for(auto*b:{&pauseButton,&timerButton,&ctrlGearButton,&addEngineButton,
              &viewButton,&timerViewButton,&genMinusButton,&genPlusButton,&dataInfoButton}){
   b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff646b70));
   b->setColour(juce::TextButton::textColourOffId,juce::Colours::white);}
 }
 std::function<void(juce::Component*)> listen=[&](juce::Component*c){c->addKeyListener(this);for(int i=0;i<c->getNumChildComponents();++i)listen(c->getChildComponent(i));};
 listen(this); addKeyListener(this);
 setSize(1000,720); grabKeyboardFocus(); // mac dinh vua 1024x768, khong cat (run93)
 refreshDevices();
 {juce::String splErr; splCalState.load(mn::SplCalState::defaultFile(),&splErr);
  // partial: kenh tot van dung duoc nhung phai bao ro, khong dung lang le;
  // corrupt: khong tin hieu chuan nao. missing/ok khong canh bao.
  splCalLoadWarning=splCalWarningFor(splCalState,splErr);}
 loadSettings(true);
 if(capture.history.empty()&&initialView.isEmpty()){
  auto autoDir=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Make Noise");autoDir.createDirectory();
  auto autoFile=autoDir.getChildFile("NghiaRTA-autosave.szs");
  if(!autoFile.existsAsFile())autoFile=juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory().getChildFile("NghiaRTA-autosave.szs");
  juce::String szsErr;
  if(autoFile.existsAsFile()){
   if(capture.loadSessionSzsFile(autoFile,&szsErr)){
    syncTraceMeta();rebuildTraceList();
    if(!capture.history.empty())result.setText(juce::String::fromUTF8("Đã nạp Phiên tự lưu ")
     +juce::String((int)capture.history.size())
     +juce::String::fromUTF8(" trace")
     +(szsErr.isNotEmpty()?juce::String::fromUTF8(" — cảnh báo: ")+szsErr:juce::String()),
     juce::dontSendNotification);}
   else if(szsErr.isNotEmpty())
    result.setText(juce::String::fromUTF8("Phiên tự lưu không nạp được: ")+szsErr,
     juce::dontSendNotification);}}
 {auto mf=appDataOrLegacy("mic-correction.csv");
  if(mf.existsAsFile()){juce::String err;mn::Curve curve;
   if(mn::parseCurveCsv(mf.loadFileAsString(),curve,err)){
    micCurve=curve;micCorrOn=true;
    result.setText(juce::String::fromUTF8("Mic Correction bật từ mic-correction.csv (")
     +juce::String((int)micCurve.size())
     +juce::String::fromUTF8(" điểm)"),juce::dontSendNotification);}}}
 applyForcedSkin(); // --darkskin/--lightskin thang uiLightSkin da nap (run105)
 updateButtons(); startTimerHz(20);
 // --view=... chi de CI chup tung man that; khong ghi settings.
 if(initialView.isNotEmpty()){
  if(initialView=="tf"||initialView=="tf-log"||initialView=="tf-etc"||initialView=="spectrum"){
   // Anh CI Capture [DU LIEU MAU]: 2 capture dung loai + 1 capture loai
   // kia de chung minh khong chong cheo view. Khong luu settings that.
   captureDemo=true;tfView=initialView!="spectrum";setMode(0);
   if(tfView){int topMode=initialView=="tf-log"?1:(initialView=="tf-etc"?2:0);
    engine.tfSettings[0].tfTopMode=topMode;
    tfFrameType[0]=topMode==0?0:(topMode==1?3:4);
    tfFrameBox[0].setSelectedId(topMode+1,juce::dontSendNotification);
    liveIr=mn::computeLiveIr(mn::synthTransfer({{5.28,1.0},{13.0,0.25118864315},{21.0,-0.1}},48000,8192),
                             std::vector<double>(4097,0.95),48000,8192);}
   auto synthSpec=[&](double base,double peakHz){
    mn::TFFrame f;f.valid=true;
    for(int i=0;i<=120;++i){double hz=20.0*std::pow(1000.0,i/120.0);
     double db=base+14.0*std::exp(-std::pow(std::log2(hz/peakHz),2.0));
     f.centerHz.push_back(hz);f.magDb.push_back(db);
     f.phaseDeg.push_back(0.0);f.coherence.push_back(0.0);}
    return f;};
   auto synthTf=[&](double delayMs,double gainDb){
    mn::TFFrame f;f.valid=true;
    for(int i=0;i<=120;++i){double hz=20.0*std::pow(1000.0,i/120.0);
     double ph=-360.0*hz*delayMs/1000.0;
     while(ph>180.0)ph-=360.0;while(ph<=-180.0)ph+=360.0;
     f.centerHz.push_back(hz);
     f.magDb.push_back(gainDb-4.0*std::exp(-std::pow(std::log2(hz/120.0),2.0)));
     f.phaseDeg.push_back(ph);f.coherence.push_back(0.95);}
    return f;};
   if(tfView){
    capture.addToHistory(synthTf(0.0,0.0),
     juce::String::fromUTF8("[TF] [DỮ LIỆU MẪU] TF1 Full"),mn::CaptureStore::kindTF);
    capture.addToHistory(synthTf(2.5,-3.0),
     juce::String::fromUTF8("[TF] [DỮ LIỆU MẪU] TF1 Sub trễ 2,5ms"),mn::CaptureStore::kindTF);
    capture.addToHistory(synthSpec(-52.0,250.0),
     juce::String::fromUTF8("[Spectrum] [DỮ LIỆU MẪU] không hiện ở TF"),
     mn::CaptureStore::kindSpectrum);
    lastTFs[0]=synthTf(1.0,-1.0);lastTF=lastTFs[0];lastTFPhase=lastTFs[0];
   }else{
    capture.addToHistory(synthSpec(-54.0,180.0),
     juce::String::fromUTF8("[Spectrum] [DỮ LIỆU MẪU] Spectrum 1 trước"),
     mn::CaptureStore::kindSpectrum);
    capture.addToHistory(synthSpec(-48.0,1000.0),
     juce::String::fromUTF8("[Spectrum] [DỮ LIỆU MẪU] Spectrum 1 sau"),
     mn::CaptureStore::kindSpectrum);
    capture.addToHistory(synthTf(0.0,0.0),
     juce::String::fromUTF8("[TF] [DỮ LIỆU MẪU] không hiện ở Spectrum"),
     mn::CaptureStore::kindTF);
    mn::SpectrumFrame lf;lf.valid=true;
    auto frozen=synthSpec(-50.0,500.0);
    lf.centerHz=frozen.centerHz;lf.bandDb=frozen.magDb;lf.peakDb=frozen.magDb;
    specFrames[0]=lf;lastFrame=lf;specEngineCount=juce::jmax(specEngineCount,1);
   }
   if(tfView){tfEngineCount=juce::jmax(tfEngineCount,1);tfDelayStatus[0]=4;} // mau CI: chi hien tren the (refreshEngineCards), khong ghi de delayMs that
   syncEngineCount();rebuildTraceList();
   result.setText(juce::String::fromUTF8(tfView
    ?"[DỮ LIỆU MẪU] TF khung trên Lin/Log/ETC từ IR mẫu đỉnh 5,28 ms, phản xạ 13 ms -12 dB; Phase/Magnitude + Capture TF, không phải đo thật"
    :"[DỮ LIỆU MẪU] Capture đóng băng màu riêng + legend; capture loại kia không hiện ở view này, không phải đo thật"),
    juce::dontSendNotification);}
  else if(initialView=="scope"){tfView=true;showScope=true;
   scopeButton.setToggleState(true,juce::dontSendNotification);setMode(0);}
  else if(initialView=="impulse"){tfView=false;setMode(1);}
  else if(initialView=="spl"){tfView=false;setMode(2);}
  else if(initialView=="autopeq")autoPeqButton.triggerClick();
  else if(initialView=="submap")subMapButton.triggerClick();
  else if(initialView=="feedback"){
   feedbackDemo=true;tfView=false;showSpectroFrame=true;
   spectrumFrameType[0]=0;spectrumFrameType[1]=1;
   specFrameBox[0].setSelectedId(1,juce::dontSendNotification);
   specFrameBox[1].setSelectedId(2,juce::dontSendNotification);
   mn::SpectrumFrame f;f.valid=true;f.peakDbfs=-22;f.rmsDbfs=-38;
   for(int i=0;i<=240;++i){double hz=20.0*std::pow(1000.0,i/240.0);
    double db=-58.0+10.0*std::exp(-std::pow(std::log2(hz/180.0),2.0));
    if(std::abs(std::log2(hz/1000.0))<0.025)db=-16.0;
    if(std::abs(std::log2(hz/2500.0))<0.025)db=-17.5;
    f.centerHz.push_back(hz);f.bandDb.push_back(db);f.peakDb.push_back(db);}
   for(int i=0;i<20;++i)feedbackDetector.update(f,0.05);
   lastFeedbackCount=feedbackDetector.marks().size();
   specFrames[0]=f;lastFrame=f; spectroHistory.assign(120,f.bandDb); setMode(0);
   result.setText(juce::String::fromUTF8("[DỮ LIỆU MẪU] Chống hú: đỉnh bền đạt -18 dB báo đỏ, giữ Hz 3 giây sau khi đỉnh tụt/mất, trên Spectrum/Spectrograph + notch dự đoán, không tự cắt, không phải đo thật"),juce::dontSendNotification);}
  else if(initialView=="liveir"||initialView=="ir"){
   irDemo=true;tfView=false;
   liveIr=mn::computeLiveIr(mn::synthTransfer({{5.28,1.0},{13.0,0.4},{21.0,-0.2}},48000,8192),std::vector<double>(4097,0.95),48000,8192);
   irTracker.update(liveIr.peakMs,liveIr.coherence,1.0); delayTracking=true; setMode(1);
   result.setText(juce::String::fromUTF8("[DỮ LIỆU MẪU] Live IR đỉnh 5,28 ms + phản xạ, không phải đo thật"),juce::dontSendNotification);}
  else if(initialView=="giaothoa"||initialView=="giaothoa-demo"||initialView=="giaothoa-smartsum")giaoThoaButton.triggerClick();
  else if(initialView=="ioinput"||initialView=="iooutput"
       ||initialView=="ioinput-ticked"||initialView=="iooutput-ticked"
       ||initialView=="newspectrum"
       ||initialView=="newtf"||initialView=="menuconfig"||initialView=="datamenu"
       ||initialView=="tracemenu"||initialView=="graphsettings"){
   // run156: mode chup CI dialog/menu that, mo sau khi cua so hien.
   juce::String v=initialView;
   juce::MessageManager::callAsync([this,v]{
    if(v=="ioinput")showIoConfig(0);
    else if(v=="iooutput")showIoConfig(1);
    else if(v=="ioinput-ticked")showIoConfig(0,true);
    else if(v=="iooutput-ticked")showIoConfig(1,true);
    else if(v=="newspectrum")showNewSpectrum(false);
    else if(v=="newtf"){tfView=true;setMode(0);showNewTf(false);}
    else if(v=="menuconfig")showMenu(1);
    else if(v=="datamenu")showDataMenu();
    else if(v=="tracemenu")showTraceMenu(captureIdxBox.getSelectedId()-1);
    else if(v=="graphsettings")showGraphSettings();});}
  resized();repaint();}
}
MainComponent::~MainComponent(){juce::LookAndFeel::setDefaultLookAndFeel(nullptr);setLookAndFeel(nullptr);
 if(!feedbackDemo&&!irDemo&&!captureDemo){saveSettings();
  auto autoDir=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Make Noise");autoDir.createDirectory();
  auto autoFile=autoDir.getChildFile("NghiaRTA-autosave.szs");
  auto legacyFile=juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory().getChildFile("NghiaRTA-autosave.szs");
  {bool ok=false;try{juce::String szsErr;ok=capture.saveSessionSzsAtomic(autoFile,&szsErr);}catch(...){} if(ok)legacyFile.deleteFile();}}
 stopTimer(); engine.close();}
void MainComponent::setMode(int m){if(m!=mode)engine.invalidateSweepRecord(4);mode=m;for(int i=0;i<3;++i)modeButtons[i].setToggleState(i==m,juce::dontSendNotification);
 if(m==0){} else if(m==1){result.setText(juce::String::fromUTF8("Impulse: Live IR từ TF phức (cửa sổ tần số + zero-pad), đỉnh trực tiếp ms/m, Coh thấp sẽ cảnh báo, chưa có TF thì trống"),juce::dontSendNotification);}
 else result.setText(juce::String::fromUTF8("SPL Mode: A/C/Z")+splCalLabel()+juce::String::fromUTF8("; chưa hiệu chuẩn thì chưa phải SPL tuyệt đối"),juce::dontSendNotification);
 resized();repaint();}
void MainComponent::applyForcedSkin(){
 if(forcedSkinOverride<0)return;
 lightSkin=forcedSkinOverride==1; applySkin();}
void MainComponent::repaintPanels(){
 // Video Nguyen 2026-12-28: dong dropdown Generator de bong chu
 // Noise/White/Sine tren nut +Spectrum/View, timer repaint() cua
 // MainComponent khong invalidate nut con trong Ctrl viewport.
 // Repaint thang panel opaque + moi nut con dang hien de xoa sach.
 for(auto*panel:{(juce::Component*)&dataContent,(juce::Component*)&ctrlContent}){
  panel->repaint();
  for(int i=0;i<panel->getNumChildComponents();++i){
   auto*c=panel->getChildComponent(i);
   if(c->isVisible())c->repaint();}}
 dataViewport.repaint();ctrlViewport.repaint();}
void MainComponent::applySkin(){
 // Skin sang (run98): panel/tab/tieu de sang, chu toi; logic de quy o UiTheme.
 mn::ui::applySkinToTree(*this,lightSkin,&cursorLabel);
 dataContent.setBackground(lightSkin?juce::Colour(mn::ui::lightDataBar):juce::Colour(mn::ui::dataBar));
 ctrlContent.setBackground(lightSkin?juce::Colour(mn::ui::lightCtrlBar):juce::Colour(mn::ui::panelDark));
 // Nut Pink dang bat: xanh dam chu trang ca 2 skin, khong xam sang
 // chu trang nhat kho doc nhu video 2026-12-28.
 pinkButton.setColour(juce::TextButton::buttonOnColourId,juce::Colour(mn::ui::pinkOnButton));
 pinkButton.setColour(juce::TextButton::textColourOnId,juce::Colours::white);
 // run144: readout Ctrl luon nen den chu xanh, Skin Sang khong doi thanh chu toi
 ctrlReadout.setColour(juce::Label::backgroundColourId,juce::Colours::black);
 ctrlReadout.setColour(juce::Label::textColourId,juce::Colour(0xff39ff14));
 for(auto*l:{&readoutUnit,&readoutMax}){
  l->setColour(juce::Label::backgroundColourId,juce::Colours::black);
  l->setColour(juce::Label::textColourId,juce::Colours::white);}
 styleGraphCombos();
 searchEditor.setColour(juce::TextEditor::backgroundColourId,juce::Colours::white);
 searchEditor.setColour(juce::TextEditor::textColourId,juce::Colours::black);
 mn::ui::styleGenLevelEditor(genLevelEditor,lightSkin); // run166: sau applySkinToTree, giu chu -48 dB tuong phan
 const auto txt=lightSkin?juce::Colour(mn::ui::lightText):juce::Colours::white;
 for(auto&b:menuButtons){b.setColour(juce::TextButton::buttonColourId,juce::Colour(mn::ui::menuGrey));
  b.setColour(juce::TextButton::textColourOffId,juce::Colours::black);}
 tabButton.setColour(juce::TextButton::buttonColourId,
   lightSkin?juce::Colour(mn::ui::lightTab):juce::Colour(mn::ui::panelTab));
 tabButton.setColour(juce::TextButton::textColourOffId,txt);
 commandBar.applySkin(lightSkin);
 result.setText(lightSkin?juce::String::fromUTF8("Skin Sáng"):juce::String::fromUTF8("Skin Tối"),juce::dontSendNotification);
 repaintPanels();repaint();}
void MainComponent::showGraphSettings(){
 int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
 auto* dlg=new SettingsDialog(dbTop,dbBottom,fMin,fMax,engine.tfSettings[i].avgDepth,splMeter.calOffset,tfMagTop,tfMagBottom);
 dlg->octBox2.setSelectedId(octBox.getSelectedId(),juce::dontSendNotification);
 dlg->onOk=[this,dlg,i]{
  double t=dlg->dbTopEd.getText().getDoubleValue(),b=dlg->dbBottomEd.getText().getDoubleValue();
  double lo=dlg->fMinEd.getText().getDoubleValue(),hi=dlg->fMaxEd.getText().getDoubleValue();
  if(t>=b+6&&b>=-140&&t>=-60&&t<=30){dbTop=t;dbBottom=b;}
  if(lo>=10&&lo<=19999&&hi>lo*2&&hi<=40000){fMin=lo;fMax=hi;}
  {int want=juce::jlimit(0,64,dlg->avgEd.getText().getIntValue());int best=0,bd=1000;
   for(int k:{0,1,2,4,6,8,16,32,64}){int d=std::abs(k-want);if(d<bd){bd=d;best=k;}}
   engine.tfSettings[i].avgDepth=best;}
  octBox.setSelectedId(dlg->octBox2.getSelectedId());
  {double tt=dlg->tfTopEd.getText().getDoubleValue(),tb=dlg->tfBottomEd.getText().getDoubleValue();
   if(tt>tb+5&&tt<=40&&tb>=-40){tfMagTop=tt;tfMagBottom=tb;}}
  bool calOk=true;{double calV=0;
   if(parseCalOffsetDb(dlg->calEd.getText(),calV)){
    splMeter.calOffset=calV;calOffsetCh[splChannel()]=splMeter.calOffset;splCalState.calibrated[splChannel()]=false;}
   else calOk=false;}
  bool calSaved=calOk&&splCalState.save(mn::SplCalState::defaultFile());
  if(calSaved){juce::String splErr;splCalState.load(mn::SplCalState::defaultFile(),&splErr);
   splCalLoadWarning=splCalWarningFor(splCalState,splErr);}
  splWeightBox.setSelectedId(dlg->weightBox2.getSelectedId());
  saveSettings();
  result.setText(juce::String::fromUTF8("Cài đặt: ")+juce::String(dbBottom,0)+".."+juce::String(dbTop,0)+" dB, "+juce::String(fMin,0)+"-"+juce::String(fMax,0)+" Hz"+(!calOk?juce::String::fromUTF8(" — Cal Offset nhập sai (cần số -50 đến 150 dB), giữ nguyên ")+juce::String(splMeter.calOffset,1)+juce::String::fromUTF8(" dB, không áp Cal"):(calSaved?juce::String():juce::String::fromUTF8(" — Cal Offset phiên này đã áp nhưng không lưu được trạng thái chưa hiệu chuẩn, mở lại có thể thấy calibrated cũ"))),juce::dontSendNotification);
  repaint();};
 juce::DialogWindow::LaunchOptions o;o.content.setOwned(dlg);
 o.dialogTitle="Graph Settings";
 o.dialogBackgroundColour=juce::Colours::darkgrey;o.escapeKeyTriggersCloseButton=true;
 o.useNativeTitleBar=true;o.resizable=true;o.componentToCentreAround=this;o.launchAsync();}
void MainComponent::applyPreset(int n,bool save){
 if(n<0||n>8)return;auto&p=presets[n];
 if(save){p={true,tfView,showData,showCtrl,showTab,showCommand,showMeters,skinToPersist(),mode,dbTop,dbBottom,fMin,fMax};
  activePresetIdx=n;tabPresetBox.setSelectedId(n+1,juce::dontSendNotification);
  if(saveSettings())result.setText(juce::String::fromUTF8("Đã lưu View Preset ")+juce::String(n+1),juce::dontSendNotification);return;}
 if(!p.valid){tabPresetBox.setSelectedId(activePresetIdx+1,juce::dontSendNotification);
  result.setText(juce::String::fromUTF8("View Preset ")+juce::String(n+1)+juce::String::fromUTF8(" chưa lưu (Shift+")+juce::String(n+1)+juce::String::fromUTF8(" để lưu)"),juce::dontSendNotification);return;}
 activePresetIdx=n;tabPresetBox.setSelectedId(n+1,juce::dontSendNotification);
 tfView=p.tfView;showData=p.showData;showCtrl=p.showCtrl;showTab=p.showTab;showCommand=p.showCommand;showMeters=p.showMeters;
 persistedLightSkin=p.light;lightSkin=forcedSkinOverride>=0?forcedSkinOverride==1:p.light;dbTop=p.dbTop;dbBottom=p.dbBottom;fMin=p.fMin;fMax=p.fMax;setMode(p.mode);applySkin();resized();repaint();
 result.setText(juce::String::fromUTF8("View Preset ")+juce::String(n+1),juce::dontSendNotification);}
void MainComponent::rebuildTraceList(){
 auto q=searchEditor.getText();filteredTraces.clear();
 captureIdxBox.clear(juce::dontSendNotification);
 for(size_t i=0;i<capture.history.size();++i){
  // Data/selector chi hien capture dung loai cua view dang xem:
  // Spectrum View khong thay capture TF va nguoc lai.
  if(capture.kindAt((int)i)!=(tfView?mn::CaptureStore::kindTF
                                    :mn::CaptureStore::kindSpectrum))continue;
  juce::String meta=i<capture.histMeta.size()?capture.histMeta[i]:juce::String();
  if(captureSearchMatches(q,meta)){filteredTraces.push_back((int)i);
   captureIdxBox.addItem(juce::String((int)i+1)+": "+meta.substring(0,34)
    +" ("+mn::CaptureStore::captureColourName(capture.colourAt((int)i))+")",(int)i+1);}}
 if(filteredTraces.empty()){captureIdxBox.addItem(
   tfView?juce::String::fromUTF8("Chưa có Capture TF")
         :juce::String::fromUTF8("Chưa có Capture Spectrum"),999);
  captureIdxBox.setSelectedId(999,juce::dontSendNotification);}
 else captureIdxBox.setSelectedId(filteredTraces[0]+1,juce::dontSendNotification);
 // O trace tren do thi: nhan NGAN du nghia (so + 14 ky tu ten + mau)
 // trong hop 168px, khong cat item dai 34 ky tu; ten day du o
 // tooltip va result khi chon (captureIdxBox giu ten day du o Data).
 traceBox.clear(juce::dontSendNotification);
 for(int idx:filteredTraces){
  juce::String meta=idx<(int)capture.histMeta.size()?capture.histMeta[idx]:juce::String();
  traceBox.addItem(juce::String(idx+1)+": "+meta.substring(0,14)
   +" ("+mn::CaptureStore::captureColourName(capture.colourAt(idx))+")",idx+1);}
 if(filteredTraces.empty())
  traceBox.addItem(captureIdxBox.getItemText(0),captureIdxBox.getItemId(0));
 traceBox.setSelectedId(captureIdxBox.getSelectedId(),juce::dontSendNotification);
 {int sel=captureIdxBox.getSelectedId()-1;
  traceBox.setTooltip(sel>=0&&sel<(int)capture.histMeta.size()
   ?capture.histMeta[sel]
   :juce::String::fromUTF8("Trace Capture đang chọn trên đồ thị"));}
 {juce::String tree;for(int idx:filteredTraces){bool vis=captureTraceVisible(capture.histVisible,idx);
   juce::String nm=idx<(int)capture.histMeta.size()?capture.histMeta[idx].substring(0,30):juce::String(idx+1);
   juce::String ext=tfView?".trf":".srf";
   if(!nm.endsWithIgnoreCase(ext))nm+=ext;
   tree+=juce::String::fromUTF8("      ")+nm
    +(vis?juce::String():juce::String::fromUTF8(" (\u1ea9n)"))
    +juce::String::fromUTF8("\n  \u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\u2500\n");}
  traceTreeLabel.setText(tree.isEmpty()?"   No Data":tree,juce::dontSendNotification);}
 searchLabel.setText(juce::String((int)filteredTraces.size())+"/"+juce::String((int)capture.history.size())+juce::String::fromUTF8(" trace"),juce::dontSendNotification);}
void MainComponent::paintOverChildren(juce::Graphics&g){
 if(!sessionFolderIconVisible(showData,sessionLabel.isVisible(),traceTreeLabel.isVisible()))return;
 g.saveState();g.reduceClipRegion(dataArea);
 auto base=dataArea.getPosition()+sessionLabel.getPosition()-dataViewport.getViewPosition();
 // Icon canh dong 2 theo chieu cao font/nhan that, trong cot 28px
 // da chua o border trai; khong de chu S o DPI150.
 int lineH=(int)std::lround(sessionLabel.getFont().getHeight());
 int fy=base.y+juce::jmax(0,(sessionLabel.getHeight()-2*lineH)/2)+lineH+2;
 g.setColour(sessionFolderColour());g.fillRect(base.x+2,fy+4,20,14);
 g.fillRect(base.x+2,fy,10,6);
 g.setColour(juce::Colours::black);g.drawRect(base.x+2,fy+4,20,14,1);
 auto tb=dataArea.getPosition()+traceTreeLabel.getPosition()-dataViewport.getViewPosition();
 int rowH=juce::jmax(14,(int)std::lround(traceTreeLabel.getFont().getHeight()*1.25));
 g.reduceClipRegion(juce::Rectangle<int>(tb.x,tb.y,traceTreeLabel.getWidth(),traceTreeLabel.getHeight()));
 for(size_t r=0;r<filteredTraces.size();++r){int idx=filteredTraces[r];
  int y=tb.y+(int)r*rowH*2+2;
  if(y>=tb.y+traceTreeLabel.getHeight())break;
  bool vis=captureTraceVisible(capture.histVisible,idx);
  g.setColour(captureIconColour(capture.colourAt(idx)));
  g.fillRect(tb.x+8,y,14,18);
  g.setColour(juce::Colours::black);g.drawRect(tb.x+8,y,14,18,1);
  g.drawLine((float)tb.x+16,(float)y,(float)tb.x+22,(float)y+6,1.0f);
  if(captureHiddenXVisible(capture.histVisible,idx)){g.setColour(juce::Colours::red);
   g.drawLine((float)tb.x+6,(float)y,(float)tb.x+24,(float)y+18,2.5f);
   g.drawLine((float)tb.x+24,(float)y,(float)tb.x+6,(float)y+18,2.5f);}}
 g.restoreState();}
void MainComponent::mouseDrag(const juce::MouseEvent&e){
 auto pos=e.getEventRelativeTo(this).getPosition();if(pos==lastMousePos)return;lastMousePos=pos;
 if(draggingSel&&!tfView&&!rtaArea.isEmpty()){
  double frac=(double)(e.x-rtaArea.getX()-54)/juce::jmax(1,rtaArea.getWidth()-54);
  double hz=fMin*std::pow(fMax/fMin,juce::jlimit(0.0,1.0,frac));
  dragRegionBounds(selStartHz,hz,selHzLo,selHzHi);repaint();}
 if(draggingSel&&tfView&&!tfArea.isEmpty()){
  auto fr2=mn::ui::tfSlotAreas(tfArea,tfSlotVisible);
  auto sl=fr2.mag.getWidth()>0?fr2.mag:fr2.phase;
  double frac=(double)(e.x-sl.getX()-52)/juce::jmax(1,sl.getWidth()-52);
  double hz=fMin*std::pow(fMax/fMin,juce::jlimit(0.0,1.0,frac));
  dragRegionBounds(selStartHz,hz,selHzLo,selHzHi);repaint();}
 if(draggingDbScale){double shift=(e.y-dragDbStartY)*0.15;
  dbTop=juce::jlimit(-40.0,30.0,dragDbStartTop+shift);
  dbBottom=juce::jlimit(-140.0,dbTop-12.0,dragDbStartBottom+shift);
  cursorLabel.setText(juce::String::fromUTF8("Thang dB ")+juce::String(dbBottom,0)+" .. "+juce::String(dbTop,0)+" dB",juce::dontSendNotification);
  repaint();}
 if(draggingTfMag){double shift=(e.y-dragDbStartY)*0.05;
  tfMagTop=juce::jlimit(3.0,40.0,dragTfMagTop+shift);
  tfMagBottom=juce::jlimit(-40.0,tfMagTop-6.0,dragTfMagBottom+shift);
  cursorLabel.setText(juce::String::fromUTF8("Magnitude ")+juce::String(tfMagBottom,1)+" .. "+juce::String(tfMagTop,1)+" dB",juce::dontSendNotification);
  repaint();}}
void MainComponent::computeRegionStats(){
  if(selHzHi<=selHzLo*1.01){selHzLo=selHzHi=0;repaint();return;} // bam don xoa vung
  int sel=captureIdxBox.getSelectedId()-1;
  const mn::TFFrame*fr=nullptr;juce::String src;
  if(sel>=0&&sel<(int)capture.history.size()
     &&capture.kindAt(sel)==mn::CaptureStore::kindTF){
   fr=&capture.history[(size_t)sel];
   src=sel<(int)capture.histMeta.size()?capture.histMeta[(size_t)sel]:juce::String("Capture");}
  else{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
   if(lastTFs[i].valid){fr=&lastTFs[i];src="Live "+tfNames[i];}}
  if(!fr){cursorLabel.setText(juce::String::fromUTF8("Vùng chọn: chưa có TF Capture/live hợp lệ"),juce::dontSendNotification);repaint();return;}
  double cohSum=0,cohMin=1e9,sinS=0,cosS=0,powCoh=0;int n=0,nCoh80=0,nCoh50=0,nCohF=0;std::vector<double> hzList;
  double dbOff=(sel>=0&&sel<4)?traceDbOffset[sel]:0; // cong DbOffset trace nhu PowerShell
  std::vector<double> mags,phases,phaseHz;
  for(size_t k=0;k<fr->centerHz.size()&&k<fr->magDb.size();++k){
   double hz=fr->centerHz[k];if(hz<selHzLo||hz>selHzHi)continue;
   if(!std::isfinite(fr->magDb[k]))continue;
   ++n;mags.push_back(fr->magDb[k]+dbOff);hzList.push_back(hz);
   if(k<fr->phaseDeg.size()&&std::isfinite(fr->phaseDeg[k])){
    double r=fr->phaseDeg[k]*juce::MathConstants<double>::pi/180.0;
    sinS+=std::sin(r);cosS+=std::cos(r);phases.push_back(fr->phaseDeg[k]);phaseHz.push_back(hz);}
   if(k<fr->coherence.size()&&std::isfinite(fr->coherence[k])){
    cohSum+=fr->coherence[k];cohMin=juce::jmin(cohMin,fr->coherence[k]);if(fr->coherence[k]>=0.8)++nCoh80;if(fr->coherence[k]>=0.5){++nCoh50;powCoh+=std::pow(10.0,(fr->magDb[k]+dbOff)/10.0);++nCohF;}}}
  if(n==0){cursorLabel.setText(juce::String::fromUTF8("Vùng chọn: không có điểm nào trong dải"),juce::dontSendNotification);repaint();return;}
  auto stats=calcRegionStats(hzList,mags);
  double magAvg=stats.magAvg,magDev=stats.flatRms;
  double peakHz=stats.peakHz,peakDb=stats.peakDb,bwHz=stats.bwHz,qVal=stats.qVal;
  double phAvg=std::atan2(sinS,cosS)*180.0/juce::MathConstants<double>::pi;
  double phVar=0;for(double v:phases){double dd=v-phAvg;
   while(dd>180)dd-=360;while(dd<=-180)dd+=360;phVar+=dd*dd;}
  double phRms=phases.empty()?0:std::sqrt(phVar/phases.size());
  juce::String cmpTxt;
  if(sel>=0){for(int j=sel+1;j<(int)capture.history.size();++j){
   if(capture.kindAt(j)!=mn::CaptureStore::kindTF)continue;
   if(j<(int)capture.histVisible.size()&&!capture.histVisible[(size_t)j])continue;
   const auto&g=capture.history[(size_t)j];double ps=0;int nn=0;
   for(size_t k=0;k<g.centerHz.size()&&k<g.magDb.size();++k){
    if(g.centerHz[k]<selHzLo||g.centerHz[k]>selHzHi||!std::isfinite(g.magDb[k]))continue;
    ps+=std::pow(10.0,g.magDb[k]/10.0);++nn;}
   if(nn>0)cmpTxt=juce::String::fromUTF8(", so trace kề Mag TB chênh ")
    +juce::String(magAvg-10*std::log10(ps/nn),2)+"dB";
   break;}}
  double slopeDbOct=stats.slopeDbOct,flatRms=stats.flatRms,houseRms=stats.houseRms;
  double gdMs=0;bool gdOk=regionGroupDelayMs(phaseHz,phases,gdMs);
  auto rs=mn::TFEngine::regionStats(*fr,selHzLo,selHzHi);
  cursorLabel.setText(src+" | "+juce::String(selHzLo,0)+"-"+juce::String(selHzHi,0)
   +" Hz, "+juce::String(n)+juce::String::fromUTF8(" điểm, Mag TB ")
   +juce::String(magAvg,2)+juce::String::fromUTF8("±")+juce::String(magDev,2)
   +" dB, Phase TB "+juce::String(phAvg,1)+juce::String::fromUTF8("±")+juce::String(phRms,1)
   +juce::String::fromUTF8("°, Coh TB ")+juce::String(cohSum/n,2)
   +" min "+juce::String(cohMin>1e8?0:cohMin,2)
   +juce::String::fromUTF8(", đỉnh ")+juce::String(peakHz,0)+"Hz "
   +juce::String(peakDb,1)+juce::String::fromUTF8("dB nhô ")+juce::String(peakDb-magAvg,1)
   +"dB, Coh>=80% "+juce::String(nCoh80)+"/"+juce::String(n)
   +" >=50% "+juce::String(nCoh50)+"/"+juce::String(n)
   +(rs.valid&&rs.resonanceHz>0?juce::String::fromUTF8(", cộng hưởng ")+juce::String(rs.resonanceHz,0)+"Hz Q "+juce::String(rs.resonanceQ,1):juce::String())+(bwHz>0?juce::String::fromUTF8(", rộng -3dB ")+juce::String(bwHz,0)+"Hz Q "+juce::String(qVal,1):juce::String())+cmpTxt+juce::String::fromUTF8(", dốc ")+juce::String(slopeDbOct,1)+"dB/oct, RMS lệch Flat "+juce::String(flatRms,2)+"dB, trong ±3dB "+juce::String(stats.flatIn3Pct)+"%, RMS lệch House "+juce::String(houseRms,2)+"dB trong ±3dB "+juce::String(stats.houseIn3Pct)+"%, Group Delay "+(gdOk?juce::String(gdMs,2)+"ms":juce::String::fromUTF8("chưa đủ điểm"))+(nCohF>0?juce::String::fromUTF8(", Mag lọc Coh ")+juce::String(10*std::log10(powCoh/nCohF),2)+"dB":juce::String()),
   juce::dontSendNotification);
  repaint();
}
void MainComponent::computeSpectrumRegionStats(){
 if(selHzHi<=selHzLo*1.01){selHzLo=selHzHi=0;repaint();return;}
 int sel=captureIdxBox.getSelectedId()-1;std::vector<double> hzList,mags;juce::String src;
 if(sel>=0&&sel<(int)capture.history.size()&&capture.kindAt(sel)==mn::CaptureStore::kindSpectrum){
  auto&fr=capture.history[(size_t)sel];src=sel<(int)capture.histMeta.size()?capture.histMeta[(size_t)sel]:juce::String("Capture Spectrum");
  for(size_t k=0;k<fr.centerHz.size()&&k<fr.magDb.size();++k)if(fr.centerHz[k]>=selHzLo&&fr.centerHz[k]<=selHzHi&&std::isfinite(fr.magDb[k])){hzList.push_back(fr.centerHz[k]);mags.push_back(fr.magDb[k]);}}
 else{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);auto&fr=specFrames[i];src="Live Spectrum "+tfNames[i];
  for(size_t k=0;k<fr.centerHz.size()&&k<fr.bandDb.size();++k)if(fr.centerHz[k]>=selHzLo&&fr.centerHz[k]<=selHzHi&&std::isfinite(fr.bandDb[k])){hzList.push_back(fr.centerHz[k]);mags.push_back(fr.bandDb[k]);}}
 if(mags.empty()){cursorLabel.setText(juce::String::fromUTF8("Vùng Spectrum: chưa có điểm hợp lệ"),juce::dontSendNotification);repaint();return;}
 auto stats=calcRegionStats(hzList,mags);
 double avg=stats.magAvg,dev=stats.flatRms,slope=stats.slopeDbOct;
 double peakDb=stats.peakDb,peakHz=stats.peakHz,houseRms=stats.houseRms;
 double bwHz=stats.bwHz,qVal=stats.qVal;
 cursorLabel.setText(src+" | "+juce::String(selHzLo,0)+"-"+juce::String(selHzHi,0)+" Hz, "+juce::String((int)mags.size())+juce::String::fromUTF8(" điểm, Mag TB ")+juce::String(avg,2)+juce::String::fromUTF8("±")+juce::String(dev,2)+juce::String::fromUTF8(" dB, đỉnh ")+juce::String(peakHz,0)+"Hz "+juce::String(peakDb,1)+juce::String::fromUTF8("dB nhô ")+juce::String(peakDb-avg,1)+juce::String::fromUTF8("dB, dốc ")+juce::String(slope,1)+juce::String::fromUTF8("dB/oct, RMS lệch Flat ")+juce::String(dev,2)+juce::String::fromUTF8("dB, trong ±3dB ")+juce::String(stats.flatIn3Pct)+juce::String::fromUTF8("%, RMS lệch House ")+juce::String(houseRms,2)+juce::String::fromUTF8("dB trong ±3dB ")+juce::String(stats.houseIn3Pct)+"%"+(bwHz>0?juce::String::fromUTF8(", cộng hưởng rộng -3dB ")+juce::String(bwHz,0)+"Hz Q "+juce::String(qVal,1):juce::String()),juce::dontSendNotification);repaint();}
void MainComponent::mouseUp(const juce::MouseEvent&){lastMousePos={-10000,-10000};
 if(draggingDbScale||draggingTfMag)saveSettings();
 draggingDbScale=false;draggingTfMag=false;
 if(draggingSel){draggingSel=false;if(tfView)computeRegionStats();else computeSpectrumRegionStats();}}
void MainComponent::mouseDown(const juce::MouseEvent&e){lastMousePos={-10000,-10000};
 draggingDbScale=false;draggingTfMag=false;
 if(e.mods.isRightButtonDown()
    &&(e.eventComponent==&captureIdxBox||e.eventComponent==&traceTreeLabel
       ||e.eventComponent==&traceBox)){
  showTraceMenu(captureIdxBox.getSelectedId()-1);return;}
 if(e.eventComponent==&searchIcon){searchEditor.grabKeyboardFocus();return;}
 if(e.mods.isRightButtonDown()&&e.eventComponent==&sessionLabel){
  showDataMenu();return;}
 if(!e.mods.isRightButtonDown()&&e.eventComponent==&traceTreeLabel){
  int rowH=juce::jmax(14,(int)std::lround(traceTreeLabel.getFont().getHeight()*1.25));
  int row=(e.y/rowH)/2; // moi file 2 dong: ten + ke phan cach
  if(row>=0&&row<(int)filteredTraces.size()){
   int idx=filteredTraces[(size_t)row];
   captureIdxBox.setSelectedId(idx+1,juce::dontSendNotification);
   traceBox.setSelectedId(idx+1,juce::dontSendNotification);
   if(e.x<52&&capture.toggleVisible(idx)){ // bam hinh file: hien X tat song, bam lai khoi phuc, khong xoa
    result.setText("Trace "+juce::String(idx+1)+(capture.histVisible[(size_t)idx]?juce::String::fromUTF8(" hiện"):juce::String::fromUTF8(" ẩn \u2715")),juce::dontSendNotification);
    rebuildTraceList();saveSettings();repaint();}
   return;}}
 if(!tfView&&mode==0&&rtaArea.contains(e.getPosition())&&e.x<rtaArea.getX()+54){
  draggingDbScale=true;dragDbStartY=e.y;dragDbStartTop=dbTop;dragDbStartBottom=dbBottom;return;}
 if(tfView&&!tfArea.isEmpty()){
  auto fr=mn::ui::tfSlotAreas(tfArea,tfSlotVisible);
  juce::Rectangle<int> slots[3]={fr.lin,fr.phase,fr.mag};
  for(int i=0;i<3;++i)if(tfSlotVisible[i]&&tfFrameType[i]==2
     &&slots[i].contains(e.getPosition())&&e.x<slots[i].getX()+52){
   draggingTfMag=true;dragDbStartY=e.y;
   dragTfMagTop=tfMagTop;dragTfMagBottom=tfMagBottom;return;}}
 if(!tfView&&!e.mods.isCtrlDown()&&!e.mods.isRightButtonDown()&&rtaArea.contains(e.getPosition())&&e.x>=rtaArea.getX()+54){
   double frac=(double)(e.x-rtaArea.getX()-54)/juce::jmax(1,rtaArea.getWidth()-54);
   double hz=fMin*std::pow(fMax/fMin,juce::jlimit(0.0,1.0,frac));
   auto hzToX=[&](double h){return rtaArea.getX()+54+(int)std::round(std::log(h/fMin)/std::log(fMax/fMin)*(rtaArea.getWidth()-54));};
   double anchor=hz;
   if(selHzHi>selHzLo&&selHzLo>0
      &&regionEdgeAnchor(e.x,hzToX(selHzLo),hzToX(selHzHi),selHzLo,selHzHi,anchor))
    selStartHz=anchor;
   else{selStartHz=hz;selHzLo=selHzHi=hz;}
   draggingSel=true;repaint();return;}
 if(tfView&&!e.mods.isCtrlDown()&&!e.mods.isRightButtonDown()&&!tfArea.isEmpty()){
  auto fr2=mn::ui::tfSlotAreas(tfArea,tfSlotVisible);
  juce::Rectangle<int> sl[2]={fr2.phase,fr2.mag};
  for(int i=0;i<2;++i)if(sl[i].contains(e.getPosition())&&e.x>=sl[i].getX()+52){
   double frac=(double)(e.x-sl[i].getX()-52)/juce::jmax(1,sl[i].getWidth()-52);
   double hz=fMin*std::pow(fMax/fMin,juce::jlimit(0.0,1.0,frac));
   // keo mep vung v0635: gan mep cu thi giu mep doi dien
   auto hzToX=[&](double h){return sl[i].getX()+52+(int)std::round(std::log(h/fMin)/std::log(fMax/fMin)*(sl[i].getWidth()-52));};
   double anchor=hz;
   if(selHzHi>selHzLo&&selHzLo>0
      &&regionEdgeAnchor(e.x,hzToX(selHzLo),hzToX(selHzHi),selHzLo,selHzHi,anchor)){
    selStartHz=anchor;}
   else{selStartHz=hz;selHzLo=selHzHi=selStartHz;}
   draggingSel=true;repaint();return;}}
 if(e.mods.isCtrlDown()&&(rtaArea.contains(e.getPosition())||tfArea.contains(e.getPosition()))){
  auto a=rtaArea.contains(e.getPosition())?rtaArea:tfArea;
  double frac=(double)(e.x-a.getX())/juce::jmax(1,a.getWidth());
  lockedHz=fMin*std::pow(fMax/fMin,juce::jlimit(0.0,1.0,frac));lockedCursor=true;
  cursorLabel.setText(juce::String::fromUTF8("Locked Cursor: ")+juce::String(lockedHz,0)+juce::String::fromUTF8(" Hz (Ctrl+X xóa)"),juce::dontSendNotification);repaint();}}
// --- Nhom nhanh 2026-12-27: Data hamburger + chuot phai trace ---
void MainComponent::syncTraceMeta(){
 while((int)traceFolder.size()<(int)capture.history.size())traceFolder.push_back(-1);
 while((int)traceArchived.size()<(int)capture.history.size())traceArchived.push_back(false);
 traceFolder.resize(capture.history.size());traceArchived.resize(capture.history.size());}
void MainComponent::copyTrace(int idx){
 if(idx<0||idx>=(int)capture.history.size())return;auto&fr=capture.history[(size_t)idx];
 juce::String txt="Hz\tMagnitude_dB\tPhase_deg\tCoherence\n";
 for(size_t i=0;i<fr.centerHz.size();++i)
  txt+=csvNum(fr.centerHz[i],2)+"\t"+csvNum(fr.magDb[i],3)+"\t"
      +csvNum(fr.phaseDeg[i],2)+"\t"+csvNum(fr.coherence[i],4)+"\n";
 juce::SystemClipboard::copyTextToClipboard(txt);
 result.setText(juce::String::fromUTF8("Đã sao chép trace vào clipboard"),juce::dontSendNotification);}
void MainComponent::exportTraces(bool all){
 syncTraceMeta();int sel=captureIdxBox.getSelectedId()-1;
 if(!all&&(sel<0||sel>=(int)capture.history.size()))return;
 if(all&&capture.history.empty())return;
 juce::String txt;
 if(all)for(size_t i=0;i<capture.history.size();++i)
  txt+=capture.serializeTraceCsv((int)i);
 else txt=capture.serializeTraceCsv(sel);
 if(txt.isEmpty()){
  result.setText(juce::String::fromUTF8("Export CSV lỗi: trace không hợp lệ"),
   juce::dontSendNotification);return;}
 dataChooser=std::make_shared<juce::FileChooser>(
  juce::String::fromUTF8(all?"Export All Traces CSV":"Export Trace CSV"),
  juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
   .getChildFile(all?"make-noise-traces.csv":"make-noise-trace.csv"),"*.csv");
 dataChooser->launchAsync(juce::FileBrowserComponent::saveMode
  |juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::warnAboutOverwriting,
  [this,txt,chooser=dataChooser](const juce::FileChooser&fc){auto file=fc.getResult();(void)chooser;
   if(file==juce::File())return;
   if(!file.hasFileExtension("csv"))file=file.withFileExtension("csv");
   bool ok=writeAtomicText(file,txt);
   result.setText(ok?juce::String::fromUTF8("Đã export ")+file.getFullPathName()
                    :juce::String::fromUTF8("Export lỗi: không ghi được file, giữ file cũ"),
                  juce::dontSendNotification);});}
void MainComponent::saveTraceAs(int idx){
 if(idx<0||idx>=(int)capture.history.size())return;
 captureIdxBox.setSelectedId(idx+1,juce::dontSendNotification);exportTraces(false);}
void MainComponent::confirmDeleteTrace(int idx){
 if(idx<0||idx>=(int)capture.history.size())return;syncTraceMeta();
 juce::String name=idx<(int)capture.histMeta.size()?capture.histMeta[(size_t)idx]:juce::String(idx+1);
 juce::String fingerprint=capture.serializeSessionSzs();
 auto opts=juce::MessageBoxOptions()
  .withIconType(juce::MessageBoxIconType::WarningIcon)
  .withTitle(juce::String::fromUTF8("Xóa trace?"))
  .withMessage(juce::String::fromUTF8("Xóa trace \"")+name+juce::String::fromUTF8("\"? Không khôi phục được."))
  .withButton(juce::String::fromUTF8("Xóa"),1)
  .withButton(juce::String::fromUTF8("Hủy"),0).withAssociatedComponent(this);
 juce::AlertWindow::showAsync(opts,[this,idx,fingerprint](int c){if(c!=1)return;
  syncTraceMeta();
  if(idx<0||idx>=(int)capture.history.size()||capture.serializeSessionSzs()!=fingerprint){
   result.setText(juce::String::fromUTF8("Danh sách trace đã đổi, hãy mở lại thao tác xóa"),juce::dontSendNotification);return;}
  capture.eraseHistory(idx);
  traceFolder.erase(traceFolder.begin()+idx);
  traceArchived.erase(traceArchived.begin()+idx);
  rebuildTraceList();saveSettings();repaint();});}
void MainComponent::renameTrace(int idx){
 syncTraceMeta();juce::String fingerprint=capture.serializeSessionSzs();
 if(idx<0||idx>=(int)capture.histMeta.size())return;
 auto*aw=new juce::AlertWindow("Rename Trace",juce::String::fromUTF8("Tên trace mới:"),
  juce::MessageBoxIconType::NoIcon);
 aw->addTextEditor("name",capture.histMeta[(size_t)idx]);
 aw->addButton("OK",1,juce::KeyPress(juce::KeyPress::returnKey));
 aw->addButton(juce::String::fromUTF8("Hủy"),0,juce::KeyPress(juce::KeyPress::escapeKey));
 aw->enterModalState(true,juce::ModalCallbackFunction::create(
  [this,aw,idx,fingerprint](int r){if(r==1){syncTraceMeta();
    if(idx<0||idx>=(int)capture.histMeta.size()||capture.serializeSessionSzs()!=fingerprint){
     result.setText(juce::String::fromUTF8("Danh sách trace đã đổi, hãy mở lại thao tác đổi tên"),juce::dontSendNotification);}
    else{auto n=aw->getTextEditorContents("name").trim();
     if(n.isNotEmpty()){capture.histMeta[(size_t)idx]=n;rebuildTraceList();saveSettings();}}}
   delete aw;}),false);}
void MainComponent::averageTrace(int idx){
 // Average: trung binh cong Magnitude/Phase (vector) / Coherence voi
 // cac trace dang hien khac cung luoi Hz; tao trace moi, giu trace goc.
 if(idx<0||idx>=(int)capture.history.size())return;syncTraceMeta();
 std::vector<int> src;
 for(size_t i=0;i<capture.history.size();++i)
  if((i>=capture.histVisible.size()||capture.histVisible[i])
     &&capture.kindAt((int)i)==capture.kindAt(idx)
     &&capture.history[i].centerHz.size()==capture.history[(size_t)idx].centerHz.size())
   src.push_back((int)i);
 if(src.size()<2){result.setText(juce::String::fromUTF8(
   "Average cần ít nhất 2 trace đang hiện cùng lưới Hz"),juce::dontSendNotification);return;}
 mn::TFFrame avg=capture.history[(size_t)idx];
 for(size_t i=0;i<avg.centerHz.size();++i){double re=0,im=0,coh=0;
  int cnt=0,cohCnt=0;
  for(int j:src){auto&fr=capture.history[(size_t)j];
   if(i>=fr.magDb.size()||i>=fr.phaseDeg.size()
      ||!std::isfinite(fr.magDb[i])||!std::isfinite(fr.phaseDeg[i]))
    continue; // NaN khong dau doc trung binh
   double mag=std::pow(10.0,fr.magDb[i]/20.0);
   double ph=fr.phaseDeg[i]*juce::MathConstants<double>::pi/180.0;
   re+=mag*std::cos(ph);im+=mag*std::sin(ph);++cnt;
   if(i<fr.coherence.size()&&std::isfinite(fr.coherence[i])){
    coh+=fr.coherence[i];++cohCnt;}}
  const double nan=std::numeric_limits<double>::quiet_NaN();
  if(cnt==0){avg.magDb[i]=nan;avg.phaseDeg[i]=nan;
   avg.coherence[i]=nan;continue;}
  re/=cnt;im/=cnt;
  double amp=std::sqrt(re*re+im*im);
  avg.magDb[i]=amp>0?20.0*std::log10(amp):nan;
  avg.phaseDeg[i]=std::atan2(im,re)*180.0/juce::MathConstants<double>::pi;
  if(avg.phaseDeg[i]<=-180.0)avg.phaseDeg[i]+=360.0; // (-180,180]
  avg.coherence[i]=cohCnt>0?coh/cohCnt:nan;}
 avg.valid=true;
 if(!capture.addToHistory(avg,mn::CaptureStore::kindLabel(capture.kindAt(idx))+" "
  +juce::String::fromUTF8("Average ")+juce::String((int)src.size())
  +juce::String::fromUTF8(" trace ")+juce::Time::getCurrentTime().toString(true,true),
  capture.kindAt(idx))){
  result.setText(juce::String::fromUTF8(
   "Average lỗi: trace trung bình toàn NaN, không tạo trace mới"),
   juce::dontSendNotification);return;}
 syncTraceMeta();rebuildTraceList();saveSettings();repaint();
 result.setText(juce::String::fromUTF8("Đã tạo trace Average từ ")
  +juce::String((int)src.size())+juce::String::fromUTF8(" trace"),juce::dontSendNotification);}

// --- Capture tach loai Spectrum/TF (video Nguyen 2026-12-28 07:25) ---
// Truoc day nut Capture luon chup TF ke ca o Spectrum View nen RTA khong
// thay dai dong bang, sang TF thi duong capture chong live kho phan biet.
bool MainComponent::captureSpectrumEngine(int i,juce::String&msg,const juce::String&nameOverride){
 const int fi=juce::jlimit(0,3,i);
 const auto&fr=(useFrozen&&fi<(int)frozenSpec.size())?frozenSpec[fi]:specFrames[fi];
 const juce::String guard=captureEngineGuardMsg(false,i,specEngineCount,
  engine.meters().running.load(),
  i>=0&&i<4&&fr.valid&&!fr.bandDb.empty()&&fr.centerHz.size()==fr.bandDb.size());
 if(guard.isNotEmpty()){msg=guard;return false;}
 mn::TFFrame cap;cap.centerHz=fr.centerHz;cap.magDb=fr.bandDb;
 cap.phaseDeg.assign(fr.bandDb.size(),0.0);
 cap.coherence.assign(fr.bandDb.size(),0.0);cap.valid=true;
 auto&st=engine.tfSettings[i];
 juce::String name=st.specName.isNotEmpty()?st.specName
   :juce::String("Spectrum ")+juce::String(i+1);
 juce::String meta=(nameOverride.isNotEmpty()?nameOverride+" ":"")+ "[Spectrum] "+name+" "
  +juce::Time::getCurrentTime().toString(true,true)
  +juce::String::fromUTF8(" Kênh")+juce::String(st.specChan+1)
  +" Oct1/"+juce::String(st.specBands)
  +juce::String::fromUTF8(" Trọng số ")
  +juce::StringArray{"Z","A","C","InvA","InvC"}[juce::jlimit(0,4,st.specWeight)]
  +" FFT"+juce::String(st.specFft)+" Avg"+juce::String(st.specAvg);
 if(!capture.addToHistory(cap,meta,mn::CaptureStore::kindSpectrum,-1,
   std::numeric_limits<double>::quiet_NaN(),
   juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M:%S"))){
  msg=juce::String::fromUTF8("Chưa chụp Spectrum: sóng toàn NaN/không hợp lệ");
  return false;}
 int idx=(int)capture.history.size()-1;
 msg=juce::String::fromUTF8("Đã chụp ")+meta
   +juce::String::fromUTF8(" — màu ")
   +mn::CaptureStore::captureColourName(capture.colourAt(idx))
   +juce::String::fromUTF8(", đường đóng băng hiện trên RTA");
 return true;}
bool MainComponent::captureTfEngine(int i,juce::String&msg,const juce::String&nameOverride){
 auto fail=[this]{sweepCaptureFresh=false;return false;};
 const int fi=juce::jlimit(0,3,i);
 const auto&srcTf=(useFrozen&&fi<(int)frozenTf.size())?frozenTf[fi]:lastTFs[fi];
 const bool sweepFrameOk=sweepCaptureFresh&&sweepAccum.valid
  &&!sweepAccum.centerHz.empty();
 const juce::String guard=captureEngineGuardMsg(true,i,tfEngineCount,
  engine.meters().running.load()||sweepFrameOk,
  i>=0&&i<4&&(sweepFrameOk||(srcTf.valid&&!srcTf.centerHz.empty())));
 if(guard.isNotEmpty()){msg=guard;return fail();}
 capture.current=sweepFrameOk?sweepAccum:srcTf;
 capture.perEngine[i]=capture.current;capture.hasCapture=true;sweepCaptureFresh=false;
 auto&st=engine.tfSettings[i];
 double cohSum=0;int cohCnt=0;
 for(double c:capture.perEngine[i].coherence)
  if(std::isfinite(c)){cohSum+=c;++cohCnt;}
 double cohAvg=cohCnt>0?cohSum/cohCnt
  :std::numeric_limits<double>::quiet_NaN();
 capture.meta[i]=(nameOverride.isNotEmpty()?nameOverride+" ":"")+"[TF] "+tfNames[i]+" "
  +juce::Time::getCurrentTime().toString(true,true)
  +" Mea"+juce::String(st.meaCh+1)+"/Ref"+juce::String(st.refCh+1)
  +" Oct1/"+juce::String(st.bandsPerOctave)
  +juce::String::fromUTF8(" PhaseOct1/")+juce::String(st.phaseBandsPerOctave)
  +juce::String::fromUTF8(" Trễ ")+juce::String(st.delayMs,2)
  +"ms Avg"+juce::String(st.avgDepth)+" Coh"+uiNum(cohAvg,2);
 if(!capture.addToHistory(capture.current,capture.meta[i],
                          mn::CaptureStore::kindTF,-1,st.delayMs,
                          juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M:%S"))){
  msg=juce::String::fromUTF8("Chưa chụp TF: TF toàn NaN/Ref dưới cổng — phát Pink, kiểm tra Ref rồi chụp lại");
  capture.current=mn::TFFrame();capture.perEngine[i]=mn::TFFrame();
  capture.hasCapture=false;return false;}
 int idx=(int)capture.history.size()-1;
 msg=juce::String::fromUTF8("Đã chụp ")+capture.meta[i]
   +juce::String::fromUTF8(" — màu ")
   +mn::CaptureStore::captureColourName(capture.colourAt(idx))
   +juce::String::fromUTF8(", đường đóng băng hiện ở Magnitude + Phase");
 return true;}
void MainComponent::cancelSweepRun(bool notify){
 if(sweepRunGen==0&&!sweepAccumActive&&sweepEngine<0
    &&!engine.sweepRecording())return;
 ++sweepGeneration;sweepRunGen=0;sweepGenType=-1;
 engine.invalidateSweepRecord(4); // doi Generator/view/Stop: stale
 engine.cancelSweepRecord();sweepAccumActive=false;sweepEngine=-1;
 sweepCaptureFresh=false;lastSweepRecord=mn::AudioEngine::SweepRecord{};
 if(notify)result.setText(juce::String::fromUTF8(
  "Đã hủy lượt Sweep (đổi loại/view hoặc Dừng/gián đoạn) — không Capture dữ liệu cũ"),
  juce::dontSendNotification);}
void MainComponent::captureSweepTf(int lockedEngine){
 frozenSpec.assign(specFrames,specFrames+4);frozenTf.assign(lastTFs,lastTFs+4);useFrozen=true;
 juce::String defName="Sweep TF "+juce::Time::getCurrentTime().formatted("%H:%M:%S");
 auto aw=std::make_shared<juce::AlertWindow>(juce::String::fromUTF8("Đặt tên Capture"),
  juce::String::fromUTF8("Tên trace Sweep TF (Enter/Lưu mới lưu, Esc/Hủy không lưu):"),juce::AlertWindow::NoIcon);
 aw->addTextEditor("capName",defName);
 aw->addButton(juce::String::fromUTF8("Lưu"),1,juce::KeyPress(juce::KeyPress::returnKey));
 aw->addButton(juce::String::fromUTF8("Hủy"),0,juce::KeyPress(juce::KeyPress::escapeKey));
 if(auto*ed=aw->getTextEditor("capName"))ed->selectAll();
 aw->enterModalState(true,juce::ModalCallbackFunction::create([this,lockedEngine,aw](int r){
  if(!captureNameDialogSaves(r)){sweepNameCancel(sweepCaptureFresh,sweepAccum,useFrozen);
   result.setText(juce::String::fromUTF8("Đã hủy Capture Sweep TF — không lưu trace nào"),juce::dontSendNotification);return;}
  juce::String msg;bool ok=captureTfEngine(lockedEngine,msg,aw->getTextEditorContents("capName").trim());
  if(!ok)sweepCaptureFresh=false;
  useFrozen=false;result.setText(msg,juce::dontSendNotification);
  if(ok){syncTraceMeta();rebuildTraceList();
   if(!capture.history.empty())captureIdxBox.setSelectedId((int)capture.history.size(),juce::dontSendNotification);
   saveSettings();repaint();}
 }),false);}
void MainComponent::captureCurrentView(bool all){
 // v0631 Capture dat ten: dong bang du lieu luc bam, hoi ten truoc khi luu;
 // Esc/Huy khong luu, khong tang dem. Chup tat ca hoi ten chung 1 lan.
 frozenSpec.assign(specFrames,specFrames+4); frozenTf.assign(lastTFs,lastTFs+4); useFrozen=true;
 juce::String defName=(tfView?"TF ":"Spectrum ")
  +juce::Time::getCurrentTime().formatted("%H:%M:%S");
 auto aw=std::make_shared<juce::AlertWindow>(juce::String::fromUTF8("Đặt tên Capture"),
  juce::String::fromUTF8("Tên trace (Enter/Lưu mới lưu, Esc/Hủy không lưu):"),
  juce::AlertWindow::NoIcon);
 aw->addTextEditor("capName",defName);
 aw->addButton(juce::String::fromUTF8("Lưu"),1,juce::KeyPress(juce::KeyPress::returnKey));
 aw->addButton(juce::String::fromUTF8("Hủy"),0,juce::KeyPress(juce::KeyPress::escapeKey));
 if(auto*ed=aw->getTextEditor("capName"))ed->selectAll();
 aw->enterModalState(true,juce::ModalCallbackFunction::create([this,all,aw](int r){
  juce::String capName=aw->getTextEditorContents("capName").trim();
  if(!captureNameDialogSaves(r)){useFrozen=false;sweepCaptureFresh=false;
   result.setText(juce::String::fromUTF8("Đã hủy Capture — không lưu trace nào"),
    juce::dontSendNotification);return;}
 juce::String msg;int done=0;
 if(all){
  int n=tfView?tfEngineCount:specEngineCount;
  if(n<=0){result.setText(tfView
    ?juce::String::fromUTF8("Chưa khai TF Engine — bấm + TF Engine trước khi Capture All")
    :juce::String::fromUTF8("Chưa khai Spectrum Engine — bấm + Spectrum Engine trước khi Capture All"),
    juce::dontSendNotification);return;}
  for(int i=0;i<n;++i){juce::String one;
   if(tfView?captureTfEngine(i,one,capName):captureSpectrumEngine(i,one,capName)){++done;msg+=one+" | ";}
   else msg+=one+" | ";}
  result.setText(juce::String::fromUTF8("Capture All ")
   +(tfView?"[TF] ":"[Spectrum] ")+juce::String(done)+"/"+juce::String(n)
   +juce::String::fromUTF8(" engine: ")+msg,juce::dontSendNotification);
 }else{
  int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
  bool ok=tfView?captureTfEngine(i,msg,capName):captureSpectrumEngine(i,msg,capName);
  result.setText(msg,juce::dontSendNotification);
  if(!ok){useFrozen=false;return;} // khong tao muc rong khi chua khai/chua chay
 }
 useFrozen=false;
 syncTraceMeta();rebuildTraceList();
 if(!capture.history.empty())
  captureIdxBox.setSelectedId((int)capture.history.size(),juce::dontSendNotification);
 saveSettings();repaint();
 }),false);
}
void MainComponent::recaptureTrace(int idx){
 if(idx<0||idx>=(int)capture.history.size())return;
 int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
 if(capture.kindAt(idx)==mn::CaptureStore::kindSpectrum){
  if(i>=specEngineCount||!specFrames[i].valid||specFrames[i].bandDb.empty()){
   result.setText(juce::String::fromUTF8(
    "Recapture: chưa có Spectrum live hợp lệ, chạy đo trước"),juce::dontSendNotification);return;}
  mn::TFFrame cap;cap.centerHz=specFrames[i].centerHz;cap.magDb=specFrames[i].bandDb;
  cap.phaseDeg.assign(cap.magDb.size(),0.0);
  cap.coherence.assign(cap.magDb.size(),0.0);cap.valid=true;
  if(!mn::CaptureStore().addToHistory(cap,"tmp",
       mn::CaptureStore::kindSpectrum)){
   result.setText(juce::String::fromUTF8(
    "Recapture: Spectrum toàn NaN, giữ trace cũ"),juce::dontSendNotification);return;}
  capture.history[(size_t)idx]=cap;
 }else{
  if(i>=tfEngineCount||!lastTFs[i].valid){result.setText(juce::String::fromUTF8(
    "Recapture: chưa có TF live hợp lệ, chạy đo trước"),juce::dontSendNotification);return;}
  // Qua addToHistory tren ban tam de chan Inf/toan NaN, goi phase.
  mn::CaptureStore tmp;
  if(!tmp.addToHistory(lastTFs[i],"tmp",mn::CaptureStore::kindTF)){
   result.setText(juce::String::fromUTF8(
    "Recapture: TF toàn NaN/Ref dưới cổng, giữ trace cũ"),juce::dontSendNotification);return;}
  capture.history[(size_t)idx]=tmp.history.back();
 }
 if(idx<(int)capture.histMeta.size())
  capture.histMeta[(size_t)idx]+=juce::String::fromUTF8(" (Recapture ")
   +juce::Time::getCurrentTime().toString(true,true)+")";
 rebuildTraceList();saveSettings();repaint();}
void MainComponent::newDataFolder(){
 auto*aw=new juce::AlertWindow("New Folder",juce::String::fromUTF8("Tên thư mục trace:"),
  juce::MessageBoxIconType::NoIcon);
 aw->addTextEditor("name",juce::String::fromUTF8("Thư mục ")+juce::String(dataFolders.size()+1));
 aw->addButton("OK",1,juce::KeyPress(juce::KeyPress::returnKey));
 aw->addButton(juce::String::fromUTF8("Hủy"),0,juce::KeyPress(juce::KeyPress::escapeKey));
 aw->enterModalState(true,juce::ModalCallbackFunction::create(
  [this,aw](int r){if(r==1){auto n=aw->getTextEditorContents("name").trim();
    if(n.isNotEmpty()&&!dataFolders.contains(n)){dataFolders.add(n);
     int sel=captureIdxBox.getSelectedId()-1;syncTraceMeta();
     if(sel>=0&&sel<(int)traceFolder.size())traceFolder[(size_t)sel]=dataFolders.size()-1;
     rebuildTraceList();saveSettings();}}
   delete aw;}),false);}
void MainComponent::showTraceMenu(int idx){
 syncTraceMeta();bool has=idx>=0&&idx<(int)capture.history.size();
 juce::String fingerprint=capture.serializeSessionSzs();
 juce::PopupMenu m;auto U=[](const char*s){return juce::String::fromUTF8(s);};
 m.addItem(1,U("Info"),has);m.addItem(2,U("Rename...\tF2"),has);
 m.addItem(3,U("Average với trace đang hiện"),has);
 m.addItem(4,U("Recapture"),has&&lastTF.valid);
 {juce::PopupMenu col;const char* n[4]={"Xanh","Cam","Hồng","Trắng"};
  for(int i=0;i<4;++i)col.addItem(100+i,U(n[i]),has,
   has&&tfColors[idx%4]==i);m.addSubMenu(U("Color"),col);}
 m.addItem(5,U("Save As CSV..."),has);
 m.addItem(10,has?(capture.kindAt(idx)==mn::CaptureStore::kindTF
   ?U("Save As .trf..."):U("Save As .srf...")):U("Save As .trf/.srf..."),has);
 m.addItem(6,U("Copy (ASCII)\tCtrl+D"),has);m.addSeparator();
 m.addItem(7,(has&&idx<(int)capture.histVisible.size()&&capture.histVisible[(size_t)idx])
   ?U("Hide Trace\tH"):U("Show Trace\tH"),has);
 {juce::PopupMenu fol;fol.addItem(200,U("Session Data (không thư mục)"),has,
   has&&traceFolder[(size_t)idx]<0);
  for(int i=0;i<dataFolders.size();++i)
   fol.addItem(201+i,dataFolders[i],has,has&&traceFolder[(size_t)idx]==i);
  m.addSubMenu(U("Move to Folder"),fol);}
 m.addItem(8,(has&&traceArchived[(size_t)idx])?U("Unarchive"):U("Archive"),has);
 m.addSeparator();m.addItem(9,U("Delete...\tDelete"),has);
 m.showMenuAsync(juce::PopupMenu::Options().withMousePosition(),
  [this,idx,U,fingerprint](int id){if(id==0)return;syncTraceMeta();
   if(idx<0||idx>=(int)capture.history.size()||capture.serializeSessionSzs()!=fingerprint){
    result.setText(U("Danh sách trace đã đổi, hãy mở lại menu"),juce::dontSendNotification);return;}
   if(id>=100&&id<104){int e=idx%4;if(e<0||e>=4)return;tfColors[e]=id-100;
    engine.tfSettings[e].specColor=id-100;saveSettings();repaint();return;}
   if(id>=200){if(idx>=(int)traceFolder.size())return;traceFolder[(size_t)idx]=id-201;rebuildTraceList();saveSettings();return;}
   switch(id){
    case 1:result.setText(idx<(int)capture.histMeta.size()
      ?capture.histMeta[(size_t)idx]:U("Chưa có trace"),juce::dontSendNotification);
     cursorLabel.setText(idx<(int)capture.histMeta.size()
      ?capture.histMeta[(size_t)idx]:U(""),juce::dontSendNotification);break;
    case 2:renameTrace(idx);break;
    case 3:averageTrace(idx);break;
    case 4:recaptureTrace(idx);break;
    case 5:saveTraceAs(idx);break;
    case 10:{const bool isTf=capture.kindAt(idx)==mn::CaptureStore::kindTF;
     const juce::String ext=isTf?".trf":".srf";
     const juce::String txt=capture.serializeTraceFile(idx);
     if(txt.isEmpty()){
      result.setText(U("Lưu trace lỗi: trace không hợp lệ"),
       juce::dontSendNotification);break;}
     dataChooser=std::make_shared<juce::FileChooser>(
      U(isTf?"Lưu trace TF .trf":"Lưu trace Spectrum .srf"),
      juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
       .getChildFile("make-noise-trace"+ext),"*"+ext);
     dataChooser->launchAsync(juce::FileBrowserComponent::saveMode
      |juce::FileBrowserComponent::canSelectFiles
      |juce::FileBrowserComponent::warnAboutOverwriting,
      [this,txt,ext,chooser=dataChooser](const juce::FileChooser&fc){
       auto file=fc.getResult();(void)chooser;
       if(file==juce::File())return;
       if(!file.hasFileExtension(ext))file=file.withFileExtension(ext);
       const bool ok=writeAtomicText(file,txt);
       result.setText(ok?juce::String::fromUTF8("Đã lưu trace ")
          +file.getFullPathName()
         :juce::String::fromUTF8("Lưu trace lỗi: không ghi được file, giữ file cũ"),
        juce::dontSendNotification);});}break;
    case 6:copyTrace(idx);break;
    case 7:if(capture.toggleVisible(idx)){rebuildTraceList();saveSettings();repaint();}break;
    case 8:if(idx>=(int)traceArchived.size())break;traceArchived[(size_t)idx]=!traceArchived[(size_t)idx];
     rebuildTraceList();saveSettings();repaint();break;
    case 9:confirmDeleteTrace(idx);break;}});}
void MainComponent::saveSessionSzs(){
 if(capture.history.empty()){
  result.setText(juce::String::fromUTF8("Chưa có trace để lưu Phiên"),juce::dontSendNotification);return;}
 mn::CaptureStore snapshot=capture;int snapshotCount=(int)capture.history.size();
 dataChooser=std::make_shared<juce::FileChooser>(
  juce::String::fromUTF8("Lưu Phiên .szs"),
  juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
   .getChildFile("NghiaRTA-session.szs"),"*.szs");
 dataChooser->launchAsync(juce::FileBrowserComponent::saveMode
  |juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::warnAboutOverwriting,
  [this,snapshot,snapshotCount,chooser=dataChooser](const juce::FileChooser&fc){auto file=fc.getResult();(void)chooser;
   if(file==juce::File())return;
   if(!file.hasFileExtension("szs"))file=file.withFileExtension("szs");
   juce::String err;
   bool ok=snapshot.saveSessionSzsAtomic(file,&err);
   result.setText(ok?juce::String::fromUTF8("Đã lưu Phiên ")
      +juce::String(snapshotCount)
      +juce::String::fromUTF8(" trace: ")+file.getFullPathName()
     :juce::String::fromUTF8("Lỗi lưu Phiên: ")
      +(err.isNotEmpty()?err
        :juce::String::fromUTF8("không ghi được file, giữ file cũ")),
    juce::dontSendNotification);});}
void MainComponent::loadSessionSzs(){
 dataChooser=std::make_shared<juce::FileChooser>(
  juce::String::fromUTF8("Nạp Phiên .szs"),
  juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),"*.szs");
 dataChooser->launchAsync(juce::FileBrowserComponent::openMode
  |juce::FileBrowserComponent::canSelectFiles,
  [this,chooser=dataChooser](const juce::FileChooser&fc){auto file=fc.getResult();(void)chooser;
   if(file==juce::File())return; // huy chon: giu nguyen
   juce::String err;
   mn::CaptureStore trial=capture;
   if(!trial.loadSessionSzsFile(file,&err)){
    result.setText(err.isNotEmpty()?err
      :juce::String::fromUTF8("File Phiên không có trace hợp lệ - giữ nguyên Data Bar"),
     juce::dontSendNotification);return;}
   capture=std::move(trial);
   traceFolder.assign(capture.history.size(),-1);
   traceArchived.assign(capture.history.size(),false);
   syncTraceMeta();rebuildTraceList();saveSettings();repaint();
   result.setText(juce::String::fromUTF8("Đã nạp Phiên ")
    +juce::String((int)capture.history.size())
    +juce::String::fromUTF8(" trace")
    +(err.isNotEmpty()?juce::String::fromUTF8(" — cảnh báo: ")+err:juce::String()),
    juce::dontSendNotification);});}
void MainComponent::showDataMenu(){
 syncTraceMeta();bool has=!capture.history.empty();
 int sel=captureIdxBox.getSelectedId()-1;
 juce::String fingerprint=capture.serializeSessionSzs();
 juce::PopupMenu m;auto U=[](const char*s){return juce::String::fromUTF8(s);};
 m.addItem(1,U("Import Trace (.trf/.srf/.csv)...\tCtrl+O"));
 m.addItem(2,U("Export Trace CSV...\tCtrl+E"),has);
 m.addItem(3,U("Export All Traces CSV..."),has);
 m.addItem(11,U("Lưu Phiên .szs..."),has);
 m.addItem(12,U("Nạp Phiên .szs..."));m.addSeparator();
 {juce::PopupMenu sort;sort.addItem(101,U("Sort A-Z"),has);
  sort.addItem(102,U("Sort mới nhất trước"),has);
  sort.addItem(103,U("Sort cũ nhất trước"),has);
  m.addSubMenu(U("Sort"),sort);}
 m.addItem(4,U("Hide All Traces"),has);
 m.addItem(5,U("Show All Traces"),has);
 m.addItem(6,U("Show Archived"),true,showArchived);m.addSeparator();
 m.addItem(7,U("New Folder..."));
 m.addItem(8,U("Archive Trace chọn"),has);
 m.addItem(9,U("Trace chọn: Info/Rename/Average/..."),has);m.addSeparator();
 m.addItem(10,U("Delete All Traces..."),has);
 m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&dataMenuButton),
  [this,sel,U,fingerprint](int id){syncTraceMeta();
   bool historyDependent=(id>=101&&id<=103)||id==2||id==3||id==11||id==4||id==5||id==8||id==9||id==10;
   if(historyDependent&&capture.serializeSessionSzs()!=fingerprint){
    result.setText(U("Danh sách trace đã đổi, hãy mở lại menu"),juce::dontSendNotification);return;}
   if(id>=101&&id<=103){std::vector<int> idx(capture.history.size());
    std::iota(idx.begin(),idx.end(),0);
    std::sort(idx.begin(),idx.end(),[&](int a,int b){
     return id==101?capture.histMeta[a]<capture.histMeta[b]:(id==102?a>b:a<b);});
    capture.syncParallel();
    auto h=capture.history;auto hm=capture.histMeta;auto hv=capture.histVisible;
    auto hk=capture.histKind;auto hc=capture.histColour;auto ho=capture.histOffset;
    auto tf=traceFolder;auto ta=traceArchived;
    for(size_t i=0;i<idx.size();++i){capture.history[i]=h[idx[i]];
     capture.histMeta[i]=hm[idx[i]];
     capture.histVisible[i]=hv[idx[i]];
     capture.histKind[i]=hk[idx[i]];capture.histColour[i]=hc[idx[i]];
     capture.histOffset[i]=ho[idx[i]];
     traceFolder[i]=tf[idx[i]];traceArchived[i]=ta[idx[i]];}
    rebuildTraceList();saveSettings();repaint();return;}
   switch(id){
    case 1:importCsvButton.triggerClick();break;
    case 2:exportTraces(false);break;
    case 3:exportTraces(true);break;
    case 11:saveSessionSzs();break;
    case 12:loadSessionSzs();break;
    case 4:for(size_t i=0;i<capture.histVisible.size();++i)capture.histVisible[i]=false;
     saveSettings();repaint();break;
    case 5:for(size_t i=0;i<capture.histVisible.size();++i)capture.histVisible[i]=true;
     saveSettings();repaint();break;
    case 6:showArchived=!showArchived;rebuildTraceList();saveSettings();break;
    case 7:newDataFolder();break;
    case 8:if(sel>=0&&sel<(int)traceArchived.size()){
      traceArchived[(size_t)sel]=true;rebuildTraceList();saveSettings();repaint();}break;
    case 9:showTraceMenu(sel);break;
    case 10:{syncTraceMeta();juce::String deleteFingerprint=capture.serializeSessionSzs();
      auto opts=juce::MessageBoxOptions()
       .withIconType(juce::MessageBoxIconType::WarningIcon)
       .withTitle(U("Xóa mọi trace?"))
       .withMessage(U("Xóa mọi trace đã chụp? Không khôi phục được."))
       .withButton(U("Xóa hết"),1).withButton(U("Hủy"),0)
       .withAssociatedComponent(this);
      juce::AlertWindow::showAsync(opts,[this,deleteFingerprint](int c){if(c==1){syncTraceMeta();
       if(capture.serializeSessionSzs()!=deleteFingerprint){
        result.setText(juce::String::fromUTF8("Danh sách trace đã đổi, hãy mở lại thao tác xóa"),juce::dontSendNotification);return;}
       capture.clearAll();traceFolder.clear();traceArchived.clear();
       rebuildTraceList();saveSettings();repaint();}});}break;}});}
void MainComponent::showMenu(int which){
 // Dung menu tach sang MenuBuilder (run102): gom trang thai + callback id.
 mn::ui::MenuState st;
 for(int i=0;i<octBox.getNumItems();++i)st.octItems.push_back(octBox.getItemText(i));
 for(int i=0;i<specWeightBox.getNumItems();++i)st.weightItems.push_back(specWeightBox.getItemText(i));
 for(int i=0;i<fftBox.getNumItems();++i)st.fftItems.push_back(fftBox.getItemText(i));
 st.octId=selId(octBox,1,5,1); st.weightId=selId(specWeightBox,1,5,1);
 st.fftId=selId(fftBox,1,4,2);
 st.mode=mode;
 st.specEngineCount=specEngineCount; st.tfEngineCount=tfEngineCount; st.tabCount=(int)tabs.size();
 st.showData=showData; st.showCtrl=showCtrl; st.showTab=showTab;
 st.showCommand=showCommand; st.tfView=tfView; st.showMeters=showMeters;
 st.lightSkin=lightSkin; st.readoutSpl=readoutSpl; st.peakHoldOn=peakHoldOn;
 for(int i=0;i<9;++i)st.presetValid[(size_t)i]=presets[i].valid;
 st.hasTrace=!capture.history.empty();st.showArchived=showArchived;
 // Menu vong F: nap trang thai THAT luc mo menu, khong de mac dinh true.
 // Dang chay = co the tuong ung dang bat VA engine dang chay that;
 // the TF con phai enabled (dong bo voi tfCardRunning o nut the).
 {const bool live=engine.meters().running.load();
  st.specRunning=false;st.tfRunning=false;
  for(int i=0;i<juce::jmin(4,specEngineCount);++i)
   if(specCardRunning[i]&&live)st.specRunning=true;
  for(int i=0;i<juce::jmin(4,tfEngineCount);++i)
   if(tfCardRunning[i]&&engine.tfSettings[i].enabled&&live)st.tfRunning=true;
  const int sel=captureIdxBox.getSelectedId()-1;
  const int selEng=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
  st.selEngineIdx=selEng;
  st.selEngineRunning=live&&tfCardRunning[selEng]&&engine.tfSettings[selEng].enabled;
  st.selSpecRunning=live&&specCardRunning[selEng];
  st.hasSelectedTrace=sel>=0&&sel<(int)capture.history.size();
  st.hasTfTrace=capture.countKind(mn::CaptureStore::kindTF)>0;}
 st.showSpectro=showSpectroFrame;st.activeTab=activeTab;
 for(auto&t:tabs)st.tabNames.add(t.name);
 for(int i=0;i<3;++i)st.tfSlot[i]=tfSlotVisible[i];
 mn::ui::showMenu(which,&menuButtons[which],st,[this](int id){handleMenuId(id);});
}
void MainComponent::handleMenuId(int id){
  if(id>=100&&id<104){backendBox.setSelectedId(id-99);return;}
  if(id>=111&&id<=114){engineBox.setSelectedId(id-110);return;}
  if(id>=120&&id<128){genBox.setSelectedId(id-119);return;}
  if(id>=130&&id<135){octBox.setSelectedId(id-129);return;}
  if(id>=140&&id<145){specWeightBox.setSelectedId(id-139);return;}
  if(id>=150&&id<154){fftBox.setSelectedId(id-149);return;} // 150-153 FFT4096/8192/16384/32768
  if(id>=200&&id<209){applyPreset(id-200,false);return;}
  if(id>=220&&id<229){applyPreset(id-220,true);return;}
  if(id>=300&&id<=312){
   switch(id){
    case 300:showManageConfigurations();break;
    case 301:showMeasurementConfig();break;
    case 302:showSplConfig();break;
    case 303:showCommandBarConfig();break;
    case 304:showNewSpectrum(false);break;
    case 305:showNewSpectrum(true);break;
    case 306:showNewTf(false);break;
    case 307:showNewTf(true);break;
    case 308:addTabButton.triggerClick();break;
    case 309:{tabs[activeTab]={tabs[activeTab].name,tfView,showData,showCtrl,mode};
      TabState nt=tabs[activeTab];nt.name+=" (copy)";tabs.push_back(nt);
      activeTab=(int)tabs.size()-1;tabBox.addItem(nt.name,(int)tabs.size());
      tabBox.setSelectedId((int)tabs.size(),juce::dontSendNotification);
      resized();repaint();saveSettings();}break;
    case 310:if(tabs.size()>1){tabs.erase(tabs.begin()+activeTab);
      activeTab=juce::jlimit(0,(int)tabs.size()-1,activeTab);
      tabBox.clear(juce::dontSendNotification);
      for(size_t i=0;i<tabs.size();++i)tabBox.addItem(tabs[i].name,(int)i+1);
      tabBox.setSelectedId(activeTab+1,juce::dontSendNotification);
      tfView=tabs[(size_t)activeTab].tfView;resized();repaint();saveSettings();}break;
    case 311:if(tabs.size()>1){int n=(activeTab+1)%(int)tabs.size();
      std::swap(tabs[(size_t)activeTab],tabs[(size_t)n]);activeTab=n;
      tabBox.clear(juce::dontSendNotification);
      for(size_t i=0;i<tabs.size();++i)tabBox.addItem(tabs[i].name,(int)i+1);
      tabBox.setSelectedId(activeTab+1,juce::dontSendNotification);
      resized();repaint();saveSettings();}break;
    case 312:showAmplitudeCalibration();break;
   }return;}
  if(id>=330&&id<333){int i=id-330;tfSlotVisible[i]=!tfSlotVisible[i];
   if(!tfSlotVisible[0]&&!tfSlotVisible[1]&&!tfSlotVisible[2])tfSlotVisible[i]=true;
   tfView=true;resized();repaint();saveSettings();return;}
  if(id>=340&&id<349){selectTabFromUi(id-340);return;}
  if(id==350){startEngineFromUi();return;}
  if(id==351){stopEngineFromUi();return;}
  switch(id){
   case 1:saveSettings();break;case 2:loadSettings();break;
   case 3:refreshDevices();break;case 4:openSelected();break;
   case 5:commandBar.buttons[3].triggerClick();break;case 6:peakResetButton.triggerClick();break;
   case 7:commandBar.buttons[0].triggerClick();break;case 8:commandBar.buttons[9].triggerClick();break;
   case 9:commandBar.buttons[4].triggerClick();break;case 10:commandBar.buttons[5].triggerClick();break;
   case 11:captureTFButton.triggerClick();break;case 12:captureAllButton.triggerClick();break;
   case 13:findDelayButton.triggerClick();break;case 14:{tfView=false;resized();repaint();}break;
   case 15:result.setText(juce::String::fromUTF8("Make Noise: Data trái, đồ thị giữa, Ctrl phải, Command Bar dưới. Không nút giả."),juce::dontSendNotification);break;
   case 20:{int idx=captureIdxBox.getSelectedId()-1;
     if(idx>=0&&idx<(int)capture.history.size()){auto&fr=capture.history[(size_t)idx];juce::String txt;
      for(size_t i=0;i<fr.centerHz.size();++i)txt+=csvNum(fr.centerHz[i],2)+"\t"+csvNum(fr.magDb[i],2)+"\t"+csvNum(fr.phaseDeg[i],2)+"\t"+csvNum(fr.coherence[i],3)+"\n";
      juce::SystemClipboard::copyTextToClipboard(txt);
      result.setText(juce::String::fromUTF8("Đã sao chép trace ASCII vào clipboard"),juce::dontSendNotification);}}break;
   case 21:confirmDeleteTrace(captureIdxBox.getSelectedId()-1);break;
   case 320:importCsvButton.triggerClick();break;
   case 321:exportTraces(false);break;
   case 322:exportTraces(true);break;
   case 323:renameTrace(captureIdxBox.getSelectedId()-1);break;
   case 324:showSpectroFrame=!showSpectroFrame;tfView=false;resized();repaint();saveSettings();break;
   case 325:showArchived=!showArchived;rebuildTraceList();saveSettings();break;
   case 326:showGraphSettings();break;
   case 327:if(helpGuideAction(0)==0)result.setText(helpQuickGuideViText(),juce::dontSendNotification);break;
   case 22:juce::JUCEApplication::getInstance()->quit();break;
   case 30:showTab=!showTab;resized();repaint();break;
   case 31:showCommand=!showCommand;resized();repaint();break;
   case 32:showMeters=!showMeters;repaint();break;
   case 33:readoutSpl=!readoutSpl;break;
   case 40:commandBar.buttons[7].triggerClick();break;case 41:commandBar.buttons[8].triggerClick();break;
   case 42:{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);traceDbOffset[i]=0;repaint();}break;
   case 43:commandBar.buttons[6].triggerClick();break;
   case 44:autoPeqButton.triggerClick();break;case 45:giaoThoaButton.triggerClick();break;
   case 46:subMapButton.triggerClick();break;case 47:polarityButton.triggerClick();break;
   case 48:goldenButton.triggerClick();break;
   case 50:result.setText(juce::String::fromUTF8("Phím: B Data, O Ctrl, A Tab, U Command, S Spectrum, T TF, Space Capture, Shift+Space Capture All, V Reset Avg, L Tìm độ trễ, G Pink, Ctrl+S/Ctrl+T thêm engine, Ctrl+↑/↓ dB trace, Y/Ctrl+Y xóa lệch dB, E SPL, Shift+E Meters, K readout SPL, I Impulse, Alt+H SPL, P Peak Hold, 1-9 Preset, Shift+1-9 lưu Preset, Ctrl+Shift+X Skin, Alt+S Graph Settings, =/- zoom dB, Ctrl+=/- zoom tần số, mũi tên cuộn, Ctrl+click Locked Cursor, Ctrl+P khóa đỉnh, Ctrl+X xóa khóa, Alt+P Auto PEQ, Alt+M SubMap, Alt+X Giao Thoa, Ctrl+O Import, Ctrl+E Export, Ctrl+D Copy trace, F2 Rename, Delete xóa trace, H ẩn/hiện trace, F1 trợ giúp"),juce::dontSendNotification);break;
   case 17:showIoConfig();break;
   case 115:tfEnableButton.triggerClick();break;
   case 116:if(engineCount<4)engineBox.setSelectedId(engineCount+1);break;
   case 125:pinkButton.triggerClick();break;
   case 60:persistedLightSkin=true;lightSkin=forcedSkinOverride>=0?forcedSkinOverride==1:true;applySkin();saveSettings();break;case 61:persistedLightSkin=false;lightSkin=forcedSkinOverride>=0?forcedSkinOverride==1:false;applySkin();saveSettings();break;
   case 62:showGraphSettings();break;
   case 63:setMode(0);break;case 64:setMode(1);break;case 65:setMode(2);break;
   case 66:peakHoldButton.triggerClick();break;
   default:break;}}
void MainComponent::deleteEngine(int idx,bool isTf){
 int&count=isTf?tfEngineCount:specEngineCount;
 if(idx<0||idx>=count)return;
 juce::String gone=isTf?tfNames[idx]:engine.tfSettings[idx].specName;
 auto copySpec=[this](int dst,int src){auto&a=engine.tfSettings[dst];auto&b=engine.tfSettings[src];
  a.specName=b.specName;a.specColor=b.specColor;a.specChan=b.specChan;a.specWeight=b.specWeight;
  a.specAvg=b.specAvg;a.specFft=b.specFft;a.specBands=b.specBands;a.deviceId=b.deviceId;
  specCardRunning[dst]=specCardRunning[src];specSmooth[dst]=specSmooth[src];};
 auto copyTf=[this](int dst,int src){auto&a=engine.tfSettings[dst];auto&b=engine.tfSettings[src];
  a.delayMs=b.delayMs;a.bandsPerOctave=b.bandsPerOctave;a.phaseBandsPerOctave=b.phaseBandsPerOctave;
  a.avgDepth=b.avgDepth;a.enabled=b.enabled;engine.setTfChannels(dst,b.meaCh,b.refCh);engine.resetTfAverage(dst);a.deviceId=b.deviceId;a.tfTopMode=b.tfTopMode;
  tfNames[dst]=tfNames[src];tfColors[dst]=tfColors[src];tfCardRunning[dst]=tfCardRunning[src];tfDelayStatus[dst]=tfDelayStatus[src];lastTFs[dst]=lastTFs[src];
  traceDbOffset[dst]=traceDbOffset[src];
  capture.perEngine[dst]=capture.perEngine[src];capture.meta[dst]=capture.meta[src];};
 int selBefore=tfSelBox.getSelectedId()-1;
 if(count==1){
  if(isTf){auto keep=engine.tfSettings[idx];engine.tfSettings[idx]=mn::AudioEngine::TFSettings{};
   engine.tfSettings[idx].specName=keep.specName;engine.tfSettings[idx].specColor=keep.specColor;
   engine.tfSettings[idx].specChan=keep.specChan;engine.tfSettings[idx].specWeight=keep.specWeight;
   engine.tfSettings[idx].specAvg=keep.specAvg;engine.tfSettings[idx].specFft=keep.specFft;engine.tfSettings[idx].specBands=keep.specBands;
   engine.resetTfAverage(idx);
   tfNames[idx]="TF1";tfColors[idx]=0;tfCardRunning[idx]=true;tfDelayStatus[idx]=0;lastTFs[idx]={};
   traceDbOffset[idx]=0;capture.perEngine[idx]={};capture.meta[idx]={};
   if(idx>=specEngineCount)engine.tfSettings[idx].deviceId={};}
  else{engine.tfSettings[idx].specName="Spectrum 1";engine.tfSettings[idx].specColor=0;
   engine.tfSettings[idx].specChan=0;engine.tfSettings[idx].specWeight=0;engine.tfSettings[idx].specAvg=4;
   engine.tfSettings[idx].specFft=8192;engine.tfSettings[idx].specBands=48;
   specCardRunning[idx]=true;specSmooth[idx].clear();
   if(idx>=tfEngineCount)engine.tfSettings[idx].deviceId={};}
  count=0; // xoa engine cuoi: ve trang thai chua khai, the bien mat
 }else{
  for(int k=idx;k<count-1;++k){if(isTf)copyTf(k,k+1);else copySpec(k,k+1);}
  count--;
  // Don slot cuoi vua trong: tao engine moi khong thua huong cau hinh cu.
  int last=count; auto&st=engine.tfSettings[last];
  if(isTf){st.delayMs=0;st.bandsPerOctave=6;st.phaseBandsPerOctave=12;st.avgDepth=16;
   st.enabled=true;engine.setTfChannels(last,0,1);engine.resetTfAverage(last);st.deviceId={};st.tfTopMode=0;
   tfNames[last]="TF"+juce::String(last+1);tfColors[last]=last;
   tfCardRunning[last]=true;tfDelayStatus[last]=0;lastTFs[last]={};traceDbOffset[last]=0;
   capture.perEngine[last]={};capture.meta[last]={};
   if(last>=specEngineCount)st.deviceId={};}
  else{st.specName="Spectrum "+juce::String(last+1);st.specColor=last;st.specChan=0;
   st.specWeight=0;st.specAvg=4;st.specFft=8192;st.specBands=48;
   specCardRunning[last]=true;specSmooth[last].clear();
   if(last>=tfEngineCount)st.deviceId={};}
  int mx=juce::jmax(specEngineCount,tfEngineCount);
  // Selection dich theo engine con lai: xoa truoc selection thi lui 1,
  // xoa dung selection thi giu chi so (engine ke tiep) kep trong count.
  int sel=selBefore>idx?selBefore-1:selBefore;
  tfSelBox.setSelectedId(juce::jlimit(1,juce::jmax(1,mx),sel+1),juce::dontSendNotification);
 }
 syncEngineCount();refreshEngineCards();resized();repaint();saveSettings();
 result.setText(juce::String::fromUTF8("Đã xóa engine ")+gone,juce::dontSendNotification);}
void MainComponent::syncEngineCount(){
 engineCount=juce::jlimit(1,4,juce::jmax(specEngineCount,tfEngineCount));
 if(tfSelBox.getSelectedId()>engineCount)tfSelBox.setSelectedId(engineCount,juce::dontSendNotification);
 if(tfSelBox.getSelectedId()<1)tfSelBox.setSelectedId(1,juce::dontSendNotification);
 engineBox.setSelectedId(engineCount,juce::dontSendNotification);}
bool engineCardVisibilitySelfTest(juce::String& log){
 bool ok=true; auto check=[&](const char*name,bool cond){
  log+=juce::String(cond?"PASS ":"FAIL ")+juce::String::fromUTF8(name)+"\n"; ok=ok&&cond;};
 int spec=0,tf=0; // mo app lan dau / chua khai cong
 check("chưa khai: 0 thẻ Spectrum hiện",visibleEngineCardCount(false,spec,tf)==0&&!engineCardVisible(false,spec,tf,0));
 check("chưa khai: 0 thẻ TF hiện",visibleEngineCardCount(true,spec,tf)==0&&!engineCardVisible(true,spec,tf,0));
 spec=1; // khai + Spectrum Engine
 check("khai Spectrum: thẻ Spectrum hiện",engineCardVisible(false,spec,tf,0)&&visibleEngineCardCount(false,spec,tf)==1);
 check("khai Spectrum: TF vẫn ẩn",visibleEngineCardCount(true,spec,tf)==0);
 spec=0; tf=1; // xoa Spectrum cuoi, khai + TF Engine
 check("xóa Spectrum cuối: ẩn lại",visibleEngineCardCount(false,spec,tf)==0);
 check("khai TF: thẻ TF hiện, Spectrum ẩn",engineCardVisible(true,spec,tf,0)&&visibleEngineCardCount(false,spec,tf)==0);
 tf=0; // xoa TF cuoi
 check("xóa TF cuối: ẩn lại",visibleEngineCardCount(true,spec,tf)==0&&!engineCardVisible(true,spec,tf,0));
 check("2 Spectrum/3 TF hiện đúng số",visibleEngineCardCount(false,2,3)==2&&visibleEngineCardCount(true,2,3)==3
   &&engineCardVisible(false,2,3,1)&&!engineCardVisible(false,2,3,2));
 check("notch step -6/-9/-12",notchStepDb(-7.4)==-6&&notchStepDb(-7.5)==-9&&notchStepDb(-10.4)==-9&&notchStepDb(-10.5)==-12&&notchStepDb(std::numeric_limits<double>::quiet_NaN())==0&&feedbackGate(0)&&!feedbackGate(1));
 {bool gok=false;auto gt=gainBeforeFeedbackText(30,36,gok);check("GBF dat tot",gok&&gt.contains("6.0"));
  gt=gainBeforeFeedbackText(30,33,gok);check("GBF dat",gok&&gt.contains(juce::String::fromUTF8("(đạt)")));
  gt=gainBeforeFeedbackText(30,32.9,gok);check("GBF chua dat",gok&&gt.contains(juce::String::fromUTF8("chưa đạt")));
  gt=gainBeforeFeedbackText(30,std::numeric_limits<double>::quiet_NaN(),gok);check("GBF NaN tu choi",!gok);gt=gainBeforeFeedbackText(30,std::numeric_limits<double>::infinity(),gok);check("GBF inf tu choi",!gok);
  gt=gainBeforeFeedbackText(9999,36,gok);check("GBF ngoai khoang tu choi",!gok);gt=gainBeforeFeedbackText(30,-9999,gok);check("GBF am vo ly tu choi",!gok);}
 {double cv=0;
  check("Cal parse dung: so tran",parseCalOffsetDb("12.5",cv)&&cv==12.5);
  check("Cal parse dung: hau to dB mot lan",parseCalOffsetDb("12,5 dB",cv)&&cv==12.5);
  check("Cal parse dung: bien -50/150",parseCalOffsetDb("-50dB",cv)&&cv==-50&&parseCalOffsetDb("150",cv)&&cv==150);
  check("Cal parse sai: 1d/1B/1Bd/1ddBB",!parseCalOffsetDb("1d",cv)&&!parseCalOffsetDb("1B",cv)&&!parseCalOffsetDb("1Bd",cv)&&!parseCalOffsetDb("1ddBB",cv));
  check("Cal parse sai: DB/db/2 lan dB",!parseCalOffsetDb("1DB",cv)&&!parseCalOffsetDb("1db",cv)&&!parseCalOffsetDb("1dBdB",cv));
  check("Cal parse sai: NaN/Inf/rong/chu",!parseCalOffsetDb("NaN",cv)&&!parseCalOffsetDb("Infinity",cv)&&!parseCalOffsetDb("",cv)&&!parseCalOffsetDb("abc",cv));
  check("Cal parse sai: ngoai khoang",!parseCalOffsetDb("-50.1",cv)&&!parseCalOffsetDb("150.1dB",cv));
  double pv=0;
  check("PEQ parse dung bien Hz/gain/Q",parsePeqStrict("40",40,16000,pv)&&parsePeqStrict("16000",40,16000,pv)&&parsePeqStrict("-15",-15,15,pv)&&parsePeqStrict("+15",-15,15,pv)&&parsePeqStrict("0,4",0.4,10,pv)&&parsePeqStrict("10",0.4,10,pv));
  check("PEQ parse sai ngoai mien khong kep",!parsePeqStrict("39.9",40,16000,pv)&&!parsePeqStrict("16001",40,16000,pv)&&!parsePeqStrict("-15.1",-15,15,pv)&&!parsePeqStrict("15.1",-15,15,pv)&&!parsePeqStrict("0.39",0.4,10,pv)&&!parsePeqStrict("10.1",0.4,10,pv));
  check("PEQ parse sai chu/NaN/Inf/rong",!parsePeqStrict("100Hz",40,16000,pv)&&!parsePeqStrict("NaN",40,16000,pv)&&!parsePeqStrict("Infinity",40,16000,pv)&&!parsePeqStrict("",40,16000,pv)&&!parsePeqStrict("1.2.3",40,16000,pv));
  check("House parse dung bien -12/12dB 25/500Hz",parsePeqStrict("-12",-12,12,pv)&&parsePeqStrict("12",-12,12,pv)&&parsePeqStrict("6,5",-12,12,pv)&&parsePeqStrict("25",25,500,pv)&&parsePeqStrict("500",25,500,pv));
  check("House parse sai khong kep/thanh 0",!parsePeqStrict("100",-12,12,pv)&&!parsePeqStrict("-12.1",-12,12,pv)&&!parsePeqStrict("abc",-12,12,pv)&&!parsePeqStrict("",-12,12,pv)&&!parsePeqStrict("24",25,500,pv)&&!parsePeqStrict("501",25,500,pv)&&!parsePeqStrict("",25,500,pv));
  {auto L1=peqDlgLayout(1100,700,8,190);auto L2=peqDlgLayout(800,580,8,190);
   auto L3=peqDlgLayout(700,420,8,224);auto L4=peqDlgLayout(500,380,8,300);
   auto sum=[](const PeqDlgLayout&L){return L.togRows*L.togRowH+L.ctrlRows*L.rowH
    +L.graphH+L.headH+8*L.pr+L.infoH;};
   check("Layout PEQ mac dinh/min/700x420/500x380 info>=72 tong dung",
    L1.infoH>=190&&L1.graphH>=90&&L1.pr>=24&&sum(L1)==684
    &&L2.infoH>=72&&L2.graphH>=90&&sum(L2)==564
    &&L3.infoH>=72&&sum(L3)==404&&L4.infoH>=72&&sum(L4)==364);}}
 {int bid=0;
  check("backend id 1..4 hop le",validBackendIdValue(juce::var(1),bid)&&bid==1&&validBackendIdValue(juce::var(4),bid)&&bid==4);
  check("backend Unknown id5 khong map ASIO/WinMM",!validBackendIdValue(juce::var(5),bid)&&!validBackendIdInt(5));
  check("backend 0/am/lon/bool/chuoi tu choi",!validBackendIdValue(juce::var(0),bid)&&!validBackendIdValue(juce::var(-1),bid)&&!validBackendIdValue(juce::var(99),bid)&&!validBackendIdValue(juce::var(true),bid)&&!validBackendIdValue(juce::var("4"),bid)&&!validBackendIdValue(juce::var(2.5),bid));
  double lastMs=1000.0;
  check("SPL pause dt=0 baseline doi",splLiveDtSec(3000.0,lastMs,false)==0.0&&lastMs==3000.0);
  check("SPL live sau pause chi dt that",std::abs(splLiveDtSec(3050.0,lastMs,true)-0.05)<1e-9);
  check("SPL doi engine/kenh/thiet bi reset",splSourceChanged(1,0,"k",0,0,"k")&&splSourceChanged(0,1,"k",0,0,"k")&&splSourceChanged(0,0,"k2",0,0,"k")&&!splSourceChanged(0,0,"k",0,0,"k"));
  check("SPL dong roi mo lai cung thiet bi van reset",splSourceChanged(0,0,"",0,0,"k")&&splSourceChanged(0,0,"k",0,0,""));}
 {int dem=0;
  if(captureNameDialogSaves(captureDialogKeyResult(juce::KeyPress::returnKey)))++dem;
  check("hàng 1 Enter lưu tên tăng đếm đúng 1",dem==1&&captureNameDialogSaves(1));
  if(captureNameDialogSaves(captureDialogKeyResult(juce::KeyPress::escapeKey)))++dem;
  if(captureNameDialogSaves(-1)||captureNameDialogSaves(2))++dem;
  check("hàng 2 Esc hủy không tăng số capture",dem==1&&!captureNameDialogSaves(0));
  check("hàng 67 phím C Capture TF",captureKeyAction('C',false,true)==1
   &&captureKeyAction('C',true,true)==1
   &&captureKeyAction(juce::KeyPress::spaceKey,false,true)==1
   &&captureKeyAction(juce::KeyPress::spaceKey,true,true)==3);
  check("hàng 68 phím Capture Spectrum",captureKeyAction('C',false,false)==2
   &&captureKeyAction(juce::KeyPress::spaceKey,false,false)==2
   &&captureKeyAction(juce::KeyPress::spaceKey,true,false)==4
   &&captureKeyAction('X',false,false)==0);
  mn::CaptureStore store; mn::TFFrame bad; bad.valid=false;
  const bool added=store.addToHistory(bad,"thieu-trace",mn::CaptureStore::kindTF);
  check("hàng 69 Capture thiếu trace không lưu giả",!added&&store.history.empty()
   &&captureEngineGuardMsg(true,0,0,false,false).contains(
     juce::String::fromUTF8("Chưa khai TF Engine"))
   &&captureEngineGuardMsg(false,0,1,false,false).contains(
     juce::String::fromUTF8("Chưa chụp Spectrum"))
   &&captureEngineGuardMsg(false,5,1,true,true).contains(
     juce::String::fromUTF8("không còn tồn tại"))
   &&captureEngineGuardMsg(true,0,1,true,true).isEmpty());}
 {std::vector<double>hz{100,200,400,800},mg{0,3,6,9};
  auto st=calcRegionStats(hz,mg);double lo=0,hi=0;
  dragRegionBounds(800,100,lo,hi);
  check("hàng 9 kéo vùng TF thống kê Mag đỉnh",
   std::abs(st.magAvg-5.72)<0.01&&st.peakHz==800&&st.peakDb==9
   &&lo==100&&hi==800);
  std::vector<double>hz2{100,200,350,500,700},mg2{-6,0,-3,-6,0};
  auto st2=calcRegionStats(hz2,mg2);
  check("hàng 10 kéo vùng Spectrum Q đỉnh bằng nhau giữ đầu tiên",
   st2.peakHz==200&&std::abs(st2.bwHz-150)<0.01
   &&std::abs(st2.qVal-1.33)<0.01);
  double anchor=0;
  check("hàng 28 kéo mép vùng 7px neo đối diện",
   regionEdgeAnchor(107,100,300,100,800,anchor)&&anchor==800
   &&regionEdgeAnchor(293,100,300,100,800,anchor)&&anchor==100
   &&!regionEdgeAnchor(108,100,300,100,800,anchor)
   &&!regionEdgeAnchor(200,100,300,100,800,anchor)
   &&!regionEdgeAnchor(100,100,300,0,800,anchor));
  double plo=0,phi=0;
  check("hàng 29 Ctrl+Shift+V nhập vùng Hz",
   parseRegionHzText("100-600",plo,phi)&&plo==100&&phi==600
   &&parseRegionHzText("100,5-600",plo,phi)&&plo==100.5&&phi==600
   &&!parseRegionHzText("600-100",plo,phi)
   &&!parseRegionHzText("5-600",plo,phi)
   &&!parseRegionHzText("abc-600",plo,phi));
  double gd=0,gd2=0,gd3=0;
  check("hàng 30 kéo vùng Group Delay ghép đúng Hz Phase",
   regionGroupDelayMs({100,200,300,400},{0,-36,-72,-108},gd)
   &&std::abs(gd-1.0)<0.01
   &&regionGroupDelayMs({100,300,400},{0,-72,-108},gd2)
   &&std::abs(gd2-1.0)<0.01
   &&!regionGroupDelayMs({100,200},{0,-36},gd3));
  check("hàng 37 Flat RMS vùng kéo",std::abs(st.flatRms-3.57)<0.01);
  check("hàng 38 House RMS vùng kéo",std::abs(st.houseRms-4.24)<0.01);
  {auto st39=calcRegionStats({100,200,400,800},{-6,-6,-6,0});
   check("hàng 39 phần trăm trong ±3dB vùng kéo",
    st39.flatIn3Pct==75&&st39.houseIn3Pct==50);}
  check("hàng 40 slope dB/oct vùng kéo",
   std::abs(st.slopeDbOct-3.0)<0.01);}
 { // Hang 31: giai chap Sweep qua wrapper dung chung production.
  const int n31=480000;std::vector<float>ref31(n31),mea31(n31,0.0f);
  unsigned seed31=22222;
  for(int i=0;i<n31;++i){seed31=seed31*1664525u+1013904223u;
   ref31[i]=(float)(((seed31>>9)&0x7fffff)/4194304.0-1.0);}
  for(int i=240;i<n31;++i)mea31[i]=0.5f*ref31[i-240];
  auto chk31=sweepDeconvChecked(mea31,ref31,48000);
  double mag1k=1e9;
  if(chk31.valid)for(size_t i=0;i<chk31.frame.centerHz.size();++i)
   if(std::abs(std::log2(chk31.frame.centerHz[i]/1000.0))<0.02)
    mag1k=chk31.frame.magDb[i];
  bool cohNan=chk31.valid;
  if(chk31.valid)for(double c:chk31.frame.coherence)
   cohNan=cohNan&&std::isnan(c);
  auto meaNan=mea31;meaNan[100]=std::numeric_limits<float>::quiet_NaN();
  auto meaInf=mea31;meaInf[100]=std::numeric_limits<float>::infinity();
  check("hàng 31 Sweep giải chập FFT đỉnh 5ms -6dB chặn NaN/inf",
   chk31.valid&&std::abs(chk31.peakMs-5.0)<0.5
   &&std::abs(mag1k+6.02)<1.5&&cohNan
   &&chk31.frame.centerHz.front()<=25
   &&chk31.frame.centerHz.back()>=16000
   &&!sweepDeconvChecked({},{},48000).valid
   &&!sweepDeconvChecked(mea31,{1.0f},48000).valid
   &&!sweepDeconvChecked(mea31,ref31,100).valid
   &&!sweepDeconvChecked(meaNan,ref31,48000).valid
   &&!sweepDeconvChecked(meaInf,ref31,48000).valid);
  // Hang 32: dinh IR, hai dinh bang nhau giu dinh som, H rong.
  auto ir32=mn::computeLiveIr(
   mn::synthTransfer({{5.28,1.0}},48000,8192),
   std::vector<double>(4097,0.95),48000,8192);
  auto ir32b=mn::computeLiveIr(
   mn::synthTransfer({{4.0,1.0},{10.0,1.0}},48000,8192),
   std::vector<double>(4097,0.95),48000,8192);
  auto ir32c=mn::computeLiveIr({},{},48000,8192);
  check("hàng 32 Sweep đỉnh IR hai đỉnh bằng nhau giữ sớm",
   ir32.valid&&std::abs(ir32.peakMs-5.28)<0.3
   &&ir32b.valid&&std::abs(ir32b.peakMs-4.0)<0.3
   &&!ir32c.valid);
  // Hang 33: xong o TF/Spectrum deu Capture TF; doi view giua
  // luot stale huy; merge giu diem swept huu han; luu that 1.
  mn::TFFrame acc33;acc33.valid=true;
  acc33.centerHz={100,200,400};acc33.magDb={0,
   std::numeric_limits<double>::quiet_NaN(),-3};
  acc33.phaseDeg={0,0,0};acc33.coherence={50,50,50};
  mn::TFFrame swept33=acc33;swept33.magDb={1,2,
   std::numeric_limits<double>::quiet_NaN()};
  auto merged33=mn::mergeSweepCapture(acc33,swept33);
  mn::CaptureStore store33;
  const bool added33=store33.addToHistory(chk31.frame,"sweep",
   mn::CaptureStore::kindTF);
  check("hàng 33 Sweep Capture TF bất kể view stale hủy",
   sweepFinishAction(true,false,true,true)==3
   &&sweepFinishAction(true,true,true,true)==1
   &&sweepFinishAction(true,false,false,true)==2
   &&sweepFinishAction(true,false,true,false)==2
   &&sweepFinishAction(false,false,true,true)==0
   &&merged33.magDb[0]==1&&merged33.magDb[1]==2
   &&merged33.magDb[2]==-3&&added33
   &&store33.history.size()==1);
  // Hang 34: Huy dat ten xoa fresh/accum/frozen, khong tang.
  bool fresh34=true,frozen34=true;mn::TFFrame accum34=chk31.frame;
  const size_t hist34=store33.history.size();
  sweepNameCancel(fresh34,accum34,frozen34);
  check("hàng 34 Sweep Hủy đặt tên xóa fresh accum frozen",
   !fresh34&&!frozen34&&accum34.centerHz.empty()
   &&store33.history.size()==hist34);
  // Hang 35: X-over 3-way phang, Fc/slope/RMS, LR24 tai Fc,
  // NaN/thieu hang bi chan.
  std::vector<mn::Xover3Row>rows35;
  for(int i=0;i<241;++i){double f=40.0*std::pow(400.0,i/240.0);
   rows35.push_back({f,0,0,100,0,0,100,0,0,100});}
  auto opts35=xover3RowsValid(rows35)?mn::xoverOptimize3(rows35)
   :std::vector<mn::Xover3Option>{};
  bool opt35=!opts35.empty()&&opts35.size()<=5;
  for(auto&o:opts35)opt35=opt35&&o.fcLow>=60&&o.fcLow<=160
   &&o.fcHigh>=1000&&o.fcHigh<=4000
   &&(o.codeLow==12||o.codeLow==24||o.codeLow==48)
   &&(o.codeHigh==12||o.codeHigh==24||o.codeHigh==48)
   &&std::isfinite(o.rmsDb);
  auto lrFc=mn::xoverFilterResponse(100,100,24,false);
  auto lr4=mn::xoverFilterResponse(400,100,24,false);
  auto lrQ=mn::xoverFilterResponse(25,100,24,true);
  auto rowsNan=rows35;
  rowsNan[3].midM=std::numeric_limits<double>::quiet_NaN();
  check("hàng 35 X-over 3-way Fc slope RMS chặn NaN",
   opt35&&std::abs(lrFc.first+6.02)<0.1
   &&std::abs(lr4.first+48.2)<0.5
   &&std::abs(lrQ.first+48.2)<0.5
   &&!xover3RowsValid(rowsNan)
   &&!xover3RowsValid({rows35[0],rows35[1],rows35[2],
                       rows35[3],rows35[4]}));
  // Hang 36: Copy du 3 dai/so that, chi khi ket qua hop le.
  auto text36=xover3ResultText(opts35);
  check("hàng 36 X-over 3-way Copy đủ 3 dải chỉ khi hợp lệ",
   text36.contains("Sub")&&text36.contains("Mid")
   &&text36.contains("Treble")&&text36.contains("Fc")
   &&text36.contains("LR")&&text36.contains("delay")
   &&text36.contains("RMS")&&xover3CopyAllowed(text36)
   &&!xover3CopyAllowed(xover3ResultText({}))
   &&!xover3CopyAllowed(juce::String::fromUTF8(
        "Chưa đủ dữ liệu 3-way.")));}

 { // Hang 46/47: thu tu dropdown hai khung va luu/nap nhan/type.
  bool order46=tfFrameOrderLabel(1,0)=="Phase"
   &&tfFrameOrderLabel(1,1)=="RTA"
   &&tfFrameOrderLabel(1,2)=="Spectrograph"
   &&tfFrameOrderLabel(1,3)=="Magnitude"
   &&tfFrameOrderLabel(2,0)=="Magnitude"
   &&tfFrameOrderLabel(2,1)=="RTA"
   &&tfFrameOrderLabel(2,2)=="Phase"
   &&tfFrameOrderLabel(2,3)=="Spectrograph";
  check("hàng 46 thứ tự dropdown Phase Magnitude hai khung",order46);
  bool round47=true;
  for(int pane=1;pane<=2;++pane)for(int idx=0;idx<4;++idx){
   int type=tfFrameTypeForIndex(pane,idx);
   int loaded=tfFrameTypeLoaded(pane,type);
   round47=round47&&loaded==type
    &&tfFrameIndexForType(pane,loaded)==idx
    &&tfFrameLabel(loaded)==tfFrameOrderLabel(pane,idx);}
  check("hàng 47 lưu nạp nhãn dropdown type sai về mặc định",
   round47&&tfFrameTypeLoaded(1,99)==1
   &&tfFrameLabel(tfFrameTypeLoaded(1,99))=="Phase"
   &&tfFrameTypeLoaded(2,0)==2
   &&tfFrameLabel(tfFrameTypeLoaded(2,0))=="Magnitude");
  // Hang 60: peak hold chi len, NaN khong pha dinh.
  double pk60=peakHoldNext(-60.0,-20.0);
  pk60=peakHoldNext(pk60,-35.0);
  bool hold60=pk60==-20.0;
  pk60=peakHoldNext(pk60,-10.0);
  hold60=hold60&&pk60==-10.0
   &&peakHoldNext(pk60,std::numeric_limits<double>::quiet_NaN())==-10.0;
  check("hàng 60 Peak giữ đỉnh RTA NaN không phá",hold60);
  // Hang 63: Phase wrap/step qua bien +-180.
  check("hàng 63 TF Phase nhảy wrap qua biên",
   phaseStepDeg(170.0,-170.0)==20.0
   &&phaseStepDeg(-170.0,170.0)==-20.0
   &&phaseWrapDeg(-180.0)==180.0
   &&phaseWrapDeg(540.0)==180.0);
  // Hang 70: chon trace Auto Phase id>=2 map id-2.
  check("hàng 70 Auto Phase chọn trace theo id",
   autoPhaseTraceIndex(1,3)==-1&&autoPhaseTraceIndex(2,3)==0
   &&autoPhaseTraceIndex(4,3)==2&&autoPhaseTraceIndex(5,3)==-1
   &&autoPhaseTraceIndex(2,0)==-1);
  // Hang 72/73: cong ap delay >=35% va thong bao coherence thap.
  check("hàng 72 Auto Phase áp delay cổng tin cậy 35",
   !autoPhaseApplyAllowed(true,34.9)
   &&autoPhaseApplyAllowed(true,35.0)
   &&autoPhaseApplyAllowed(true,90.0)
   &&!autoPhaseApplyAllowed(false,90.0)
   &&!autoPhaseApplyAllowed(true,
        std::numeric_limits<double>::quiet_NaN()));
  auto blockedApply73=autoPhaseBlockedText(20.0,false);
  auto blockedCopy73=autoPhaseBlockedText(20.0,true);
  check("hàng 73 Auto Phase coherence thấp chặn áp Copy",
   blockedApply73.contains("20%")&&blockedApply73.contains("35%")
   &&blockedApply73.contains(juce::String::fromUTF8("Chặn áp ảo"))
   &&blockedCopy73.contains("20%")&&blockedCopy73.contains("35%")
   &&blockedCopy73.contains(juce::String::fromUTF8("Chặn Copy"))
   &&!autoPhaseApplyAllowed(true,20.0));}

 { // Hang 74/75/77: SubMap nhap/drag/ngoai vung.
  check("hàng 74 SubMap nhập vị trí dấu phẩy và kẹp biên",
   subMapParseNum("1,5")==1.5&&subMapParseNum("-2,25")==-2.25
   &&subMapFieldClamp(-30,30,99)==30
   &&subMapFieldClamp(-30,30,-99)==-30
   &&subMapFieldClamp(0,12,-1)==0&&subMapFieldClamp(0,12,99)==12
   &&subMapFieldClamp(0,40,-5)==0
   &&subMapFieldClamp(-12,6,99)==6);
  double dragX=0,dragY=0;
  subMapDragPos(150,100,300,200,25,dragX,dragY);
  bool drag75=dragX==0&&dragY==6.5;
  subMapDragPos(0,200,300,200,25,dragX,dragY);
  drag75=drag75&&dragX==-15&&dragY==-12;
  subMapDragPos(300,0,300,200,25,dragX,dragY);
  drag75=drag75&&dragX==15&&dragY==25
   &&subMapDragHit(13.9)&&!subMapDragHit(14.0);
  check("hàng 75 SubMap kéo loa tâm góc bắt 14px",drag75);
  check("hàng 77 SubMap lỗi ngoài vùng kể cả NaN",
   subMapFieldOut(30.1,-30,30)&&!subMapFieldOut(30.0,-30,30)
   &&subMapFieldOut(-0.1,0,12)&&subMapFieldOut(40.1,0,40)
   &&subMapFieldOut(-12.1,-12,6)
   &&subMapFieldOut(std::numeric_limits<double>::quiet_NaN(),-30,30)
   &&!subMapFieldOut(6.0,-12,6));
  // Hang 79/80: Manage Config apply/restore.
  auto* snapObj79=new juce::DynamicObject();
  juce::var snap79(snapObj79);
  bool groups79=!configSnapshotGroupsOk(juce::var())
   &&!configSnapshotGroupsOk(snap79);
  for(auto*k:{"device","engines","tabs","ui","generator"})
   snapObj79->setProperty(k,juce::var(new juce::DynamicObject()));
  groups79=groups79&&!configSnapshotGroupsOk(snap79);
  snapObj79->setProperty("spl",juce::var(new juce::DynamicObject()));
  check("hàng 79 Manage Config apply đủ 6 nhóm",
   groups79&&configSnapshotGroupsOk(snap79));
  check("hàng 80 Manage Config restore lỗi cứu legacy trống",
   configRestoreAction(false,false,false,false)==0
   &&configRestoreAction(false,true,true,false)==1
   &&configRestoreAction(true,false,true,false)==1
   &&configRestoreAction(true,false,false,true)==2
   &&configRestoreAction(true,false,false,false)==3);
  // Hang 82/84: Giao Thoa chon trace va RMS 50-250.
  check("hàng 82 Giao Thoa chọn Sub Full chặn trùng",
   giaoThoaPickAction(1,3,3)==0&&giaoThoaPickAction(2,2,3)==1
   &&giaoThoaPickAction(2,3,3)==2&&giaoThoaPickAction(2,9,3)==0);
  auto rms84=giaoThoaRms50250({{40,100,1},{251,100,1},{100,0,1},
   {125,2,1},{250,2,1},
   {100,std::numeric_limits<double>::quiet_NaN(),1}});
  check("hàng 84 Giao Thoa RMS 50 250 loại NaN ngoài dải",
   rms84.cnt==3&&std::abs(rms84.rmsDb-0.9428090416)<1e-9);}

 { // Hang 86/89: Smart Sum chon trace va Apply/Restore.
  check("hàng 86 Smart Sum chọn trace vị trí dùng được",
   smartSumUsablePositions({1,1,0,1},{1,0,1,1})==2
   &&smartSumUsablePositions({},{1,1})==0
   &&smartSumUsablePositions({1,1,0,1},{1,1,0,1})==3);
  check("hàng 89 Smart Sum Apply Restore cổng tin cậy",
   smartSumApplyAction(false,false)==0
   &&smartSumApplyAction(false,true)==0
   &&smartSumApplyAction(true,false)==1
   &&smartSumApplyAction(true,true)==2
   &&smartSumRestoreAction(false)==0
   &&smartSumRestoreAction(true)==1);
  // Hang 90/92/93: Auto PEQ target/sua tay/luu-nap.
  check("hàng 90 Auto PEQ chọn target theo id",
   autoPeqTargetFromId(1)==0&&autoPeqTargetFromId(2)==1
   &&autoPeqTargetFromId(3)==2&&autoPeqTargetFromId(4)==3
   &&autoPeqTargetFromId(0)==0&&autoPeqTargetFromId(99)==0);
  double peqHz=0,peqGain=0,peqQ=0;
  check("hàng 92 Auto PEQ áp tay parse strict dấu phẩy",
   peqManualEditCode("100,5","-3,25","1,5",peqHz,peqGain,peqQ)==0
   &&peqHz==100.5&&peqGain==-3.25&&peqQ==1.5
   &&peqManualEditCode("39","0","1",peqHz,peqGain,peqQ)==1
   &&peqManualEditCode("100","15,1","1",peqHz,peqGain,peqQ)==2
   &&peqManualEditCode("100","0","0,39",peqHz,peqGain,peqQ)==3
   &&peqManualEditCode("100","0","10",peqHz,peqGain,peqQ)==0
   &&peqManualEditCode("abc","0","1",peqHz,peqGain,peqQ)==1);
  auto peqCsv93=peqExportChoice(true);
  auto peqTxt93=peqExportChoice(false);
  check("hàng 93 Auto PEQ lưu nạp export và target CSV",
   juce::String(peqCsv93.name)=="auto-peq.csv"
   &&juce::String(peqCsv93.ext)==".csv"
   &&juce::String(peqTxt93.name)=="auto-peq.txt"
   &&juce::String(peqTxt93.ext)==".txt"
   &&peqTargetIdAfterLoad(1,true)==4
   &&peqTargetIdAfterLoad(2,false)==2);
  // Hang 94/95: X-over chon Sub/Full khac vai con lai.
  check("hàng 94 X-over chọn Sub khác Mid Treble",
   xover3SubReady(0,1,2)&&!xover3SubReady(-1,1,2)
   &&!xover3SubReady(1,1,2)&&!xover3SubReady(2,1,2));
  check("hàng 95 X-over chọn Full khác Sub Mid",
   xover3FullReady(2,0,1)&&!xover3FullReady(-1,0,1)
   &&!xover3FullReady(0,0,1)&&!xover3FullReady(1,0,1));}

 { // Hang 3/4/5: Capture Session Data/icon/X do.
  check("hàng 3 Capture thư mục Session Data vàng cổng vẽ",
   sessionFolderColour().getARGB()==0xfff2c94c
   &&sessionFolderIconVisible(true,true,true)
   &&!sessionFolderIconVisible(false,true,true)
   &&!sessionFolderIconVisible(true,false,true)
   &&!sessionFolderIconVisible(true,true,false));
  check("hàng 4 Capture icon màu theo CaptureStore",
   captureIconColour(0).getARGB()
     ==mn::CaptureStore::captureColour(0).getARGB()
   &&captureIconColour(1).getARGB()
     ==mn::CaptureStore::captureColour(1).getARGB()
   &&captureIconColour(0).getARGB()!=captureIconColour(1).getARGB());
  std::vector<bool> histVis5={true,false,true};
  check("hàng 5 Capture X đỏ ẩn hiện theo lưu trữ",
   captureTraceVisible(histVis5,5)
   &&!captureTraceVisible(histVis5,1)
   &&captureHiddenXVisible(histVis5,1)
   &&captureTraceVisible(histVis5,2)
   &&!captureHiddenXVisible(histVis5,2));
  // Hang 16/17: dropdown pane doi view theo id chon.
  check("hàng 16 Dropdown Phase pane đổi view theo id",
   tfPaneTypeFromSelectedId(1,1)==1
   &&tfPaneTypeFromSelectedId(1,4)==2
   &&tfPaneTypeFromSelectedId(1,2)==5
   &&tfPaneTypeFromSelectedId(1,0)==1);
  check("hàng 17 Dropdown Magnitude pane đổi view theo id",
   tfPaneTypeFromSelectedId(2,1)==2
   &&tfPaneTypeFromSelectedId(2,3)==1
   &&tfPaneTypeFromSelectedId(2,4)==6
   &&tfPaneTypeFromSelectedId(2,99)==6);
  // Hang 25/26: tim kiem kinh lup va Default Tab/Session Data.
  check("hàng 25 Capture tìm kiếm kính lúp lọc không phân biệt hoa",
   captureSearchIconText()==juce::String::fromUTF8("\u2315")
   &&captureSearchMatches("","Loa full 1")
   &&captureSearchMatches("   ","Loa full 1")
   &&captureSearchMatches("LOA","Loa full 1")
   &&captureSearchMatches("sub","Sub 1")
   &&!captureSearchMatches("treble","Loa full 1"));
  check("hàng 26 Capture Default Tab Session Data id tab",
   defaultTabSessionLabel()
     ==juce::String::fromUTF8("Default Tab\nSession Data")
   &&defaultTabId()==1
   &&tabIndexFromId(1,3,1)==0&&tabIndexFromId(3,3,1)==2
   &&tabIndexFromId(1,3,0)==-1&&tabIndexFromId(0,3,1)==-1
   &&tabIndexFromId(9,3,1)==-1);
  // Hang 11-14/18-20: identity/Sweep/Generator/I-O In1-8.
  {std::vector<std::uint64_t> ids11={7,9,7,7,9};
   check("hàng 11 Trace identity ordinal reload",
    traceOrdinalOf(ids11,0)==0&&traceOrdinalOf(ids11,2)==1
    &&traceOrdinalOf(ids11,3)==2&&traceOrdinalOf(ids11,4)==1
    &&traceReloadIndex(ids11,7,1)==2
    &&traceReloadIndex(ids11,7,5)==3
    &&traceReloadIndex(ids11,9,0)==1
    &&traceReloadIndex(ids11,0,0)==-1
    &&traceReloadIndex(ids11,123,0)==-1);}
  check("hàng 12 Sweep accum từng tick khóa engine",
   sweepLiveOk(5,5,4,4,true,true,1,1,8193,8193)
   &&!sweepLiveOk(5,6,4,4,true,true,1,1,8193,8193)
   &&!sweepLiveOk(5,5,6,4,true,true,1,1,8193,8193)
   &&sweepEngineLock(2,0)==2&&sweepEngineLock(-1,9)==3
   &&sweepEngineLock(-1,-2)==0);
  check("hàng 13 Timestamp xrun cổng Sweep frames lớn",
   sweepLiveOk(5,5,4,4,true,true,1,1,8193,8193)
   &&!sweepLiveOk(5,5,4,4,true,true,1,1,8194,8193)
   &&!sweepLiveOk(0,0,4,4,true,true,1,1,8193,8193));
  check("hàng 14 Generator bỏ cảnh báo dB",
   genWarnDropAction(true,-48.0,-48.0,true)==1
   &&genWarnDropAction(true,-47.995,-48.0,true)==1
   &&genWarnDropAction(true,-30.0,-20.0,false)==2
   &&genWarnDropAction(true,0.0,-48.0,true)==0
   &&genWarnDropAction(false,-48.0,-48.0,false)==0);
  {bool use18[8]={true,true,true,true,true,true,true,true};bool ok18=true;
   for(int i=0;i<8;++i)ok18=ok18&&ioInTickSet(use18,i,false)&&!use18[i]
    &&ioInTickSet(use18,i,true)&&use18[i];
   check("hàng 18 I-O tick In1-8",ok18&&!ioInTickSet(use18,8,true)
    &&!ioInTickSet(use18,-1,true));}
  {juce::String names19[8];bool ok19=true;
   for(int i=0;i<8;++i)ok19=ok19
    &&ioInNameSet(names19,i,"In"+juce::String(i+1))
    &&names19[i]=="In"+juce::String(i+1);
   juce::String long65=juce::String(std::string(65,'x'));
   juce::String exact64=juce::String(std::string(64,'y'));
   check("hàng 19 I-O name In1-8",ok19
    &&!ioInNameSet(names19,0,long65)&&names19[0]=="In1"
    &&ioInNameSet(names19,0,exact64)&&names19[0].length()==64
    &&!ioInNameSet(names19,8,"x"));}
  {double cal20[8]={0,0,0,0,0,0,0,0};bool ok20=true;
   for(int i=0;i<8;++i)ok20=ok20&&ioInCalSet(cal20,i,(double)i-3.0)
    &&cal20[i]==(double)i-3.0;
   check("hàng 20 I-O cal In1-8",ok20
    &&ioInCalSet(cal20,0,-99.0)&&cal20[0]==-50.0
    &&ioInCalSet(cal20,1,999.0)&&cal20[1]==150.0
    &&ioInCalSet(cal20,2,std::numeric_limits<double>::quiet_NaN())
    &&cal20[2]==0.0&&!ioInCalSet(cal20,8,0.0));
  // Hang 49/50/54/56-59: cong backend/chong hu/ASIO/output.
  check("hàng 49 WASAPI multi callback cổng liệt kê",
   deviceListGate(true,2)==0&&deviceListGate(true,3)==0
   &&deviceListGate(false,2)==2&&deviceListGate(false,3)==2
   &&deviceListGate(false,5)==1);
  check("hàng 50 WinMM multi callback cổng liệt kê",
   deviceListGate(true,1)==0&&deviceListGate(false,1)==2
   &&deviceListGate(false,0)==1&&deviceListGate(false,5)==1);
  check("hàng 54 Chống hú tự chạy cổng detector",
   feedbackAutoAction(0,true,true,true)==1
   &&feedbackAutoAction(1,true,true,true)==0
   &&feedbackAutoAction(0,false,true,true)==0
   &&feedbackAutoAction(0,true,false,true)==0
   &&feedbackAutoAction(0,true,true,false)==0
   &&feedbackSrcLiveOk(0,true,2)&&feedbackSrcLiveOk(7,true,8)
   &&!feedbackSrcLiveOk(0,false,2)&&!feedbackSrcLiveOk(2,true,2)
   &&!feedbackSrcLiveOk(0,true,0)&&!feedbackSrcLiveOk(8,true,9));
  check("hàng 56 ASIO liệt kê thiết bị cổng probe",
   deviceListGate(false,4)==2&&deviceListGate(true,4)==0
   &&deviceListGate(false,5)==1);
  check("hàng 57 ASIO mở cặp kênh deinterleave",
   asioPairStartOk(true,2,4)==2&&asioPairStartOk(true,6,8)==6
   &&asioPairStartOk(true,4,6)==4&&asioPairStartOk(true,0,2)==0
   &&asioPairStartOk(true,6,4)==0&&asioPairStartOk(true,4,5)==0
   &&asioPairStartOk(true,3,8)==0&&asioPairStartOk(false,2,4)==0);
  check("hàng 58 WASAPI output cổng ra",
   outputPortReady(2,2)&&outputPortReady(3,2)
   &&!outputPortReady(2,0)&&!outputPortReady(5,2)
   &&!outputPortReady(0,2));
  check("hàng 59 WinMM output cổng ra",
   outputPortReady(1,1)&&outputPortReady(1,2)
   &&!outputPortReady(1,0)&&!outputPortReady(5,2)
   &&!outputPortReady(0,2));

  check("hàng 99 X-over chỉnh tay tick",
   xoverManualAction(false,24,100,48,80)==0
   &&xoverManualAction(true,24,100,48,80)==2
   &&xoverManualAction(true,112,20,212,500)==2
   &&xoverManualAction(true,13,100,48,80)==1
   &&xoverManualAction(true,24,19,48,80)==1
   &&xoverManualAction(true,24,100,48,501)==1);
  {auto flat=xoverManualSimRms({{50,0,1},{100,0,1},{250,0,1}});
   auto sim=xoverManualSimRms({{50,-3,1},{250,3,1},{40,9,1}});
   check("hàng 100 X-over RMS mô phỏng",
    flat.cnt==3&&std::abs(flat.rmsDb)<1e-9
    &&sim.cnt==2&&std::abs(sim.rmsDb-3.0)<1e-9);}
  check("hàng 132 P2 Help vi",
   helpGuideAction(0)==0
   &&helpQuickGuideViText().contains(juce::String::fromUTF8("Hướng dẫn nhanh"))
   &&helpQuickGuideViText().contains("Generator Pink -48dB")
   &&helpQuickGuideViText().contains("Capture"));
  check("hàng 133 P2 Help en chưa làm",
   helpGuideAction(1)==1&&helpGuideAction(2)==1);
  {auto dir=juce::File::getSpecialLocation(
     juce::File::tempDirectory).getChildFile("mn-ci311-atomic");
   dir.createDirectory();auto f=dir.getChildFile("t.txt");
   bool ok=atomicTmpName("t.txt")=="t.txt.tmp"
    &&atomicOldName("t.txt")=="t.txt.old"
    &&writeAtomicText(f,"mot")&&writeAtomicText(f,"hai")
    &&f.loadFileAsString()=="hai"
    &&!dir.getChildFile("t.txt.tmp").existsAsFile()
    &&!dir.getChildFile("t.txt.old").existsAsFile();
   f.deleteFile();dir.deleteFile();
   check("hàng 142 Lưu atomic settings/session/preset/report",ok);}
  {bool ok=false;auto t=gainBeforeFeedbackText(20,27,ok);
   bool ok2=false;auto t2=gainBeforeFeedbackText(20,22.9,ok2);
   bool ok3=true;gainBeforeFeedbackText(20,
    std::numeric_limits<double>::quiet_NaN(),ok3);
   check("hàng 143 Gain Before Feedback",
    ok&&t.contains("7.0")
    &&t.contains(juce::String::fromUTF8("đạt tốt"))
    &&t.contains("24.0")&&ok2
    &&t2.contains(juce::String::fromUTF8("chưa đạt"))&&!ok3);}
  check("hàng 144 Selftest/Preflight summary chưa có",
   selftestSummaryAction(1)==1&&selftestSummaryAction(0)==0
   &&selftestSummaryAction(2)==0);

 { // CI312: assert that qua CaptureStore/computeLiveIr/merge/atomic.
  const int n312=480000;std::vector<float>ref312(n312),mea312(n312,0.0f);
  unsigned seed312=22222;
  for(int i=0;i<n312;++i){seed312=seed312*1664525u+1013904223u;
   ref312[i]=(float)(((seed312>>9)&0x7fffff)/4194304.0-1.0);}
  for(int i=240;i<n312;++i)mea312[i]=0.5f*ref312[i-240];
  auto chk312=sweepDeconvChecked(mea312,ref312,48000);
  auto dir312=juce::File::getSpecialLocation(juce::File::tempDirectory)
   .getChildFile("mn-ci312");dir312.createDirectory();
  auto szs312=dir312.getChildFile("session.szs");
  mn::CaptureStore store312;juce::String err312;
  bool add312=chk312.valid&&store312.addToHistory(chk312.frame,
   "[TF] CI312 MAU",mn::CaptureStore::kindTF,-1,chk312.peakMs,
   "2027-01-01 00:00:00");
  bool save312=add312&&store312.saveSessionSzsAtomic(szs312,&err312);
  mn::CaptureStore loaded312;
  bool load312=save312&&loaded312.loadSessionSzsFile(szs312,&err312);
  double mag312=1e9;
  if(load312&&loaded312.history.size()==1)
   for(size_t i=0;i<loaded312.history[0].centerHz.size();++i)
    if(std::abs(std::log2(loaded312.history[0].centerHz[i]/1000.0))<0.02)
     mag312=loaded312.history[0].magDb[i];
  check("hàng 31 CI312 Sweep CaptureStore lưu nạp SZS",
   load312&&loaded312.history.size()==1
   &&loaded312.kindAt(0)==mn::CaptureStore::kindTF
   &&std::abs(mag312+6.02)<1.5
   &&loaded312.histDelayMs.size()==1
   &&std::abs(loaded312.histDelayMs[0]-5.0)<0.5);
  auto ir312=mn::computeLiveIr(
   mn::synthTransfer({{5.0,0.5}},48000,8192),
   std::vector<double>(4097,0.95),48000,8192);
  double peak312=0;for(double v:ir312.samples)
   peak312=juce::jmax(peak312,std::abs(v));
  check("hàng 32 CI312 LiveIR đỉnh 5ms cực tính dương",
   ir312.valid&&std::abs(ir312.peakMs-5.0)<0.3
   &&ir312.polarity==1&&std::abs(peak312-1.0)<0.05
   &&std::abs(ir312.peakMs-chk312.peakMs)<0.5);
  mn::CaptureStore store33b;
  bool add33b=store33b.addToHistory(chk312.frame,"[TF] CI312 view",
   mn::CaptureStore::kindTF,-1,chk312.peakMs,"2027-01-01 00:00:00");
  check("hàng 33 CI312 Spectrum vẫn Capture TF stale không thêm",
   sweepFinishAction(true,false,true,true)==3
   &&sweepFinishAction(true,true,true,true)==1
   &&add33b&&store33b.history.size()==1
   &&store33b.kindAt(0)==mn::CaptureStore::kindTF);
  bool fresh34b=true,frozen34b=true;mn::TFFrame accum34b=chk312.frame;
  sweepNameCancel(fresh34b,accum34b,frozen34b);
  bool add34b=store33b.addToHistory(chk312.frame,"[TF] CI312 sau huy",
   mn::CaptureStore::kindTF,-1,chk312.peakMs,"2027-01-01 00:00:01");
  check("hàng 34 CI312 Hủy xóa sạch lượt sau thêm đúng một",
   !fresh34b&&!frozen34b&&accum34b.centerHz.empty()
   &&add34b&&store33b.history.size()==2);
  mn::TFFrame acc12;acc12.valid=true;
  acc12.centerHz={100,200,400};acc12.magDb={0,0,0};
  acc12.phaseDeg={0,0,0};acc12.coherence={50,50,50};
  int locked12=sweepEngineLock(-1,1);bool live12=true;
  for(int tick=0;tick<5;++tick){
   mn::TFFrame swept12=acc12;swept12.magDb={(double)tick,
    (double)tick+1,(double)tick+2};
   live12=live12&&sweepLiveOk(7,7,4,4,true,true,1,1,8193,8193);
   locked12=sweepEngineLock(locked12,tick<2?1:2);
   acc12=mn::mergeSweepCapture(acc12,swept12);}
  check("hàng 12 CI312 accum 5 tick khóa engine stale chặn",
   live12&&locked12==1&&acc12.magDb[0]==4&&acc12.magDb[2]==6
   &&!sweepLiveOk(7,8,4,4,true,true,1,1,8193,8193));
  check("hàng 13 CI312 cổng xrun Main frames lớn",
   sweepLiveOk(7,7,4,4,true,true,1,1,8193,8193)
   &&!sweepLiveOk(7,7,4,4,true,true,1,1,8194,8193)
   &&!sweepLiveOk(0,0,4,4,true,true,1,1,8193,8193));
  bool atomic312=true;
  for(auto*name:{"settings.txt","preset.txt","report.txt"}){
   auto f=dir312.getChildFile(name);
   atomic312=atomic312&&writeAtomicText(f,"mot")
    &&writeAtomicText(f,"hai")&&f.loadFileAsString()=="hai"
    &&!dir312.getChildFile(juce::String(name)+".tmp").existsAsFile()
    &&!dir312.getChildFile(juce::String(name)+".old").existsAsFile();}
  mn::CaptureStore loaded142;
  atomic312=atomic312&&store312.saveSessionSzsAtomic(szs312,&err312)
   &&loaded142.loadSessionSzsFile(szs312,&err312)
   &&loaded142.history.size()==1;
  check("hàng 142 CI312 atomic settings preset report session",atomic312);
  dir312.deleteRecursively();}

 { // CI313: IoConfigDialog/AlertWindow that + store/identity.
  auto makeIo313=[]{
   IoState st;mn::DeviceInfo d;d.backend=mn::BackendKind::Asio;
   d.id="ci313-sample";d.name="CI313 MAU";d.inputChannels=8;
   d.outputChannels=2;d.sampleRates={48000};st.devices={d};
   st.backendId=4;st.inIdx=0;st.outIdx=0;st.inTicked=true;
   st.outTicked=true;return st;};
  auto dir313=juce::File::getSpecialLocation(juce::File::tempDirectory)
   .getChildFile("mn-ci313");dir313.createDirectory();
  {IoConfigDialog dlg(makeIo313());IoState applied=dlg.st;
   dlg.onApply=[&](const IoState&s){applied=s;};bool ok=true;
   for(int i=0;i<8;++i){dlg.inChan.ticks[(size_t)i]=0;dlg.inChan.onTick(i);
    ok=ok&&!applied.inUse[i]&&!dlg.st.inUse[i];
    dlg.inChan.ticks[(size_t)i]=1;dlg.inChan.onTick(i);
    ok=ok&&applied.inUse[i]&&dlg.st.inUse[i];}
   auto obj=new juce::DynamicObject();
   for(int i=0;i<8;++i)obj->setProperty("inChanUse"+juce::String(i),
    applied.inUse[i]);
   auto f=dir313.getChildFile("io.json");
   bool saved=writeAtomicText(f,juce::JSON::toString(juce::var(obj)));
   auto parsed=juce::JSON::parse(f.loadFileAsString());
   IoState loaded=makeIo313();
   for(int i=0;i<8;++i)loaded.inUse[i]=(bool)parsed.getProperty(
    "inChanUse"+juce::String(i),false);
   IoConfigDialog dlg2(loaded);
   for(int i=0;i<8;++i)ok=ok&&dlg2.inChan.ticks[(size_t)i]==1;
   check("hàng 18 CI313 I-O dialog tick In1-8 lưu nạp",ok&&saved);}
  {IoConfigDialog dlg(makeIo313());IoState applied=dlg.st;
   dlg.onApply=[&](const IoState&s){applied=s;};bool ok=true;
   for(int i=0;i<8;++i){dlg.inChan.onEdit(i,3,"Mic "+juce::String(i+1));
    ok=ok&&applied.inChanName[i]=="Mic "+juce::String(i+1);}
   dlg.inChan.onEdit(0,3,juce::String(std::string(65,'x')));
   ok=ok&&applied.inChanName[0]=="Mic 1";
   dlg.inChan.onEdit(0,3,juce::String(std::string(64,'y')));
   ok=ok&&applied.inChanName[0].length()==64;
   auto obj=new juce::DynamicObject();
   for(int i=0;i<8;++i)obj->setProperty("inChanName"+juce::String(i),
    applied.inChanName[i]);
   auto f=dir313.getChildFile("names.json");
   bool saved=writeAtomicText(f,juce::JSON::toString(juce::var(obj)));
   auto parsed=juce::JSON::parse(f.loadFileAsString());
   for(int i=0;i<8;++i)ok=ok&&parsed.getProperty(
    "inChanName"+juce::String(i),"").toString()==applied.inChanName[i];
   check("hàng 19 CI313 I-O dialog name In1-8 lưu nạp",ok&&saved);}
  {IoConfigDialog dlg(makeIo313());IoState applied=dlg.st;
   dlg.onApply=[&](const IoState&s){applied=s;};bool ok=true;
   for(int i=0;i<8;++i){dlg.inChan.onEdit(i,4,juce::String(i-3));
    ok=ok&&applied.cal[i]==(double)i-3.0;}
   dlg.inChan.onEdit(0,4,"-99");ok=ok&&applied.cal[0]==-50.0;
   dlg.inChan.onEdit(1,4,"999");ok=ok&&applied.cal[1]==150.0;
   auto obj=new juce::DynamicObject();
   for(int i=0;i<8;++i)obj->setProperty("calOffsetCh"+juce::String(i),
    applied.cal[i]);
   auto f=dir313.getChildFile("cal.json");
   bool saved=writeAtomicText(f,juce::JSON::toString(juce::var(obj)));
   auto parsed=juce::JSON::parse(f.loadFileAsString());
   for(int i=0;i<8;++i)ok=ok&&(double)parsed.getProperty(
    "calOffsetCh"+juce::String(i),0.0)==applied.cal[i];
   check("hàng 20 CI313 I-O dialog cal In1-8 lưu nạp",ok&&saved);}
  {mn::TFFrame fa;fa.valid=true;fa.centerHz={100,1000};
   fa.magDb={0,-3};fa.phaseDeg={0,10};fa.coherence={90,80};
   mn::TFFrame fb=fa;fb.magDb={-6,-9};
   mn::CaptureStore store;juce::String err;
   bool ok=store.addToHistory(fa,"A",mn::CaptureStore::kindTF)
    &&store.addToHistory(fb,"B",mn::CaptureStore::kindTF)
    &&store.addToHistory(fa,"A",mn::CaptureStore::kindTF);
   auto f=dir313.getChildFile("identity.szs");
   ok=ok&&store.saveSessionSzsAtomic(f,&err);
   mn::CaptureStore loaded;ok=ok&&loaded.loadSessionSzsFile(f,&err)
    &&loaded.history.size()==3;
   std::vector<std::uint64_t> ids;
   for(size_t i=0;i<loaded.history.size();++i){
    mn::AlignTrace tr;tr.name=loaded.histMeta[i];tr.frame=loaded.history[i];
    ids.push_back(GiaoThoaDialog::traceIdentity(tr));}
   ok=ok&&ids.size()==3&&ids[0]==ids[2]&&ids[0]!=ids[1]
    &&traceOrdinalOf(ids,2)==1&&traceReloadIndex(ids,ids[0],1)==2
    &&traceReloadIndex(ids,0,0)==-1;
   std::vector<std::uint64_t> after={ids[1],ids[2]};
   ok=ok&&traceReloadIndex(after,ids[0],1)==1;
   check("hàng 11 CI313 trace identity reload store thật",ok);}
  check("hàng 14 CI313 Generator crest pending bỏ cảnh báo",
   !mn::genNeedsWarningCrest(-48.0,0,12.0,0.0)
   &&mn::genNeedsWarningCrest(-6.0,0,12.0,0.0)
   &&genWarnDropAction(true,-48.0,-48.0,true)==1
   &&genWarnDropAction(true,-30.0,-48.0,false)==2
   &&genWarnDropAction(true,0.0,-48.0,true)==0);
  auto clickAlert313=[](juce::AlertWindow&aw,const juce::String&text){
   for(int i=0;i<aw.getNumChildComponents();++i)
    if(auto*b=dynamic_cast<juce::TextButton*>(aw.getChildComponent(i)))
     if(b->getButtonText()==text){b->triggerClick();return true;}
   return false;};
  {auto store=std::make_shared<mn::CaptureStore>();
   auto result=std::make_shared<int>(-99);
   auto aw=std::make_shared<juce::AlertWindow>(
    juce::String::fromUTF8("Đặt tên Capture"),
    juce::String::fromUTF8("Tên trace:"),juce::AlertWindow::NoIcon);
   aw->addTextEditor("capName","CI313 Luu");
   aw->addButton(juce::String::fromUTF8("Lưu"),1,
    juce::KeyPress(juce::KeyPress::returnKey));
   aw->addButton(juce::String::fromUTF8("Hủy"),0,
    juce::KeyPress(juce::KeyPress::escapeKey));
   aw->enterModalState(true,juce::ModalCallbackFunction::create(
    [store,result,aw](int r){*result=r;
     if(captureNameDialogSaves(r)){mn::TFFrame fr;fr.valid=true;
      fr.centerHz={1000};fr.magDb={0};fr.phaseDeg={0};fr.coherence={90};
      store->addToHistory(fr,aw->getTextEditorContents("capName"),
       mn::CaptureStore::kindTF);}}),false);
   bool clicked=clickAlert313(*aw,juce::String::fromUTF8("Lưu"));
   for(int i=0;i<200&&*result==-99;++i)
    pumpPostedMessagesMn();juce::Thread::sleep(5);
   check("hàng 1 CI313 AlertWindow Lưu thật tăng capture",
    clicked&&*result==1&&store->history.size()==1
    &&store->histMeta[0]=="CI313 Luu");}
  {auto store=std::make_shared<mn::CaptureStore>();
   auto result=std::make_shared<int>(-99);
   auto fresh=std::make_shared<bool>(true);
   auto frozen=std::make_shared<bool>(true);
   auto accum=std::make_shared<mn::TFFrame>();
   accum->valid=true;accum->centerHz={1000};
   auto aw=std::make_shared<juce::AlertWindow>(
    juce::String::fromUTF8("Đặt tên Capture"),
    juce::String::fromUTF8("Tên trace:"),juce::AlertWindow::NoIcon);
   aw->addTextEditor("capName","CI313 Huy");
   aw->addButton(juce::String::fromUTF8("Lưu"),1,
    juce::KeyPress(juce::KeyPress::returnKey));
   aw->addButton(juce::String::fromUTF8("Hủy"),0,
    juce::KeyPress(juce::KeyPress::escapeKey));
   aw->enterModalState(true,juce::ModalCallbackFunction::create(
    [result,fresh,frozen,accum,aw](int r){*result=r;
     if(!captureNameDialogSaves(r))
      sweepNameCancel(*fresh,*accum,*frozen);}),false);
   bool clicked=clickAlert313(*aw,juce::String::fromUTF8("Hủy"));
   for(int i=0;i<200&&*result==-99;++i)
    pumpPostedMessagesMn();juce::Thread::sleep(5);
   check("hàng 2 CI313 AlertWindow Hủy thật không lưu",
    clicked&&*result==0&&store->history.empty()
    &&!*fresh&&!*frozen&&accum->centerHz.empty());}
  dir313.deleteRecursively();}

 { // CI314: Capture key/guard + keo vung TF/Spectrum/mep/Hz dialog.
  auto clickAlert314=[](juce::AlertWindow&aw,const juce::String&text){
   for(int i=0;i<aw.getNumChildComponents();++i)
    if(auto*b=dynamic_cast<juce::TextButton*>(aw.getChildComponent(i)))
     if(b->getButtonText()==text){b->triggerClick();return true;}
   return false;};
  auto nameCapture314=[&](std::shared_ptr<mn::CaptureStore> store,int kind,
                          const juce::String&name){
   auto result=std::make_shared<int>(-99);
   auto aw=std::make_shared<juce::AlertWindow>(
    juce::String::fromUTF8("Đặt tên Capture"),
    juce::String::fromUTF8("Tên trace:"),juce::AlertWindow::NoIcon);
   aw->addTextEditor("capName",name);
   aw->addButton(juce::String::fromUTF8("Lưu"),1,
    juce::KeyPress(juce::KeyPress::returnKey));
   aw->addButton(juce::String::fromUTF8("Hủy"),0,
    juce::KeyPress(juce::KeyPress::escapeKey));
   aw->enterModalState(true,juce::ModalCallbackFunction::create(
    [store,result,aw,kind](int r){*result=r;
     if(captureNameDialogSaves(r)){mn::TFFrame fr;fr.valid=true;
      fr.centerHz={100,1000};fr.magDb={0,-3};fr.phaseDeg={0,10};
      fr.coherence={0.9,0.8};
      store->addToHistory(fr,aw->getTextEditorContents("capName"),kind);}}),
    false);
   bool clicked=clickAlert314(*aw,juce::String::fromUTF8("Lưu"));
   for(int i=0;i<200&&*result==-99;++i){
    pumpPostedMessagesMn();juce::Thread::sleep(5);}
   return clicked&&*result==1;};
  {juce::KeyPress keyC('C',juce::ModifierKeys(),'c');
   juce::KeyPress ctrlC('C',juce::ModifierKeys::ctrlModifier,'c');
   juce::KeyPress shiftSpace(juce::KeyPress::spaceKey,
    juce::ModifierKeys::shiftModifier,' ');
   auto plain314=[](const juce::KeyPress&k){auto m=k.getModifiers();
    return !m.isCtrlDown()&&!m.isAltDown()&&!m.isCommandDown();};
   auto store=std::make_shared<mn::CaptureStore>();
   bool named=nameCapture314(store,mn::CaptureStore::kindTF,"CI314 TF");
   check("hàng 67 CI314 phím C Capture TF lưu đúng tên",
    captureKeyAction(keyC.getKeyCode(),
     keyC.getModifiers().isShiftDown(),true)==1
    &&plain314(keyC)&&!plain314(ctrlC)
    &&captureKeyAction(shiftSpace.getKeyCode(),
     shiftSpace.getModifiers().isShiftDown(),true)==3
    &&named&&store->history.size()==1
    &&store->kindAt(0)==mn::CaptureStore::kindTF
    &&store->histMeta[0]=="CI314 TF");}
  {juce::KeyPress keyC('C',juce::ModifierKeys(),'c');
   juce::KeyPress shiftSpace(juce::KeyPress::spaceKey,
    juce::ModifierKeys::shiftModifier,' ');
   juce::KeyPress keyX('X',juce::ModifierKeys(),'x');
   auto store=std::make_shared<mn::CaptureStore>();
   bool named=nameCapture314(store,mn::CaptureStore::kindSpectrum,
    "CI314 Spectrum");
   check("hàng 68 CI314 phím C Capture Spectrum lưu đúng tên",
    captureKeyAction(keyC.getKeyCode(),
     keyC.getModifiers().isShiftDown(),false)==2
    &&captureKeyAction(shiftSpace.getKeyCode(),
     shiftSpace.getModifiers().isShiftDown(),false)==4
    &&captureKeyAction(keyX.getKeyCode(),
     keyX.getModifiers().isShiftDown(),false)==0
    &&named&&store->history.size()==1
    &&store->kindAt(0)==mn::CaptureStore::kindSpectrum
    &&store->histMeta[0]=="CI314 Spectrum");}
  {mn::CaptureStore store;mn::TFFrame bad;bad.valid=false;
   bool added=store.addToHistory(bad,"thieu-trace",
    mn::CaptureStore::kindTF);
   check("hàng 69 CI314 Capture thiếu trace guard nguyên văn",
    captureEngineGuardMsg(true,0,0,false,false)==juce::String::fromUTF8(
     "Chưa khai TF Engine — bấm + TF Engine, khai cổng Mea/Ref rồi Chạy mới chụp được")
    &&captureEngineGuardMsg(false,5,1,true,true)==juce::String::fromUTF8(
     "Spectrum Engine đang chọn không còn tồn tại")
    &&captureEngineGuardMsg(true,0,1,false,false)==juce::String::fromUTF8(
     "Chưa chụp TF: chưa chạy đo hoặc chưa có TF hợp lệ — mở thiết bị, Chạy, phát Pink trước")
    &&captureEngineGuardMsg(true,0,1,true,true).isEmpty()
    &&!added&&store.history.empty());}
  {mn::TFFrame fr;fr.valid=true;fr.centerHz={100,200,400,800};
   fr.magDb={0,3,6,3};fr.phaseDeg={0,0,0,0};
   fr.coherence={0.8,0.85,0.9,0.85};
   double lo=0,hi=0;dragRegionBounds(800,100,lo,hi);
   std::vector<double>hzList,mags;double cohSum=0;int n=0;
   for(size_t k=0;k<fr.centerHz.size();++k){
    if(fr.centerHz[k]<lo||fr.centerHz[k]>hi)continue;
    hzList.push_back(fr.centerHz[k]);mags.push_back(fr.magDb[k]);
    cohSum+=fr.coherence[k];++n;}
   auto st=calcRegionStats(hzList,mags);
   check("hàng 9 CI314 kéo ngược vùng TF thống kê thật",
    lo==100&&hi==800&&n==4&&st.n==4
    &&std::abs(st.magAvg-3.51)<0.01
    &&std::abs(st.flatRms-2.18)<0.01
    &&st.peakHz==400&&st.peakDb==6
    &&std::abs(cohSum/n-0.85)<1e-9);}
  {mn::TFFrame fr;fr.valid=true;
   fr.centerHz={100,200,300,400,500,600,700,800};
   fr.magDb={-12,-9,-6,-3,0,-3,-6,-9};
   fr.phaseDeg.assign(8,0);fr.coherence.assign(8,0.9);
   mn::CaptureStore store;
   bool added=store.addToHistory(fr,"CI314 Spectrum Q",
    mn::CaptureStore::kindSpectrum);
   double lo=0,hi=0;dragRegionBounds(100,800,lo,hi);
   std::vector<double>hzList,mags;
   if(added)for(size_t k=0;k<store.history[0].centerHz.size();++k){
    double hz=store.history[0].centerHz[k];
    if(hz<lo||hz>hi)continue;
    hzList.push_back(hz);mags.push_back(store.history[0].magDb[k]);}
   auto st=calcRegionStats(hzList,mags);
   check("hàng 10 CI314 kéo vùng Spectrum Q đỉnh 500Hz",
    added&&store.kindAt(0)==mn::CaptureStore::kindSpectrum
    &&lo==100&&hi==800&&st.n==8
    &&std::abs(st.magAvg+4.53)<0.01
    &&st.peakHz==500&&st.peakDb==0
    &&std::abs(st.bwHz-200)<0.01
    &&std::abs(st.qVal-2.5)<0.01);}
  {auto xAtHz314=[](double hz){
    return (int)std::lround(54+946*std::log(hz/20.0)/std::log(1000.0));};
   auto hzAtX314=[](int x){
    return 20.0*std::pow(1000.0,(x-54)/946.0);};
   int loX=xAtHz314(100),hiX=xAtHz314(800);
   double anchor=0,lo=0,hi=0;
   bool leftEdge=regionEdgeAnchor(loX+7,loX,hiX,100,800,anchor)
    &&anchor==800;
   dragRegionBounds(anchor,hzAtX314(xAtHz314(200)),lo,hi);
   double anchor2=0;
   check("hàng 28 CI314 kéo mép vùng 7px neo đối diện thật",
    loX==274&&hiX==559&&leftEdge
    &&std::abs(lo-199.5)<1.0&&hi==800
    &&regionEdgeAnchor(hiX-7,loX,hiX,100,800,anchor2)&&anchor2==100
    &&!regionEdgeAnchor(loX+8,loX,hiX,100,800,anchor2));}
  {juce::KeyPress keyV('V',
    juce::ModifierKeys::ctrlModifier|juce::ModifierKeys::shiftModifier,'v');
   auto selLo=std::make_shared<double>(100);
   auto selHi=std::make_shared<double>(600);
   auto err=std::make_shared<juce::String>();
   auto runHzDialog314=[&](const juce::String&txt){
    auto result=std::make_shared<int>(-99);
    auto aw=std::make_shared<juce::AlertWindow>(
     juce::String::fromUTF8("Nhập vùng Hz"),
     juce::String::fromUTF8("Nhập đầu-cuối (vd 100-600)"),
     juce::AlertWindow::NoIcon);
    aw->addTextEditor("hz",txt);
    aw->addButton("OK",1,juce::KeyPress(juce::KeyPress::returnKey));
    aw->addButton(juce::String::fromUTF8("Hủy"),0,
     juce::KeyPress(juce::KeyPress::escapeKey));
    aw->enterModalState(true,juce::ModalCallbackFunction::create(
     [result,aw,selLo,selHi,err](int r){*result=r;if(r!=1)return;
      double lo=0,hi=0;
      if(!parseRegionHzText(aw->getTextEditorContents("hz"),lo,hi))
       *err=juce::String::fromUTF8(
        "Vùng Hz không hợp lệ: nhập dạng 100-600, cần 10≤đầu<cuối≤40000");
      else{*selLo=lo;*selHi=hi;err->clear();}}),false);
    bool clicked=clickAlert314(*aw,"OK");
    for(int i=0;i<200&&*result==-99;++i){
     pumpPostedMessagesMn();juce::Thread::sleep(5);}
    return clicked&&*result==1;};
   bool okValid=runHzDialog314("250-800");
   bool validSet=okValid&&*selLo==250&&*selHi==800&&err->isEmpty();
   bool okInvalid=runHzDialog314("800-250");
   check("hàng 29 CI314 Ctrl+Shift+V nhập vùng Hz thật",
    keyV.getKeyCode()=='V'&&keyV.getModifiers().isCtrlDown()
    &&keyV.getModifiers().isShiftDown()&&validSet&&okInvalid
    &&*selLo==250&&*selHi==800
    &&*err==juce::String::fromUTF8(
     "Vùng Hz không hợp lệ: nhập dạng 100-600, cần 10≤đầu<cuối≤40000"));}
}
}

 { // CI315: Group Delay/Flat/House/slope + dropdown TF that.
  auto dir315=juce::File::getSpecialLocation(juce::File::tempDirectory)
   .getChildFile("mn-ci315");dir315.createDirectory();
  {mn::TFFrame fr;fr.valid=true;
   fr.centerHz={50,100,200,300,400,500,600,700,800,1000};
   fr.magDb={0,0,0,0,0,
    std::numeric_limits<double>::quiet_NaN(),0,0,0,0};
   fr.phaseDeg={-162,-180,144,108,72,36,0,-36,-72,-144};
   fr.coherence.assign(10,0.9);
   double lo=0,hi=0;dragRegionBounds(800,100,lo,hi);
   std::vector<double>hzList,mags,phaseHz,phases;
   for(size_t k=0;k<fr.centerHz.size()&&k<fr.magDb.size();++k){
    double hz=fr.centerHz[k];
    if(hz<lo||hz>hi||!std::isfinite(fr.magDb[k]))continue;
    hzList.push_back(hz);mags.push_back(fr.magDb[k]);
    if(k<fr.phaseDeg.size()&&std::isfinite(fr.phaseDeg[k])){
     phases.push_back(fr.phaseDeg[k]);phaseHz.push_back(hz);}}
   double gd=0;bool gdOk=regionGroupDelayMs(phaseHz,phases,gd);
   check("hàng 30 CI315 Group Delay lọc NaN qua biên Phase",
    lo==100&&hi==800&&hzList.size()==7&&phaseHz.size()==7
    &&phases[0]==-180&&phases[1]==144&&phases[2]==108
    &&gdOk&&std::abs(gd-1.0)<0.01);}
  mn::CaptureStore store315,loaded315;juce::String err315;
  mn::TFFrame fr315;fr315.valid=true;
  fr315.centerHz={125,250,500,1000,2000};
  fr315.magDb={0,1,2,3,4};fr315.phaseDeg.assign(5,0);
  fr315.coherence.assign(5,0.9);
  auto szs315=dir315.getChildFile("region.szs");
  bool loadedOk315=store315.addToHistory(fr315,"[TF] CI315 MAU",
    mn::CaptureStore::kindTF)
   &&store315.saveSessionSzsAtomic(szs315,&err315)
   &&loaded315.loadSessionSzsFile(szs315,&err315)
   &&loaded315.history.size()==1
   &&loaded315.kindAt(0)==mn::CaptureStore::kindTF;
  double lo315=0,hi315=0;dragRegionBounds(2000,125,lo315,hi315);
  std::vector<double>hz315,mag315;
  if(loadedOk315)
   for(size_t k=0;k<loaded315.history[0].centerHz.size()
       &&k<loaded315.history[0].magDb.size();++k){
    double hz=loaded315.history[0].centerHz[k];
    if(hz<lo315||hz>hi315
       ||!std::isfinite(loaded315.history[0].magDb[k]))continue;
    hz315.push_back(hz);mag315.push_back(loaded315.history[0].magDb[k]);}
  auto st315=calcRegionStats(hz315,mag315);
  check("hàng 37 CI315 Flat RMS store lưu nạp kéo ngược",
   loadedOk315&&lo315==125&&hi315==2000&&st315.n==5
   &&std::abs(st315.magAvg-2.23)<0.01
   &&std::abs(st315.flatRms-1.43)<0.01);
  check("hàng 38 CI315 House RMS store lưu nạp kéo ngược",
   loadedOk315&&st315.n==5&&std::abs(st315.houseRms-1.85)<0.01);
  check("hàng 39 CI315 phần trăm ±3dB Flat House",
   loadedOk315&&st315.n==5&&st315.flatIn3Pct==100
   &&st315.houseIn3Pct==80);
  check("hàng 40 CI315 slope hồi quy log2 store thật",
   loadedOk315&&st315.n==5&&std::abs(st315.slopeDbOct-1.0)<0.01);
  juce::ComboBox mid315,bot315;
  mid315.addItemList({tfFrameOrderLabel(1,0),tfFrameOrderLabel(1,1),
   tfFrameOrderLabel(1,2),tfFrameOrderLabel(1,3)},1);
  bot315.addItemList({tfFrameOrderLabel(2,0),tfFrameOrderLabel(2,1),
   tfFrameOrderLabel(2,2),tfFrameOrderLabel(2,3)},1);
  int midType315=0,botType315=0;
  mid315.onChange=[&]{midType315=tfPaneTypeFromSelectedId(
   1,mid315.getSelectedId());};
  bot315.onChange=[&]{botType315=tfPaneTypeFromSelectedId(
   2,bot315.getSelectedId());};
  bool ok46=mid315.getNumItems()==4&&bot315.getNumItems()==4;
  const int midTypes315[4]={1,5,6,2};
  const int botTypes315[4]={2,5,1,6};
  for(int i=0;i<4;++i){
   ok46=ok46&&mid315.getItemId(i)==i+1&&bot315.getItemId(i)==i+1
    &&mid315.getItemText(i)==tfFrameOrderLabel(1,i)
    &&bot315.getItemText(i)==tfFrameOrderLabel(2,i);
   mid315.setSelectedId(i+1,juce::dontSendNotification);
   if(mid315.onChange)mid315.onChange();
   bot315.setSelectedId(i+1,juce::dontSendNotification);
   if(bot315.onChange)bot315.onChange();
   ok46=ok46&&midType315==midTypes315[i]
    &&botType315==botTypes315[i]
    &&mid315.getText()==tfFrameOrderLabel(1,i)
    &&bot315.getText()==tfFrameOrderLabel(2,i);}
  check("hàng 46 CI315 ComboBox dropdown TF thứ tự onChange",ok46);
  mid315.setSelectedId(4,juce::dontSendNotification);
  if(mid315.onChange)mid315.onChange();
  bot315.setSelectedId(3,juce::dontSendNotification);
  if(bot315.onChange)bot315.onChange();
  auto obj315=new juce::DynamicObject();
  obj315->setProperty("tfFrameType1",midType315);
  obj315->setProperty("tfFrameType2",botType315);
  auto json315=dir315.getChildFile("dropdown.json");
  bool saved315=writeAtomicText(json315,
   juce::JSON::toString(juce::var(obj315)));
  auto parsed315=juce::JSON::parse(json315.loadFileAsString());
  int loadedMid315=tfFrameTypeLoaded(1,
   (int)parsed315.getProperty("tfFrameType1",1));
  int loadedBot315=tfFrameTypeLoaded(2,
   (int)parsed315.getProperty("tfFrameType2",2));
  juce::ComboBox midLoaded315,botLoaded315;
  midLoaded315.addItemList({tfFrameOrderLabel(1,0),
   tfFrameOrderLabel(1,1),tfFrameOrderLabel(1,2),
   tfFrameOrderLabel(1,3)},1);
  botLoaded315.addItemList({tfFrameOrderLabel(2,0),
   tfFrameOrderLabel(2,1),tfFrameOrderLabel(2,2),
   tfFrameOrderLabel(2,3)},1);
  midLoaded315.setSelectedId(tfFrameIndexForType(1,loadedMid315)+1,
   juce::dontSendNotification);
  botLoaded315.setSelectedId(tfFrameIndexForType(2,loadedBot315)+1,
   juce::dontSendNotification);
  bool labels315=midType315==2&&botType315==1&&saved315
   &&loadedMid315==2&&loadedBot315==1
   &&midLoaded315.getText()=="Magnitude"
   &&botLoaded315.getText()=="Phase";
  midLoaded315.setSelectedId(
   tfFrameIndexForType(1,tfFrameTypeLoaded(1,99))+1,
   juce::dontSendNotification);
  botLoaded315.setSelectedId(
   tfFrameIndexForType(2,tfFrameTypeLoaded(2,0))+1,
   juce::dontSendNotification);
  check("hàng 47 CI315 dropdown lưu nạp nhãn type sai mặc định",
   labels315&&midLoaded315.getText()=="Phase"
   &&botLoaded315.getText()=="Magnitude");
  dir315.deleteRecursively();}
 { // CI316: dropdown/Capture Suite/kinh lup/Default Tab that.
  auto dir316=juce::File::getSpecialLocation(
   juce::File::tempDirectory).getChildFile("mn-ci316");
  dir316.deleteRecursively();dir316.createDirectory();
  juce::ComboBox phase316,mag316;
  phase316.addItemList({tfFrameOrderLabel(1,0),tfFrameOrderLabel(1,1),
   tfFrameOrderLabel(1,2),tfFrameOrderLabel(1,3)},1);
  mag316.addItemList({tfFrameOrderLabel(2,0),tfFrameOrderLabel(2,1),
   tfFrameOrderLabel(2,2),tfFrameOrderLabel(2,3)},1);
  int phaseType316=0,magType316=0;
  phase316.onChange=[&]{phaseType316=tfPaneTypeFromSelectedId(
   1,phase316.getSelectedId());};
  mag316.onChange=[&]{magType316=tfPaneTypeFromSelectedId(
   2,mag316.getSelectedId());};
  bool ok16=true;const int seq16[5]={1,4,2,3,1};
  const int types16[5]={1,2,5,6,1};
  for(int i=0;i<5;++i){
   phase316.setSelectedId(seq16[i],juce::dontSendNotification);
   if(phase316.onChange)phase316.onChange();
   ok16=ok16&&phaseType316==types16[i]
    &&phase316.getText()==tfFrameLabel(types16[i]);}
  check("hàng 16 CI316 ComboBox Phase chọn vòng nhãn",ok16);
  bool ok17=true;const int seq17[5]={1,3,4,2,1};
  const int types17[5]={2,1,6,5,2};
  for(int i=0;i<5;++i){
   mag316.setSelectedId(seq17[i],juce::dontSendNotification);
   if(mag316.onChange)mag316.onChange();
   ok17=ok17&&magType316==types17[i]
    &&mag316.getText()==tfFrameLabel(types17[i]);}
  check("hàng 17 CI316 ComboBox Magnitude chọn vòng nhãn",ok17);
  mn::CaptureStore store316;mn::TFFrame fr316;fr316.valid=true;
  fr316.centerHz={100,1000};fr316.magDb={0,0};
  fr316.phaseDeg={0,0};fr316.coherence={0.9,0.9};
  bool added316=store316.addToHistory(fr316,"[TF] Loa full 1",
    mn::CaptureStore::kindTF)
   &&store316.addToHistory(fr316,"[TF] Sub 1",
    mn::CaptureStore::kindTF)
   &&store316.history.size()==2;
  auto draw316=[&](bool showData){
   juce::Image img(juce::Image::ARGB,80,80,true);
   juce::Graphics g(img);g.fillAll(juce::Colours::black);
   if(sessionFolderIconVisible(showData,true,true)){
    g.setColour(sessionFolderColour());g.fillRect(2,4,20,14);
    g.fillRect(2,0,10,6);
    g.setColour(juce::Colours::black);g.drawRect(2,4,20,14,1);}
   for(int r=0;r<2;++r){int y=24+r*28;
    g.setColour(captureIconColour(store316.colourAt(r)));
    g.fillRect(8,y,14,18);
    g.setColour(juce::Colours::black);g.drawRect(8,y,14,18,1);
    g.drawLine(16.0f,(float)y,22.0f,(float)y+6,1.0f);
    if(captureHiddenXVisible(store316.histVisible,r)){
     g.setColour(juce::Colours::red);
     g.drawLine(6.0f,(float)y,24.0f,(float)y+18,2.5f);
     g.drawLine(24.0f,(float)y,6.0f,(float)y+18,2.5f);}}
   return img;};
  auto count316=[](const juce::Image&img,juce::Colour c,
                   int x0,int y0,int x1,int y1){
   int n=0;for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)
    if(img.getPixelAt(x,y).getARGB()==c.getARGB())++n;return n;};
  auto img316=draw316(true);auto imgOff316=draw316(false);
  int yellow316=count316(img316,sessionFolderColour(),0,0,30,22);
  check("hàng 3 CI316 thư mục vàng offscreen cổng hiện ẩn",
   added316&&img316.getPixelAt(12,11).getARGB()
     ==sessionFolderColour().getARGB()
   &&yellow316>=200&&yellow316<=340
   &&count316(imgOff316,sessionFolderColour(),0,0,30,22)==0
   &&!sessionFolderIconVisible(true,false,true)
   &&!sessionFolderIconVisible(true,true,false));
  bool ok4=added316
   &&store316.colourAt(0)!=store316.colourAt(1);
  for(int r=0;r<2;++r){int y=24+r*28;
   auto c=mn::CaptureStore::captureColour(store316.colourAt(r));
   ok4=ok4&&img316.getPixelAt(12,y+12).getARGB()==c.getARGB()
    &&count316(img316,c,8,y,22,y+18)>100;}
  check("hàng 4 CI316 icon màu từng hàng offscreen",ok4);
  int redBefore316=count316(img316,juce::Colours::red,0,52,30,70);
  bool toggled316=store316.toggleVisible(1)
   &&store316.histVisible.size()>1&&!store316.histVisible[1];
  auto imgHidden316=draw316(true);
  int redHidden316=count316(imgHidden316,juce::Colours::red,0,52,30,70);
  bool restored316=store316.toggleVisible(1)
   &&store316.histVisible[1];
  auto imgRestored316=draw316(true);
  int redRestored316=count316(imgRestored316,juce::Colours::red,
   0,52,30,70);
  check("hàng 5 CI316 X đỏ ẩn hiện lại toggleVisible thật",
   added316&&toggled316&&redHidden316>redBefore316+10
   &&restored316&&redRestored316==redBefore316);
  juce::TextEditor search316;juce::Label icon316;
  icon316.setText(captureSearchIconText(),juce::dontSendNotification);
  std::vector<int> filtered316;
  search316.onTextChange=[&]{filtered316.clear();
   for(size_t i=0;i<store316.history.size();++i){
    if(store316.kindAt((int)i)!=mn::CaptureStore::kindTF)continue;
    juce::String meta=i<store316.histMeta.size()
     ?store316.histMeta[i]:juce::String();
    if(captureSearchMatches(search316.getText(),meta))
     filtered316.push_back((int)i);}};
  auto query316=[&](const char*q){
   search316.setText(q,juce::dontSendNotification);
   if(search316.onTextChange)search316.onTextChange();
   return filtered316;};
  check("hàng 25 CI316 kính lúp TextEditor lọc trace thật",
   added316&&icon316.getText()==captureSearchIconText()
   &&query316("LOA")==std::vector<int>{0}
   &&query316("sub")==std::vector<int>{1}
   &&query316("")==std::vector<int>({0,1})
   &&query316("treble").empty());
  juce::ComboBox tab316;tab316.addItem("Default Tab",defaultTabId());
  tab316.addItem("Tab 2",2);tab316.addItem("Tab 3",3);
  int active316=0;
  tab316.onChange=[&]{int n=tabIndexFromId(tab316.getSelectedId(),
    3,active316);if(n>=0)active316=n;};
  auto selectTab316=[&](int id){
   tab316.setSelectedId(id,juce::dontSendNotification);
   if(tab316.onChange)tab316.onChange();return active316;};
  bool tabSeq316=selectTab316(3)==2&&selectTab316(3)==2
   &&selectTab316(1)==0&&selectTab316(2)==1;
  auto obj316=new juce::DynamicObject();
  obj316->setProperty("activeTab",active316);
  auto json316=dir316.getChildFile("tab.json");
  bool saved316=writeAtomicText(json316,
   juce::JSON::toString(juce::var(obj316)));
  auto parsed316=juce::JSON::parse(json316.loadFileAsString());
  int loadedTab316=(int)parsed316.getProperty("activeTab",0);
  juce::ComboBox tabLoaded316;
  tabLoaded316.addItem("Default Tab",defaultTabId());
  tabLoaded316.addItem("Tab 2",2);tabLoaded316.addItem("Tab 3",3);
  tabLoaded316.setSelectedId(loadedTab316+1,
   juce::dontSendNotification);
  juce::Label session316;
  session316.setText(defaultTabSessionLabel(),
   juce::dontSendNotification);
  check("hàng 26 CI316 Default Tab đổi lưu nạp Session Data",
   tabSeq316&&saved316&&loadedTab316==1
   &&tabLoaded316.getText()=="Tab 2"
   &&session316.getText()
     ==juce::String::fromUTF8("Default Tab\nSession Data"));
  dir316.deleteRecursively();}
 { // CI317 hang 60/63/70/72/73/74/75: assert that tren production
  // helper/dialog/editor/canvas; pixel offscreen sao chep hinh hoc,
  // session/confidence la du lieu mau, chua chung minh GraphPaint
  // that/DPI/soundcard/clipboard he dieu hanh/phim-chuot vat ly.
  auto dir317=juce::File::getSpecialLocation(
   juce::File::tempDirectory).getChildFile("mn-ci317");
  dir317.createDirectory();
  {double peak=-90.0;
   for(double v:{-40.0,-20.0,-10.0,-35.0,
        std::numeric_limits<double>::quiet_NaN()})
    peak=peakHoldNext(peak,v);
   juce::Image img(juce::Image::ARGB,120,60,true);
   {juce::Graphics g(img);g.fillAll(juce::Colours::black);
   g.setColour(juce::Colours::darkgrey);
   g.fillRect(10,35,100,10); // cot hien tai -35 dB
   g.setColour(juce::Colours::yellow);
   g.fillRect(10,20,100,3);} // thanh vang Peak 3 px
   int yellow=0,rowAbove=0;
   for(int y=0;y<60;++y)for(int x=0;x<120;++x){
    bool isYellow=(img.getPixelAt(x,y).getARGB()&0x00ffffff)==(juce::Colours::yellow.getARGB()&0x00ffffff);
    if(isYellow)++yellow;
    if(y==19&&isYellow)++rowAbove;}
   check("hàng 60 CI317 Peak thanh vàng offscreen",std::abs(peak+10.0)<1e-9&&yellow==300&&rowAbove==0
    &&(img.getPixelAt(60,21).getARGB()&0x00ffffff)==(juce::Colours::yellow.getARGB()&0x00ffffff));}
  {mn::CaptureStore store;mn::TFFrame fr;fr.valid=true;
   fr.centerHz={50,100,200,400,800};fr.magDb={0,0,0,0,0};
   fr.phaseDeg={170,-170,-150,180,-180};
   fr.coherence={1,1,1,1,1};
   bool added=store.addToHistory(fr,"CI317 Phase",
    mn::CaptureStore::kindTF);
   juce::Image img(juce::Image::ARGB,120,80,true);
   {juce::Graphics g(img);g.fillAll(juce::Colours::black);
   g.setColour(juce::Colours::cyan);
   auto pt=[&](int i){return juce::Point<float>(
    10.0f+20.0f*(float)i,40.0f-(float)fr.phaseDeg[(size_t)i]/10.0f);};
   for(int i=1;i<5;++i)
    if(std::abs(fr.phaseDeg[(size_t)i]-fr.phaseDeg[(size_t)i-1])<=180.0)
     g.drawLine({pt(i-1),pt(i)},2.0f);
   for(int i=0;i<5;++i)g.fillEllipse(
    juce::Rectangle<float>(4.0f,4.0f).withCentre(pt(i)));}
   int jumpPixels=0,normalPixels=0;
   for(int y=0;y<80;++y)for(int x=0;x<120;++x){
    auto px317=img.getPixelAt(x,y);if(px317.getGreen()>80&&px317.getBlue()>80&&px317.getRed()<80){
     if(x>=14&&x<=26)++jumpPixels;
     if(x>=34&&x<=46)++normalPixels;}}
   check("hàng 63 CI317 Phase wrap CaptureStore offscreen",added&&store.history.size()==1
    &&store.history[0].phaseDeg==std::vector<double>({170,-170,-150,180,180})
    &&std::abs(phaseStepDeg(170.0,-170.0)-20.0)<1e-9
    &&std::abs(phaseStepDeg(-170.0,-150.0)-20.0)<1e-9
    &&jumpPixels==0&&normalPixels>0);}
  {auto mkTrace=[](const char*name,double mag){
    mn::AlignTrace tr;tr.name=name;tr.frame.valid=true;
    tr.frame.centerHz={50,80,100,125,160,200};
    tr.frame.magDb={mag,mag,mag,mag,mag,mag};
    tr.frame.phaseDeg={0,0,0,0,0,0};
    tr.frame.coherence={1,1,1,1,1,1};return tr;};
   std::vector<mn::AlignTrace> traces317{
    mkTrace("[TF] Full CI317",-6.0),
    mkTrace("[TF] Sub CI317",-3.0),
    mkTrace("[TF] Total CI317",0.0)};
   GiaoThoaDialog dlg317(traces317,{}, {});
   dlg317.analyzeBtn.onClick();
   bool invalidBefore=!dlg317.session.valid
    &&!dlg317.hasCommitted&&!dlg317.virtualApplied;
   dlg317.fullBox.setSelectedId(2,juce::sendNotificationSync);
   dlg317.subBox.setSelectedId(3,juce::sendNotificationSync);
   check("hàng 70 CI317 Auto Phase chọn trace thật",invalidBefore&&dlg317.positions[0].hasFull
    &&dlg317.positions[0].hasSub
    &&dlg317.positions[0].full.name=="[TF] Full CI317"
    &&dlg317.positions[0].sub.name=="[TF] Sub CI317");
   dlg317.session.valid=true;
   auto&cons=dlg317.session.consensus;
   cons.confidencePct=90.0;cons.addedDelaySubMs=2.5;
   cons.delayMs=2.5;cons.delayMetres=0.8575;
   cons.speakerToDelay="Sub";cons.invertSub=false;
   cons.bandLowHz=80.0;cons.bandHighHz=160.0;
   cons.optimalMatchAfterPct=98.0;
   dlg317.applyOptBtn.onClick();
   bool applied=dlg317.virtualApplied&&dlg317.hasCommitted
    &&std::abs(dlg317.committedDelayMs-2.5)<1e-9
    &&std::abs(dlg317.delaySlider.getValue()-2.5)<1e-9;
   dlg317.copyDelayBtn.onClick();
   check("hàng 72 CI317 Auto Phase áp Copy delay",applied
    &&dlg317.info.getText().contains("2.50")
    &&juce::SystemClipboard::getTextFromClipboard().contains("2.50"));
   cons.confidencePct=20.0;dlg317.virtualApplied=false;
   dlg317.applyOptBtn.onClick();
   bool blockedApply=dlg317.info.getText()
     ==autoPhaseBlockedText(20.0,false)
    &&!dlg317.virtualApplied
    &&std::abs(dlg317.committedDelayMs-2.5)<1e-9
    &&std::abs(dlg317.delaySlider.getValue()-2.5)<1e-9;
   dlg317.copyDelayBtn.onClick();
   check("hàng 73 CI317 Auto Phase chặn tin cậy thấp",blockedApply&&dlg317.info.getText()
    ==autoPhaseBlockedText(20.0,true));}
  {SubMapDialog dlg317(4);
   dlg317.xEd[0].setText("1,5",juce::dontSendNotification);
   dlg317.yEd[0].setText("-2,25",juce::dontSendNotification);
   dlg317.zEd[0].setText("0,5",juce::dontSendNotification);
   dlg317.applyEditors();
   auto text=mn::subMapSerialize(dlg317.cfg);
   auto file317=dir317.getChildFile("submap-ci317.txt");
   bool wrote=!text.isEmpty()&&writeAtomicText(file317,text);
   mn::SubMapConfig loaded;
   bool parsed=wrote&&mn::subMapParse(
    file317.loadFileAsString(),loaded);
   check("hàng 74 CI317 SubMap nhập lưu nạp",dlg317.cfg.subs.size()==4
    &&std::abs(dlg317.cfg.subs[0].x-1.5)<1e-9
    &&std::abs(dlg317.cfg.subs[0].y+2.25)<1e-9
    &&std::abs(dlg317.cfg.subs[0].z-0.5)<1e-9
    &&parsed&&loaded.subs.size()==dlg317.cfg.subs.size()
    &&std::abs(loaded.subs[0].x-1.5)<1e-9
    &&std::abs(loaded.subs[0].y+2.25)<1e-9
    &&std::abs(loaded.subs[0].z-0.5)<1e-9);}
  {SubMapDialog dlg317(4);
   dlg317.cfg.audDist=15.0;dlg317.cfg.audDepth=5.0;
   dlg317.canvas.setBounds(0,0,300,200);
   dlg317.cfg.subs[0].x=0.0;dlg317.cfg.subs[0].y=0.0;
   dlg317.cfg.subs[1].x=-14.0;dlg317.cfg.subs[1].y=-10.0;
   dlg317.cfg.subs[2].x=14.0;dlg317.cfg.subs[2].y=-10.0;
   dlg317.cfg.subs[3].x=14.0;dlg317.cfg.subs[3].y=20.0;
   auto pt=dlg317.canvas.toPx(0.0,0.0,-15.0,15.0,-12.0,25.0);
   bool hit=subMapDragHit(pt.getDistanceFrom(pt));
   double dragX=0,dragY=0;
   subMapDragPos(150.0,100.0,300.0,200.0,25.0,dragX,dragY);
   dlg317.cfg.subs[0].x=dragX;dlg317.cfg.subs[0].y=dragY;
   dlg317.cfg.layout=4;dlg317.canvas.onDragged();
   check("hàng 75 CI317 SubMap kéo loa Tự do",hit&&std::abs(dragX)<1e-9
    &&std::abs(dragY-6.5)<1e-9&&dlg317.cfg.layout==4
    &&dlg317.layoutBox.getSelectedId()==5
    &&dlg317.xEd[0].getText()=="0.00"
    &&dlg317.yEd[0].getText()=="6.50");}
  dir317.deleteRecursively();}
 { // CI318 hang 77/79/80/82/84/86/89: assert that tren production
  // dialog/editor/nut/helper; session Smart Sum la du lieu mau, chua
  // chung minh phim-chuot vat ly/popup/DPI/soundcard/file that.
  auto dir318=juce::File::getSpecialLocation(
   juce::File::tempDirectory).getChildFile("mn-ci318");
  dir318.createDirectory();
  {SubMapDialog dlg318(4);
   dlg318.xEd[0].setText("99",juce::dontSendNotification);
   dlg318.yEd[0].setText("-99",juce::dontSendNotification);
   dlg318.zEd[0].setText("99",juce::dontSendNotification);
   dlg318.delayEd[0].setText("-5",juce::dontSendNotification);
   dlg318.gainEd[0].setText("99",juce::dontSendNotification);
   dlg318.applyEditors();dlg318.refreshInfo();
   auto&s=dlg318.cfg.subs[0];
   check("hàng 77 CI318 SubMap kẹp 5 ô ngoài vùng",
    dlg318.subMapClampedFields==5&&s.x==30.0&&s.y==-30.0
    &&s.z==12.0&&s.delayMs==0.0&&s.gainDb==6.0
    &&dlg318.info.getText().contains(
      juce::String::fromUTF8("Đã kẹp 5 ô ngoài vùng")));}
  {auto*obj=new juce::DynamicObject();juce::var snap(obj);
   for(auto*k:{"device","engines","tabs","ui","generator"})
    obj->setProperty(k,juce::var(new juce::DynamicObject()));
   auto file=dir318.getChildFile("snapshot-ci318.json");
   bool wrote=writeAtomicText(file,juce::JSON::toString(snap));
   auto parsed=juce::JSON::parse(file.loadFileAsString());
   bool blocked=wrote&&parsed.isObject()
    &&!configSnapshotGroupsOk(parsed);
   obj->setProperty("spl",juce::var(new juce::DynamicObject()));
   wrote=writeAtomicText(file,juce::JSON::toString(snap));
   parsed=juce::JSON::parse(file.loadFileAsString());
   check("hàng 79 CI318 Manage Config cổng 6 nhóm",
    blocked&&wrote&&parsed.isObject()
    &&configSnapshotGroupsOk(parsed));}
  {auto root=mn::ConfigSnapshotStore::emptyRoot();
   auto corrupt=juce::JSON::parse("{khong-phai-json");
   check("hàng 80 CI318 Manage Config restore trống corrupt",
    !mn::ConfigSnapshotStore::slotSnapshot(root,0).isObject()
    &&mn::ConfigSnapshotStore::slotName(root,0).isEmpty()
    &&!corrupt.isObject()
    &&configRestoreAction(false,false,false,false)==0
    &&configRestoreAction(false,true,true,false)==1
    &&configRestoreAction(true,false,false,true)==2
    &&configRestoreAction(true,false,false,false)==3);}
  {auto mkTrace=[](const char*name,double mag){
    mn::AlignTrace tr;tr.name=name;tr.frame.valid=true;
    tr.frame.centerHz={40,50,100,250,251};
    tr.frame.magDb={mag,mag,mag,mag,mag};
    tr.frame.phaseDeg={0,0,0,0,0};
    tr.frame.coherence={1,1,1,1,1};return tr;};
   std::vector<mn::AlignTrace> traces{
    mkTrace("[TF] Full CI318",-6.0),
    mkTrace("[TF] Sub CI318",-3.0),
    mkTrace("[TF] Total CI318",0.0)};
   GiaoThoaDialog dlg(traces,{}, {});
   dlg.fullBox.setSelectedId(2,juce::sendNotificationSync);
   dlg.subBox.setSelectedId(2,juce::sendNotificationSync);
   dlg.analyzeBtn.onClick();
   bool duplicate=!dlg.session.valid&&dlg.info.getText()
    ==juce::String::fromUTF8("Full và Sub đang chọn trùng một trace")
      +juce::String::fromUTF8(
       " — chọn hai trace khác nhau cho Full/Sub rồi phân tích lại.");
   dlg.subBox.setSelectedId(3,juce::sendNotificationSync);
   dlg.analyzeBtn.onClick();
   check("hàng 82 CI318 Giao Thoa chặn trùng chọn lại",
    duplicate&&dlg.positions[0].hasFull&&dlg.positions[0].hasSub
    &&dlg.positions[0].full.name=="[TF] Full CI318"
    &&dlg.positions[0].sub.name=="[TF] Sub CI318");
   mn::AlignTrace full=mkTrace("Full RMS",0.0);
   mn::AlignTrace sub=mkTrace("Sub RMS",0.0);
   full.frame.magDb={50,0,1,1,50};
   sub.frame.magDb={50,0,1,1,50};
   std::vector<std::array<double,3>> points;
   for(size_t i=0;i<full.frame.centerHz.size();++i)
    points.push_back({full.frame.centerHz[i],
     full.frame.magDb[i]+sub.frame.magDb[i],1.0});
   auto rms=giaoThoaRms50250(points);
   check("hàng 84 CI318 Giao Thoa RMS 50 250 từ trace",
    rms.cnt==3&&std::abs(rms.rmsDb-0.9428090416)<1e-9);
   GiaoThoaDialog smartDlg(traces,{}, {});
   smartDlg.fullBox.setSelectedId(2,juce::sendNotificationSync);
   smartDlg.smartBtn.onClick();
   bool fullOnly=smartDlg.hasSmart&&smartDlg.smartApplied==0
    &&smartDlg.positions[0].hasFull&&!smartDlg.positions[0].hasSub;
   smartDlg.subBox.setSelectedId(3,juce::sendNotificationSync);
   smartDlg.smartBtn.onClick();
   check("hàng 86 CI318 Smart Sum chọn đủ Full Sub",
    fullOnly&&smartDlg.hasSmart&&smartDlg.positions[0].hasFull
    &&smartDlg.positions[0].hasSub
    &&smartDlg.positions[0].full.name=="[TF] Full CI318"
    &&smartDlg.positions[0].sub.name=="[TF] Sub CI318");
   GiaoThoaDialog restoreDlg(traces,{}, {});
   restoreDlg.restoreBtn.onClick();
   bool noPoint=restoreDlg.info.getText()
    ==juce::String::fromUTF8("Restore: chưa có điểm khôi phục. Bấm Phân tích hoặc Áp delay tối ưu trước; Bỏ áp dụng ảo là về 0/không đảo.");
   restoreDlg.delaySlider.setValue(0.25,juce::dontSendNotification);
   auto&sm=restoreDlg.smart;sm.valid=true;sm.candidatesValid=true;
   sm.recommendValid=true;sm.bandReliable=true;
   sm.bandLowHz=80.0;sm.bandHighHz=160.0;sm.crossoverHz=100.0;
   sm.currentMatchPct=90.0;sm.currentRmsPhaseDeg=10.0;
   sm.currentMeanPhaseDeg=5.0;sm.currentSumGainDb=3.0;
   sm.meanCoherencePct=90.0;sm.coveragePct=90.0;
   sm.confidencePct=90.0;sm.positionsUsed=1;
   sm.gridHz={100.0};sm.predictedCurrentDb={0.0};
   sm.predictedPreviewDb={0.0};sm.predictedADb={0.0};
   sm.predictedBDb={0.0};sm.deltaPhaseDeg={0.0};
   auto fillCand=[](mn::SmartSumCandidate&c,bool invert){
    c.valid=true;c.invertSub=invert;c.addedDelaySubMs=1.5;
    c.speakerToDelay="Sub";c.delayMs=1.5;c.delayMetres=0.5145;
    c.matchPct=98.0;c.rmsPhaseDeg=10.0;c.meanPhaseDeg=5.0;
    c.sumGainDb=3.0;c.confidencePct=90.0;c.score=0.0;};
   fillCand(sm.keepPolarity,false);fillCand(sm.invertSub,true);
   restoreDlg.hasSmart=true;
   restoreDlg.applyABtn.onClick();
   bool applied=restoreDlg.smartApplied==1
    &&restoreDlg.virtualApplied&&restoreDlg.hasCommitted
    &&std::abs(restoreDlg.committedDelayMs-1.5)<1e-9
    &&std::abs(restoreDlg.delaySlider.getValue()-1.5)<1e-9;
   restoreDlg.restoreBtn.onClick();
   check("hàng 89 CI318 Smart Sum Apply Restore thật",
    noPoint&&applied&&restoreDlg.smartApplied==0
    &&!restoreDlg.virtualApplied
    &&std::abs(restoreDlg.delaySlider.getValue()-0.25)<1e-9
    &&restoreDlg.info.getText().contains(
      juce::String::fromUTF8("Restore: đã về trạng thái gốc")));}
  dir318.deleteRecursively();}
 { // CI319 hang 90/92/93/94/95/99/100: assert that tren production
  // dialog/editor/nut/helper; trace la du lieu mau, chua chung minh
  // chuot/modal/popup/DPI/soundcard/file nguoi dung qua chooser.
  auto dir319=juce::File::getSpecialLocation(
   juce::File::tempDirectory).getChildFile("mn-ci319");
  dir319.createDirectory();
  {mn::TFFrame frame;frame.valid=true;
   for(int i=0;i<=240;++i){
    double hz=40.0*std::pow(400.0,i/240.0);
    frame.centerHz.push_back(hz);
    frame.magDb.push_back(
     8.0*std::exp(-std::pow(std::log2(hz/250.0),2.0)));
    frame.phaseDeg.push_back(0.0);frame.coherence.push_back(0.95);}
   AutoPeqDialog dlg({{"[TF] Mau CI319",frame}});
   dlg.targetBox.setSelectedId(1,juce::dontSendNotification);
   dlg.runButton.onClick();
   bool flat=dlg.result.valid&&!dlg.result.points.empty()
    &&dlg.targetType==0&&dlg.targetBox.getText()=="Target Flat 0 dB";
   dlg.targetBox.setSelectedId(2,juce::dontSendNotification);
   dlg.applyButton.onClick();
   check("hàng 90 CI319 Auto PEQ target Flat stale House",
    flat&&dlg.info.getText()==juce::String::fromUTF8(
     "Target đã đổi sau lần tính: bấm Tính Auto PEQ lại trước khi áp dụng/xuất"));
   dlg.targetBox.setSelectedId(1,juce::dontSendNotification);
   dlg.hzEd[0].setText("250,0",juce::dontSendNotification);
   dlg.gainEd[0].setText("-3,5",juce::dontSendNotification);
   dlg.qEd[0].setText("1,5",juce::dontSendNotification);
   dlg.applyButton.onClick();
   bool edited=dlg.result.valid&&!dlg.result.points.empty()
    &&std::abs(dlg.result.points[0].hz-250.0)<1e-9
    &&std::abs(dlg.result.points[0].gainDb+3.5)<1e-9
    &&std::abs(dlg.result.points[0].q-1.5)<1e-9;
   dlg.gainEd[0].setText("99",juce::dontSendNotification);
   dlg.applyButton.onClick();
   check("hàng 92 CI319 Auto PEQ sửa tay dấu phẩy chặn gain",
    edited&&std::abs(dlg.result.points[0].gainDb+3.5)<1e-9
    &&dlg.info.getText().contains(juce::String::fromUTF8(
     "PEQ1: gain nhập sai hoặc ngoài khoảng -15..+15 dB")));
   auto txt=mn::peqExportText(dlg.result);
   auto csv=mn::peqExportCsv(dlg.result);
   auto txtFile=dir319.getChildFile("auto-peq.txt");
   auto csvFile=dir319.getChildFile("auto-peq.csv");
   bool exported=writeAtomicText(txtFile,txt)
    &&writeAtomicText(csvFile,csv)
    &&txtFile.loadFileAsString().replace("\r\n","\n")==txt
    &&csvFile.loadFileAsString().replace("\r\n","\n")==csv
    &&csv.contains("250");
   mn::Curve curve;juce::String err;
   bool loaded=mn::parseCurveCsv(
     "100,3\n1000,0\n10000,0\n",curve,err);
   int targetId=peqTargetIdAfterLoad(1,loaded);
   mn::Curve bad;juce::String badErr;
   bool rejected=!mn::parseCurveCsv(
     "1000,99\n2000,0\n",bad,badErr)&&badErr.isNotEmpty();
   check("hàng 93 CI319 Auto PEQ export nạp Target CSV",
    exported&&loaded&&curve.size()==3
    &&std::abs(mn::curveDbAt(curve,100.0)-3.0)<1e-9
    &&targetId==4&&rejected
    &&peqTargetIdAfterLoad(targetId,false)==4);}
  {auto mkTrace=[](const char*name){
    mn::AlignTrace tr;tr.name=name;tr.frame.valid=true;
    tr.frame.centerHz={40,100,1000,10000};
    tr.frame.magDb={0,0,0,0};tr.frame.phaseDeg={0,0,0,0};
    tr.frame.coherence={0.95,0.95,0.95,0.95};return tr;};
   std::vector<mn::AlignTrace> traces{
    mkTrace("Sub CI319"),mkTrace("Mid CI319"),
    mkTrace("Top CI319")};
   GiaoThoaDialog dlg(traces,{}, {});
   dlg.sub3Box.setSelectedId(2,juce::sendNotificationSync);
   dlg.mid3Box.setSelectedId(2,juce::sendNotificationSync);
   dlg.top3Box.setSelectedId(4,juce::sendNotificationSync);
   dlg.xover3Btn.onClick();
   bool subDup=dlg.info.getText().contains(juce::String::fromUTF8(
    "3 vai phải là 3 trace khác nhau, đang chọn trùng"));
   dlg.mid3Box.setSelectedId(3,juce::sendNotificationSync);
   dlg.xover3Btn.onClick();
   check("hàng 94 CI319 X-over Sub khác Mid Top",
    subDup&&!dlg.info.getText().contains(juce::String::fromUTF8(
     "đang chọn trùng"))
    &&dlg.sub3Box.getSelectedId()==2
    &&dlg.mid3Box.getSelectedId()==3
    &&dlg.top3Box.getSelectedId()==4);
   dlg.top3Box.setSelectedId(2,juce::sendNotificationSync);
   dlg.xover3Btn.onClick();
   bool topDup=dlg.info.getText().contains(juce::String::fromUTF8(
    "3 vai phải là 3 trace khác nhau, đang chọn trùng"));
   dlg.top3Box.setSelectedId(4,juce::sendNotificationSync);
   dlg.xover3Btn.onClick();
   check("hàng 95 CI319 X-over Top khác Sub Mid",
    topDup&&!dlg.info.getText().contains(juce::String::fromUTF8(
     "đang chọn trùng"))
    &&dlg.sub3Box.getSelectedId()==2
    &&dlg.mid3Box.getSelectedId()==3
    &&dlg.top3Box.getSelectedId()==4);}
  {auto synth=[](int kind,double delayMs){
    mn::TFFrame f;f.valid=true;
    for(int i=0;i<=240;++i){
     double hz=20.0*std::pow(1000.0,i/240.0);
     double fullMag=-10.0*std::log10(1.0+std::pow(100.0/hz,4.0));
     double subMag=-10.0*std::log10(1.0+std::pow(hz/100.0,4.0));
     double ph=-360.0*hz*delayMs/1000.0;
     while(ph>180.0)ph-=360.0;while(ph<=-180.0)ph+=360.0;
     f.centerHz.push_back(hz);
     f.magDb.push_back(kind==0?fullMag:subMag);
     f.phaseDeg.push_back(ph);f.coherence.push_back(0.95);}
    return f;};
   std::vector<mn::AlignTrace> traces{
    {"Full mau CI319",synth(0,0.0)},
    {"Sub mau CI319",synth(1,0.28)},
    {"Tong mau CI319",synth(0,0.14)}};
   GiaoThoaDialog dlg(traces,{}, {});
   dlg.fullBox.setSelectedId(2,juce::sendNotificationSync);
   dlg.subBox.setSelectedId(3,juce::sendNotificationSync);
   dlg.manTopEd.setText("99,100",juce::dontSendNotification);
   dlg.manSubEd.setText("99,100",juce::dontSendNotification);
   dlg.manTgl.setToggleState(true,juce::dontSendNotification);
   dlg.xoverBtn.onClick();
   bool invalid=dlg.info.getText().contains(juce::String::fromUTF8(
     "ô mã,Fc chưa hợp lệ"))&&dlg.graph.manHz.empty();
   dlg.manTopEd.setText("24,100",juce::dontSendNotification);
   dlg.manSubEd.setText("24,100",juce::dontSendNotification);
   dlg.xoverBtn.onClick();
   bool manual=dlg.info.getText().contains(juce::String::fromUTF8(
     "Chỉnh tay X-over mô phỏng thật"))
    &&!dlg.graph.manHz.empty()
    &&dlg.graph.manHz.size()==dlg.graph.manDb.size();
   std::vector<std::array<double,3>> points;
   for(size_t i=0;i<dlg.graph.manHz.size();++i)
    points.push_back({dlg.graph.manHz[i],dlg.graph.manDb[i],0.95});
   auto rms=xoverManualSimRms(points);
   juce::String rmsText=juce::String::fromUTF8("RMS 50–250Hz ")
    +juce::String(rms.rmsDb,2)
    +juce::String::fromUTF8(
     "dB, delay/đảo cực giữ phương án tốt nhất");
   bool rmsOk=manual&&rms.cnt>0&&dlg.info.getText().contains(rmsText);
   dlg.manTgl.setToggleState(false,juce::dontSendNotification);
   dlg.xoverBtn.onClick();
   check("hàng 99 CI319 X-over chỉnh tay tick mô phỏng",
    invalid&&manual&&dlg.graph.manHz.empty()
    &&dlg.graph.manDb.empty());
   check("hàng 100 CI319 X-over RMS mô phỏng khớp info",
    rmsOk);}
  dir319.deleteRecursively();}
}

 { // CI320 hang 35/36/132/143: assert that tren production
  // dialog/nut/modal/helper; trace la du lieu mau, chua chung minh
  // chuot/modal vat ly/popup/DPI/soundcard/file nguoi dung that.
  auto dir320=juce::File::getSpecialLocation(
   juce::File::tempDirectory).getChildFile("mn-ci320");
  dir320.createDirectory();
  {auto synth=[](int kind,bool nanMid){
    mn::TFFrame f;f.valid=true;
    for(int i=0;i<=240;++i){
     double hz=20.0*std::pow(1000.0,i/240.0);
     double sub=-10.0*std::log10(1.0+std::pow(hz/100.0,4.0));
     double mid=-10.0*std::log10(1.0+std::pow(100.0/hz,4.0))
      -10.0*std::log10(1.0+std::pow(hz/2000.0,4.0));
     double top=-10.0*std::log10(1.0+std::pow(2000.0/hz,4.0));
     f.centerHz.push_back(hz);
     f.magDb.push_back(kind==0?sub:kind==1?(nanMid
      ?std::numeric_limits<double>::quiet_NaN():mid):top);
     f.phaseDeg.push_back(0.0);f.coherence.push_back(0.95);}
    return f;};
   std::vector<mn::AlignTrace> traces{
    {"Sub mau CI320",synth(0,false)},
    {"Mid mau CI320",synth(1,false)},
    {"Top mau CI320",synth(2,false)}};
   GiaoThoaDialog dlg(traces,{}, {});
   dlg.sub3Box.setSelectedId(2,juce::sendNotificationSync);
   dlg.mid3Box.setSelectedId(3,juce::sendNotificationSync);
   dlg.top3Box.setSelectedId(4,juce::sendNotificationSync);
   dlg.xover3Btn.onClick();
   bool computed=dlg.info.getText().contains("3way #1")
    &&dlg.last3Text==dlg.info.getText()
    &&!dlg.graph.manHz.empty()
    &&dlg.graph.manHz.size()==dlg.graph.manDb.size();
   juce::SystemClipboard::copyTextToClipboard("CI320 sentinel");
   GiaoThoaDialog emptyDlg(traces,{}, {});
   emptyDlg.copy3Btn.onClick();
   bool blocked=juce::SystemClipboard::getTextFromClipboard()
    =="CI320 sentinel";
   dlg.copy3Btn.onClick();
   check("hàng 36 CI320 X-over 3-way Copy chặn chưa tính",
    blocked&&computed
    &&juce::SystemClipboard::getTextFromClipboard()==dlg.last3Text);
   std::vector<mn::AlignTrace> badTraces{
    {"Sub mau CI320",synth(0,false)},
    {"Mid NaN CI320",synth(1,true)},
    {"Top mau CI320",synth(2,false)}};
   GiaoThoaDialog badDlg(badTraces,{}, {});
   badDlg.sub3Box.setSelectedId(2,juce::sendNotificationSync);
   badDlg.mid3Box.setSelectedId(3,juce::sendNotificationSync);
   badDlg.top3Box.setSelectedId(4,juce::sendNotificationSync);
   badDlg.xover3Btn.onClick();
   check("hàng 35 CI320 X-over 3-way Fc RMS NaN chặn",
    computed&&!badDlg.info.getText().contains("3way #")
    &&badDlg.info.getText().contains(juce::String::fromUTF8(
     "Chưa đủ dữ liệu 3-way.")));}
  {auto file=dir320.getChildFile("help-vi.txt");
   auto text=helpQuickGuideViText();
   bool written=writeAtomicText(file,text)
    &&file.loadFileAsString()==text
    &&writeAtomicText(file,text+" CI320")
    &&file.loadFileAsString()==text+" CI320"
    &&!dir320.getChildFile("help-vi.txt.tmp").existsAsFile()
    &&!dir320.getChildFile("help-vi.txt.old").existsAsFile();
   check("hàng 132 CI320 Help vi atomic ghi đọc lại",
    helpGuideAction(0)==0&&helpGuideAction(1)==1
    &&text.contains(juce::String::fromUTF8("Hướng dẫn nhanh"))
    &&text.contains("Generator Pink -48dB")
    &&text.contains("Capture")
    &&text.contains(juce::String::fromUTF8("chuột phải"))
    &&written);}
  {std::vector<mn::AlignTrace> traces;
   GiaoThoaDialog dlg(traces,{}, {});
   auto runGbf=[&](const char*before,const char*after){
    dlg.gbfBtn.onClick();
    auto*mm=juce::ModalComponentManager::getInstance();
    juce::AlertWindow*aw=nullptr;
    for(int i=0;i<mm->getNumModalComponents();++i)
     if(auto*c=dynamic_cast<juce::AlertWindow*>(
      mm->getModalComponent(i)))aw=c;
    if(aw==nullptr)return false;
    if(auto*ed=aw->getTextEditor("before"))
     ed->setText(before,juce::dontSendNotification);
    if(auto*ed=aw->getTextEditor("after"))
     ed->setText(after,juce::dontSendNotification);
    for(int i=0;i<aw->getNumChildComponents();++i)
     if(auto*b=dynamic_cast<juce::TextButton*>(
      aw->getChildComponent(i)))
      if(b->getButtonText()==juce::String::fromUTF8("Tính")){
       b->triggerClick();
       for(int j=0;j<200&&mm->getNumModalComponents()>0;++j){
        pumpPostedMessagesMn();juce::Thread::sleep(5);}
       return true;}
    return false;};
   bool valid=runGbf("20","27")
    &&dlg.info.getText().contains(juce::String::fromUTF8(
     "cải thiện 7.0 dB"))
    &&dlg.info.getText().contains(juce::String::fromUTF8("đạt tốt"))
    &&dlg.info.getText().contains(juce::String::fromUTF8(
     "gain an toàn 24.0 dB"))
    &&juce::SystemClipboard::getTextFromClipboard()
     ==dlg.info.getText();
   bool invalid=runGbf("abc","27")
    &&dlg.info.getText().contains(juce::String::fromUTF8(
     "nhập sai hoặc ngoài khoảng -60 đến 60 dB"));
   check("hàng 143 CI320 Gain Before Feedback modal thật",
    valid&&invalid);}
  dir320.deleteRecursively();}
 { // CI321 hang 113/114 P1: preset target v1 + nhieu vi tri,
  // du lieu mau ghi [DU LIEU MAU], chua do may that.
  auto dir321=juce::File::getSpecialLocation(
   juce::File::tempDirectory).getChildFile("mn-ci321");
  dir321.createDirectory();
  TargetPreset321 preset;preset.name=juce::String::fromUTF8(
   "House phòng [DỮ LIỆU MẪU]");preset.toleranceDb=1.5;
  preset.points={{40,4.65},{100,2.0},{200,0},{1000,0},{16000,0}};
  auto file321=dir321.getChildFile("target-v1.csv");
  TargetPreset321 back;juce::String err321;
  bool saved=saveTargetPreset321(file321,preset)
   &&parseTargetPreset321(file321.loadFileAsString()
     .replace("\r\n","\n"),back,err321)
   &&back.name==preset.name&&back.version==1
   &&std::abs(back.toleranceDb-1.5)<0.005
   &&back.points.size()==5
   &&std::abs(back.points[0].second-4.65)<0.005;
  TargetPreset321 bad;juce::String badErr;
  TargetPreset321 house321;juce::String houseErr;
  bool houseOk=currentTargetPreset321(1,6,60,{}, {},1.0,house321,houseErr)
   &&house321.name=="House +6 dB"&&house321.points[0].second>1.0;
  bool rejected=!parseTargetPreset321(
    "# Make Noise target v1\n# name: X\n# version: 1\n"
    "hz,db\n100,0\n1000,0\n",bad,badErr)
   &&!parseTargetPreset321(
    "# Make Noise target v1\n# name: X\n# version: 2\n"
    "# unit: Hz,dB\nhz,db\n100,0\n100,1\n",bad,badErr)
   &&!parseTargetPreset321(
    "# Make Noise target v1\n# name: X\n# version: 1\n"
    "# unit: Hz,dB\nhz,db\n100,NaN\n1000,0\n",bad,badErr);
  check("hàng 113 CI321 target preset v1 lưu nạp strict",
   saved&&rejected&&houseOk);
  auto synth321=[](double peak){
   mn::TFFrame f;f.valid=true;
   for(int i=0;i<=240;++i){
    double hz=40.0*std::pow(400.0,i/240.0);
    double d=std::log2(hz/250.0);
    f.centerHz.push_back(hz);
    f.magDb.push_back(peak*std::exp(-d*d));
    f.phaseDeg.push_back(0.0);f.coherence.push_back(0.95);}
   return f;};
  std::vector<MultiPos321> mp321{
   {juce::String::fromUTF8("P1-trục [DỮ LIỆU MẪU]"),false,4.0,synth321(6)},
   {juce::String::fromUTF8("P2-trái [DỮ LIỆU MẪU]"),false,0.25,synth321(3)},
   {juce::String::fromUTF8("P3-phải [DỮ LIỆU MẪU]"),false,0.25,synth321(-3)},
   {juce::String::fromUTF8("P1-trục [DỮ LIỆU MẪU]"),true,1.0,synth321(6)}};
  auto mr321=combineMultiPos321(mp321);
  auto single321=combineMultiPos321({mp321[0]});
  auto badW321=mp321;badW321[0].weight=5.0;
  auto eq321=mp321;for(auto&it:eq321)it.weight=1.0;
  eq321.pop_back();auto mrEq321=combineMultiPos321(eq321);
  double at250321=0,coh250321=0;
  bool interpOk=mrEq321.valid
   &&interpFrame321(mrEq321.combined,250.0,at250321,coh250321);
  check("hàng 114 CI321 nhiều vị trí trọng số dispersion",
   mr321.valid&&mr321.usedPositions==3&&mr321.repeatCount==1
   &&mr321.warnDominant&&mr321.maxWeightSharePct>70.0
   &&mr321.dispersionMedianDb>0&&mr321.dispersionP90Db
     >=mr321.dispersionMedianDb
   &&mr321.combined.centerHz.size()>=40
   &&!single321.valid&&!combineMultiPos321(badW321).valid
   &&interpOk&&std::abs(at250321-3.34)<0.15
   &&mr321.coveragePoints>=40&&mr321.worstLabel.isNotEmpty()
   &&!mr321.excluded.isEmpty());
  { // CI322 hang 115/116 validator boost/cut [DU LIEU MAU]
   auto flat322=synth321(0);
   std::vector<mn::PeqTraceInput> tr322{
    {juce::String::fromUTF8("phẳng [DỮ LIỆU MẪU]"),flat322}};
   juce::String e322,w322;
   bool boostOk=validateBoostCut322(
     {{250,3.0,2.0,true}},tr322,e322,w322)
    &&!validateBoostCut322({{250,3.5,2.0,true}},tr322,e322,w322)
    &&!validateBoostCut322(
      {{250,3.0,0.4,true},{260,3.0,0.4,true}},tr322,e322,w322);
   auto lowCoh=tr322;
   for(auto&t:lowCoh)
    for(auto&c:t.frame.coherence)c=0.3;
   boostOk=boostOk
    &&!validateBoostCut322({{250,1.0,2.0,true}},lowCoh,e322,w322)
    &&!validateBoostCut322({{250,3.0,2.0,true}},{},e322,w322)
    &&validateBoostCut322({{250,-3.0,2.0,true}},{},e322,w322);
   auto midCoh=tr322;
   for(auto&t:midCoh)
    for(auto&c:t.frame.coherence)c=0.6;
   boostOk=boostOk
    &&validateBoostCut322({{250,1.5,2.0,true}},midCoh,e322,w322)
    &&!validateBoostCut322({{250,2.0,2.0,true}},midCoh,e322,w322);
   std::vector<mn::PeqTraceInput> null322{
    {juce::String::fromUTF8("null [DỮ LIỆU MẪU]"),synth321(-12)}};
   boostOk=boostOk
    &&validateBoostCut322({{250,1.0,2.0,true}},null322,e322,w322)
    &&!validateBoostCut322({{250,2.0,2.0,true}},null322,e322,w322);
   std::vector<mn::PeqTraceInput> disp322{
    {juce::String::fromUTF8("disp1 [DỮ LIỆU MẪU]"),synth321(6)},
    {juce::String::fromUTF8("disp2 [DỮ LIỆU MẪU]"),synth321(-3)}};
   boostOk=boostOk
    &&validateBoostCut322({{250,1.0,2.0,true}},disp322,e322,w322)
    &&!validateBoostCut322({{250,2.0,2.0,true}},disp322,e322,w322);
   auto edge322=tr322;
   for(auto&t:edge322)
    for(size_t k=0;k<t.frame.centerHz.size();++k)
     if(t.frame.centerHz[k]<200.0)t.frame.coherence[k]=0.0;
   boostOk=boostOk
    &&!validateBoostCut322({{210,1.0,2.0,true}},edge322,e322,w322)
    &&validateBoostCut322({{250,1.0,2.0,true}},edge322,e322,w322);
   auto gap322=tr322;
   for(auto&t:gap322)
    for(size_t k=0;k<t.frame.centerHz.size();++k)
     if(t.frame.centerHz[k]>=240.0&&t.frame.centerHz[k]<=260.0)
      t.frame.magDb[k]=std::numeric_limits<double>::quiet_NaN();
   boostOk=boostOk
    &&!validateBoostCut322({{250,1.0,2.0,true}},gap322,e322,w322)
    &&validateBoostCut322({{500,1.0,2.0,true}},gap322,e322,w322)
    &&validateBoostCut322({{250,0.0,2.0,true}},tr322,e322,w322)
    &&w322.contains("gain 0");
   {std::vector<mn::PeqTraceInput> oneCov322{tr322[0],
     {juce::String::fromUTF8("cov2 [DỮ LIỆU MẪU]"),synth321(0)}};
    for(size_t k=0;k<oneCov322[1].frame.centerHz.size();++k)
     if(oneCov322[1].frame.centerHz[k]>=200.0
        &&oneCov322[1].frame.centerHz[k]<=320.0)
      oneCov322[1].frame.magDb[k]
       =std::numeric_limits<double>::quiet_NaN();
    boostOk=boostOk
     &&!validateBoostCut322({{250,1.0,2.0,true}},oneCov322,e322,w322)
     &&validateBoostCut322({{500,1.0,2.0,true}},oneCov322,e322,w322);}
   {AutoPeqDialog dlg322(disp322);
    dlg322.runButton.onClick();
    bool solverGate=dlg322.result.valid
     &&validateBoostCut322(dlg322.result.points,
        dlg322.validatorTraces322,e322,w322);
    bool uiDisp=false;
    if(dlg322.result.valid&&!dlg322.result.points.empty()){
     dlg322.pointEnable[0].setToggleState(
      true,juce::dontSendNotification);
     dlg322.hzEd[0].setText("250",juce::dontSendNotification);
     dlg322.gainEd[0].setText("2",juce::dontSendNotification);
     dlg322.qEd[0].setText("2",juce::dontSendNotification);
     dlg322.applyButton.onClick();
     uiDisp=dlg322.info.getText().contains("null/dispersion");}
    boostOk=boostOk&&solverGate&&uiDisp
     &&dlg322.validatorTraces322.size()==2;}
   {AutoPeqDialog dlgNull322(
     {{juce::String::fromUTF8("null [DỮ LIỆU MẪU]"),synth321(-12)}});
    dlgNull322.runButton.onClick();
    bool nullGate=(!dlgNull322.result.valid
      &&dlgNull322.result.error.contains("validator boost/cut"))
     ||(dlgNull322.result.valid
      &&validateBoostCut322(dlgNull322.result.points,
         dlgNull322.validatorTraces322,e322,w322));
    auto noAnch322=synth321(6);
    for(auto&c:noAnch322.coherence)c=0.0;
    AutoPeqDialog dlgEx322(
     {{juce::String::fromUTF8("A [DỮ LIỆU MẪU]"),synth321(0)},
      {juce::String::fromUTF8("B [DỮ LIỆU MẪU]"),synth321(0)},
      {juce::String::fromUTF8("C [DỮ LIỆU MẪU]"),noAnch322}});
    dlgEx322.runButton.onClick();
    boostOk=boostOk&&nullGate
     &&dlgEx322.validatorTraces322.size()==2;
    AutoPeqDialog dlgFb322(
     {{juce::String::fromUTF8("A [DỮ LIỆU MẪU]"),synth321(0)},
      {juce::String(),synth321(0)}});
    dlgFb322.runButton.onClick();
    AutoPeqDialog dlgFb2_322(
     {{juce::String::fromUTF8("A [DỮ LIỆU MẪU]"),synth321(0)},
      {juce::String::fromUTF8("B [DỮ LIỆU MẪU]"),noAnch322}});
    dlgFb2_322.runButton.onClick();
    boostOk=boostOk
     &&dlgFb322.validatorTraces322.size()==2
     &&dlgFb2_322.validatorTraces322.size()==1;}
   check("hàng 115 CI322 trần boost coherence tổng",boostOk);
   bool cutOk=validateBoostCut322(
     {{250,-9.0,2.0,true}},tr322,e322,w322)&&w322.isEmpty()
    &&!validateBoostCut322({{250,-12.5,2.0,true}},tr322,e322,w322)
    &&!validateBoostCut322(
      {{250,-9.0,0.4,true},{260,-9.0,0.4,true}},tr322,e322,w322)
    &&!validateBoostCut322(
      {{250,-6.0,2.0,true},{250,-6.0,2.0,true}},tr322,e322,w322);
   cutOk=cutOk
    &&validateBoostCut322({{250,-10.0,2.0,true}},tr322,e322,w322)
    &&w322.contains(juce::String::fromUTF8("cut sâu"))
    &&validateBoostCut322(
      {{250,-3.0,2.0,true},{260,-3.0,2.0,true}},tr322,e322,w322)
    &&w322.contains("1/12");
   std::vector<mn::PeqTraceInput> lowCut322{
    {juce::String::fromUTF8("cut1 [DỮ LIỆU MẪU]"),synth321(6)},
    {juce::String::fromUTF8("cut2 [DỮ LIỆU MẪU]"),synth321(6)}};
   for(auto&t:lowCut322)
    for(size_t k=0;k<t.frame.centerHz.size();++k)
     if(t.frame.centerHz[k]>=200.0&&t.frame.centerHz[k]<=320.0)
      t.frame.coherence[k]=0.3;
   cutOk=cutOk
    &&!validateBoostCut322({{250,-3.0,2.0,true}},lowCut322,e322,w322)
    &&validateBoostCut322({{250,-3.0,0.7,true}},lowCut322,e322,w322)
    &&w322.contains(juce::String::fromUTF8("coherence thấp"))
    &&!validateBoostCut322({{250,-3.0,0.7,true}},
        {lowCut322[0]},e322,w322);
   {auto noAnchCut322=lowCut322[1];
    for(auto&c:noAnchCut322.frame.coherence)c=0.0;
    cutOk=cutOk&&!validateBoostCut322({{250,-3.0,0.7,true}},
     {lowCut322[0],noAnchCut322},e322,w322);}
   {mn::PeqResult dip322;dip322.valid=true;
    dip322.gridHz={200,250,320};dip322.beforeDb={0,0,0};
    dip322.afterDb={-3,0,-2.5};dip322.targetDb={0,0,0};
    dip322.validBand={true,true,true};
    cutOk=cutOk&&predictedDipWarning322(dip322).contains(
      juce::String::fromUTF8("lõm mới"));
    dip322.afterDb={-1.5,0,-1.5};
    cutOk=cutOk
     &&predictedDipWarning322(dip322,1.0).contains(
       juce::String::fromUTF8("lõm mới"))
     &&predictedDipWarning322(dip322,2.0).isEmpty();
    dip322.beforeDb={-0.9,0,-0.9};dip322.afterDb={-1.1,0,-1.1};
    cutOk=cutOk&&predictedDipWarning322(dip322,1.0).contains(
      juce::String::fromUTF8("lõm mới"));
    dip322.beforeDb={0,0,0};dip322.afterDb={-0.1,0,-0.1};
    cutOk=cutOk&&predictedDipWarning322(dip322,0.0).contains(
      juce::String::fromUTF8("lõm mới"));}
   {AutoPeqDialog dlg0(tr322);
    dlg0.result={};dlg0.result.valid=true;
    dlg0.lastWarn322="canh bao cu";
    cutOk=cutOk&&dlg0.applyEdits()&&dlg0.lastWarn322.isEmpty();}
   check("hàng 116 CI322 trần cut chồng lấn tổng",cutOk);}
  dir321.deleteRecursively();}
 // MenuBuilder vong E: 10 check (which sai/id trung/tick/disabled/
 // activeTab/nhan Viet) chay trong suite da dang ky o Main.cpp;
 // khong them suite moi, khong doi hanh vi UI. FAIL menu keo suite FAIL.
 {bool menuOk=mn::ui::menuBuilderSelfTest(log); ok=ok&&menuOk;}
 log+=ok?"SELFTEST PASS engine-card-visibility\n":"SELFTEST FAIL engine-card-visibility\n";
 return ok;}
bool ioTickChannelSelfTest(juce::String& log){
 bool ok=true; auto check=[&](const char*name,bool cond){
  log+=juce::String(cond?"PASS ":"FAIL ")+juce::String::fromUTF8(name)+"\n"; ok=ok&&cond;};
 int inIdx=-1,outIdx=-1; bool inTicked=false,outTicked=false;
 check("I-O chưa tick: 0 cổng vào hiện",ioVisibleChannelCount(inTicked,2)==0);
 check("I-O chưa tick: 0 cổng ra hiện",ioVisibleChannelCount(outTicked,2)==0);
 // Tick Input thiet bi 0, ghep phat cung soundcard idx 0 nhung chua tick Output
 ioTickDevice(true,true,0,0,inIdx,outIdx,inTicked,outTicked);
 check("tick Input: cổng vào hiện đủ 2 kênh",inTicked&&ioVisibleChannelCount(inTicked,2)==2);
 check("tick Input: cổng ra vẫn trống",!outTicked&&ioVisibleChannelCount(outTicked,2)==0&&outIdx==0);
 ioTickDevice(false,true,0,0,inIdx,outIdx,inTicked,outTicked);
 check("tick Output: cổng ra hiện, cổng vào giữ",outTicked&&ioVisibleChannelCount(outTicked,2)==2&&inTicked);
 ioTickDevice(true,false,-1,-1,inIdx,outIdx,inTicked,outTicked);
 check("bỏ tick Input: cổng vào ẩn lại",!inTicked&&inIdx<0&&ioVisibleChannelCount(inTicked,2)==0);
 check("bỏ tick Input: cổng ra đã tick vẫn hiện",outTicked&&ioVisibleChannelCount(outTicked,2)==2);
 // Doi tick sang thiet bi khac (idx 2, ghep 3): cong doi theo, phia kia bo tick cu
 ioTickDevice(true,true,2,3,inIdx,outIdx,inTicked,outTicked);
 check("đổi thiết bị Input: cổng vào theo thiết bị mới",inTicked&&inIdx==2);
 check("đổi thiết bị Input: cổng ra cũ ẩn, chờ tick Output",!outTicked&&outIdx==3&&ioVisibleChannelCount(outTicked,4)==0);
 check("mono hiện 1 cổng, nhiều kênh hiện đủ",ioVisibleChannelCount(true,1)==1&&ioVisibleChannelCount(true,8)==8);
 ioTickDevice(false,false,-1,-1,inIdx,outIdx,inTicked,outTicked);
 check("bỏ tick Output: cổng ra ẩn lại",!outTicked&&outIdx<0&&ioVisibleChannelCount(outTicked,2)==0);
 log+=ok?"SELFTEST PASS io-tick-channel\n":"SELFTEST FAIL io-tick-channel\n";
 return ok;}

void MainComponent::invalidateTfDelayLocks(int status){
 // Dung/rut USB/doi thiet bi-backend: khoa xanh cu khong con gia tri
 // tren cau hinh moi; delayMs giu lam so tham khao nhung the hien
 // trang thai chua chay/yeu cho toi khi Find Delay lai that.
 for(int i=0;i<4;++i)if(tfDelayStatus[i]==1)tfDelayStatus[i]=status;
 refreshEngineCards();}
void MainComponent::findDelayForEngine(int i){
 i=juce::jlimit(0,3,i);
 tfSelBox.setSelectedId(i+1,juce::dontSendNotification);
 auto fail=[this,i](int status,const juce::String&msg){
  tfDelayStatus[i]=status;result.setText(msg,juce::dontSendNotification);
  refreshEngineCards();repaint();};
 if(i>=tfEngineCount){fail(3,tfNames[i]+juce::String::fromUTF8(
   ": chưa khai TF Engine — bấm + TF Engine để khai cổng"));return;}
 if(!tfCardRunning[i]||!engine.tfSettings[i].enabled
    ||!engine.meters().running.load()){
  fail(3,tfNames[i]+juce::String::fromUTF8(
   ": chưa chạy — mở thiết bị, bấm Chạy rồi Find Delay"));return;}
 if(engine.tfSettings[i].meaCh==engine.tfSettings[i].refCh){
  fail(2,tfNames[i]+juce::String::fromUTF8(
   ": Mea/Ref trùng kênh — chọn Mea1/Ref2 hoặc Mea2/Ref1"));return;}
 if(engine.tfSettings[i].avgDepth<2){
  fail(2,tfNames[i]+juce::String::fromUTF8(
   ": Avg depth 1 không chốt delay (coherence 100% giả) — chọn Avg từ 2, chờ đủ trung bình"));return;}
 auto ir=engine.liveIr(i);
 if(!ir.valid||!std::isfinite(ir.peakMs)){
  fail(2,tfNames[i]+juce::String::fromUTF8(
   ": chưa có TF hợp lệ/chưa đủ trung bình — phát Pink, kiểm tra Ref/Mea, chờ Avg"));return;}
 if(ir.lowCoherence||!std::isfinite(ir.coherence)||ir.coherence<0.5){
  fail(2,tfNames[i]+juce::String::fromUTF8(": Coherence yếu (")
   +juce::String(ir.coherence*100,0)
   +juce::String::fromUTF8("%) — chưa khóa delay, tăng Pink/kiểm tra Ref"));
  return;}
 if(ir.peakMs<-5.0||ir.peakMs>15.0){
  fail(2,tfNames[i]+juce::String::fromUTF8(": đỉnh IR ")
   +juce::String(ir.peakMs,2)
   +juce::String::fromUTF8(" ms ngoài thang bù -5..15 ms — chưa khóa"));
  return;}
 liveIr=ir;engine.tfSettings[i].delayMs=ir.peakMs;tfDelayStatus[i]=1;
 tfDelaySlider.setValue(ir.peakMs,juce::dontSendNotification);
 irTracker.reset();irTracker.update(ir.peakMs,ir.coherence,1.0);
 saveSettings();refreshEngineCards();repaint();
 result.setText(tfNames[i]+juce::String::fromUTF8(": Find Delay khóa ")
  +juce::String(ir.peakMs,2)+" ms / "+juce::String(ir.peakMeters,2)
  +juce::String::fromUTF8(" m, ")+(ir.polarity<0
    ?juce::String::fromUTF8("NGƯỢC CỰC"):juce::String::fromUTF8("cùng cực"))
  +juce::String::fromUTF8(", Coh ")+juce::String(ir.coherence*100,0)
  +juce::String::fromUTF8("%"),juce::dontSendNotification);}
bool tfDelayCardSelfTest(juce::String& log){
 bool ok=true; auto check=[&](const char*name,bool cond){
  log+=juce::String(cond?"PASS ":"FAIL ")+juce::String::fromUTF8(name)+"\n";
  ok=ok&&cond;};
 check("thẻ TF hiện ms + mét khi đủ rộng",
  tfDelayCardText(5.46,1,120)=="5.46 ms / 1.87 m");
 check("thẻ TF vừa hiện ms+mét gọn",tfDelayCardText(5.46,1,72)=="5.46ms 1.87m");
 check("thẻ TF hẹp chỉ hiện ms",tfDelayCardText(5.46,1,60)=="5.46 ms");
 check("coherence yếu ghi rõ, không số khóa giả",
  tfDelayCardText(5.46,2,90).contains(juce::String::fromUTF8("yếu")));
 check("chưa chạy ghi rõ",
  tfDelayCardText(0,3,90).contains(juce::String::fromUTF8("Chưa chạy")));
 check("đổi engine số đổi theo từng delay",
  tfDelayCardText(5.46,1,60)!=tfDelayCardText(2.10,1,60));
 check("NaN không hiện số giả",!tfDelayCardText(std::nan(""),1,60).contains("0.00"));
 check("thẻ hẹp Coh yếu vẫn hiện chữ, không ms",
  !tfDelayCardText(5.46,2,40).contains("ms")
  &&tfDelayCardText(5.46,2,40).contains(juce::String::fromUTF8("Yếu")));
 check("thẻ hẹp chưa chạy vẫn hiện chữ, không ms",
  !tfDelayCardText(5.46,3,40).contains("ms"));
 check("mẫu CI ghi MẪU, không như khóa thật",
  tfDelayCardText(5.28,4,120).contains(juce::String::fromUTF8("MẪU")));
 check("dừng/rút USB bỏ xanh khóa cũ",tfDelayCardStatus(1,false,false)==3);
 check("đang chạy giữ khóa thật",tfDelayCardStatus(1,true,false)==1);
 check("mẫu CI không thành khóa thật",tfDelayCardStatus(1,true,true)==4);
 check("thẻ TF đủ cao cho tên+2 đèn+Find Delay",
  tfDelayCardHeight(true)>=70&&tfDelayCardHeight(false)>=78);
 EngineCard card;card.dualMeter=true;card.setSize(150,tfDelayCardHeight(true));
 auto b=card.findDelayBounds();
 check("nút Find Delay trong thẻ, không chồng 2 đèn",
  b.getWidth()>=62&&b.getBottom()<=card.getHeight()&&b.getY()>=44);
 log+=ok?"SELFTEST PASS tf-delay-card\n":"SELFTEST FAIL tf-delay-card\n";
 return ok;}
void MainComponent::refreshEngineCards(){
 static const juce::Colour cols[4]={juce::Colour(0xffe91e63),juce::Colour(0xff39ff14),
  juce::Colour(0xffff9800),juce::Colour(0xff29b6f6)};
 int sel=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
 auto&m=engine.meters();
 float lv=juce::jlimit(0.0f,1.0f,juce::jmax(m.inPeakL.load(),m.inPeakR.load()));
 for(int i=0;i<4;++i){
  specCards[i].name=engine.tfSettings[i].specName.isNotEmpty()
   ?engine.tfSettings[i].specName:("Spectrum "+juce::String(i+1));
  specCards[i].colour=cols[juce::jlimit(0,3,engine.tfSettings[i].specColor)];
  specCards[i].selected=i==sel;specCards[i].running=specCardRunning[i]&&m.running.load();
  specCards[i].level=(specCardRunning[i]&&m.running.load())?lv:0.0f;specCards[i].repaint();
  tfCards[i].name=tfNames[i];tfCards[i].colour=cols[juce::jlimit(0,3,tfColors[i])];
  tfCards[i].selected=i==sel;tfCards[i].running=tfCardRunning[i]&&m.running.load();
  tfCards[i].level=(tfCardRunning[i]&&m.running.load())?lv:0.0f;
  // 2 den Mea/Ref rieng: lay peak dung kenh meaCh/refCh cua engine i
  // (doi Mea2/Ref1 thi den doi theo), engine tat thi den ve 0.
  tfCards[i].dualMeter=true;
  tfCards[i].meaCh=engine.tfSettings[i].meaCh;
  tfCards[i].refCh=engine.tfSettings[i].refCh;
  const float pk[2]={m.inPeakL.load(),m.inPeakR.load()};
  auto meterFor=[&](int ch){return ch==persistedPairStart?pk[0]:(ch==persistedPairStart+1?pk[1]:0.0f);};
  tfCards[i].levelMea=(tfCardRunning[i]&&m.running.load())?meterFor(tfCards[i].meaCh):0.0f;
  tfCards[i].levelRef=(tfCardRunning[i]&&m.running.load())?meterFor(tfCards[i].refCh):0.0f;
  bool demoCard=captureDemo&&tfView&&i==0;
  tfCards[i].delayMs=demoCard?5.28:engine.tfSettings[i].delayMs;
  tfCards[i].delayStatus=tfDelayCardStatus(tfDelayStatus[i],
   tfCardRunning[i]&&m.running.load()&&engine.tfSettings[i].enabled,demoCard);
  tfCards[i].repaint();}}
bool MainComponent::createSpectrumEngine(const juce::String&name,const mn::DeviceInfo&device,int ch,bool avg){
 if(!mn::isKnownBackend(device.backend)){ // chan ngay dau, truoc moi mutation
  result.setText(juce::String::fromUTF8("Thiết bị chưa rõ đường âm thanh (Unknown) — chưa tạo Spectrum Engine, không đổi trạng thái"),juce::dontSendNotification);return false;}
 int deviceIdx=-1;int matches=0;for(size_t k=0;k<devices.size();++k)if(devices[k].backend==device.backend&&devices[k].id==device.id&&devices[k].name==device.name&&devices[k].identity==device.identity){deviceIdx=(int)k;++matches;}if(matches!=1)deviceIdx=-1;
 if(deviceIdx<0||devices[(size_t)deviceIdx].inputChannels<=0||ch<0||ch>7||ch>=devices[(size_t)deviceIdx].inputChannels){
  result.setText(juce::String::fromUTF8("Thiết bị đã chọn không còn/không xác định duy nhất/kênh không hợp lệ, chưa tạo Spectrum Engine"),juce::dontSendNotification);return false;}
 if(specEngineCount>=4){result.setText(juce::String::fromUTF8("Đã đủ 4 Spectrum Engine"),juce::dontSendNotification);return false;}
 int i=specEngineCount++;
 auto&st=engine.tfSettings[i];
 st.specName=name.isNotEmpty()?name:("Spectrum "+juce::String(i+1));
 st.specChan=juce::jlimit(0,7,ch);st.specColor=i;st.specAvg=avg?16:1;st.specBands=48;
 st.specWeight=0;st.specFft=8192;specSmooth[i].clear();traceDbOffset[i]=0;
 if(i>=tfEngineCount)st.deviceId={};
 if(deviceIdx>=0&&deviceIdx<(int)devices.size()){
  st.deviceId=devices[(size_t)deviceIdx].id;
  if(mn::isKnownBackend(devices[(size_t)deviceIdx].backend)){backendChoiceLocked=true;backendBox.setSelectedId((int)devices[(size_t)deviceIdx].backend+1,juce::dontSendNotification);}
  persistedInputId=devices[(size_t)deviceIdx].id;
  persistedOutputId=devices[(size_t)deviceIdx].outputChannels>0
   ?devices[(size_t)deviceIdx].id:juce::String();
  {auto bk=devices[(size_t)deviceIdx].backend;
   inputBox.clear(juce::dontSendNotification);outputBox.clear(juce::dontSendNotification);
   for(size_t k=0;k<devices.size();++k){auto&d=devices[k];if(d.backend!=bk)continue;
    if(d.inputChannels>0)inputBox.addItem(d.name+" ("+juce::String(d.inputChannels)+juce::String::fromUTF8(" vào)"),(int)k+1);
    if(d.outputChannels>0)outputBox.addItem(d.name+" ("+juce::String(d.outputChannels)+" ra)",(int)k+1);}}
  inputBox.setSelectedId(deviceIdx+1,juce::dontSendNotification);
  ioInTicked=true;persistedInputId=devices[(size_t)deviceIdx].id;
  if(devices[(size_t)deviceIdx].outputChannels>0){
   outputBox.setSelectedId(deviceIdx+1,juce::dontSendNotification);ioOutTicked=true;
   persistedOutputId=devices[(size_t)deviceIdx].id;}}
 if(st.specChan>=0&&st.specChan<8)inChanUse[st.specChan]=true;{int m=0;for(int k=0;k<8;++k)if(inChanUse[k])m|=1<<k;engine.setChannelUseMask8(m,(outChanUse[0]?1:0)|(outChanUse[1]?2:0));}specCardRunning[i]=true;syncEngineCount();
 tfView=false;setMode(0);tfSelBox.setSelectedId(i+1);
 refreshEngineCards();resized();repaint();saveSettings();return true;}
bool MainComponent::createTfEngine(const juce::String&name,const mn::DeviceInfo&device,int mea,int ref,bool avg){
 if(!mn::isKnownBackend(device.backend)){ // chan ngay dau, truoc moi mutation
  result.setText(juce::String::fromUTF8("Thiết bị chưa rõ đường âm thanh (Unknown) — chưa tạo TF Engine, không đổi trạng thái"),juce::dontSendNotification);return false;}
 int deviceIdx=-1;int matches=0;for(size_t k=0;k<devices.size();++k)if(devices[k].backend==device.backend&&devices[k].id==device.id&&devices[k].name==device.name&&devices[k].identity==device.identity){deviceIdx=(int)k;++matches;}if(matches!=1)deviceIdx=-1;
 if(deviceIdx<0||devices[(size_t)deviceIdx].inputChannels<=0||mea<0||mea>7||mea>=devices[(size_t)deviceIdx].inputChannels||ref<0||ref>7||ref>=devices[(size_t)deviceIdx].inputChannels||mea==ref){
  result.setText(juce::String::fromUTF8("Thiết bị đã chọn không còn/không xác định duy nhất/kênh Mea-Ref không hợp lệ, chưa tạo TF Engine"),juce::dontSendNotification);return false;}
 if(tfEngineCount>=4){result.setText(juce::String::fromUTF8("Đã đủ 4 TF Engine"),juce::dontSendNotification);return false;}
 int i=tfEngineCount++;
 auto&st=engine.tfSettings[i];
 tfNames[i]=name.isNotEmpty()?name:("TF"+juce::String(i+1));
 engine.setTfChannels(i,mea,ref); engine.resetTfAverage(i);
 st.avgDepth=avg?16:6;st.enabled=true;tfColors[i]=i;
 st.delayMs=0;tfDelayStatus[i]=0;st.bandsPerOctave=6;st.phaseBandsPerOctave=12;st.tfTopMode=0;lastTFs[i]={};
 traceDbOffset[i]=0;capture.perEngine[i]={};capture.meta[i]={};st.deviceId={};
 if(st.specName.isEmpty())st.specName=tfNames[i]+" Spectrum";
 if(deviceIdx>=0&&deviceIdx<(int)devices.size()){
  st.deviceId=devices[(size_t)deviceIdx].id;
  if(mn::isKnownBackend(devices[(size_t)deviceIdx].backend)){backendChoiceLocked=true;backendBox.setSelectedId((int)devices[(size_t)deviceIdx].backend+1,juce::dontSendNotification);}
  persistedInputId=devices[(size_t)deviceIdx].id;
  persistedOutputId=devices[(size_t)deviceIdx].outputChannels>0
   ?devices[(size_t)deviceIdx].id:juce::String();
  {auto bk=devices[(size_t)deviceIdx].backend;
   inputBox.clear(juce::dontSendNotification);outputBox.clear(juce::dontSendNotification);
   for(size_t k=0;k<devices.size();++k){auto&d=devices[k];if(d.backend!=bk)continue;
    if(d.inputChannels>0)inputBox.addItem(d.name+" ("+juce::String(d.inputChannels)+juce::String::fromUTF8(" vào)"),(int)k+1);
    if(d.outputChannels>0)outputBox.addItem(d.name+" ("+juce::String(d.outputChannels)+" ra)",(int)k+1);}}
  inputBox.setSelectedId(deviceIdx+1,juce::dontSendNotification);
  ioInTicked=true;persistedInputId=devices[(size_t)deviceIdx].id;
  if(devices[(size_t)deviceIdx].outputChannels>0){
   outputBox.setSelectedId(deviceIdx+1,juce::dontSendNotification);ioOutTicked=true;
   persistedOutputId=devices[(size_t)deviceIdx].id;}}
 inChanUse[mea]=true;inChanUse[ref]=true;{int mm=0;for(int k=0;k<8;++k)if(inChanUse[k])mm|=1<<k;engine.setChannelUseMask8(mm,(outChanUse[0]?1:0)|(outChanUse[1]?2:0));}
 tfCardRunning[i]=true;syncEngineCount();
 tfView=true;setMode(0);tfSelBox.setSelectedId(i+1);
 refreshEngineCards();resized();repaint();saveSettings();return true;}
void MainComponent::showNewSpectrum(bool avg){
 if(devices.empty())refreshDevices();
 auto*dlg=new NewMeasurementDialog(false,devices,inputBox.getSelectedId()-1);
 dlg->onCreate=[this,avg](juce::String n,mn::DeviceInfo d,int ch,int){return createSpectrumEngine(n,d,ch,avg);};
 juce::DialogWindow::LaunchOptions o;o.content.setOwned(dlg);
 o.dialogTitle=avg?"New Spectrum Avg Measurement":"New Spectrum Measurement";
 mn::ui::applySkinToTree(*dlg,lightSkin,nullptr);
 o.dialogBackgroundColour=lightSkin?juce::Colour(0xffe8eaec):juce::Colour(0xff202326);
 o.escapeKeyTriggersCloseButton=true;o.useNativeTitleBar=true;o.resizable=false;
 o.componentToCentreAround=this;o.launchAsync();}
void MainComponent::showNewTf(bool avg){
 if(devices.empty())refreshDevices();
 auto*dlg=new NewMeasurementDialog(true,devices,inputBox.getSelectedId()-1);
 dlg->onCreate=[this,avg](juce::String n,mn::DeviceInfo d,int mea,int ref){return createTfEngine(n,d,mea,ref,avg);};
 juce::DialogWindow::LaunchOptions o;o.content.setOwned(dlg);
 o.dialogTitle=avg?"New TF Avg Measurement":"New TF Measurement";
 mn::ui::applySkinToTree(*dlg,lightSkin,nullptr);
 o.dialogBackgroundColour=lightSkin?juce::Colour(0xffe8eaec):juce::Colour(0xff202326);
 o.escapeKeyTriggersCloseButton=true;o.useNativeTitleBar=true;o.resizable=false;
 o.componentToCentreAround=this;o.launchAsync();}
void MainComponent::showIoConfig(int initialTab,bool demoTicked){
 refreshDevices();
 auto makeState=[this]{
  IoState s;s.devices=devices;s.backendId=validBackendIdInt(backendBox.getSelectedId())?backendBox.getSelectedId():5; // Unknown giu 5, khong map ASIO
  s.inIdx=inputBox.getSelectedId()-1;s.outIdx=outputBox.getSelectedId()-1;
  if(s.inIdx>=(int)devices.size())s.inIdx=-1;
  if(s.outIdx>=(int)devices.size())s.outIdx=-1;
  // Thiet bi da khai tu settings cu: tick san + hien cong duoi dung.
  // Chua khai (ioIncompleteDeclared / chua chon) thi chua tick, cong an.
  s.inTicked=ioInTicked&&s.inIdx>=0&&devices[(size_t)s.inIdx].inputChannels>0;
  s.outTicked=ioOutTicked&&s.outIdx>=0&&devices[(size_t)s.outIdx].outputChannels>0;
  s.rateId=desiredRateId(rateBox);s.bufferId=desiredBufferId(bufferBox);
  s.running=engine.meters().running.load();s.micCorrOn=micCorrOn;
  s.loopback=engine.loopbackEnabled();
  s.inPeak[0]=engine.meters().inPeakL.load();s.inPeak[1]=engine.meters().inPeakR.load();
  s.friendlyIn=friendlyInName;s.friendlyOut=friendlyOutName;
  for(int i=0;i<8;++i){s.inChanName[i]=inChanName[i];s.cal[i]=calOffsetCh[i];s.inUse[i]=inChanUse[i];}
  for(int i=0;i<2;++i){s.outChanName[i]=outChanName[i];
   s.trim[i]=engine.outputTrimDb(i);
   s.inUse[i]=inChanUse[i];s.outUse[i]=outChanUse[i];}
  for(int i=0;i<9;++i)s.presetNames[i]=outputPresetNames[i];
  s.activePreset=activeOutputPreset;return s;};
 IoState initialState=makeState();
 if(demoTicked){ // anh CI: thiet bi mau ghi ro, khong ap vao engine that
  initialState=IoState();
  mn::DeviceInfo demo;demo.backend=mn::BackendKind::Asio;
  demo.id="demo-io-ticked";
  demo.name=juce::String::fromUTF8("[DỮ LIỆU MẪU] Soundcard 2 vào / 2 ra");
  demo.inputChannels=2;demo.outputChannels=2;demo.sampleRates={48000};
  initialState.devices={demo};initialState.backendId=4;
  initialState.inIdx=0;initialState.outIdx=0;
  initialState.inTicked=initialTab==0;initialState.outTicked=initialTab==1;
  initialState.inChanName[0]="Left";initialState.inChanName[1]="Right";
  initialState.outChanName[0]="Left";initialState.outChanName[1]="Right";}
 auto*dlg=new IoConfigDialog(initialState);
 // run163 bo sung: note nam ngoai tabs tren nen dialog; skin sang nen
 // sang ma Label mac dinh chu trang nen khong doc duoc. Doi mau chu
 // theo skin (sang: lightText, toi: trang), khong doi font/vi tri.
 dlg->note.setColour(juce::Label::textColourId,
  lightSkin?juce::Colour(mn::ui::lightText):juce::Colours::white);
 dlg->tabs.setCurrentTabIndex(juce::jlimit(0,1,initialTab));
 dlg->onRefresh=demoTicked
  ?std::function<IoState()>([initialState]{return initialState;})
  :std::function<IoState()>([this,makeState]{refreshDevices();return makeState();});
 dlg->onCalibrate=[this]{showAmplitudeCalibration();};
 dlg->onPollMeters=[this]{return std::make_pair(engine.meters().inPeakL.load(),engine.meters().inPeakR.load());};
 dlg->onMicCorrToggle=[this]{micCorrOn=!micCorrOn;saveSettings();};
 dlg->onApply=demoTicked?std::function<void(const IoState&)>([](const IoState&){})
  :std::function<void(const IoState&)>([this](const IoState&s){
  if(validBackendIdInt(s.backendId)){backendChoiceLocked=true;backendBox.setSelectedId(s.backendId,juce::dontSendNotification);}
  else result.setText(juce::String::fromUTF8("I-O: đường âm thanh Unknown/ngoài miền — giữ backend đang chọn, không map ASIO/Wave"),juce::dontSendNotification);
  rateBox.setSelectedId(s.rateId,juce::dontSendNotification);
  bufferBox.setSelectedId(s.bufferId,juce::dontSendNotification);
  // Giu id truoc refresh: refresh liet ke lai co the doi thu tu index,
  // dung index cu se mo nham cong khac cong vua khai.
  juce::String wantInId=(s.inIdx>=0&&s.inIdx<(int)s.devices.size())?s.devices[(size_t)s.inIdx].id:juce::String();
  juce::String wantOutId=(s.outIdx>=0&&s.outIdx<(int)s.devices.size())?s.devices[(size_t)s.outIdx].id:juce::String();
  { // Doi Use/Trim/thiet bi o I-O: huy hop canh bao/Play phien cu
    // (hop Trim moi o duoi, neu co, khoa theo gia tri vua ap).
    int newInUse=0;for(int k=0;k<8;++k)if(s.inUse[k])newInUse|=1<<k;
    int newOutUse=(s.outUse[0]?1:0)|(s.outUse[1]?2:0);
    // Trim doi rieng khong huy o day: pending Trim cap nhat gia tri
    // moi nhat o duoi, pending khac tu khoa theo Trim cu trong callback.
    if(newInUse!=engine.channelUseInMask()||newOutUse!=engine.channelUseOutMask()
       ||(engine.isOpen()&&(wantInId!=engine.openConfig().input.id
                            ||wantOutId!=engine.openConfig().output.id)))
     invalidateGenPending();}
  ioIncompleteDeclared=wantInId.isEmpty()||wantOutId.isEmpty();
  ioInTicked=s.inTicked&&wantInId.isNotEmpty();
  ioOutTicked=s.outTicked&&wantOutId.isNotEmpty();
  persistedInputId=wantInId;persistedOutputId=wantOutId;
  refreshDevices();
  int mappedIn=-1,mappedOut=-1;
  for(size_t i=0;i<devices.size();++i){
   if(wantInId.isNotEmpty()&&devices[i].id==wantInId)mappedIn=(int)i;
   if(wantOutId.isNotEmpty()&&devices[i].id==wantOutId)mappedOut=(int)i;}
  if(mappedIn>=0)inputBox.setSelectedId(mappedIn+1,juce::dontSendNotification);
  else inputBox.setSelectedId(0,juce::dontSendNotification);
  if(mappedOut>=0)outputBox.setSelectedId(mappedOut+1,juce::dontSendNotification);
  else outputBox.setSelectedId(0,juce::dontSendNotification);
  friendlyInName=s.friendlyIn;friendlyOutName=s.friendlyOut;
  { // Tang Trim khi dang phat khong vong canh bao: RMS that+Trim
    // vuot -24 chua xac nhan thi GIU Trim cu (tieng khong khut),
    // canh bao async; xac nhan moi ap Trim moi, huy giu Trim cu.
    double oldTrim=juce::jmax(engine.outputTrimDb(0),engine.outputTrimDb(1));
    double newTrim=juce::jmax(s.trim[0],s.trim[1]);
    // Xet RMS THAT dang phat (WAV hold RMS nho hon muc yeu cau):
    // Trim day muc ra that vuot -24 chua xac nhan thi giu Trim cu.
    double actualRms=engine.generatorLevelDb();
    double trimCrest=engine.generatorTrimCrestDb(); // cached dang phat, khop callback
    double holdOut=engine.generatorHoldOutputDb();
    double effOldTrim=mn::effectiveTrimDbForActualRmsCapped(actualRms,trimCrest,oldTrim,holdOut);
    double effNewTrim=mn::effectiveTrimDbForActualRmsCapped(actualRms,trimCrest,newTrim,holdOut);
    // Vuong: tang Trim vuot tran Vuong rieng cung canh bao, bat ke
    // tran RMS chung (Pink) da xac nhan cao hon.
    for(int i=0;i<2;++i)engine.setOutputTrimDb(i,s.trim[i]);genTrimEditor.setText(juce::String(engine.outputTrimDb(0),1)+" dB",juce::dontSendNotification);}
  for(int i=0;i<8;++i){inChanName[i]=s.inChanName[i];calOffsetCh[i]=s.cal[i];inChanUse[i]=s.inUse[i];}
  for(int i=0;i<2;++i){outChanName[i]=s.outChanName[i];outChanUse[i]=s.outUse[i];}
  {int m=0;for(int k=0;k<8;++k)if(inChanUse[k])m|=1<<k;engine.setChannelUseMask8(m,(outChanUse[0]?1:0)|(outChanUse[1]?2:0));}
  splMeter.calOffset=calOffsetCh[splChannel()];
  calOffsetEditor.setText(juce::String(splMeter.calOffset,1),juce::dontSendNotification);
  engine.setLoopbackEnabled(s.loopback);
  for(int i=0;i<9;++i)outputPresetNames[i]=s.presetNames[i];
  activeOutputPreset=s.activePreset;
  saveSettings();
  // Chi mo lai khi thiet bi/backend/rate/buffer doi; sua ten/trim/preset
  // khong duoc mo lai thiet bi (mat dong bo, giat tieng).
  if(mappedIn<0||mappedOut<0){
   engine.stop(); // thieu cap: dung engine cu, khong de do tiep cong cu im lang
   status.setText(juce::String::fromUTF8("I-O chưa đủ cặp thu/phát cùng một soundcard — đã dừng engine cũ. Tick đủ Input và Output của cùng thiết bị, rồi bấm Chạy"),juce::dontSendNotification);
   result.setText(status.getText(),juce::dontSendNotification);updateButtons();}
  if(mappedIn>=0&&mappedOut>=0){
   bool same=engine.isOpen()
    &&engine.openConfig().input.id==devices[(size_t)mappedIn].id
    &&engine.openConfig().output.id==devices[(size_t)mappedOut].id
    &&engine.openConfig().sampleRate==desiredRate(rateBox)
    &&engine.openConfig().bufferFrames==desiredBuffer(bufferBox);
   if(!same){bool wasRunning=engine.meters().running.load();
    auto opened=openSelected(); // khong stop truoc: AudioEngine giu Pink/khoi phuc
    if(opened.failed()){
     // Giu nguyen thong bao loi + khoi phuc, khong ghi de bang start thanh cong.
     juce::String msg=opened.getErrorMessage();
     if(wasRunning&&engine.isOpen()&&!engine.meters().running.load()){
      auto r=engine.start();
      msg+=r.wasOk()?juce::String::fromUTF8(" — thiết bị cũ đang chạy lại")
                    :juce::String::fromUTF8(" — chạy lại thiết bị cũ lỗi: ")+r.getErrorMessage();}
     status.setText(msg,juce::dontSendNotification);
     result.setText(msg,juce::dontSendNotification);updateButtons();}
    else if(wasRunning){auto r=engine.start();
     status.setText(r.wasOk()?engine.status():r.getErrorMessage(),juce::dontSendNotification);
     result.setText(status.getText(),juce::dontSendNotification);updateButtons();}}}});
 juce::DialogWindow::LaunchOptions o;o.content.setOwned(dlg);
 o.dialogTitle=demoTicked?juce::String::fromUTF8("[DỮ LIỆU MẪU] I-O Config — đã tick, ảnh kiểm tra"):"I-O Config";
 o.dialogBackgroundColour=lightSkin?juce::Colour(0xffe8eaec):juce::Colour(0xff202326);
 o.escapeKeyTriggersCloseButton=true;o.useNativeTitleBar=true;o.resizable=true;
 o.componentToCentreAround=this;o.launchAsync();}
// Manage Configurations snapshot toan bo: thiet bi/engine/tab/Generator/
// SPL/skin trong configs.json rieng (ConfigSnapshotStore), khong chen
// schema settings. Nap snapshot khong tu bat Pink/Generator (an toan loa),
// khong tu mo lai thiet bi: chon dung id neu con, thieu thi bao ro.
juce::var MainComponent::captureConfigSnapshot(){
 auto* snap=new juce::DynamicObject();
 snap->setProperty("savedAt",juce::Time::getCurrentTime().toISO8601(true));
 auto* dev=new juce::DynamicObject();
 dev->setProperty("backend",validBackendIdInt(backendBox.getSelectedId())?backendBox.getSelectedId():5); // Unknown: validate snapshot se tu choi, khong ghi WinMM gia
 dev->setProperty("rate",desiredRateId(rateBox));
 dev->setProperty("buffer",desiredBufferId(bufferBox));
 int ii=inputBox.getSelectedId()-1,oo=outputBox.getSelectedId()-1;
 dev->setProperty("inputId",ii>=0&&ii<(int)devices.size()?devices[(size_t)ii].id:juce::String());
 dev->setProperty("outputId",oo>=0&&oo<(int)devices.size()?devices[(size_t)oo].id:juce::String());
 dev->setProperty("friendlyIn",friendlyInName);dev->setProperty("friendlyOut",friendlyOutName);
 dev->setProperty("loopback",engine.loopbackEnabled());
 dev->setProperty("activeOutputPreset",activeOutputPreset);
 // ioIncomplete phai khop id thuc te: thieu mot phia la incomplete du
 // co cu chua bat, de nap lai khong tu dien thiet bi mac dinh.
 dev->setProperty("ioIncomplete",ioIncompleteDeclared
  ||dev->getProperty("inputId").toString().isEmpty()
  ||dev->getProperty("outputId").toString().isEmpty());
 for(int i=0;i<8;++i){juce::String s(i);
  dev->setProperty("inChanName"+s,inChanName[i]);if(i<2)dev->setProperty("outChanName"+s,outChanName[i]);
  dev->setProperty("inChanUse"+s,inChanUse[i]);if(i<2)dev->setProperty("outChanUse"+s,outChanUse[i]);
  dev->setProperty("calOffsetCh"+s,calOffsetCh[i]);if(i<2)dev->setProperty("trimDb"+s,engine.outputTrimDb(i));}
 for(int i=0;i<9;++i)dev->setProperty("outputPreset"+juce::String(i),outputPresetNames[i]);
 snap->setProperty("device",juce::var(dev));
 auto* eng=new juce::DynamicObject();
 eng->setProperty("specCount",specEngineCount);eng->setProperty("tfCount",tfEngineCount);
 eng->setProperty("selected",juce::jlimit(0,3,tfSelBox.getSelectedId()-1));
 for(int i=0;i<4;++i){juce::String s(i);auto&st=engine.tfSettings[i];
  eng->setProperty("delayMs"+s,st.delayMs);eng->setProperty("bands"+s,st.bandsPerOctave);
  eng->setProperty("phaseBands"+s,st.phaseBandsPerOctave);eng->setProperty("avg"+s,st.avgDepth);
  eng->setProperty("enabled"+s,st.enabled);eng->setProperty("meaCh"+s,st.meaCh);
  eng->setProperty("refCh"+s,st.refCh);eng->setProperty("specBands"+s,st.specBands);
  eng->setProperty("deviceId"+s,st.deviceId);eng->setProperty("specName"+s,st.specName);
  eng->setProperty("specColor"+s,st.specColor);eng->setProperty("specChan"+s,st.specChan);
  eng->setProperty("specWeight"+s,st.specWeight);eng->setProperty("specAvg"+s,st.specAvg);
  eng->setProperty("specFft"+s,st.specFft);eng->setProperty("tfName"+s,tfNames[i]);
  eng->setProperty("tfColor"+s,tfColors[i]);eng->setProperty("traceDbOffset"+s,traceDbOffset[i]);
  eng->setProperty("specRunning"+s,specCardRunning[i]);eng->setProperty("tfRunning"+s,tfCardRunning[i]);
  eng->setProperty("tfTopMode"+s,juce::jlimit(0,2,st.tfTopMode));}
 snap->setProperty("engines",juce::var(eng));
 if(activeTab>=0&&activeTab<(int)tabs.size())
  tabs[(size_t)activeTab]={tabs[(size_t)activeTab].name,tfView,showData,showCtrl,mode};
 auto* tb=new juce::DynamicObject();
 tb->setProperty("count",juce::jlimit(1,9,(int)tabs.size()));tb->setProperty("active",activeTab);
 for(int i=0;i<9;++i){juce::String s(i);
  TabState ts=i<(int)tabs.size()?tabs[(size_t)i]:TabState{"Tab "+juce::String(i+1)};
  tb->setProperty("name"+s,ts.name);tb->setProperty("tfView"+s,ts.tfView);
  tb->setProperty("showData"+s,ts.showData);tb->setProperty("showCtrl"+s,ts.showCtrl);
  tb->setProperty("mode"+s,ts.mode);}
 snap->setProperty("tabs",juce::var(tb));
 auto* ui=new juce::DynamicObject();
 ui->setProperty("mode",mode);ui->setProperty("tfView",tfView);
 ui->setProperty("showData",showData);ui->setProperty("showCtrl",showCtrl);
 ui->setProperty("showTab",showTab);ui->setProperty("showCommand",showCommand);
 ui->setProperty("showMeters",showMeters);ui->setProperty("lightSkin",skinToPersist());
 ui->setProperty("dbTop",dbTop);ui->setProperty("dbBottom",dbBottom);
 ui->setProperty("fMin",fMin);ui->setProperty("fMax",fMax);
 ui->setProperty("tfMagTop",tfMagTop);ui->setProperty("tfMagBottom",tfMagBottom);
 ui->setProperty("showSpectro",showSpectroFrame);ui->setProperty("showArchived",showArchived);
 ui->setProperty("peakHold",peakHoldOn);
 for(int i=0;i<2;++i)ui->setProperty("specFrameType"+juce::String(i),spectrumFrameType[i]);
 for(int i=0;i<3;++i){ui->setProperty("tfFrameType"+juce::String(i),tfFrameType[i]);
  ui->setProperty("tfSlotVisible"+juce::String(i),tfSlotVisible[i]);}
 snap->setProperty("ui",juce::var(ui));
 auto* gen=new juce::DynamicObject();
 // Snapshot lay dung API engine (muc da tran crest, pinkDb dong bo):
 // o go chua Enter/canh bao dang giu khong lam snapshot lech muc that.
 {gen->setProperty("type",engine.generatorType());
  gen->setProperty("freq",engine.generatorFreq());
  gen->setProperty("levelDb",engine.generatorRequestedLevelDb());}
 gen->setProperty("mask",engine.generatorOutputMask());
 gen->setProperty("wavPath",genWavPath);
 snap->setProperty("generator",juce::var(gen));
 auto* spl=new juce::DynamicObject();
 spl->setProperty("weight",splMeter.weight);spl->setProperty("fast",splMeter.fast);
 spl->setProperty("calOffset",splMeter.calOffset);
 snap->setProperty("spl",juce::var(spl));
 return juce::var(snap);}
bool MainComponent::applyConfigSnapshot(const juce::var& snap,juce::String& note){
 auto U=[](const char*t){return juce::String::fromUTF8(t);};
 auto dev=snap.getProperty("device",juce::var());
 auto eng=snap.getProperty("engines",juce::var());
 auto tb=snap.getProperty("tabs",juce::var());
 auto ui=snap.getProperty("ui",juce::var());
 auto gen=snap.getProperty("generator",juce::var());
 auto spl=snap.getProperty("spl",juce::var());
 if(!configSnapshotGroupsOk(snap)){note=U("Snapshot thiếu nhóm dữ liệu, không nạp");return false;}
 // Validate chat truoc khi dong thiet bi: snapshot hong thi giu nguyen
 // trang thai dang chay, khong dung/doi nua voi.
 {auto root=mn::ConfigSnapshotStore::emptyRoot();
  auto* entry=new juce::DynamicObject();
  entry->setProperty("name","snapshot");entry->setProperty("snapshot",snap);
  root.getProperty("slots",juce::var()).getArray()->set(0,juce::var(entry));
  juce::String verr;
  if(!mn::ConfigSnapshotStore::validate(root,&verr)){
   note=U("Snapshot không hợp lệ, không nạp: ")+verr;return false;}}
 // Dang chay/mo backend cu: dong han backend (khong chi stop) de
 // Exclusive/ASIO cu khong giu thiet bi, Pink tat theo close().
 engine.close();
 // Thiet bi: chon lai theo id tren dung backend; khong tu mo/phat.
 {int bid=0;if(validBackendIdValue(dev.getProperty("backend",juce::var()),bid)){
   backendChoiceLocked=true;backendBox.setSelectedId(bid,juce::dontSendNotification);}
  else{backendBox.setSelectedId(0,juce::dontSendNotification);ioIncompleteDeclared=true;}} // Unknown: de trong, refresh khong map
 rateBox.setSelectedId(juce::jlimit(1,3,(int)dev.getProperty("rate",2)),juce::dontSendNotification);
 bufferBox.setSelectedId(juce::jlimit(1,4,(int)dev.getProperty("buffer",3)),juce::dontSendNotification);
 friendlyInName=dev.getProperty("friendlyIn","").toString();
 friendlyOutName=dev.getProperty("friendlyOut","").toString();
 engine.setLoopbackEnabled((bool)dev.getProperty("loopback",false));
 activeOutputPreset=juce::jlimit(0,8,(int)dev.getProperty("activeOutputPreset",0));
 bool snapIncomplete=(bool)dev.getProperty("ioIncomplete",false);
 for(int i=0;i<8;++i){juce::String s(i);
  inChanName[i]=dev.getProperty("inChanName"+s,inChanName[i]).toString();
  if(i<2)outChanName[i]=dev.getProperty("outChanName"+s,outChanName[i]).toString();
  inChanUse[i]=(bool)dev.getProperty("inChanUse"+s,false);
  if(i<2)outChanUse[i]=(bool)dev.getProperty("outChanUse"+s,true);
  calOffsetCh[i]=juce::jlimit(-50.0,150.0,(double)dev.getProperty("calOffsetCh"+s,0.0));
  if(i<2)engine.setOutputTrimDb(i,(double)dev.getProperty("trimDb"+s,0.0));genTrimEditor.setText(juce::String(engine.outputTrimDb(0),1)+" dB",juce::dontSendNotification);}
 {int m=0;for(int k=0;k<8;++k)if(inChanUse[k])m|=1<<k;engine.setChannelUseMask8(m,(outChanUse[0]?1:0)|(outChanUse[1]?2:0));}
 for(int i=0;i<9;++i)outputPresetNames[i]=dev.getProperty("outputPreset"+juce::String(i),"").toString();
 // Xoa chon cu + bat incomplete truoc refresh: thiet bi snapshot bi mat
 // thi refresh KHONG tu dien cap mac dinh mo nham soundcard khac.
 inputBox.setSelectedId(0,juce::dontSendNotification);
 outputBox.setSelectedId(0,juce::dontSendNotification);
 persistedInputId=dev.getProperty("inputId","").toString();
 persistedOutputId=dev.getProperty("outputId","").toString();
 ioIncompleteDeclared=true;
 refreshDevices();
 auto selectId=[this](juce::ComboBox&box,const juce::String&id,bool input){
  if(id.isEmpty())return false;
  for(size_t i=0;i<devices.size();++i)
   if(devices[i].id==id&&(input?devices[i].inputChannels>0:devices[i].outputChannels>0)
      &&box.indexOfItemId((int)i+1)>=0){box.setSelectedId((int)i+1,juce::dontSendNotification);return true;}
  return false;};
 bool inOk=selectId(inputBox,dev.getProperty("inputId","").toString(),true);
 bool outOk=selectId(outputBox,dev.getProperty("outputId","").toString(),false);
 if(!inOk)inputBox.setSelectedId(0,juce::dontSendNotification);
 if(!outOk)outputBox.setSelectedId(0,juce::dontSendNotification);
 // Thieu thiet bi/incomplete thi giu co de refresh sau khong tu dien.
 ioIncompleteDeclared=snapIncomplete||!inOk||!outOk;
 ioInTicked=inOk;ioOutTicked=outOk;
 // Engine toan bo 4 slot + so luong + engine dang chon.
 specEngineCount=juce::jlimit(0,4,(int)eng.getProperty("specCount",0));
 tfEngineCount=juce::jlimit(0,4,(int)eng.getProperty("tfCount",0));
 for(int i=0;i<4;++i){juce::String s(i);auto&st=engine.tfSettings[i];
  st.delayMs=juce::jlimit(-100.0,100.0,(double)eng.getProperty("delayMs"+s,0.0));
  st.bandsPerOctave=juce::jlimit(3,48,(int)eng.getProperty("bands"+s,6));
  st.phaseBandsPerOctave=juce::jlimit(3,48,(int)eng.getProperty("phaseBands"+s,12));
  st.avgDepth=juce::jlimit(0,64,(int)eng.getProperty("avg"+s,16));
  st.enabled=(bool)eng.getProperty("enabled"+s,true);
  engine.setTfChannels(i,(int)eng.getProperty("meaCh"+s,0),
                         (int)eng.getProperty("refCh"+s,1));
  st.specBands=juce::jlimit(3,48,(int)eng.getProperty("specBands"+s,48));
  st.deviceId=eng.getProperty("deviceId"+s,"").toString();
  st.specName=eng.getProperty("specName"+s,"").toString();
  st.specColor=juce::jlimit(0,3,(int)eng.getProperty("specColor"+s,i));
  st.specChan=juce::jlimit(0,7,(int)eng.getProperty("specChan"+s,0));
  st.specWeight=juce::jlimit(0,4,(int)eng.getProperty("specWeight"+s,0));
  st.specAvg=juce::jlimit(-1,64,(int)eng.getProperty("specAvg"+s,4));
  st.specFft=juce::jlimit(4096,32768,(int)eng.getProperty("specFft"+s,8192));
  tfNames[i]=eng.getProperty("tfName"+s,tfNames[i]).toString();
  tfColors[i]=juce::jlimit(0,3,(int)eng.getProperty("tfColor"+s,i));
  traceDbOffset[i]=(double)eng.getProperty("traceDbOffset"+s,0.0);
  specCardRunning[i]=(bool)eng.getProperty("specRunning"+s,false);
  tfCardRunning[i]=(bool)eng.getProperty("tfRunning"+s,false);
  st.tfTopMode=juce::jlimit(0,2,(int)eng.getProperty("tfTopMode"+s,0));
  specSmooth[i].clear();}
 syncEngineCount();
 tfSelBox.setSelectedId(juce::jlimit(1,engineCount,(int)eng.getProperty("selected",0)+1),juce::dontSendNotification);
 if(tfSelBox.onChange)tfSelBox.onChange();
 // Tab toan bo.
 {int tc=juce::jlimit(1,9,(int)tb.getProperty("count",1));tabs.clear();
  for(int i=0;i<tc;++i){juce::String s(i);TabState ts;
   ts.name=tb.getProperty("name"+s,"Tab "+juce::String(i+1)).toString();
   ts.tfView=(bool)tb.getProperty("tfView"+s,false);
   ts.showData=(bool)tb.getProperty("showData"+s,true);
   ts.showCtrl=(bool)tb.getProperty("showCtrl"+s,true);
   ts.mode=juce::jlimit(0,2,(int)tb.getProperty("mode"+s,0));tabs.push_back(ts);}
  activeTab=juce::jlimit(0,tc-1,(int)tb.getProperty("active",0));
  tabBox.clear(juce::dontSendNotification);
  for(int i=0;i<tc;++i)tabBox.addItem(tabs[(size_t)i].name,i+1);
  tabBox.setSelectedId(activeTab+1,juce::dontSendNotification);
  // Tab active la nguon dung cho tfView/showData/showCtrl/mode, dong bo
  // xuong ui o duoi thay vi de ui cu ghi de tab vua nap.
  auto&at=tabs[(size_t)activeTab];
  auto* uio=ui.getDynamicObject();
  uio->setProperty("tfView",at.tfView);uio->setProperty("showData",at.showData);
  uio->setProperty("showCtrl",at.showCtrl);uio->setProperty("mode",at.mode);}
 // UI + skin.
 tfView=(bool)ui.getProperty("tfView",false);showData=(bool)ui.getProperty("showData",true);
 showCtrl=(bool)ui.getProperty("showCtrl",true);showTab=(bool)ui.getProperty("showTab",true);
 showCommand=(bool)ui.getProperty("showCommand",true);showMeters=(bool)ui.getProperty("showMeters",true);
 persistedLightSkin=(bool)ui.getProperty("lightSkin",false);
 lightSkin=forcedSkinOverride>=0?forcedSkinOverride==1:persistedLightSkin;
 dbTop=(double)ui.getProperty("dbTop",-12.0);dbBottom=(double)ui.getProperty("dbBottom",-96.0);
 if(dbTop<=dbBottom){dbTop=-12;dbBottom=-96;}
 fMin=(double)ui.getProperty("fMin",20.0);fMax=(double)ui.getProperty("fMax",20000.0);
 if(fMin<10||fMax<=fMin*2){fMin=20;fMax=20000;}
 tfMagTop=(double)ui.getProperty("tfMagTop",18.0);tfMagBottom=(double)ui.getProperty("tfMagBottom",-18.0);
 showSpectroFrame=(bool)ui.getProperty("showSpectro",false);
 showArchived=(bool)ui.getProperty("showArchived",false);
 peakHoldOn=(bool)ui.getProperty("peakHold",true);
 for(int i=0;i<2;++i){spectrumFrameType[i]=juce::jlimit(0,1,(int)ui.getProperty("specFrameType"+juce::String(i),i));
  specFrameBox[i].setSelectedId(spectrumFrameType[i]+1,juce::dontSendNotification);}
 {int sel=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
  int m=juce::jlimit(0,2,engine.tfSettings[sel].tfTopMode);
  tfFrameType[0]=m==0?0:(m==1?3:4);
  {int t1=(int)ui.getProperty("tfFrameType1",1),t2=(int)ui.getProperty("tfFrameType2",2);
   tfFrameType[1]=tfFrameTypeLoaded(1,t1);
   tfFrameType[2]=tfFrameTypeLoaded(2,t2);}
  tfFrameBox[0].setSelectedId(m+1,juce::dontSendNotification);
  tfFrameBox[1].setSelectedId(tfFrameIndexForType(1,tfFrameType[1])+1,juce::dontSendNotification);
  tfFrameBox[2].setSelectedId(tfFrameIndexForType(2,tfFrameType[2])+1,juce::dontSendNotification);}
 for(int i=0;i<3;++i)
  tfSlotVisible[i]=(bool)ui.getProperty("tfSlotVisible"+juce::String(i),true);
 // Generator: khoi phuc loai/tan so/muc/mask nhung LUON tat phat.
 {int gt=juce::jlimit(0,7,(int)gen.getProperty("type",0));
  double gf=juce::jlimit(10.0,20000.0,(double)gen.getProperty("freq",1000.0));
  double gl=mn::clampGenLevelDb((double)gen.getProperty("levelDb",-48.0));
  int gm=juce::jlimit(1,3,(int)gen.getProperty("mask",3));
  invalidateGenPending();
  engine.setPinkEnabled(false,gl);engine.setGenerator(gt,gf,gl);
  // O hien muc yeu cau (toi 0), nhan duoi hien RMS that sau crest.
  engine.setGeneratorOutputMask(gm);
  genBox.setSelectedId(gt+1,juce::dontSendNotification);
  genFreqEditor.setText(juce::String(gf,0),juce::dontSendNotification);
  genLevelEditor.setText(juce::String(gl,std::abs(gl-std::round(gl))<0.05?0:1)+" dB",juce::dontSendNotification);
  genOutputBox.setSelectedId(gm==1?2:(gm==2?3:1),juce::dontSendNotification);
  // WAV: nap lai file tu wavPath (sweep one-shot se reset khi bam Phat
  // qua setPinkEnabled, khong tu phat khi nap snapshot).
  genWavPath=gen.getProperty("wavPath","").toString();
  juce::String wavNote;
  if(gt==5){
   juce::File wf(genWavPath);
   juce::AudioFormatManager fm;fm.registerBasicFormats();
   std::unique_ptr<juce::AudioFormatReader> rd(
    wf.existsAsFile()?fm.createReaderFor(wf):nullptr);
   if(rd){juce::AudioBuffer<float> buf((int)rd->numChannels,
     (int)juce::jmin<juce::int64>(rd->lengthInSamples,48000*60));
    rd->read(&buf,0,buf.getNumSamples(),0,true,true);
    std::vector<float> mono((size_t)buf.getNumSamples());
    for(int i=0;i<buf.getNumSamples();++i){double sm=0;
     for(int ch=0;ch<buf.getNumChannels();++ch)sm+=buf.getSample(ch,i);
     mono[(size_t)i]=(float)(sm/juce::jmax(1,buf.getNumChannels()));}
    double dst=rateBox.getText().getDoubleValue();if(!std::isfinite(dst)||dst<=0)dst=48000;
    engine.setWav(mn::resampleAudio(mono,rd->sampleRate,dst),dst);
    wavNote=U("; đã nạp lại WAV ")+wf.getFileName();}
   else wavNote=U("; thiếu file WAV trong snapshot, nạp lại WAV trước khi phát");}
  {double rmsS=engine.generatorLevelDb(),crestS=engine.generatorTrimCrestDb();
   double peakCrestS=engine.crestDbForType(engine.generatorType());
   double trimS=mn::effectiveTrimDbForActualRmsCapped(rmsS,crestS,
     juce::jmax(engine.outputTrimDb(0),engine.outputTrimDb(1)),
     engine.generatorHoldOutputDb());
  genLabel.setText(U("Yêu cầu ")+juce::String(gl,1)
   +U(" dB • RMS thật ")+juce::String(rmsS,1)
   +U(" dBFS • peak ")+juce::String(rmsS+peakCrestS+trimS,1)
   +U(" • Trim hiệu dụng ")+juce::String(trimS,1)+" dB"
   +(engine.levelCappedByCrest()?U(" • kẹp crest: RMS tối đa ")+juce::String(-0.1-peakCrestS,1)+U(" dBFS"):juce::String())+wavNote,
   juce::dontSendNotification);}}
 // SPL.
 splMeter.weight=juce::jlimit(0,2,(int)spl.getProperty("weight",1));
 splMeter.fast=(bool)spl.getProperty("fast",true);
 splMeter.calOffset=juce::jlimit(-50.0,150.0,(double)spl.getProperty("calOffset",calOffsetCh[splChannel()]));calOffsetCh[splChannel()]=splMeter.calOffset;
 splWeightBox.setSelectedId(splMeter.weight+1,juce::dontSendNotification);
 splSpeedBox.setSelectedId(splMeter.fast?1:2,juce::dontSendNotification);
 calOffsetEditor.setText(juce::String(splMeter.calOffset,1),juce::dontSendNotification);
 setMode(juce::jlimit(0,2,(int)ui.getProperty("mode",0)));
 applySkin();refreshEngineCards();resized();repaint();updateButtons();
 note=U("đã khôi phục thiết bị/engine/tab/Generator/SPL/skin; Generator đang tắt")
     +((inOk&&outOk)?U(", bấm Chạy để đo"):U("; thiết bị trong snapshot chưa thấy, cắm lại rồi Làm mới/chọn I-O"));
 return true;}
void MainComponent::showManageConfigurations(){
 auto U=[](const char*t){return juce::String::fromUTF8(t);};
 auto fingerprintOf=[this](const mn::ConfigSnapshotStore::Document& d){
  juce::String s=juce::String(d.exists?1:0)+"/"+juce::String(d.corrupt?1:0)+"/"+d.error+"/"+juce::JSON::toString(d.root);
  for(int i=0;i<9;++i)s+="/"+juce::String(configValid[i]?1:0)+","+juce::String(configMode[i])+","+juce::String(configTf[i]?1:0)+","+configNames[i];
  return s;};
 mn::ConfigSnapshotStore store;auto doc=store.load();
 juce::String fingerprint=fingerprintOf(doc);
 juce::PopupMenu m;
 m.addSectionHeader(doc.corrupt
   ?(doc.error.contains(U("đã cứu"))
     ?U("Cấu hình cứu từng ô: ")+doc.error+U(" — ô hỏng để trống, lưu sẽ sao lưu file hỏng trước")
     :U("configs.json hỏng: ")+doc.error+U(" — chưa cứu được ô nào, lưu sẽ sao lưu file hỏng trước"))
   :U("Snapshot toàn bộ thiết bị/engine/tab/Generator/SPL/skin (9 ô)"));
 for(int i=0;i<9;++i){
  juce::String saved=mn::ConfigSnapshotStore::slotName(doc.root,i);
  bool has=saved.isNotEmpty();
  juce::String n=has?saved:(configNames[i].isNotEmpty()?configNames[i]:U("Cấu hình ")+juce::String(i+1));
  m.addItem(100+i,U("Nạp ")+n+(has?juce::String():configValid[i]?U(" (bản cũ: chỉ mode/TF)"):juce::String()),
            has||configValid[i]);
  m.addItem(200+i,U("Lưu snapshot vào ")+n,true);}
 m.addSeparator();
 m.addItem(209,U("Nạp cấu hình I-O cũ v0630 (NghiaRTA-cfg-*.txt)..."),true);
 m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&menuButtons[1]),
  [this,U,fingerprint,fingerprintOf](int id){
   if(!((id>=100&&id<=108)||(id>=200&&id<=209)))return;
   mn::ConfigSnapshotStore store;
   auto currentDoc=store.load();
   if(fingerprintOf(currentDoc)!=fingerprint){
    result.setText(U("Cấu hình đã đổi, hãy mở lại menu"),juce::dontSendNotification);return;}
   if(id==209){
    // Nap cfg I-O v0630 de len snapshot hien tai: chi doi device/Cal
    // qua importLegacyCfgV0630, applyConfigSnapshot dong backend +
    // tat Generator, KHONG tu Chay/phat. Loi truoc apply thi giu
    // nguyen trang thai dang chay.
    dataChooser=std::make_shared<juce::FileChooser>(
     U("Chọn cấu hình I-O cũ v0630"),
     juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
     "NghiaRTA-cfg-*.txt");
    dataChooser->launchAsync(juce::FileBrowserComponent::openMode
     |juce::FileBrowserComponent::canSelectFiles,
     [this,U,chooser=dataChooser](const juce::FileChooser&fc){
      auto file=fc.getResult();(void)chooser;
      if(file==juce::File())return; // huy chon: giu nguyen
      auto fail=[this,U](const juce::String&msg){
       result.setText(msg+U(" — giữ nguyên trạng thái, không nạp cfg cũ"),
        juce::dontSendNotification);};
      if(!file.existsAsFile()){fail(U("File cfg cũ không còn tồn tại"));return;}
      if(!file.getFileName().startsWithIgnoreCase("NghiaRTA-cfg-")
         ||!file.hasFileExtension("txt")){
       fail(U("Chỉ nạp file NghiaRTA-cfg-*.txt của bản v0630"));return;}
      if(file.getSize()<=0||file.getSize()>1048576){
       fail(U("File cfg cũ rỗng hoặc quá lớn (giới hạn 1 MB)"));return;}
      juce::String cfgText=file.loadFileAsString();
      if(cfgText.trim().isEmpty()){fail(U("File cfg cũ không đọc được nội dung"));return;}
      // File khong co khoa I-O nao nhan dien duoc thi import se tra
      // nguyen snapshot nen; chan truoc de khong dong engine vo ich.
      juce::StringArray cfgKeys;
      for(auto line:juce::StringArray::fromLines(cfgText)){
       auto t=line.trim();
       if(t.isNotEmpty()&&(int)t[0]==0xFEFF)t=t.substring(1).trim();
       int eq=t.indexOfChar('=');
       if(eq>0)cfgKeys.addIfNotAlreadyThere(t.substring(0,eq).trim());}
      static const char* known[]={"In","InWinMMIdx","InWasapi","InWasapiId",
       "Out","OutWinMMIdx","OutWasapi","OutWasapiId","Driver","Friendly",
       "Cal","AsioDriver","AsioClsid",
       "In1Cal","In2Cal","In3Cal","In4Cal","In5Cal","In6Cal","In7Cal","In8Cal"};
      bool anyKnown=false;
      for(auto k:known)if(cfgKeys.contains(k)){anyKnown=true;break;}
      if(!anyKnown){fail(U("File không có trường I-O v0630 nào nhận diện được"));return;}
      int splCh=splChannel();
      bool cfgHasSplCal=cfgKeys.contains("Cal")
       ||cfgKeys.contains("In"+juce::String(splCh+1)+"Cal");
      auto base=captureConfigSnapshot();
      juce::var imported;juce::String importError;
      if(!mn::ConfigSnapshotStore::importLegacyCfgV0630(
           base,cfgText,imported,&importError)){
       fail(importError.isNotEmpty()?importError
        :U("Không nạp được cấu hình I-O cũ v0630"));return;}
      auto baseDev=base.getProperty("device",juce::var());
      auto dev=imported.getProperty("device",juce::var());
      if(juce::JSON::toString(dev)==juce::JSON::toString(baseDev)){
       result.setText(U("Cfg cũ ")+file.getFileName()
        +U(" không đổi thiết bị/Cal so với hiện tại — giữ nguyên trạng thái, không đóng engine"),
        juce::dontSendNotification);return;}
      // Cal legacy phai thang spl.calOffset cu trong snapshot nen,
      // neu khong apply se ghi de calOffsetCh[kenh SPL] bang gia tri cu.
      if(cfgHasSplCal){
       auto spl=imported.getProperty("spl",juce::var());
       if(auto* splObj=spl.getDynamicObject())
        splObj->setProperty("calOffset",
         (double)dev.getProperty("calOffsetCh"+juce::String(splCh),0.0));}
      juce::String inId=dev.getProperty("inputId","").toString();
      juce::String outId=dev.getProperty("outputId","").toString();
      bool snapIncomplete=(bool)dev.getProperty("ioIncomplete",false);
      juce::String note;
      if(!applyConfigSnapshot(imported,note)){
       fail(note.isNotEmpty()?note:U("Không áp được cấu hình I-O cũ v0630"));return;}
      bool settingsOk=saveSettings();
      auto selectedId=[this](juce::ComboBox&box){
       int i=box.getSelectedId()-1;
       return i>=0&&i<(int)devices.size()?devices[(size_t)i].id:juce::String();};
      bool inOk=inId.isNotEmpty()&&selectedId(inputBox)==inId;
      bool outOk=outId.isNotEmpty()&&selectedId(outputBox)==outId;
      int backendId=0;bool backendOk=validBackendIdValue(dev.getProperty("backend",juce::var()),backendId);
      juce::String backendName=!backendOk?juce::String::fromUTF8("Unknown (chưa rõ đường)")
       :(backendId==1?"Wave/WinMM"
       :(backendId==2?"WASAPI Shared":(backendId==3?"WASAPI Exclusive":"ASIO")));
      juce::String calText;
      for(int i=0;i<8;++i)
       calText+=juce::String(i?"/":"")+juce::String(calOffsetCh[i],1);
      juce::String msg=U("Đã nạp cfg cũ ")+file.getFileName()
       +U(": ")+backendName
       +U(", thu ")+(friendlyInName.isNotEmpty()?friendlyInName:inId)
       +U(", phát ")+(friendlyOutName.isNotEmpty()?friendlyOutName:outId)
       +U("; Cal In1–In8 ")+calText+U(" dB");
      if(snapIncomplete||ioIncompleteDeclared)
       msg+=U("; I-O CHƯA ĐỦ (incomplete), chọn lại thiết bị trong I-O Config");
      if(inId.isEmpty())msg+=U("; thiếu id thu trong cfg");
      else if(!inOk)msg+=U("; id thu vắng trên máy này: ")+inId;
      if(outId.isEmpty())msg+=U("; thiếu id phát trong cfg");
      else if(!outOk)msg+=U("; id phát vắng trên máy này: ")+outId;
      msg+=U("; Generator đang tắt, không tự Chạy/phát — kiểm I-O rồi bấm Chạy");
      if(!settingsOk)msg+=U(" — không lưu được settings");
      result.setText(msg,juce::dontSendNotification);});
    return;}
   if(id>=200){int i=id-200;
    juce::String name=mn::ConfigSnapshotStore::slotName(currentDoc.root,i);
    if(name.isEmpty())name=configNames[i].isNotEmpty()?configNames[i]:U("Cấu hình ")+juce::String(i+1);
    juce::String error;
    if(store.saveSlot(i,name,captureConfigSnapshot(),&error)){
     configSession.restore(store,mn::resolveConfigSnapshotPath(
      store.file().getParentDirectory().getFullPathName(),
      store.file().getFileName())); // phien dang dung = file moi luu
     configValid[i]=true;configMode[i]=mode;configTf[i]=tfView;configNames[i]=name;
     bool settingsOk=saveSettings();
     result.setText((settingsOk?U("Đã lưu snapshot toàn bộ ")+name+U(" (thiết bị/engine/tab/Generator/SPL/skin)"):U("Đã lưu snapshot ")+name+U(" nhưng không lưu được settings"))
      +(currentDoc.corrupt?U(" — file cấu hình cũ hỏng đã sao lưu configs.corrupt*.json; ")+currentDoc.error:juce::String()),juce::dontSendNotification);}
    else result.setText(U("Không lưu được snapshot: ")+error,juce::dontSendNotification);}
   else if(id>=100){int i=id-100;auto& d=currentDoc;
    auto snap=mn::ConfigSnapshotStore::slotSnapshot(d.root,i);
    // CI277 config-snapshot: khoi phuc tu file loi giu nguyen cau
    // hinh dang dung. Duong dan tuong doi neo thu muc du an, ten
    // file giu nguyen. Ngoai le duy nhat: o da cuu tung phan
    // (doc.corrupt kem snapshot o hop le) van nap duoc o cuu do.
    const auto configPath=mn::resolveConfigSnapshotPath(
     store.file().getParentDirectory().getFullPathName(),
     store.file().getFileName());
    const bool restored=configSession.restore(store,configPath);
    const int restoreAction=configRestoreAction(
     restored,d.corrupt,snap.isObject(),configValid[i]);
    if(restoreAction==0){
     result.setText(U("configs.json lỗi: ")+d.error
      +U(" — giữ nguyên cấu hình hiện tại, không nạp"),
      juce::dontSendNotification);return;}
    if(restoreAction==1){juce::String note;
     if(applyConfigSnapshot(snap,note)){
      if(!restored){configSession.current=d.root;
       configSession.path=configPath;} // o cuu: ghi nhan dang dung
      configNames[i]=mn::ConfigSnapshotStore::slotName(d.root,i);
      configValid[i]=true;configMode[i]=mode;configTf[i]=tfView;bool settingsOk=saveSettings();
      result.setText(U("Đã nạp ")+configNames[i]+U(": ")+note+(settingsOk?juce::String():U(" — không lưu được settings"))
       +(d.corrupt?U(" — ")+d.error:juce::String()),juce::dontSendNotification);}
     else result.setText(note.isNotEmpty()?note:U("Không nạp được snapshot"),juce::dontSendNotification);}
    else if(restoreAction==2){tfView=configTf[i];setMode(configMode[i]);resized();repaint();bool settingsOk=saveSettings();
     result.setText(U("Đã nạp bản cũ (chỉ mode/TF), lưu snapshot để đủ toàn bộ")+(settingsOk?juce::String():U(" — không lưu được settings")),juce::dontSendNotification);}
    else result.setText(U("Ô cấu hình trống"),juce::dontSendNotification);}});}
static void launchSuiteConfig(juce::Component*parent,const juce::String&title,
 std::vector<SuiteConfigDialog::Row> rows){
 auto*dlg=new SuiteConfigDialog(std::move(rows));
 juce::DialogWindow::LaunchOptions o;o.content.setOwned(dlg);o.dialogTitle=title;
 o.dialogBackgroundColour=juce::Colour(0xff202326);o.escapeKeyTriggersCloseButton=true;
 o.useNativeTitleBar=true;o.resizable=false;o.componentToCentreAround=parent;o.launchAsync();}
void MainComponent::showMeasurementConfig(){
 auto U=[](const char*t){return juce::String::fromUTF8(t);};
 launchSuiteConfig(this,"Measurement Config",{
  {U("Spectrum Averaging Depth"),{"-1","1","2","4","8","16","32","64"},specAvgBox.getSelectedId(),
   [this](int id){specAvgBox.setSelectedId(id);}},
  {U("TF Averaging Depth"),{"0","1","2","4","6","8","16","32","64"},tfAvgBox.getSelectedId(),
   [this](int id){tfAvgBox.setSelectedId(id);}},
  {U("Độ mịn Oct"),{"1/48 Oct","1/24 Oct","1/12 Oct","1/6 Oct","1/3 Oct"},octBox.getSelectedId(),
   [this](int id){octBox.setSelectedId(id);}},
  {U("FFT"),{"4096","8192","16384","32768"},fftBox.getSelectedId(),
   [this](int id){fftBox.setSelectedId(id);}}});}
void MainComponent::showSplConfig(){
 auto U=[](const char*t){return juce::String::fromUTF8(t);};
 launchSuiteConfig(this,"SPL Config",{
  {U("Trọng số"),{"Z","A","C"},splWeightBox.getSelectedId(),
   [this](int id){splWeightBox.setSelectedId(id);}},
  {U("Tốc độ"),{"Fast","Slow"},splSpeedBox.getSelectedId(),
   [this](int id){splSpeedBox.setSelectedId(id);}},
  {U("Hiển thị"),{"SPL Mode",U("Real Time")},mode==2?1:2,
   [this](int id){setMode(id==1?2:0);resized();repaint();}}});}
void MainComponent::showCommandBarConfig(){
 auto U=[](const char*t){return juce::String::fromUTF8(t);};
 launchSuiteConfig(this,"Command Bar Config",{
  {"Command Bar",{U("Hiện"),U("Ẩn")},showCommand?1:2,
   [this](int id){showCommand=id==1;resized();repaint();saveSettings();}},
  {"Data Bar",{U("Hiện"),U("Ẩn")},showData?1:2,
   [this](int id){showData=id==1;resized();repaint();saveSettings();}},
  {"Ctrl Bar",{U("Hiện"),U("Ẩn")},showCtrl?1:2,
   [this](int id){showCtrl=id==1;resized();repaint();saveSettings();}},
  {"Tab Bar",{U("Hiện"),U("Ẩn")},showTab?1:2,
   [this](int id){showTab=id==1;resized();repaint();saveSettings();}}});}
int MainComponent::splChannel() const{
 int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
 if(engine.inputIsMono())return 0; // mono chi co kenh trai that
 return juce::jlimit(0,7,engine.tfSettings[i].specChan);}
juce::String MainComponent::splDeviceKey(int ch) const{
 // Khoa thiet bi dang mo that: backend|inputId|rate|kenh.
 if(!engine.isOpen())return {};
 auto&c=engine.openConfig();
 return juce::String((int)c.input.backend)+"|"+c.input.id+"|"
  +juce::String(c.sampleRate)+"|"+juce::String(ch);}
juce::String MainComponent::splCalLabel() const{
 int ch=splChannel();
 // Doi thiet bi/backend/rate thi khoa khac -> tu bo calibrated.
 // Gain ngoai app khong doc duoc: doi gain mic phai hieu chuan lai.
 // No OSHA/NIOSH: chua co dose/TWA, khong dung cho an toan lao dong.
 juce::String warn=splCalLoadWarning.isNotEmpty()?juce::String::fromUTF8(" — ")+splCalLoadWarning:juce::String();
 if(splCalState.calibratedFor(ch,splDeviceKey(ch)))
  return juce::String::fromUTF8(" (đã hiệu chuẩn calibrator ")+juce::String(splCalState.targetDb[ch],0)
   +juce::String::fromUTF8(" dB, Kênh ")+juce::String(ch+1)
   +juce::String::fromUTF8("; giữ nguyên gain mic, đổi gain phải hiệu chuẩn lại; chưa OSHA/NIOSH dose/TWA)")+warn;
 return juce::String::fromUTF8(" (tương đối dBFS+Cal Offset, chưa calibrator đúng thiết bị Kênh ")+juce::String(ch+1)
  +juce::String::fromUTF8("; chưa OSHA/NIOSH dose/TWA)")+warn;}
void MainComponent::showAmplitudeCalibration(){
 int ch=splChannel();
 // Khoa engine+kenh+thiet bi luc mo wizard (keyAtOpen): doi engine/kenh/
 // thiet bi giua chung hoac sau khi do xong thi mau bi xoa va Ap dung bi
 // chan, khong luu offset cua thiet bi cu gan cho thiet bi moi.
 int sel=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
 juce::String keyAtOpen=splDeviceKey(ch);
 auto lockOk=[this,sel,ch,keyAtOpen]{
  return keyAtOpen.isNotEmpty()&&engine.meters().running.load()
   &&juce::jlimit(0,3,tfSelBox.getSelectedId()-1)==sel
   &&engine.tfSettings[sel].specChan==ch
   &&mn::calApplyAllowed(keyAtOpen,splDeviceKey(ch),ch,ch);};
 bool wizardOpened=mn::showSplCalibratorWizard(this,ch,
  [this,sel,ch,lockOk]{
   mn::CalSample s;
   if(!lockOk()||!specFrames[sel].valid)return s;
   auto&fr=specFrames[sel];
   s.rmsDbfs=fr.rmsDbfs;s.peakDbfs=fr.peakDbfs;
   s.band1kDb=fr.band1kDb;s.dominantHz=fr.dominantHz;return s;},
  [this,ch,keyAtOpen,lockOk](double offset,double target,int channel)->bool{
   // Kiem lai khoa ngay luc luu: keyAtOpen phai con dung nguyen.
   if(!lockOk()||!mn::calApplyAllowed(keyAtOpen,splDeviceKey(channel),ch,channel)
      ||(target!=94.0&&target!=114.0)||!std::isfinite(offset)
      ||offset<-50.0||offset>150.0){
    result.setText(juce::String::fromUTF8("KHÔNG LƯU hiệu chuẩn SPL: thiết bị/kênh đã đổi sau khi đo. Khai đúng thiết bị/kênh, bấm Chạy rồi đo lại. ")
     +juce::String::fromUTF8(mn::splGainWarning()),juce::dontSendNotification);
    return false;}
   calOffsetCh[channel]=offset;
   splCalState.calibrated[channel]=true;
   splCalState.targetDb[channel]=target;
   splCalState.offsetDb[channel]=offset;
   splCalState.dateIso[channel]=juce::Time::getCurrentTime().toISO8601(true);
   splCalState.deviceKey[channel]=keyAtOpen; // khoa luc do, khong phai luc luu
   if(!splCalState.save(mn::SplCalState::defaultFile())){
    splCalState.calibrated[channel]=false;
    result.setText(juce::String::fromUTF8("KHÔNG LƯU được hiệu chuẩn SPL xuống đĩa; chưa coi là đã hiệu chuẩn."),juce::dontSendNotification);
    cursorLabel.setText(result.getText(),juce::dontSendNotification);return false;}
   {juce::String splErr;splCalState.load(mn::SplCalState::defaultFile(),&splErr);
    splCalLoadWarning=splCalWarningFor(splCalState,splErr);} // hieu chuan lai xong: canh bao cu het stale, kenh khac con partial van bao
   if(channel==splChannel()){splMeter.calOffset=offset;
    calOffsetEditor.setText(juce::String(offset,1),juce::dontSendNotification);}
   result.setText(juce::String::fromUTF8("Đã hiệu chuẩn SPL Kênh ")+juce::String(channel+1)
    +juce::String::fromUTF8(" bằng calibrator ")+juce::String(target,0)
    +juce::String::fromUTF8(" dB: Cal Offset ")+juce::String(offset,2)
    +juce::String::fromUTF8(" dB. ")+juce::String::fromUTF8(mn::splGainWarning())
    +(splCalLoadWarning.isNotEmpty()?juce::String::fromUTF8(" ")+splCalLoadWarning:juce::String()),
    juce::dontSendNotification);
   saveSettings();repaint();return true;},
  lockOk);
 if(!wizardOpened)result.setText(juce::String::fromUTF8("Không mở được wizard hiệu chuẩn SPL: kênh ngoài In1–In8 hoặc thiếu khóa thiết bị/kênh; chưa lưu offset nào."),juce::dontSendNotification);}
void MainComponent::styleGraphCombos(){
 // RTA/Spectrograph dropdown nho khong hop nhu Suite; Oct co hop toi nho.
 for(auto&b:specFrameBox){
  b.setColour(juce::ComboBox::backgroundColourId,juce::Colours::transparentBlack);
  b.setColour(juce::ComboBox::outlineColourId,juce::Colours::transparentBlack);
  b.setColour(juce::ComboBox::textColourId,juce::Colours::white);
  b.setColour(juce::ComboBox::arrowColourId,juce::Colours::white);}
 for(auto* b:{&octBox,&tfOctBox,&tfPhaseOctBox}){
  b->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff202326));
  b->setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff9aa3ab));
  b->setColour(juce::ComboBox::textColourId,juce::Colours::white);
  b->setColour(juce::ComboBox::arrowColourId,juce::Colours::white);}}
bool MainComponent::keyPressed(const juce::KeyPress&k,juce::Component*origin){
 // Phim tat chuan Suite cho chuc nang da co; khong cuop phim khi dang go chu.
 // Rieng Ctrl+Tab/Ctrl+so/Ctrl+W chon tab: xu ly truoc guard TextEditor,
 // focus dang o o nhap van chuyen tab duoc (khong chen ky tu nao).
 auto mods=k.getModifiers(); int code=k.getKeyCode();
 if(mods.isCtrlDown()&&(code==juce::KeyPress::tabKey||code=='W'
    ||(code>='1'&&code<='9'))){
  if(code==juce::KeyPress::tabKey){
   const int count=(int)tabs.size();
   if(count>0){const int step=mods.isShiftDown()?-1:1;
    selectTabFromUi(((activeTab+step)%count+count)%count);}
   return true;}
  if(code=='W'){if(tabs.size()>1)handleMenuId(310);return true;}
  selectTabFromUi(code-'1');return true;}
 if(dynamic_cast<juce::TextEditor*>(origin)!=nullptr) return false;
 auto plain=[&]{return !mods.isCtrlDown()&&!mods.isAltDown()&&!mods.isCommandDown();};
 // Ctrl+Tab/Ctrl+so/Ctrl+W da xu ly o dau ham (truoc guard TextEditor);
 // selectTabFromUi repaint the engine + thanh tab ngay.
 if(code==juce::KeyPress::F1Key){showMenu(6);return true;}
 if(code==juce::KeyPress::F2Key){renameTrace(captureIdxBox.getSelectedId()-1);return true;}
 if(code==juce::KeyPress::deleteKey){confirmDeleteTrace(captureIdxBox.getSelectedId()-1);return true;}
 if(mods.isCtrlDown()&&code=='O'){importCsvButton.triggerClick();return true;}
 if(mods.isCtrlDown()&&mods.isShiftDown()&&code=='E'){showSplConfig();return true;}
 if(mods.isCtrlDown()&&code=='E'){exportTraces(false);return true;}
 if(mods.isCtrlDown()&&code=='D'){copyTrace(captureIdxBox.getSelectedId()-1);return true;}
 if(mods.isCtrlDown()&&mods.isShiftDown()&&code=='S'){saveSessionSzs();return true;} // v0630 Ctrl+Shift+S luu phien .szs
 if(mods.isCtrlDown()&&mods.isShiftDown()&&code=='V'){
  auto aw=std::make_shared<juce::AlertWindow>(juce::String::fromUTF8("Nhập vùng Hz"),juce::String::fromUTF8("Nhập đầu-cuối (vd 100-600)"),juce::AlertWindow::NoIcon);
  aw->addTextEditor("hz","100-600");aw->addButton("OK",1,juce::KeyPress(juce::KeyPress::returnKey));
  aw->addButton(juce::String::fromUTF8("Hủy"),0,juce::KeyPress(juce::KeyPress::escapeKey));
  aw->enterModalState(true,juce::ModalCallbackFunction::create([this,aw](int r){
   if(r!=1)return;
   double lo=0,hi=0;
   if(!parseRegionHzText(aw->getTextEditorContents("hz"),lo,hi)){
    cursorLabel.setText(juce::String::fromUTF8("Vùng Hz không hợp lệ: nhập dạng 100-600, cần 10≤đầu<cuối≤40000"),juce::dontSendNotification);}
   else{selHzLo=lo;selHzHi=hi;
    if(tfView)computeRegionStats();else computeSpectrumRegionStats();}}),false);
  return true;}
 if(mods.isCtrlDown()&&code=='C'){if(selHzHi>selHzLo&&selHzLo>0){juce::SystemClipboard::copyTextToClipboard(cursorLabel.getText());return true;}copyTrace(captureIdxBox.getSelectedId()-1);return true;}
 if(code==juce::KeyPress::escapeKey){lockedCursor=false;selHzLo=selHzHi=0;repaint();return true;} // Esc xoa khoa cursor + vung chon
 if(code==juce::KeyPress::returnKey){int idx=captureIdxBox.getSelectedId()-1;
   if(idx>=0&&idx<(int)capture.histMeta.size())result.setText(capture.histMeta[(size_t)idx],juce::dontSendNotification);
   return true;}
 if(mods.isCtrlDown()&&(code=='S'||code=='T')){
   if(code=='S')showNewSpectrum(false);
   else showNewTf(mods.isShiftDown());
   return true;}
 if(mods.isCtrlDown()&&code==juce::KeyPress::upKey){commandBar.buttons[7].triggerClick();return true;}
 if(mods.isCtrlDown()&&code==juce::KeyPress::downKey){commandBar.buttons[8].triggerClick();return true;}
 if(mods.isCtrlDown()&&code=='Y'){commandBar.buttons[6].triggerClick();return true;}
 if(mods.isAltDown()&&(code=='A'||code=='O')){showIoConfig();return true;} // Alt+O I-O nhu PowerShell
 if(mods.isAltDown()&&code>='1'&&code<='5'){ // Alt+1..5 zoom Hz preset
  static const double ranges[5][2]={{20,20000},{20,200},{100,1000},{1000,10000},{5000,20000}};
  fMin=ranges[code-'1'][0];fMax=ranges[code-'1'][1];repaint();return true;}
 if(mods.isAltDown()&&code=='G'){showMeasurementConfig();return true;}
 if(mods.isAltDown()&&code=='N'){showCtrl=true;resized();genBox.grabKeyboardFocus();return true;}
 if(mods.isCtrlDown()&&mods.isShiftDown()&&code=='X'){persistedLightSkin=!skinToPersist();lightSkin=forcedSkinOverride>=0?forcedSkinOverride==1:persistedLightSkin;applySkin();saveSettings();return true;}
 if(mods.isCtrlDown()&&code=='X'){lockedCursor=false;repaint();return true;}
 if(mods.isCtrlDown()&&code=='P'){if(!lastFrame.centerHz.empty()){size_t bi=0;for(size_t i=1;i<lastFrame.bandDb.size();++i)if(lastFrame.bandDb[i]>lastFrame.bandDb[bi])bi=i;lockedHz=lastFrame.centerHz[bi];lockedCursor=true;repaint();}return true;}
 if(mods.isAltDown()&&code=='P'){autoPeqButton.triggerClick();return true;}
 if(mods.isAltDown()&&code=='M'){subMapButton.triggerClick();return true;}
 if(mods.isAltDown()&&code=='X'){giaoThoaButton.triggerClick();return true;}
 if(mods.isAltDown()&&code=='H'){setMode(2);return true;}
 if(mods.isAltDown()&&(code=='S'||code=='T'||code=='I')){showGraphSettings();return true;}
 if(mods.isCtrlDown()&&(code=='='||code=='+')){double c=std::sqrt(fMin*fMax);fMin=juce::jmax(10.0,c/ std::sqrt(fMax/fMin)*0.7);fMax=juce::jmin(40000.0,c*std::sqrt(fMax/fMin)*0.7);if(fMax<=fMin*2)fMax=juce::jmin(40000.0,fMin*2+1);repaint();return true;}
 if(mods.isCtrlDown()&&code=='-'){double c=std::sqrt(fMin*fMax);double r=std::sqrt(fMax/fMin)/0.7;fMin=juce::jmax(10.0,c/r);fMax=juce::jmin(40000.0,c*r);repaint();return true;}
 if(!plain())return false;
 {juce::juce_wchar ch=k.getTextCharacter();
  if(ch>='1'&&ch<='9'){applyPreset(ch-'1',mods.isShiftDown());return true;}
  if(mods.isShiftDown()&&juce::String("!@#$%^&*(").containsChar(ch)){applyPreset(juce::String("!@#$%^&*(").indexOfChar(ch),true);return true;}}
 if(code=='='||code=='+'){double span=juce::jmax(6.0,(dbTop-dbBottom)*0.8),c=(dbTop+dbBottom)/2;dbTop=juce::jmin(30.0,c+span/2);dbBottom=dbTop-span;if(dbBottom<-140){dbBottom=-140;dbTop=dbBottom+span;}if(dbTop<-60){dbTop=-60;dbBottom=dbTop-span;}dbBottom=juce::jlimit(-140.0,dbTop-6.0,dbBottom);repaint();return true;}
 if(code=='-'){double span=juce::jmin(170.0,(dbTop-dbBottom)/0.8),c=(dbTop+dbBottom)/2;dbTop=juce::jmin(30.0,c+span/2);dbBottom=dbTop-span;if(dbBottom<-140){dbBottom=-140;dbTop=dbBottom+span;}if(dbTop<-60){dbTop=-60;dbBottom=dbTop-span;}dbBottom=juce::jlimit(-140.0,dbTop-6.0,dbBottom);repaint();return true;}
 if(code==juce::KeyPress::leftKey||code==juce::KeyPress::rightKey){
   double f=code==juce::KeyPress::leftKey?0.85:1.18;
   if(fMin*f>=10&&fMax*f<=40000){fMin*=f;fMax*=f;}repaint();return true;}
 if(code==juce::KeyPress::upKey||code==juce::KeyPress::downKey){
   double d=code==juce::KeyPress::upKey?3:-3;d=juce::jlimit(-140.0-dbBottom,30.0-dbTop,d);dbTop+=d;dbBottom+=d;repaint();return true;}
 if(code==juce::KeyPress::spaceKey||code=='C'){
   if(code==juce::KeyPress::spaceKey
      &&dynamic_cast<juce::ComboBox*>(origin)!=nullptr)return false;
   const int act=captureKeyAction(code,mods.isShiftDown(),tfView);
   if(act>=3)captureAllButton.triggerClick();
   else if(act>=1)captureTFButton.triggerClick();
   return act!=0;}
 switch(code){
  case 'B':commandBar.buttons[0].triggerClick();return true;
  case 'O':commandBar.buttons[9].triggerClick();return true;
  case 'A':showTab=!showTab;resized();repaint();return true;
  case 'U':showCommand=!showCommand;resized();repaint();return true;
  case 'S':commandBar.buttons[4].triggerClick();return true;
  case 'R':setMode(0);commandBar.buttons[4].triggerClick();return true;
  case 'I':setMode(1);return true;
  case 'P':peakHoldButton.triggerClick();return true;
  case 'T':commandBar.buttons[5].triggerClick();return true;
  case 'V':commandBar.buttons[3].triggerClick();return true;
  case 'L':findDelayButton.triggerClick();return true;
  case 'G':pinkButton.triggerClick();return true;
  case 'Y':{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);traceDbOffset[i]=0;repaint();}return true;
  case 'E':if(mods.isShiftDown()){showMeters=!showMeters;repaint();}
           else{showCtrl=true;resized();splLabel.grabKeyboardFocus();}return true;
  case 'K':readoutSpl=!readoutSpl;return true;
  case 'H':{int idx=captureIdxBox.getSelectedId()-1;
   if(capture.toggleVisible(idx)){rebuildTraceList();saveSettings();repaint();}}return true;
  default:return false;}
}
void MainComponent::refreshDevices(){
 // Dang chay thi khong liet ke lai: listAllDevices probe tung driver
 // ASIO, co the da driver dang mo (UMC). Giu danh sach hien tai den khi Dung.
 if(deviceListGate(engine.meters().running.load(),
    backendBox.getSelectedId())==0)return; // dang chay cam probe ASIO
 if(engine.isOpen())engine.close(); // mo nhung da dung: dong backend cu truoc khi liet ke lai
 // Giu lua chon theo id qua lam moi/rut-cam; khong nhay sang thiet bi khac.
 juce::String prevInId,prevOutId,prevInName,prevOutName; int prevBackend=-1;
 {int pi=inputBox.getSelectedId()-1,po=outputBox.getSelectedId()-1;
  if(pi>=0&&pi<(int)devices.size()){prevInId=devices[(size_t)pi].id;prevInName=devices[(size_t)pi].name;prevBackend=(int)devices[(size_t)pi].backend;}
  if(po>=0&&po<(int)devices.size()){prevOutId=devices[(size_t)po].id;prevOutName=devices[(size_t)po].name;
   if(prevBackend<0)prevBackend=(int)devices[(size_t)po].backend;}}
 devices=engine.listAllDevices(); inputBox.clear(juce::dontSendNotification); outputBox.clear(juce::dontSendNotification);
 if(deviceListGate(false,backendBox.getSelectedId())==1){
  // Backend Unknown/ngoai mien tu load: khong liet ke/map sang WinMM/ASIO.
  inputBox.addItem(juce::String::fromUTF8("Chưa rõ đường âm thanh (Unknown)"),999);
  outputBox.addItem(juce::String::fromUTF8("Chưa rõ đường âm thanh (Unknown)"),999);
  inputBox.setSelectedId(999,juce::dontSendNotification);
  outputBox.setSelectedId(999,juce::dontSendNotification);
  status.setText(juce::String::fromUTF8("Đường âm thanh Unknown — chọn ASIO/WASAPI/Wave trong I-O, chưa tự đổi backend"),juce::dontSendNotification);
  result.setText(status.getText(),juce::dontSendNotification);return;}
 auto wanted=(mn::BackendKind)(backendBox.getSelectedId()-1);
 auto lockedBackend=wanted; bool ioFellBack=false; int fbIn=-1,fbOut=-1;
 juce::String lockedInId=prevInId.isNotEmpty()?prevInId:persistedInputId;
 juce::String lockedOutId=prevOutId.isNotEmpty()?prevOutId:persistedOutputId;
 // Khoa chi khi cap khoa van ghep duoc. ASIO mat: fallback uu tien
 // Exclusive->Shared->Wave, chi doi LUA CHON + tick Use, khong tu mo/phat.
 if(!ioIncompleteDeclared){
  bool prevValid=mn::lockedPairStillPairable(devices,wanted,lockedInId,lockedOutId);
  if(!prevValid&&mn::resolveIoDefaultBackend(devices,backendChoiceLocked,
      wanted,lockedInId,lockedOutId,wanted,fbIn,fbOut,ioFellBack)){
   backendBox.setSelectedId((int)wanted+1,juce::dontSendNotification);
   if(ioFellBack&&fbIn>=0&&fbOut>=0){
    backendChoiceLocked=false; // cap khoa da mat, khoa cu het hieu luc
    persistedInputId=devices[(size_t)fbIn].id;
    persistedOutputId=devices[(size_t)fbOut].id;
    ioInTicked=true;ioOutTicked=true; // tick Use dong bo Input/Output
    prevInId={};prevOutId={};
    if(engine.meters().running.load())engine.stop(); // dung cu, khong phat cap moi
   }}}
 for(size_t i=0;i<devices.size();++i){auto&d=devices[i]; if(d.backend!=wanted) continue;
  if(d.inputChannels>0) inputBox.addItem(d.name+" ("+juce::String(d.inputChannels)+juce::String::fromUTF8(" vào)"),(int)i+1);
  if(outputPortReady((int)d.backend+1,d.outputChannels))
   outputBox.addItem(d.name+" ("+juce::String(d.outputChannels)+" ra)",(int)i+1);}
 tfDeviceBox.clear(juce::dontSendNotification); tfDeviceBox.addItem(juce::String::fromUTF8("Thiết bị chung"),1); tfDeviceBox.setSelectedId(1,juce::dontSendNotification);
 auto selectId=[this,wanted](juce::ComboBox&box,const juce::String&id,bool input){
  for(size_t i=0;i<devices.size();++i)if(devices[i].id==id&&devices[i].backend==wanted
   &&(input?devices[i].inputChannels>0:devices[i].outputChannels>0)){
   box.setSelectedId((int)i+1,juce::dontSendNotification);return true;}
  return false;};
 // Lua chon tay da luu (persisted) la nguon dung khi prev rong sau rut
 // USB: cam lai ve dung thiet bi, mat thi bao mat chu khong nhay cap khac.
 juce::String wantInId=ioFellBack&&fbIn>=0?devices[(size_t)fbIn].id
  :(prevInId.isNotEmpty()?prevInId
  :(backendChoiceLocked?persistedInputId:juce::String()));
 juce::String wantOutId=ioFellBack&&fbOut>=0?devices[(size_t)fbOut].id
  :(prevOutId.isNotEmpty()?prevOutId
  :(backendChoiceLocked?persistedOutputId:juce::String()));
 bool inOk=wantInId.isNotEmpty()&&selectId(inputBox,wantInId,true);
 bool outOk=wantOutId.isNotEmpty()&&selectId(outputBox,wantOutId,false);
 // Doi backend chu dong khong phai mat thiet bi: bo chon cu, chon cap mac dinh.
 if(prevBackend>=0&&prevBackend!=(int)wanted&&!backendChoiceLocked){
  prevInId={};prevOutId={};wantInId={};wantOutId={};}
 bool hadPrev=wantInId.isNotEmpty()||wantOutId.isNotEmpty();
 juce::String lostInName=prevInName.isNotEmpty()?prevInName:wantInId;
 juce::String lostOutName=prevOutName.isNotEmpty()?prevOutName:wantOutId;
 juce::String lostMsg;
 if(ioFellBack&&fbIn>=0&&fbOut>=0)
  lostMsg=mn::backendName(lockedBackend)
   +juce::String::fromUTF8(" đã mất/không ghép được cặp — đã chuyển chọn sang ")
   +mn::backendName(wanted)+": "+devices[(size_t)fbIn].name
   +juce::String::fromUTF8(" (chưa tự mở/phát; kiểm tra rồi bấm Chạy)");
 else if(hadPrev&&(!inOk||!outOk))
  lostMsg=juce::String::fromUTF8("Thiết bị đã mất/rút: ")
   +(!inOk&&wantInId.isNotEmpty()?lostInName+juce::String::fromUTF8(" (thu) "):juce::String())
   +(!outOk&&wantOutId.isNotEmpty()?lostOutName+juce::String::fromUTF8(" (phát)"):juce::String())
   +juce::String::fromUTF8(" — cắm lại rồi bấm Làm mới, chọn lại I-O, bấm Chạy");
 bool manualLost=!ioFellBack&&backendChoiceLocked&&hadPrev
  &&((wantInId.isNotEmpty()&&!inOk)||(wantOutId.isNotEmpty()&&!outOk));
 if(manualLost){
  // Chon tay bi mat/rut: giu trang thai mat, KHONG tu dien cap/backend khac.
  if(!inOk)inputBox.setSelectedId(0,juce::dontSendNotification);
  if(!outOk)outputBox.setSelectedId(0,juce::dontSendNotification);
 }else if(hadPrev&&(!inOk||!outOk)&&!backendChoiceLocked){
  if(!inOk)inputBox.setSelectedId(0,juce::dontSendNotification);
  if(!outOk)outputBox.setSelectedId(0,juce::dontSendNotification);
 }else if(!ioIncompleteDeclared&&(!inOk||!outOk)){
  // Mac dinh: cap thu/phat cung soundcard dau tien cua backend dang chon.
  // Khai I-O thieu cap thi KHONG tu dien: bam Chay khong mo nham thiet bi.
  int pairIn=-1,pairOut=-1;
  mn::preferredPairedInBackend(devices,wanted,pairIn,pairOut);
  if(pairIn>=0){
   if(!inOk)inputBox.setSelectedId(pairIn+1,juce::dontSendNotification);
   if(!outOk)outputBox.setSelectedId(pairOut+1,juce::dontSendNotification);
   // Neu mot phia cu con nhung khong ghep duoc voi phia kia, uu tien cap dung clock.
   int ci=inputBox.getSelectedId()-1,co=outputBox.getSelectedId()-1;
   if(ci>=0&&co>=0&&mn::findPairedDevice(devices,ci,false)!=co){
    inputBox.setSelectedId(pairIn+1,juce::dontSendNotification);
    outputBox.setSelectedId(pairOut+1,juce::dontSendNotification);}}
 }
 if(inputBox.getNumItems()==0){inputBox.addItem(
   juce::String::fromUTF8("Chưa thấy thiết bị thu — kiểm tra USB/driver"),999);
  inputBox.setSelectedId(999,juce::dontSendNotification);}
 if(outputBox.getNumItems()==0){outputBox.addItem(
   juce::String::fromUTF8("Chưa thấy thiết bị phát — kiểm tra USB/driver"),999);
  outputBox.setSelectedId(999,juce::dontSendNotification);}
 if(!ioIncompleteDeclared&&!hadPrev&&!manualLost&&inputBox.getSelectedId()==0&&inputBox.getNumItems()) inputBox.setSelectedItemIndex(0,juce::dontSendNotification);
 if(!ioIncompleteDeclared&&!hadPrev&&!manualLost&&outputBox.getSelectedId()==0&&outputBox.getNumItems()) outputBox.setSelectedItemIndex(0,juce::dontSendNotification);
 int inCount=0,outCount=0;
 for(auto&d:devices)if(d.backend==wanted){if(d.inputChannels>0)++inCount;
  if(outputPortReady((int)d.backend+1,d.outputChannels))++outCount;}
 if(lostMsg.isNotEmpty()){status.setText(lostMsg,juce::dontSendNotification);
  result.setText(lostMsg,juce::dontSendNotification);}
 else if(!engine.meters().running.load())
  status.setText(mn::backendName(wanted)+juce::String::fromUTF8(": thấy ")+juce::String(inCount)
   +juce::String::fromUTF8(" thu / ")+juce::String(outCount)+juce::String::fromUTF8(" phát")
   +(inCount==0||outCount==0?juce::String::fromUTF8(" — kiểm tra USB/driver, thử backend khác"):juce::String()),
   juce::dontSendNotification);
}
juce::Result MainComponent::openSelected(){ invalidateGenPending(); // doi thiet bi huy hop cu
 int inIdx=inputBox.getSelectedId()-1,outIdx=outputBox.getSelectedId()-1;
 if(inIdx<0||outIdx<0||inIdx>=(int)devices.size()||outIdx>=(int)devices.size()){
  presetFileState.selectDevice({},false); // mo that bai: giu preset cu
  status.setText(juce::String::fromUTF8("Chưa chọn đủ thiết bị thu/phát"),juce::dontSendNotification);
  result.setText(status.getText(),juce::dontSendNotification);
  return juce::Result::fail(status.getText());}
 mn::StreamConfig cfg; cfg.input=devices[(size_t)inIdx]; cfg.output=devices[(size_t)outIdx];
 if(!mn::isKnownBackend(cfg.input.backend)||!mn::isKnownBackend(cfg.output.backend)){
  presetFileState.selectDevice(cfg.input.id,false);
  status.setText(juce::String::fromUTF8("Thiết bị chưa rõ đường âm thanh (Unknown) — chọn thiết bị ASIO/WASAPI/Wave khác"),juce::dontSendNotification);
  result.setText(status.getText(),juce::dontSendNotification);
  return juce::Result::fail(status.getText());}
 // Mot thiet bi chung: khai cong moi o I-O thi moi engine theo cong moi,
 // khong de engine san (deviceId cu) chan mo thiet bi trong im lang.
 for(int i=0;i<4;++i)engine.tfSettings[i].deviceId=cfg.input.id;
 cfg.inputChannelCount=juce::jlimit(1,8,cfg.input.inputChannels);
 cfg.pairStart=asioPairStartOk(cfg.input.backend==mn::BackendKind::Asio,
  persistedPairStart,cfg.inputChannelCount);
 cfg.sampleRate=desiredRate(rateBox);cfg.bufferFrames=desiredBuffer(bufferBox);
 auto r=engine.open(cfg);
 // Chon thiet bi chi ghi nhan khi mo thanh cong; that bai giu
 // nguyen thiet bi + duong dan preset dang mo (CI277 stage5).
 presetFileState.selectDevice(cfg.input.id,r.wasOk());
 juce::String msg=r.wasOk()?engine.status()+juce::String::fromUTF8(" — bấm Chạy để đo"):r.getErrorMessage();
 if(persistedPairStart!=0&&cfg.pairStart==0)msg+=juce::String::fromUTF8(" | AsioPair ")+juce::String(persistedPairStart)+juce::String::fromUTF8(" không áp được (backend/kênh), dùng cặp 0");
 if(r.wasOk()&&cfg.inputChannelCount<2)msg+=juce::String::fromUTF8(" | Thiếu Ref: thiết bị chỉ 1 kênh vào, TF không đo được, Spectrum In1 vẫn đo");
 if(r.wasOk()){int sc=engine.tfSettings[juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1)].specChan,ac=engine.inputChannelsActual();
  if(ac>0&&sc>=ac)msg+=juce::String::fromUTF8(" | Thiếu In")+juce::String(sc+1)+juce::String::fromUTF8(": thiết bị chỉ có ")+juce::String(ac)+juce::String::fromUTF8(" kênh vào");}
 status.setText(msg,juce::dontSendNotification);result.setText(msg,juce::dontSendNotification);updateButtons();
 return r;
}
bool MainComponent::startEngineFromUi(){
 // Handler Start dung chung Ctrl/menu/thanh tab/the engine.
 if(engine.meters().running.load()){updateButtons();refreshEngineCards();return true;}
 {int ii=inputBox.getSelectedId()-1,oo=outputBox.getSelectedId()-1;
  bool diff=!engine.isOpen()||ii<0||oo<0||ii>=(int)devices.size()||oo>=(int)devices.size()
   ||engine.openConfig().input.id!=devices[(size_t)ii].id
   ||engine.openConfig().output.id!=devices[(size_t)oo].id
   ||engine.openConfig().sampleRate!=desiredRate(rateBox)
   ||engine.openConfig().bufferFrames!=desiredBuffer(bufferBox);
  if(diff)openSelected();} // khong refreshDevices: probe ASIO truoc open lam start khong callback (CI217)
 if(!engine.isOpen()){result.setText(status.getText(),juce::dontSendNotification);
  updateButtons();refreshEngineCards();repaint();return false;}
 auto r=engine.start();
 status.setText(r.wasOk()?engine.status():r.getErrorMessage(),juce::dontSendNotification);
 result.setText(status.getText(),juce::dontSendNotification);
 updateButtons();refreshEngineCards();repaint();
 return engine.meters().running.load();}
void MainComponent::stopEngineFromUi(){
 // Handler Stop dung chung: dung that + muc/RMS ve san ngay, khong giu
 // frame/muc cu tren the va readout.
 invalidateGenPending();cancelSweepRun(true);engine.stop();
 invalidateTfDelayLocks(3);
 status.setText(engine.status(),juce::dontSendNotification);
 result.setText(status.getText(),juce::dontSendNotification);
 updateButtons();refreshEngineCards();repaint();}
void MainComponent::selectTabFromUi(int n){
 // Chon tab dung chung chuot/phim/menu: tabBox.onChange luu tab cu,
 // ap trang thai tab moi, resized/repaint/saveSettings.
 if(n<0||n>=(int)tabs.size())return;
 if(n==activeTab){tabBox.setSelectedId(n+1,juce::dontSendNotification);
  refreshEngineCards();repaint();return;}
 tabBox.setSelectedId(n+1);
 refreshEngineCards();repaint();}
void MainComponent::updateButtons(){ static size_t lastHist=(size_t)-1; static bool lastTfView=false;
 // Mo/dong/rut thiet bi doi visibility the engine ngay, khong
 // cho resize cua so moi an/hien (CI277 engine-card-visibility).
 static int lastDeviceOpen=-1;
 const int deviceOpenNow=(engine.isOpen()||captureDemo||irDemo
  ||feedbackDemo)?1:0;
 if(lastDeviceOpen!=deviceOpenNow){
  const bool first=lastDeviceOpen<0;
  lastDeviceOpen=deviceOpenNow;
  if(!first)resized();}
 if(lastHist!=capture.history.size()||lastTfView!=tfView){
  lastHist=capture.history.size();lastTfView=tfView;rebuildTraceList();}
 static int lastBtnState=-1;int btnState=(tfView?1:0)|(engine.pinkEnabled()?2:0);
 if(btnState!=lastBtnState){lastBtnState=btnState;
  captureTFButton.setButtonText(tfView?juce::String::fromUTF8("Chụp TF"):juce::String::fromUTF8("Chụp Spectrum"));
  captureAllButton.setButtonText(tfView?juce::String::fromUTF8("Chụp tất cả TF"):juce::String::fromUTF8("Chụp tất cả Spectrum"));
  pinkButton.setButtonText(engine.pinkEnabled()?juce::String::fromUTF8("Dừng phát"):juce::String::fromUTF8("Phát"));}
 pinkButton.setToggleState(engine.pinkEnabled(),juce::dontSendNotification);
 bool running=engine.meters().running.load();
 for(auto*c:{(juce::Component*)&backendBox,(juce::Component*)&inputBox,(juce::Component*)&outputBox,(juce::Component*)&rateBox,(juce::Component*)&bufferBox,(juce::Component*)&refreshButton,(juce::Component*)&openButton})c->setEnabled(!running);
 startButton.setEnabled(!running); stopButton.setEnabled(running); pauseButton.setEnabled(running);
 tabStartButton.setEnabled(!running); tabStopButton.setEnabled(running);
 addEngineButton.setEnabled(visibleEngineCardCount(tfView,specEngineCount,tfEngineCount)<4); pinkButton.setEnabled(running); pink24Button.setEnabled(running); analyzeButton.setEnabled(running&&!analyzing.load()); goldenButton.setEnabled(!analyzing.load());
}
void MainComponent::timerCallback(){
 {bool popup=false;
  for(auto*panel:{(juce::Component*)&dataContent,(juce::Component*)&ctrlContent})
   for(int i=0;i<panel->getNumChildComponents();++i)
    if(auto*cb=dynamic_cast<juce::ComboBox*>(panel->getChildComponent(i)))
     popup=popup||cb->isPopupActive();
  // Popup dong (chon muc hoac bam ra ngoai): repaint Ctrl/Data ngay
  // tick nay de khong con bong chu dropdown tren nut duoi.
  if(comboPopupWasActive&&!popup)repaintPanels();
  comboPopupWasActive=popup;}
 if(engine.isOpen()&&engine.deviceLost()){cancelSweepRun(false);
  invalidateGenPending(); // mat thiet bi: hop canh bao/Play cu khong ap phien sau
  engine.close(); invalidateTfDelayLocks(3); updateButtons();
  status.setText(juce::String::fromUTF8("Thiết bị đã rút/mất kết nối — cắm lại USB, bấm Làm mới thiết bị, Mở thiết bị, Chạy"),juce::dontSendNotification);
  result.setText(status.getText(),juce::dontSendNotification);}
 engine.setActiveEngineCounts(juce::jmax(1,specEngineCount),tfEngineCount);
 updateButtons();refreshEngineCards();
 if(showTimer){timerElapsedSec=juce::Time::getMillisecondCounterHiRes()/1000.0-timerStartSec;
  int sec=(int)timerElapsedSec;static int lastSec=-1;
  if(sec!=lastSec){lastSec=sec;timerLabel.setText(juce::String(sec/60).paddedLeft('0',2)+":"+juce::String(sec%60).paddedLeft('0',2),juce::dontSendNotification);}}
 if(displayPaused||feedbackDemo||irDemo||captureDemo){
  // Pause/demo: dt SPL khong tinh khoang nghi/mau; baseline doi theo
  // tick de tick live dau tien chi tinh dt that sau khi tiep tuc.
  double pauseNowMs=juce::Time::getMillisecondCounterHiRes();
  (void)splLiveDtSec(pauseNowMs,lastSplTickMs,false); lastSplDt=0;
  juce::String splState=displayPaused
   ?juce::String::fromUTF8(" • TẠM DỪNG hiển thị — không cộng Leq")
   :juce::String::fromUTF8(" • DỮ LIỆU MẪU — không cộng Leq");
  juce::String t=splMeter.summary()+splCalLabel()+splState;
  if(t!=splLabel.getText())splLabel.setText(t,juce::dontSendNotification);
  repaint();return;}
 static int tickEngine=0; int sel=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1);
 // Engine dang chon tinh moi tick (muot), engine con lai luan phien 1/tick giam tai UI thread.
 specFrames[sel]=engine.spectrum(engine.tfSettings[sel].specBands,sel);
 auto rawDisplayFrame=specFrames[sel]; // khung hien thi tho cho SPL
 // Chong hu dung khung CO DINH 1/12 Oct/FFT8192/Z: doi Oct, A/C,
 // Averaging, FFT hien thi hay mic-correction khong doi nguong -18dB.
 // Tinh khi Spectrum/TF (mode 0) va engine chay.
 mn::SpectrumFrame feedbackFrame;
 // Gate nguon live: kenh Spectrum phai tick Use va nho hon so kenh
 // vao that cua thiet bi; khong quet ring/bands dong bang/khong co.
 const int fbChan=engine.tfSettings[sel].specChan;
 const int fbActual=engine.inputChannelsActual();
 const bool feedbackSrcLive=feedbackSrcLiveOk(fbChan,
  fbChan>=0&&fbChan<8&&inChanUse[fbChan],fbActual);
 if(feedbackGate(mode)&&engine.meters().running.load()&&feedbackSrcLive)
  feedbackFrame=engine.feedbackSpectrum(sel);
 if(micCorrOn)mn::applyMicCorrection(specFrames[sel],micCurve);
 {auto&fr=specFrames[sel];int av=juce::jlimit(1,64,engine.tfSettings[sel].specAvg);
  if(specSmooth[sel].size()!=fr.bandDb.size())specSmooth[sel]=fr.bandDb;
  else for(size_t i=0;i<fr.bandDb.size();++i){specSmooth[sel][i]+=(fr.bandDb[i]-specSmooth[sel][i])/av;fr.bandDb[i]=specSmooth[sel][i];}}
 if(engine.tfSettings[sel].enabled){engine.tfPair(sel,lastTFs[sel],lastTFPhase);
  if(micCorrOn)mn::applyMicCorrection(lastTFs[sel],micCurve);}
 else lastTFPhase={};
 int other=tickEngine++%4;
 if(other<engineCount&&other!=sel){specFrames[other]=engine.spectrum(engine.tfSettings[other].specBands,other);
  if(micCorrOn)mn::applyMicCorrection(specFrames[other],micCurve);
  {auto&fr=specFrames[other];int av=juce::jlimit(1,64,engine.tfSettings[other].specAvg);
   if(specSmooth[other].size()!=fr.bandDb.size())specSmooth[other]=fr.bandDb;
   else for(size_t i=0;i<fr.bandDb.size();++i){specSmooth[other][i]+=(fr.bandDb[i]-specSmooth[other][i])/av;fr.bandDb[i]=specSmooth[other][i];}}
  if(engine.tfSettings[other].enabled){lastTFs[other]=engine.tf(other);
   if(micCorrOn)mn::applyMicCorrection(lastTFs[other],micCurve);}}
 lastFrame=specFrames[sel];
 lastTF=lastTFs[juce::jlimit(0,3,tfSelBox.getSelectedId()-1)];
 // Giai doan 9: Delay Tracking moi ~1s, uoc luong delay con lai tu
 // trung vi Group Delay dai 100-4kHz Coherence>=0.7, bam qua cong
 // Coherence/nhay, chinh delay tung buoc <=0.05ms/lan.
 // Live IR moi tick khi xem TF/Impulse hoac dang tracking: dinh truc
 // tiep tu TF phuc. Tracking 1s/lan qua IrDelayTracker (cong Coh,
 // chong nhay dinh phan xa), chinh delay tung buoc <=0.05ms.
 if((mode==1||tfView||delayTracking)&&lastTF.valid)
  liveIr=engine.liveIr(sel);
 if(delayTracking&&engine.meters().running.load()&&liveIr.valid
    &&(++trackTick%20)==0){
  double tracked=irTracker.update(liveIr.peakMs,liveIr.coherence,1.0);
  if(irTracker.locked&&!liveIr.lowCoherence){
   int i=sel;
   double step=juce::jlimit(-0.05,0.05,tracked-engine.tfSettings[i].delayMs);
   engine.tfSettings[i].delayMs+=step;
   tfDelaySlider.setValue(engine.tfSettings[i].delayMs,juce::dontSendNotification);
   tfLabel.setText(tfNames[i]+juce::String::fromUTF8(" Delay Tracking IR: ")
    +juce::String(engine.tfSettings[i].delayMs,2)
    +juce::String::fromUTF8("ms, trôi ")+juce::String(irTracker.driftMsPerMin,2)
    +juce::String::fromUTF8("ms/phút, Coh ")
    +juce::String(liveIr.coherence*100,0)+"%",juce::dontSendNotification);}}
 if(lastFrame.valid){if(spectroHistory.size()<120)spectroHistory.push_back(lastFrame.bandDb);
  else{std::rotate(spectroHistory.begin(),spectroHistory.begin()+1,spectroHistory.end());spectroHistory.back()=lastFrame.bandDb;}}
 // Chong hu tu chay khi RTA nhay (v0629): khong can bat/tat/mo hop,
 // chi danh dau Hz + notch de xuat, khong tu cat audio/ghi DSP.
 // Pham vi tu dong: Spectrum/TF (mode 0, ca tfView),
 // khong can mo hop Chống hú, khong tick bat/tat. Dong hop dau van giu
 // trong feedbackDetector; roi view thi dau mo/xoa theo tick.
 // Doi engine/kenh mic: dau cua nguon cu khong duoc sang nguon moi.
 const double nowMs=juce::Time::getMillisecondCounterHiRes();
 const double feedbackDt=lastFeedbackTickMs>0
  ?juce::jlimit(0.001,5.0,(nowMs-lastFeedbackTickMs)/1000.0):0.05;
 lastFeedbackTickMs=nowMs;
 const bool feedbackRunning=engine.isOpen()&&!engine.deviceLost()
  &&engine.meters().running.load();
 const auto& foc=engine.openConfig();
 static juce::String fbIn,fbOut;static int fbInB=-1,fbOutB=-1,fbBuf=-1,fbInCh=-1,fbOutCh=-1;static double fbSr=-1;static uint64_t fbGen=0;
 const bool feedbackDeviceChanged=fbIn!=foc.input.id||fbOut!=foc.output.id||fbInB!=(int)foc.input.backend||fbOutB!=(int)foc.output.backend||fbSr!=foc.sampleRate||fbBuf!=foc.bufferFrames||fbInCh!=foc.input.inputChannels||fbOutCh!=foc.output.outputChannels||fbGen!=engine.streamGeneration();
 static bool lastFeedbackSrcLive=true;
 if(sel!=lastFeedbackSel
    ||engine.tfSettings[sel].specChan!=lastFeedbackChan
    ||feedbackDeviceChanged
    ||(lastFeedbackSrcLive&&!feedbackSrcLive)
    ||(lastFeedbackRunning&&!feedbackRunning)){
  const bool hadFeedback=lastFeedbackCount>0||lastFeedbackSig.isNotEmpty();
  feedbackDetector.reset();lastFeedbackCount=0;lastFeedbackSig.clear();
  if(hadFeedback)result.setText(juce::String::fromUTF8(
   "Chống hú: đã xoá dấu cũ do đổi engine/kênh/thiết bị hoặc mất thiết bị; chờ đỉnh hẹp bền mới"),
   juce::dontSendNotification);
  lastFeedbackSel=sel;lastFeedbackChan=engine.tfSettings[sel].specChan;
  fbIn=foc.input.id;fbOut=foc.output.id;fbInB=(int)foc.input.backend;fbOutB=(int)foc.output.backend;fbSr=foc.sampleRate;fbBuf=foc.bufferFrames;fbInCh=foc.input.inputChannels;fbOutCh=foc.output.outputChannels;fbGen=engine.streamGeneration();}
 lastFeedbackRunning=feedbackRunning;lastFeedbackSrcLive=feedbackSrcLive;
 try{
  if(feedbackAutoAction(mode,feedbackRunning,feedbackSrcLive,
       feedbackFrame.valid)==1)feedbackDetector.update(feedbackFrame,feedbackDt);
  else feedbackDetector.tick(feedbackDt);
 }catch(const std::exception&e){double now=juce::Time::getMillisecondCounterHiRes();if(now-lastFeedbackErrMs>5000){lastFeedbackErrMs=now;runtimeLog(juce::String("feedback scan error: ")+e.what());result.setText(juce::String::fromUTF8("Chống hú: lỗi quét, đã ghi runtime log"),juce::dontSendNotification);}}
 catch(...){double now=juce::Time::getMillisecondCounterHiRes();if(now-lastFeedbackErrMs>5000){lastFeedbackErrMs=now;runtimeLog("feedback scan unknown error");result.setText(juce::String::fromUTF8("Chống hú: lỗi quét, đã ghi runtime log"),juce::dontSendNotification);}}
 { // Result bam theo TOAN BO dau hien tai, khong chi so luong: dau
   // doi Hz/muc/notch thi cap nhat, dau tat het thi xoa chu do cu.
  juce::String sig;
  for(auto&mk:feedbackDetector.marks())
   sig+=juce::String(mk.hz,0)+"/"+juce::String(mk.levelDb,1)+"/"
       +juce::String(notchStepDb(mk.notchGainDb),0)+"/"+juce::String(mk.notchQ,0)+";";
  if(sig!=lastFeedbackSig){
   const bool hadMarks=lastFeedbackCount>0;
   lastFeedbackSig=sig;
   lastFeedbackCount=feedbackDetector.marks().size();
   if(lastFeedbackCount>0){
    juce::String txt=juce::String::fromUTF8(
     "Chống hú BÁO ĐỎ (đỉnh hẹp bền đạt ngưỡng -18 dB, khung cố định 1/12 Oct Z): ");
    bool first=true;
    for(auto&mk:feedbackDetector.marks()){
     if(!first)txt+="; ";
     first=false;
     txt+=juce::String(mk.hz,0)+juce::String::fromUTF8(" Hz, mức ")
         +juce::String(mk.levelDb,1)+juce::String::fromUTF8(" dB, notch đề xuất ")
         +juce::String(notchStepDb(mk.notchGainDb),0)+" dB Q "+juce::String(mk.notchQ,0);}
    txt+=juce::String::fromUTF8(
     " (giữ Hz 3 giây sau khi đỉnh tụt/mất; nhập tay DSP, không tự cắt)");
    result.setText(txt,juce::dontSendNotification);
   }else if(hadMarks){
    result.setText(juce::String::fromUTF8(
     "Chống hú: dấu đỏ đã tắt (quá 3 giây không còn đỉnh hẹp bền đạt -18 dB); detector vẫn tự chạy khi RTA nhảy"),
     juce::dontSendNotification);}}}
 {const bool splRunning=engine.meters().running.load();
  const double splDt=splLiveDtSec(nowMs,lastSplTickMs,splRunning);
  lastSplDt=splDt;
  // Doi engine/kenh/thiet bi: reset Leq/histogram/peak, khong cong
  // tiep Leq cua nguon cu. Cal/weight/fast theo kenh moi.
  static int lastSplSel=-1,lastSplChan=-1; static juce::String lastSplKey;
  const int splSel=sel; const int splChan=splChannel();
  juce::String splKey=splDeviceKey(splChan);
  // Reset ca khi doi nguon luc dung/dong thiet bi: last* ghi lai
  // moi trang thai (ke ca key rong khi dong) nen mo lai cung thiet
  // bi sau rut USB van reset, khong cong Leq phien cu.
  if(splSourceChanged(splSel,splChan,splKey,lastSplSel,lastSplChan,lastSplKey)){
   double co=calOffsetCh[splChan];int w=splMeter.weight;bool fa=splMeter.fast;
   splMeter.reset();splMeter.calOffset=co;splMeter.weight=w;splMeter.fast=fa;
   calOffsetEditor.setText(juce::String(co,1),juce::dontSendNotification);
   splLeqEnergy=0;splLeqTimeSec=0;splLeqCount=0;splPeakA=-120;
   lastSplSel=splSel;lastSplChan=splChan;lastSplKey=splKey;}
  if(splRunning){
  auto splFrame=rawDisplayFrame;
  if(micCorrOn&&rawDisplayFrame.valid){mn::applyMicCorrection(splFrame,micCurve);
   // Chuan hoa mic correction tai 1kHz: calibrator 94/114dB o 1k la
   // moc tuyet doi, cong nguyen curve(1k) vao SPL lam lech dung c dB.
   double c1k=mn::curveDbAt(micCurve,1000.0);
   if(std::isfinite(c1k))for(auto&db:splFrame.bandDb)if(db>-119.999)db-=c1k;}
  // dt that giua hai tick (gap>2s SplMeter tu khong cong Leq);
  // clipped tu peak frame tho >=-0,1dBFS, valid tu frame that.
  splMeter.update(splFrame.bandDb,splFrame.centerHz,splDt,
   [this](double f){double want=splMeter.weight==1?mn::SpectrumEngine::aWeightDb(f)
     :(splMeter.weight==2?mn::SpectrumEngine::cWeightDb(f):0.0);
    int sw=engine.tfSettings[juce::jlimit(0,3,tfSelBox.getSelectedId()-1)].specWeight;
    double have=sw==1?mn::SpectrumEngine::aWeightDb(f):(sw==2?mn::SpectrumEngine::cWeightDb(f):0.0);
    return want-have;},
   rawDisplayFrame.valid&&std::isfinite(rawDisplayFrame.peakDbfs)&&rawDisplayFrame.peakDbfs>=-0.1,rawDisplayFrame.valid);}}
 {juce::String splState;
  if(!engine.meters().running.load())splState=juce::String::fromUTF8(" • chưa chạy — không cộng Leq");
  else if(!rawDisplayFrame.valid)splState=juce::String::fromUTF8(" • frame KHÔNG HỢP LỆ — giữ số cũ, không cộng Leq");
  else if(std::isfinite(rawDisplayFrame.peakDbfs)&&rawDisplayFrame.peakDbfs>=-0.1)splState=juce::String::fromUTF8(" • CLIP (peak ≥ -0,1 dBFS) — không cộng Leq");
  juce::String t=splMeter.summary()+splCalLabel()+splState;
  if(t!=splLabel.getText())splLabel.setText(t,juce::dontSendNotification);}
 bool sweepDone=engine.sweepFinished();
 {int gt=engine.generatorType();bool sweeping=engine.pinkEnabled()&&(gt==4||gt==6);
  // Luot chi song khi dung generation + loai + view + mode va khong
  // gian doan (timestamp xrun doi). Sai bat ky dieu kien nao: huy
  // luot, khong cong don tiep, ket qua finish sau do la stale.
  const bool sweepLive=sweepLiveOk(sweepRunGen,sweepGeneration,gt,
   sweepGenType,tfView,sweepViewTf,mode,sweepMode,
   engine.timestampXruns(),sweepXrunBase);
  if(sweepRunGen!=0&&!sweepLive)cancelSweepRun(false);
  if(sweeping&&sweepLive&&!sweepAccumActive){sweepAccum=mn::TFFrame{};sweepAccumActive=true;
   sweepEngine=sweepEngineLock(sweepEngine,tfSelBox.getSelectedId()-1);}
  if(sweeping&&sweepLive&&sweepEngine>=0&&lastTFs[sweepEngine].valid)
   sweepAccum=mn::mergeSweepCapture(sweepAccum,lastTFs[sweepEngine]);
  if(!sweeping&&!sweepDone&&(engine.sweepRecording()||sweepAccumActive||sweepEngine>=0))cancelSweepRun(false);}
 if(sweepDone&&(sweepRunGen==0||sweepRunGen!=sweepGeneration
    ||engine.generatorType()!=sweepGenType||tfView!=sweepViewTf||mode!=sweepMode)){
  // Finish cua luot da huy/doi dieu kien: bo ghi, khong Capture stale.
  (void)engine.stopSweepRecord();sweepAccumActive=false;sweepEngine=-1;
  sweepRunGen=0;sweepCaptureFresh=false;
  result.setText(juce::String::fromUTF8(
   "Lượt Sweep đã hủy do đổi loại/view hoặc gián đoạn — bỏ kết quả cũ, không Capture"),
   juce::dontSendNotification);updateButtons();}
 else if(sweepDone){invalidateGenPending();engine.setPinkEnabled(false,engine.pinkLevelDbfs());
  int sweepSel=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
  (void)sweepSel; sweepAccumActive=false; // dung accum cong don tung tick, khong gan lai frame cuoi
  lastSweepRecord=engine.stopSweepRecord();auto& sweepRec=lastSweepRecord;
  SweepChecked sweepChk;
  if(sweepRec.valid)
   sweepChk=sweepDeconvChecked(sweepRec.mea,sweepRec.ref,sweepRec.sampleRate);
  const int sweepAct=sweepFinishAction(true,false,sweepRec.valid,sweepChk.valid);
  if(sweepAct!=3){sweepCaptureFresh=false;sweepAccum=mn::TFFrame{};
   result.setText(juce::String::fromUTF8("Quét xong nhưng ")
    +(sweepRec.valid?juce::String::fromUTF8("giải chập Sweep lỗi: ")+sweepChk.error
                     :juce::String::fromUTF8("ghi Mea/Ref lỗi: ")+sweepRec.error)
    +juce::String::fromUTF8(" — giữ Magnitude cũ, không Capture"),juce::dontSendNotification);}
  else{sweepAccum=sweepChk.frame;sweepCaptureFresh=true;
   captureSweepTf(sweepEngine);}sweepEngine=-1;sweepRunGen=0;sweepGenType=-1;
  int finiteMag[3]={0,0,0},finitePhase[3]={0,0,0},finiteCoh[3]={0,0,0};
  for(size_t k=0;k<sweepAccum.centerHz.size();++k){int band=sweepAccum.centerHz[k]<200?0:(sweepAccum.centerHz[k]<2000?1:2);
   if(k<sweepAccum.magDb.size()&&std::isfinite(sweepAccum.magDb[k]))++finiteMag[band];
   if(k<sweepAccum.phaseDeg.size()&&std::isfinite(sweepAccum.phaseDeg[k]))++finitePhase[band];
   if(k<sweepAccum.coherence.size()&&std::isfinite(sweepAccum.coherence[k]))++finiteCoh[band];}
  if(sweepAct==3)result.setText(juce::String::fromUTF8("Sweep one-shot xong: giải chập Mea/Ref, đỉnh IR ")+juce::String(sweepChk.peakMs,2)+juce::String::fromUTF8("ms, Coherence chưa đo (NaN), tự Capture TF, ")
   +juce::String((int)sweepAccum.centerHz.size())+juce::String::fromUTF8(" điểm, ")
   +(sweepAccum.centerHz.empty()?juce::String():juce::String(sweepAccum.centerHz.front(),0)+"-"+juce::String(sweepAccum.centerHz.back(),0)+" Hz")
   +juce::String::fromUTF8(", Mag/Phase/Coh hữu hạn thấp/trung/cao ")
   +juce::String(finiteMag[0])+"/"+juce::String(finitePhase[0])+"/"+juce::String(finiteCoh[0])+" | "
   +juce::String(finiteMag[1])+"/"+juce::String(finitePhase[1])+"/"+juce::String(finiteCoh[1])+" | "
   +juce::String(finiteMag[2])+"/"+juce::String(finitePhase[2])+"/"+juce::String(finiteCoh[2]),juce::dontSendNotification);
  updateButtons();}
 if(lastFrame.valid)readoutPeakMax=peakHoldNext(readoutPeakMax,lastFrame.peakDbfs);
 {const bool liveNow=engine.meters().running.load();
  juce::String t=!liveNow?juce::String::fromUTF8("-- dBFS\nchưa chạy đo")
   :(!tfView&&mode==0)?(lastFrame.valid?juce::String(lastFrame.peakDbfs,1):juce::String("0.0"))
   :(lastFrame.valid?juce::String(lastFrame.peakDbfs,1)+" dBFS Peak\n"+juce::String(lastFrame.rmsDbfs,1)+" dBFS RMS":juce::String::fromUTF8("-- dBFS\nchưa chạy đo"));
  if(t!=ctrlReadout.getText())ctrlReadout.setText(t,juce::dontSendNotification);
  juce::String mx="Max "+juce::String(readoutPeakMax,1);
  if(mx!=readoutMax.getText())readoutMax.setText(mx,juce::dontSendNotification);}
 if(readoutSpl)cursorLabel.setText(splLabel.getText(),juce::dontSendNotification);
 if(engine.meters().running.load()&&rawDisplayFrame.valid&&std::isfinite(splMeter.current)
    &&lastSplDt>0&&lastSplDt<=2.0&&rawDisplayFrame.peakDbfs<-0.1){ // invalid/clip/pause/demo dt=0: khong cong
  double rel=splMeter.current-splMeter.calOffset;
  if(rel>-119.0){splLeqEnergy+=std::pow(10.0,rel/10.0)*lastSplDt;
   splPeakA=juce::jmax(splPeakA,rel);}
  splLeqTimeSec+=lastSplDt;
  splLeqCount=(long)std::llround(splLeqTimeSec/0.05);} // quy ve tick 50ms cho GraphPaint
 repaint();}
juce::String MainComponent::tfCursorText(double hz){
 if(!lastTF.valid||lastTF.centerHz.empty())
  return juce::String::fromUTF8("TF con trỏ: chưa có TF hợp lệ");
 int best=0;
 for(size_t i=1;i<lastTF.centerHz.size();++i)
  if(std::abs(std::log(lastTF.centerHz[i]/hz))
     <std::abs(std::log(lastTF.centerHz[best]/hz)))best=(int)i;
 const auto& phaseTf=lastTFPhase.valid?lastTFPhase:lastTF;
 int bestPhase=0;
 for(size_t i=1;i<phaseTf.centerHz.size();++i)
  if(std::abs(std::log(phaseTf.centerHz[i]/hz))
     <std::abs(std::log(phaseTf.centerHz[bestPhase]/hz)))bestPhase=(int)i;
 auto unw=mn::unwrapPhaseDeg(phaseTf);
 auto gd=mn::groupDelayMs(phaseTf);
 int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
 auto at=[](const std::vector<double>&v,int k)->double{
  return k>=0&&k<(int)v.size()?v[(size_t)k]
   :std::numeric_limits<double>::quiet_NaN();};
 return tfNames[i]+juce::String::fromUTF8(" con trỏ: ")
  +uiNum(at(lastTF.centerHz,best),0)+" Hz  Mag "
  +uiNum(at(lastTF.magDb,best),1)+" dB  Phase "
  +uiNum(at(phaseTf.phaseDeg,bestPhase),0)
  +juce::String::fromUTF8("° (unwrap ")
  +uiNum(at(unw,bestPhase),0)
  +juce::String::fromUTF8("°)  Coherence ")
  +uiNum(at(lastTF.coherence,best)*100,0)
  +"%  Group Delay "
  +uiNum(at(gd,bestPhase),2)
  +juce::String::fromUTF8("ms  Trễ đặt ")
  +juce::String(engine.tfSettings[i].delayMs,2)+"ms";
}
void MainComponent::mouseMove(const juce::MouseEvent& e){
 auto pos=e.getEventRelativeTo(this).getPosition();if(pos==lastMousePos)return;lastMousePos=pos;
 // Giai doan 9: cursor TF day du Hz/Mag/Phase/unwrap/Coh/GD.
 if(tfArea.contains(e.getPosition())){
  auto fr=mn::ui::tfSlotAreas(tfArea,tfSlotVisible);
  juce::Rectangle<int> slots[3]={fr.lin,fr.phase,fr.mag};
  for(int i=0;i<3;++i)if(tfSlotVisible[i]&&slots[i].contains(e.getPosition())){
   auto plot=mn::ui::tfPlotArea(slots[i],i==2);
   double frac=juce::jlimit(0.0,1.0,(double)(e.x-plot.getX())/juce::jmax(1,plot.getWidth()));
   if(readoutSpl)break;
   if(i==0){int sel=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
    int m=juce::jlimit(0,2,engine.tfSettings[sel].tfTopMode);
    double startMs=liveIr.valid?liveIr.startMs:-5.0;
    double ms=startMs+40.0*frac;
    double v=mn::irTopValueAtMs(liveIr,m,ms);
    juce::String name=m==0?"Lin":(m==1?"Log":"ETC");
    juce::String val=std::isfinite(v)
      ?juce::String(v,1)+(m==0?" %":" dB")
      :juce::String::fromUTF8("chưa có Live IR");
    cursorLabel.setText(name+" "+juce::String(ms,2)+" ms  "+val+"  "
      +juce::String(ms*0.34342,2)+juce::String::fromUTF8(" m (20°C)")
      +(liveIr.valid?juce::String::fromUTF8(" · Đỉnh ")+juce::String(liveIr.peakMs,2)
        +juce::String::fromUTF8(" ms · Coh ")+juce::String(liveIr.coherence*100,0)+"%"
        +(liveIr.lowCoherence?juce::String::fromUTF8(" COH THẤP"):""):""),
      juce::dontSendNotification);}
   else{double hz=20.0*std::pow(1000.0,frac);
    cursorLabel.setText(tfCursorText(hz),juce::dontSendNotification);}
   break;}
  return;}
 auto plot=mn::ui::spectrumPlotArea(rtaArea);
 auto splot=mn::ui::spectroPlotArea(spectroArea);
 if(!plot.contains(e.getPosition())&&!splot.contains(e.getPosition())){
  if(cursorInSpectrum){cursorInSpectrum=false;repaint();} return;}
 auto a=plot.contains(e.getPosition())?plot:splot;
 double frac=(double)(e.x-a.getX())/juce::jmax(1,a.getWidth());
 double hz=mn::ui::spectrumFracToHz(frac,fMin,fMax);
 cursorInSpectrum=true;cursorHz=hz;
 if(lastFrame.centerHz.empty()){
  cursorDb=dbBottom;
  if(!readoutSpl)cursorLabel.setText(juce::String::fromUTF8("Con trỏ: ")
   +juce::String(hz>=1000?hz/1000.0:hz,hz>=1000?2:0)+(hz>=1000?" kHz":" Hz")
   +juce::String::fromUTF8(" — chưa có dữ liệu, mở thiết bị rồi Chạy"),
   juce::dontSendNotification);
  repaint();return;}
 int best=0; for(size_t i=1;i<lastFrame.centerHz.size();++i)
  if(std::abs(std::log(lastFrame.centerHz[i]/hz))<std::abs(std::log(lastFrame.centerHz[best]/hz))) best=(int)i;
 cursorHz=lastFrame.centerHz[best];cursorDb=lastFrame.bandDb[best];
 if(!readoutSpl)cursorLabel.setText(engine.tfSettings[juce::jlimit(0,3,tfSelBox.getSelectedId()-1)].specName+juce::String::fromUTF8(" con trỏ: ")+juce::String(lastFrame.centerHz[best]>=1000?lastFrame.centerHz[best]/1000.0:lastFrame.centerHz[best],lastFrame.centerHz[best]>=1000?2:0)+(lastFrame.centerHz[best]>=1000?" kHz  ":" Hz  ")+juce::String(lastFrame.bandDb[best],1)+" dBFS  Peak "+juce::String(lastFrame.peakDb[best],1)+" dBFS",juce::dontSendNotification);
 repaint();
}
void MainComponent::mouseExit(const juce::MouseEvent&){lastMousePos={-10000,-10000};
 if(cursorInSpectrum){cursorInSpectrum=false;
  if(!readoutSpl)cursorLabel.setText("",juce::dontSendNotification);
  repaint();}}
void MainComponent::resized(){
 auto L=mn::ui::computeMainLayout(getLocalBounds(),showData,showCtrl,showTab,showCommand&&mode!=2);
 menuArea=L.menu;tabArea=L.tab;commandArea=L.command;
 dataArea=L.data;ctrlArea=L.ctrl;centreArea=L.centre;
 int dataW=L.dataContentW,ctrlW=L.ctrlContentW;
 const bool specCompact=true; // Moi mode Spectrum/TF/Impulse/SPL deu Data/Ctrl gon nhu Suite
 {int mw[7]={42,56,62,44,72,62,44};auto menu=menuArea;
  for(int i=0;i<7;++i)menuButtons[i].setBounds(menu.removeFromLeft(mw[i]));}
 tabButton.setBounds(tabArea.getX()+2,tabArea.getY()+2,92,tabArea.getHeight()-4);
 addTabButton.setBounds(tabArea.getX()+96,tabArea.getY()+2,24,tabArea.getHeight()-4);
 // CI283: tabBox hien that de chon tab bang chuot (truoc an 10x10),
 // ke tiep Start/Stop + Preset tren cung thanh tab.
 {int tx=tabArea.getX()+122;const int th=tabArea.getHeight()-4;
  tabBox.setBounds(tx,tabArea.getY()+2,120,th);tx+=124;
  tabStartButton.setBounds(tx,tabArea.getY()+2,64,th);tx+=68;
  tabStopButton.setBounds(tx,tabArea.getY()+2,64,th);tx+=68;
  tabPresetBox.setBounds(tx,tabArea.getY()+2,96,th);}
 {juce::TextButton* topBtns[6]={&autoPeqButton,&subMapButton,&autoXoverTopButton,&giaoThoaButton,&chongHuTopButton,&xover3TopButton};
  int tw[6]={92,92,96,110,92,104};int total=586+10;bool fits=showTab&&tabArea.getWidth()>=500+total;
  int bx=tabArea.getRight()-total;
  for(int i=0;i<6;++i){topBtns[i]->setVisible(fits);topBtns[i]->setBounds(bx,tabArea.getY()+2,tw[i],tabArea.getHeight()-4);bx+=tw[i]+2;}}
 title.setBounds(tabArea.withTrimmedRight(48).reduced(8,2));
 if(activeTab>=0&&activeTab<(int)tabs.size())tabButton.setButtonText(tabs[(size_t)activeTab].name);
 commandBar.setBounds(commandArea); commandBar.setVisible(showCommand&&mode!=2);
 dataViewport.setBounds(dataArea);ctrlViewport.setBounds(ctrlArea);
 dataViewport.setVisible(showData);ctrlViewport.setVisible(showCtrl);
 dataViewport.setScrollBarsShown(!specCompact,false);
 ctrlViewport.setScrollBarsShown(!specCompact,false);
 auto stack=[](juce::Component&content,int width,std::initializer_list<std::pair<juce::Component*,int>> items){
  int y=4;for(auto [c,h]:items){c->setBounds(4,y,juce::jmax(40,width-22),h);y+=h+5;}content.setSize(width,y+28);};
 if(specCompact){
  // Data Bar gon nhu Suite: tieu de + hamburger, tim kiem, Session Data.
  int dw=dataArea.getWidth(),dh=dataArea.getHeight();
  dataContent.setSize(dw,dh);
  for(int i=0;i<dataContent.getNumChildComponents();++i)
   dataContent.getChildComponent(i)->setVisible(false);
  for(auto*c:{(juce::Component*)&dataTitle,(juce::Component*)&dataMenuButton,
              (juce::Component*)&searchIcon,(juce::Component*)&searchEditor,
              (juce::Component*)&sessionLabel,(juce::Component*)&traceTreeLabel,
              (juce::Component*)&captureIdxBox,(juce::Component*)&dataInfoButton,
              (juce::Component*)&captureLastButton})c->setVisible(true);
  dataTitle.setJustificationType(juce::Justification::centred);
  dataTitle.setBounds(4,2,dw-40,24);dataMenuButton.setBounds(dw-34,2,28,24);
  searchIcon.setBounds(6,30,22,24);searchEditor.setBounds(30,30,dw-36,24);
  sessionLabel.setBounds(6,58,dw-12,44);
  traceTreeLabel.setBounds(6,104,dw-12,juce::jmax(30,dh-104-78));
  captureIdxBox.setBounds(6,dh-72,dw-12,24);
  dataInfoButton.setBounds(6,dh-42,(dw-16)/2,28);
  captureLastButton.setButtonText(juce::String::fromUTF8("\U0001f5d1"));
  captureLastButton.setBounds(10+(dw-16)/2,dh-42,(dw-16)/2,28);
  // Ctrl Bar gon nhu Suite, Generator neo day.
  int cw=ctrlArea.getWidth(),ch=ctrlArea.getHeight(),w=cw-26; // run159 chua thanh cuon, khong cat chu phai
  ctrlContent.setSize(cw,ch);
  for(int i=0;i<ctrlContent.getNumChildComponents();++i)
   ctrlContent.getChildComponent(i)->setVisible(false);
  for(auto*c:{(juce::Component*)&modeButtons[0],(juce::Component*)&modeButtons[1],
              (juce::Component*)&modeButtons[2],(juce::Component*)&ctrlReadout,
              (juce::Component*)&readoutUnit,(juce::Component*)&readoutMax,
              (juce::Component*)&specWeightBox,(juce::Component*)&ctrlTitle,
              (juce::Component*)&avgLabel,(juce::Component*)&specAvgBox,
              (juce::Component*)&startButton,(juce::Component*)&stopButton,
              (juce::Component*)&pauseButton,(juce::Component*)&timerButton,
              (juce::Component*)&ctrlGearButton,(juce::Component*)&addEngineButton,
              (juce::Component*)&peakHoldButton,(juce::Component*)&engineBox,
              (juce::Component*)&viewButton,(juce::Component*)&timerViewButton,
              (juce::Component*)&genTitle,(juce::Component*)&genBox,
              (juce::Component*)&genLevelEditor,(juce::Component*)&pinkButton,
              (juce::Component*)&genOutputBox,(juce::Component*)&genMinusButton,
              (juce::Component*)&genPlusButton,(juce::Component*)&genFreqEditor,(juce::Component*)&genWavButton,(juce::Component*)&genLabel,(juce::Component*)&tfAvgBox,
              (juce::Component*)&trackButton,(juce::Component*)&engineEmptyHint})c->setVisible(true);
  // CI277 engine-card-visibility: the engine an khi chua mo
  // thiet bi (ke ca da khai tu settings), chi hien khi engine
  // da mo that hoac anh mau CI demo; chua mo thi hint noi ro
  // o khoi the ben duoi thay vi the chay gia.
  const bool deviceOpen=engine.isOpen()||captureDemo||irDemo
   ||feedbackDemo;
  for(int i=0;i<4;++i){
   specCards[i].setVisible(deviceOpen&&!tfView&&i<specEngineCount);
   tfCards[i].setVisible(deviceOpen&&tfView&&i<tfEngineCount);}
  timerLabel.setVisible(showTimer);
  // run156: Ctrl chay doc mot chieu, khong neo View/Generator theo day
  // (DPI150 ch~404 tung de +Engine len Signal Generator). Cao thu gon
  // khi ch<460; nhieu engine thi noi dung dai hon va cuon doc that.
  const bool compactCtrl=ch<520; // DPI150 TF: gon som, Output/Phat khong roi day
  const int rowH=compactCtrl?23:26, gap=compactCtrl?2:5; // run161 gap 2 lay cho hang Generator thu 2
  int cy=4; auto nextRow=[&](int h){int y=cy;cy+=h+gap;return y;};
  int bw=w/3;
  {int y=nextRow(rowH);for(int i=0;i<3;++i)modeButtons[i].setBounds(6+i*bw,y,bw-3,rowH);}
  {int y=nextRow(compactCtrl?40:62);
   ctrlReadout.setBounds(6,y,w*52/100,compactCtrl?40:62);
   ctrlReadout.setFont(juce::FontOptions("Segoe UI",compactCtrl?(tfView?18.0f:26.0f):34.0f,juce::Font::bold)); // TF readout 2 dong
   ctrlReadout.setJustificationType(juce::Justification::centredRight);
   specWeightBox.setBounds(6+w*54/100,y+2,w*46/100-4,18);
   readoutUnit.setBounds(6+w*54/100,y+(compactCtrl?20:28),w*46/100-4,14);
   readoutMax.setBounds(6+w*54/100,y+(compactCtrl?32:46),w*46/100-4,14);}
  ctrlTitle.setJustificationType(juce::Justification::centred);
  ctrlTitle.setBounds(6,nextRow(compactCtrl?14:22),w,compactCtrl?14:22);
  {int y=nextRow(compactCtrl?20:22);
   avgLabel.setJustificationType(juce::Justification::centredLeft);
   avgLabel.setFont(juce::FontOptions("Segoe UI",12.0f,juce::Font::plain));
   avgLabel.setMinimumHorizontalScale(0.75f);
   avgLabel.setBounds(6,y,w*60/100,compactCtrl?20:22);
   specAvgBox.setVisible(!tfView);tfAvgBox.setVisible(tfView);
   specAvgBox.setBounds(6+w*62/100,y,w*38/100-2,compactCtrl?20:22);
   tfAvgBox.setBounds(6+w*62/100,y,w*38/100-2,compactCtrl?20:22);}
  startButton.setButtonText(juce::String::fromUTF8("\u25b6"));
  stopButton.setButtonText(juce::String::fromUTF8("\u25a0"));
  {int y=nextRow(rowH);
   startButton.setBounds(6,y,bw-3,rowH);stopButton.setBounds(6+bw,y,bw-3,rowH);
   pauseButton.setBounds(6+2*bw,y,w-2*bw-3,rowH);}
  {int y=nextRow(rowH);
   if(tfView){trackButton.setBounds(6,y,w/3-3,rowH);
    timerButton.setBounds(6+w/3,y,w/3-3,rowH);
    ctrlGearButton.setBounds(6+2*w/3,y,w-2*w/3-3,rowH);}
   else{trackButton.setVisible(false);
    timerButton.setBounds(6,y,w/2-3,rowH);ctrlGearButton.setBounds(6+w/2,y,w/2-3,rowH);}}
  {const int declared=visibleEngineCardCount(tfView,specEngineCount,tfEngineCount);
   const int cnt=deviceOpen?declared:0;
   engineEmptyHint.setVisible(cnt==0);
   if(cnt==0){engineEmptyHint.setText(juce::String::fromUTF8(
     declared>0
      ?"Chưa mở thiết bị — mở I-O/chọn thiết bị rồi bấm Chạy để hiện thẻ engine"
      :tfView
       ?"Chưa khai TF Engine — bấm + TF Engine để khai cổng"
       :"Chưa khai Spectrum Engine — bấm + Spectrum Engine để khai cổng"),juce::dontSendNotification);
    engineEmptyHint.setBounds(6,nextRow(compactCtrl?30:36),w,compactCtrl?30:36);}
   for(int i=0;i<cnt;++i){auto&card=tfView?tfCards[i]:specCards[i];
    // TF card: ten + 2 dong den Mea/Ref + hang Find Delay/so ms,
    // DPI150 compact 70px, thuong 78px, khong chong cat.
    int cardH=tfView?tfDelayCardHeight(compactCtrl):(compactCtrl?30:40);
    card.setBounds(6,nextRow(cardH),w,cardH);}
   addEngineButton.setButtonText(tfView?"+ TF Engine":"+ Spectrum Engine");
   addEngineButton.setEnabled(declared<4);
   addEngineButton.setBounds(6,nextRow(rowH),w,rowH);}
  peakHoldButton.setVisible(false);engineBox.setVisible(false);
  if(showTimer)timerLabel.setBounds(6,nextRow(20),w,20);
  {int y=nextRow(compactCtrl?20:22);
   viewButton.setBounds(6,y,w/2-3,compactCtrl?20:22);
   timerViewButton.setBounds(6+w/2,y,w/2-3,compactCtrl?20:22);}
  genTitle.setJustificationType(juce::Justification::centredLeft);
  genTitle.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::bold));
  genTitle.setMinimumHorizontalScale(0.75f);
  {int gy=nextRow(compactCtrl?16:22);
   genTitle.setBounds(6,gy,w*62/100,compactCtrl?16:22);
   stage5PopupButton.setBounds(6+w*64/100,gy,w*36/100-2,compactCtrl?16:22);}
  {int genRowH=compactCtrl?23:rowH;int y=nextRow(genRowH);
   // run163: tach Generator thanh 3 hang de khong o nao bi "..." o
   // DPI100/125/150. Hang 1: loai tin hieu tron chieu rong Ctrl
   // (150px DPI150, 170px DPI100) hien ro Noise/Pink Sweep.
   genBox.setBounds(6,y,w-2,genRowH);}
  {int genRowH=compactCtrl?23:rowH;int y=nextRow(genRowH);
   // Hang 2: nut - 20% (30px DPI150) + o muc sua duoc 58% (87px
   // DPI150, 98px DPI100) + nut + 20%; truoc day o muc chi 39px va
   // nut + chi 13px nen "-48 dB"/"+" bi cat thanh "...".
   genMinusButton.setBounds(6,y,w*20/100,genRowH);
   genLevelEditor.setBounds(6+w*21/100,y,w*58/100,genRowH);
   genPlusButton.setBounds(6+w*80/100,y,w*20/100-2,genRowH);}
  {int genRowH=compactCtrl?23:rowH;int y=nextRow(genRowH);
   // Hang 3: Output 52% + Bat/Tat Pink 46% (67px DPI150) cao 27.
   genOutputBox.setBounds(6,y,w*52/100,genRowH);
   pinkButton.setBounds(6+w*54/100,y,w*46/100-2,genRowH);}
  {int genRowH=compactCtrl?23:rowH;int y=nextRow(genRowH);
   genFreqEditor.setBounds(6,y,w*48/100,genRowH);
   genWavButton.setBounds(6+w*50/100,y,w*50/100-2,genRowH);}
  // Nhan Generator du 2 dong (Yeu cau/RMS/peak/Trim khong cat "..."):
  // compact 36px thay 22, chu xuong dong that trong be ngang Ctrl.
  genLabel.setJustificationType(juce::Justification::topLeft);
  {int y=nextRow(compactCtrl?36:38);genLabel.setBounds(6,y,w-2,compactCtrl?36:38);}
  ctrlContent.setSize(cw,juce::jmax(ch,cy+4));
  ctrlViewport.setScrollBarsShown(cy+4>ch,false);
 }else{
  for(int i=0;i<dataContent.getNumChildComponents();++i)
   dataContent.getChildComponent(i)->setVisible(true);
  for(int i=0;i<ctrlContent.getNumChildComponents();++i)
   ctrlContent.getChildComponent(i)->setVisible(true);
  for(auto*c:{(juce::Component*)&pauseButton,(juce::Component*)&timerButton,
              (juce::Component*)&ctrlGearButton,(juce::Component*)&addEngineButton,
              (juce::Component*)&viewButton,(juce::Component*)&timerViewButton,
              (juce::Component*)&genMinusButton,(juce::Component*)&genPlusButton,
              (juce::Component*)&genOutputBox,(juce::Component*)&readoutUnit,
              (juce::Component*)&readoutMax,(juce::Component*)&avgLabel,
              (juce::Component*)&genTitle,(juce::Component*)&timerLabel,
              (juce::Component*)&searchIcon,(juce::Component*)&dataInfoButton})
   c->setVisible(false);
  trackButton.setVisible(false);
  for(int i=0;i<4;++i){specCards[i].setVisible(false);tfCards[i].setVisible(false);} engineEmptyHint.setVisible(false);
  status.setVisible(false); // I-O/status trong Config, khong tren man chinh
  captureLastButton.setButtonText(juce::String::fromUTF8("Xóa trace"));
  dataTitle.setJustificationType(juce::Justification::centredLeft);
  ctrlTitle.setJustificationType(juce::Justification::centredLeft);
  ctrlReadout.setFont(juce::FontOptions("Segoe UI",20.0f,juce::Font::bold));
  ctrlReadout.setJustificationType(juce::Justification::centred);
 stack(dataContent,dataW,{{&dataTitle,30},{&groupLabels[0],26},{&sessionLabel,44},{&traceTreeLabel,150},{&dataMenuButton,38},{&searchEditor,38},{&searchLabel,24},{&captureIdxBox,40},{&captureHideButton,42},{&captureLastButton,42},{&captureClearButton,46}});
 stack(ctrlContent,ctrlW,{{&ctrlTitle,30},{&groupLabels[1],26},{&modeButtons[0],38},{&ctrlReadout,68},{&specAvgBox,38},{&startButton,ctrlW<216?86:40},{&tfChanBox,38},{&engineBox,38},{&genBox,38},{&genFreqEditor,38},{&genLevelEditor,38},{&genTrimEditor,38},{&genPlayButton,40},{&peakHoldButton,38},
 {&groupLabels[2],26},{&backendBox,38},{&inputBox,48},{&outputBox,48},{&rateBox,38},{&bufferBox,38},{&refreshButton,42},{&openButton,40},
 {&groupLabels[3],26},{&pinkButton,46},{&pink24Button,56},{&analyzeButton,46},{&goldenButton,42},{&genWavButton,40},{&genLabel,62},{&stage5PopupButton,40},{&polarityButton,46},
 {&groupLabels[4],26},{&subBox,38},
 {&groupLabels[5],26},{&captureTFButton,40},{&captureAllButton,42},{&tfSelBox,38},{&tfAvgBox,38},{&tfEnableButton,40},{&tfDelayBox,38},{&tfDelaySlider,38},{&tfNameEditor,38},{&specNameEditor,38},{&tfColorBox,38},{&tfDeviceBox,38},{&specWeightBox,38},{&fftBox,38},{&tfLabel,80},
 {&groupLabels[6],26},{&splWeightBox,38},{&splSpeedBox,38},{&calOffsetEditor,38},{&splResetButton,40},{&splExportButton,40},{&scopeButton,40},{&scopeTimeBox,38},{&scopeVoltBox,38},{&scopeTrigEditor,38},{&scopeFreezeButton,40},{&splLabel,100},
 {&groupLabels[7],26},{&micCorrButton,44},{&micCorrClearButton,40},{&importCsvButton,44},{&cohBlankBox,38},{&gdButton,40},{&unwrapButton,40},{&delayTrackButton,40},{&applyIrButton,40},{&mtwStartEditor,38},{&mtwLenEditor,38},{&mtwButton,44}});
 {int w=juce::jmax(120,ctrlW-18),bw=w/3;
  for(int i=0;i<3;++i)modeButtons[i].setBounds(4+i*bw,70,bw-3,38);
  int iy=startButton.getY();
  startButton.setBounds(4,iy,bw-3,40);stopButton.setBounds(4+bw,iy,bw-3,40);
  peakResetButton.setBounds(4+2*bw,iy,bw-3,40);
  bool narrow=ctrlW<230;
  findDelayButton.setButtonText(narrow?juce::String::fromUTF8("Delay"):juce::String::fromUTF8("\u23f1 Delay"));
  startButton.setButtonText(narrow?juce::String::fromUTF8("Chạy"):juce::String::fromUTF8("\u25b6 Chạy"));
  stopButton.setButtonText(narrow?juce::String::fromUTF8("Dừng"):juce::String::fromUTF8("\u25a0 Dừng"));
  peakResetButton.setButtonText(narrow?juce::String::fromUTF8("Peak"):juce::String::fromUTF8("\u21ba Peak"));
  if(ctrlW<216){int hw=w/2;
   findDelayButton.setBounds(4,iy,hw-3,40);startButton.setBounds(4+hw,iy,hw-3,40);
   stopButton.setBounds(4,iy+43,hw-3,40);peakResetButton.setBounds(4+hw,iy+43,hw-3,40);}
  else{int qw=w/4;findDelayButton.setBounds(4,iy,qw-3,40);startButton.setBounds(4+qw,iy,qw-3,40);
   stopButton.setBounds(4+2*qw,iy,qw-3,40);peakResetButton.setBounds(4+3*qw,iy,w-3*qw-3,40);}}
 }
 tabButton.setVisible(showTab);title.setVisible(false);tabBox.setVisible(showTab);addTabButton.setVisible(showTab);
 tabStartButton.setVisible(showTab);tabStopButton.setVisible(showTab);tabPresetBox.setVisible(showTab);
 dataTitle.setText(mode==1?"Impulse":(mode==2?"SPL":(tfView?"Transfer Function":"Spectrum")),juce::dontSendNotification);
 ctrlTitle.setText(mode==1?"Impulse":(mode==2?"SPL":(tfView?"Transfer Function":"Spectrum")),juce::dontSendNotification);
 auto centre=centreArea.reduced(5,4);
 readoutArea=centre.removeFromTop(L.compactH?26:30);cursorLabel.setBounds(readoutArea);
 cursorLabel.setFont(juce::FontOptions("Segoe UI",L.compactW?16.0f:19.0f,juce::Font::bold));
 result.setVisible(!specCompact);
 if(specCompact){result.setBounds(centre.getX(),centre.getBottom(),centre.getWidth(),1);}
 else{result.setBounds(centre.removeFromBottom(L.compactH?40:42));
  centre.removeFromBottom(showMeters?(centreArea.getWidth()<712?76:44):6);}
 if(!tfView){int h=centre.getHeight();if(showSpectroFrame){rtaArea=centre.removeFromTop(h*68/100);centre.removeFromTop(6);spectroArea=centre;}else{rtaArea=centre;spectroArea={};}scopeArea={};tfArea={};}
 else{int h=centre.getHeight();
  if(!showTfFrame){tfArea={};scopeArea=centre;}
  else if(showScope){scopeArea=centre.removeFromTop(h*26/100);centre.removeFromTop(6);tfArea=centre;}
  else{scopeArea={};tfArea=centre;}
  rtaArea={};spectroArea={};}
 // O chon goc khung nhu Suite: kenh phai-tren, Oct phai-duoi trong khung.
 octBox.setVisible(!tfView&&mode==0);specChanBox.setVisible(false);tfOctBox.setVisible(false);tfPhaseOctBox.setVisible(false);
 for(int i=0;i<2;++i)specFrameBox[i].setVisible(!tfView&&mode==0&&(i==0||showSpectroFrame));
 for(int i=0;i<3;++i)tfFrameBox[i].setVisible(tfView&&showTfFrame);
 closeSpecButton.setVisible(!tfView&&mode==0);
 if(!tfView&&!rtaArea.isEmpty()){
  juce::Rectangle<int> slots[2]={rtaArea,spectroArea};
  for(int i=0;i<2;++i)if(!slots[i].isEmpty()){
   auto plot=spectrumFrameType[i]==0?mn::ui::spectrumPlotArea(slots[i]):mn::ui::spectroPlotArea(slots[i]);
   specFrameBox[i].setBounds(plot.getX()+4,plot.getY()+2,spectrumFrameType[i]==0?62:104,22);}
  auto plot=mn::ui::spectrumPlotArea(slots[0]);
  octBox.setBounds(plot.getRight()-114,plot.getBottom()-26,78,22);
  traceBox.setBounds(plot.getRight()-226,plot.getY()+2,168,22);
  if(spectroArea.isEmpty())
   closeSpecButton.setBounds(rtaArea.getX()+6,rtaArea.getBottom()-28,22,22);
  else
   closeSpecButton.setBounds(spectroArea.getX()+4,spectroArea.getY()+4,24,22);
  closeSpecButton.setButtonText(showSpectroFrame?"X":"+");}
 traceBox.setVisible(mode==0);
 for(int i=0;i<3;++i)closeTfSlotButton[i].setVisible(tfView&&showTfFrame&&tfSlotVisible[i]);
 if(tfView&&!tfArea.isEmpty()){
  auto fr=mn::ui::tfSlotAreas(tfArea,tfSlotVisible);
  juce::Rectangle<int> slots[3]={fr.lin,fr.phase,fr.mag};
  int magSlot=-1,phaseSlot=-1;
  for(int i=0;i<3;++i){if(!tfSlotVisible[i]){tfFrameBox[i].setVisible(false);continue;}
   tfFrameBox[i].setVisible(true);
   auto plot=mn::ui::tfPlotArea(slots[i],tfFrameType[i]==2);
   tfFrameBox[i].setBounds(plot.getX()+6,plot.getY()+4,juce::jmin(104,juce::jmax(76,plot.getWidth()/3)),plot.getHeight()<70?24:28);
   closeTfSlotButton[i].setBounds(slots[i].getX()+4,slots[i].getY()+4,22,22);
   if(i==0)traceBox.setBounds(plot.getRight()-174,plot.getY()+2,168,22);
   if(i==2)magSlot=i;
   if(i==1)phaseSlot=i;}
  if(magSlot>=0){auto plot=mn::ui::tfPlotArea(slots[magSlot],true);
   tfOctBox.setVisible(true);
   tfOctBox.setBounds(plot.getRight()-140,plot.getBottom()-30,100,26);}
  if(phaseSlot>=0){auto plot=mn::ui::tfPlotArea(slots[phaseSlot],false);
   tfPhaseOctBox.setVisible(true);
   tfPhaseOctBox.setBounds(plot.getRight()-140,plot.getBottom()-30,100,26);}}
 gearButton.setVisible(mode==0);
 if(tfView&&!tfArea.isEmpty())
  // run156: banh rang trong khung Magnitude, trai Oct, khong che 16k/Frequency.
  gearButton.setBounds(tfArea.getRight()-202,tfArea.getBottom()-50,24,24);
 else if(specCompact&&!rtaArea.isEmpty())
  gearButton.setBounds(centreArea.getRight()-30,rtaArea.getBottom()-60,24,24);
 else gearButton.setBounds(centreArea.getRight()-36,centreArea.getBottom()-36,32,32);
 styleGraphCombos();
 closeTfButton.setVisible(tfView&&(!showTfFrame||!tfSlotVisible[0]||!tfSlotVisible[1]||!tfSlotVisible[2]));
 if(tfView&&!tfArea.isEmpty())closeTfButton.setBounds(tfArea.getX()+30,tfArea.getY()+4,34,22);
 closeTfButton.setButtonText("+TF");
 closeTfButton.setTooltip(juce::String::fromUTF8("Mở lại mọi khung TF Lin/Log/ETC, Phase, Magnitude"));
 repaintPanels(); // doi view/engine/DPI: xoa bong chu cu o Ctrl/Data
}
void MainComponent::paint(juce::Graphics& g){
 // Ve do thi tach sang GraphPaint (run102): MainComponent chi gom trang thai.
 mn::ui::GraphPaintState s;
 s.lightSkin=lightSkin; s.peakHoldOn=peakHoldOn; s.showMeters=false; // meters trong I-O/readout, khong de len view Suite
 s.lockedCursor=lockedCursor; s.mode=mode; s.engineCount=engineCount;
 s.selectedEngine=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
 for(int i=0;i<2;++i)s.spectrumFrameType[i]=spectrumFrameType[i];
 for(int i=0;i<3;++i){s.tfFrameType[i]=tfFrameType[i];s.tfSlotVisible[i]=tfSlotVisible[i];} s.tfMagTop=tfMagTop;s.tfMagBottom=tfMagBottom;
 s.tfTopMode=juce::jlimit(0,2,engine.tfSettings[s.selectedEngine].tfTopMode);
 s.tfFrameType[0]=s.tfTopMode==0?0:(s.tfTopMode==1?3:4);
 s.irDemo=irDemo||(captureDemo&&tfView);s.tfEngineCount=tfEngineCount;
 s.dbTop=dbTop; s.dbBottom=dbBottom; s.fMin=fMin; s.fMax=fMax;
 s.lockedHz=lockedHz; s.splLeqEnergy=splLeqEnergy/0.05; s.splLeqCount=splLeqCount;
 s.splPeakA=splPeakA; s.splCalOffset=splMeter.calOffset; s.splChannel=splChannel(); s.splCalibrated=splCalState.calibratedFor(splChannel(),splDeviceKey(splChannel())); s.resultY=result.getY();
 s.menuArea=menuArea; s.tabArea=tabArea; s.dataArea=dataArea;
 s.centreArea=centreArea; s.ctrlArea=ctrlArea; s.commandArea=commandArea;
 s.rtaArea=rtaArea; s.spectroArea=spectroArea; s.scopeArea=scopeArea; s.tfArea=tfArea;
 s.lastFrame=&lastFrame; s.specFrames=specFrames; s.lastTF=&lastTF; s.lastTFPhase=&lastTFPhase; s.lastTFs=lastTFs;
 s.capture=&capture; s.spectroHistory=&spectroHistory; s.irCache=&irCache;
 s.tfView=tfView; s.selectedCapture=captureIdxBox.getSelectedId()-1;
 s.tfSettings=engine.tfSettings;
 for(int i=0;i<4;++i)s.traceDbOffset[i]=traceDbOffset[i];
 {int sn=scopeTimeBox.getSelectedId()==1?240:(scopeTimeBox.getSelectedId()==2?960:4800);
  s.scope=scopeFrozen?frozenScope:engine.scopeRing().window(sn,clampFinite(-1.0,1.0,scopeTrigEditor.getText().getDoubleValue()),true);
  s.scopeVolt=scopeVoltBox.getSelectedId()==1?0.1:(scopeVoltBox.getSelectedId()==2?0.5:1.0);}
 auto& m=engine.meters();
 s.inRmsL=m.inRmsL.load(); s.inPeakL=m.inPeakL.load();
 s.inRmsR=m.inRmsR.load(); s.inPeakR=m.inPeakR.load();
 s.outPeakL=m.outPeakL.load(); s.outPeakR=m.outPeakR.load();
 s.frames=m.frames.load(); s.xruns=m.xruns.load();
 qMarks=feedbackDetector.marks();for(auto&mk:qMarks)mk.notchGainDb=notchStepDb(mk.notchGainDb);s.feedbackMarks=&qMarks;
 s.liveIr=&liveIr; s.irTracking=delayTracking; s.irTrackedMs=irTracker.locked?irTracker.trackedMs:-1;
 s.cohBlankThr=cohBlankBox.getSelectedId()==2?0.5
   :(cohBlankBox.getSelectedId()==3?0.7
   :(cohBlankBox.getSelectedId()==4?0.9:0.0));
 s.showUnwrap=unwrapButton.getToggleState();
 s.showGroupDelay=gdButton.getToggleState();
 if(mtw.valid){s.mtwHz=&mtw.hz;s.mtwDb=&mtw.magDb;}
 s.splSummary=splMeter.summary(); s.pinkOn=engine.pinkEnabled(); s.pinkDb=engine.pinkLevelDbfs();
 s.engineRunning=m.running.load();
 if(tfEngineCount<=0)
  s.tfHint=juce::String::fromUTF8("Chưa khai TF Engine — bấm + TF Engine để khai cổng");
 else if(!m.running.load())
  s.tfHint=m.frames.load()>0
   ?juce::String::fromUTF8("Đang dừng đo — bấm Chạy ở thanh phải")
   :juce::String::fromUTF8("Chưa mở thiết bị — bấm Mở thiết bị, rồi Chạy");
 else if(!lastTF.valid)
  s.tfHint=juce::String::fromUTF8("Đang chạy — phát Pink, chờ TF hợp lệ");
 s.cursorInSpectrum=cursorInSpectrum; s.cursorHz=cursorHz; s.cursorDb=cursorDb;
 mn::ui::paintGraphs(g,s);
 if(tfView&&selHzHi>selHzLo&&selHzLo>0&&!tfArea.isEmpty()){
  auto fr2=mn::ui::tfSlotAreas(tfArea,tfSlotVisible);
  juce::Rectangle<int> sl[2]={fr2.phase,fr2.mag};
  g.setColour(juce::Colours::cyan.withAlpha(0.85f));
  for(int i=0;i<2;++i){if(sl[i].isEmpty())continue;
   auto plot=sl[i].withTrimmedLeft(52).withTrimmedBottom(20);
   auto xOf=[&](double hz){double f=std::log(hz/fMin)/std::log(fMax/fMin);
    return plot.getX()+(int)std::lround(juce::jlimit(0.0,1.0,f)*plot.getWidth());};
   g.drawRect(xOf(selHzLo),plot.getY(),juce::jmax(1,xOf(selHzHi)-xOf(selHzLo)),plot.getHeight(),2);}}
 if(!tfView&&selHzHi>selHzLo&&selHzLo>0&&!rtaArea.isEmpty()){
  auto plot=rtaArea.withTrimmedLeft(54).withTrimmedBottom(34);
  auto xOf=[&](double hz){double f=std::log(hz/fMin)/std::log(fMax/fMin);
   return plot.getX()+(int)std::lround(juce::jlimit(0.0,1.0,f)*plot.getWidth());};
  g.setColour(juce::Colours::cyan.withAlpha(0.85f));
  g.drawRect(xOf(selHzLo),plot.getY(),juce::jmax(1,xOf(selHzHi)-xOf(selHzLo)),plot.getHeight(),2);}
}

bool MainComponent::saveSettings(){ if(loadingSettings||initialView.isNotEmpty())return false; // --view demo khong ghi settings that
 if(captureDemo||irDemo||feedbackDemo)return false; // anh CI mau khong ghi settings that
 // Sanitize truoc schema all-or-nothing: 1 gia tri UI ngoai bien
 // khong duoc lam mat toan bo settings.
 dbTop=juce::jlimit(-60.0,30.0,std::isfinite(dbTop)?dbTop:-12.0);
 dbBottom=juce::jlimit(-140.0,dbTop-6.0,std::isfinite(dbBottom)?dbBottom:-96.0);
 fMin=juce::jlimit(10.0,19999.0,std::isfinite(fMin)?fMin:20.0);
 fMax=juce::jlimit(fMin*2.0+1.0,40000.0,std::isfinite(fMax)?fMax:20000.0);
 for(int i=0;i<4;++i){auto&st=engine.tfSettings[i];
  st.delayMs=juce::jlimit(-100.0,100.0,std::isfinite(st.delayMs)?st.delayMs:0.0);
  if(tfNames[i].isEmpty())tfNames[i]="TF"+juce::String(i+1);
  tfNames[i]=tfNames[i].substring(0,64);
  st.specName=st.specName.substring(0,64);}
 friendlyInName=friendlyInName.substring(0,256);
 friendlyOutName=friendlyOutName.substring(0,256);
 for(int i=0;i<8;++i)if(inChanName[i].length()>64)inChanName[i]="In"+juce::String(i+1);
 for(int i=0;i<2;++i)if(outChanName[i].length()>64)outChanName[i]=i==0?"Left":"Right";
 for(auto&pr:presets){pr.dbTop=juce::jlimit(-60.0,30.0,std::isfinite(pr.dbTop)?pr.dbTop:-12.0);
  pr.dbBottom=juce::jlimit(-140.0,pr.dbTop-6.0,std::isfinite(pr.dbBottom)?pr.dbBottom:-96.0);
  pr.fMin=juce::jlimit(10.0,19999.0,std::isfinite(pr.fMin)?pr.fMin:20.0);
  pr.fMax=juce::jlimit(pr.fMin*2.0+1.0,40000.0,std::isfinite(pr.fMax)?pr.fMax:20000.0);}
 if((int)tabs.size()>9)tabs.resize(9);
 activeTab=juce::jlimit(0,juce::jmax(0,(int)tabs.size()-1),activeTab);
 auto* obj=new juce::DynamicObject();
 obj->setProperty("schemaVersion",mn::SettingsStore::schemaVersion);
 obj->setProperty("oct",selId(octBox,1,5,1)); obj->setProperty("suiteSpectrumV2",true); obj->setProperty("genOutputMask",engine.generatorOutputMask());
 obj->setProperty("genType",engine.generatorType());
 obj->setProperty("genFreq",engine.generatorFreq());
 obj->setProperty("genLevelDb",engine.generatorRequestedLevelDb()); obj->setProperty("engines",engineCount);
 obj->setProperty("specEngines",specEngineCount);obj->setProperty("tfEngines",tfEngineCount);
 obj->setProperty("friendlyIn",friendlyInName);obj->setProperty("friendlyOut",friendlyOutName);
 obj->setProperty("loopback",engine.loopbackEnabled());obj->setProperty("activeOutputPreset",activeOutputPreset);
 for(int i=0;i<8;++i){obj->setProperty("inChanName"+juce::String(i),inChanName[i]);
  if(i<2)obj->setProperty("outChanName"+juce::String(i),outChanName[i]);
  obj->setProperty("calOffsetCh"+juce::String(i),calOffsetCh[i]);
  if(i<2)obj->setProperty("trimDb"+juce::String(i),engine.outputTrimDb(i));
  obj->setProperty("inChanUse"+juce::String(i),inChanUse[i]);
  if(i<2)obj->setProperty("outChanUse"+juce::String(i),outChanUse[i]);}
 for(int i=0;i<9;++i){obj->setProperty("outputPreset"+juce::String(i),outputPresetNames[i]);obj->setProperty("configName"+juce::String(i),configNames[i]);obj->setProperty("configValid"+juce::String(i),configValid[i]);obj->setProperty("configMode"+juce::String(i),configMode[i]);obj->setProperty("configTf"+juce::String(i),configTf[i]);}
 obj->setProperty("backend",validBackendIdInt(backendBox.getSelectedId())?backendBox.getSelectedId():5); // Unknown giu 5 khi luu settings
 obj->setProperty("rate",desiredRateId(rateBox)); obj->setProperty("buffer",desiredBufferId(bufferBox));
 for(int i=0;i<4;++i){obj->setProperty("tfDelay"+juce::String(i),engine.tfSettings[i].delayMs);
  obj->setProperty("tfAvg"+juce::String(i),engine.tfSettings[i].avgDepth);
  obj->setProperty("tfOct"+juce::String(i),engine.tfSettings[i].bandsPerOctave);
  obj->setProperty("tfPhaseOct"+juce::String(i),engine.tfSettings[i].phaseBandsPerOctave);
  obj->setProperty("tfTopMode"+juce::String(i),juce::jlimit(0,2,engine.tfSettings[i].tfTopMode));
  obj->setProperty("tfOn"+juce::String(i),engine.tfSettings[i].enabled);
  obj->setProperty("tfMeaCh"+juce::String(i),engine.tfSettings[i].meaCh);
  obj->setProperty("tfRefCh"+juce::String(i),engine.tfSettings[i].refCh);
  obj->setProperty("specBands"+juce::String(i),engine.tfSettings[i].specBands);
  obj->setProperty("tfDeviceId"+juce::String(i),engine.tfSettings[i].deviceId);
  obj->setProperty("specWeight"+juce::String(i),engine.tfSettings[i].specWeight);
  obj->setProperty("specChan"+juce::String(i),engine.tfSettings[i].specChan);
  obj->setProperty("specAvg"+juce::String(i),engine.tfSettings[i].specAvg);
  obj->setProperty("specFft"+juce::String(i),engine.tfSettings[i].specFft);
  obj->setProperty("tfName"+juce::String(i),tfNames[i]);
  obj->setProperty("tfColor"+juce::String(i),tfColors[i]);
  obj->setProperty("specName"+juce::String(i),engine.tfSettings[i].specName);
  obj->setProperty("specColor"+juce::String(i),engine.tfSettings[i].specColor);}
 obj->setProperty("sessionSavedAt",juce::Time::getCurrentTime().toISO8601(true));
 int ii=inputBox.getSelectedId()-1,oo=outputBox.getSelectedId()-1;
 // Thiet bi da luu vang mat (rut USB): giu ID cu, khong ghi de mac dinh.
 if(ioInTicked&&ii>=0&&ii<(int)devices.size())persistedInputId=devices[(size_t)ii].id;
 if(ioOutTicked&&oo>=0&&oo<(int)devices.size())persistedOutputId=devices[(size_t)oo].id;
 obj->setProperty("inputDeviceId",persistedInputId);
 obj->setProperty("outputDeviceId",persistedOutputId);
 { // 4 truong ASIO root (Some chot): driver/clsid/pair/legacy cung ten ConfigSnapshot
  auto asioName=[this](const juce::String&id){for(auto&d:devices)if(d.id==id)return d.name;return juce::String();};
  const bool inAsio=persistedInputId.startsWith("asio:");
  const juce::String asioId=inAsio?persistedInputId
      :(persistedOutputId.startsWith("asio:")?persistedOutputId:juce::String());
  juce::String clsid,driver;
  if(asioId.isNotEmpty()){const auto rest=asioId.substring(5);
   if(rest.startsWithChar('{'))clsid=rest;else driver=rest;
   if(driver.isEmpty())driver=asioName(asioId);}
  obj->setProperty("asioDriver",driver);
  obj->setProperty("asioClsid",clsid);
obj->setProperty("asioPair",persistedPairStart);
  obj->setProperty("legacyDriver",driver);}
 obj->setProperty("ioInTicked",ioInTicked);obj->setProperty("ioOutTicked",ioOutTicked);

 // UI/preset/tab (run93)
 if(activeTab>=0&&activeTab<(int)tabs.size())
  tabs[(size_t)activeTab]={tabs[(size_t)activeTab].name,tfView,showData,showCtrl,mode};
 obj->setProperty("uiMode",mode);
 obj->setProperty("uiTfView",tfView);
 obj->setProperty("uiShowData",showData);
 obj->setProperty("uiShowCtrl",showCtrl);
 obj->setProperty("uiShowTab",showTab);
 obj->setProperty("uiShowCommand",showCommand);
 obj->setProperty("uiShowMeters",showMeters);
 obj->setProperty("uiLightSkin",skinToPersist()); // arg ep skin khong ghi de settings (run105)
 obj->setProperty("uiDbTop",dbTop);
 obj->setProperty("uiDbBottom",dbBottom);
 obj->setProperty("uiFMin",fMin);
 obj->setProperty("uiFMax",fMax);
 for(int i=0;i<2;++i)obj->setProperty("specFrameType"+juce::String(i),spectrumFrameType[i]);
 for(int i=0;i<3;++i)obj->setProperty("tfFrameType"+juce::String(i),tfFrameType[i]);
 obj->setProperty("uiTabCount",juce::jlimit(1,9,(int)tabs.size()));
 obj->setProperty("uiActiveTab",juce::jlimit(0,8,activeTab));
 for(int i=0;i<9;++i){juce::String s(i);
  TabState ts=i<(int)tabs.size()?tabs[(size_t)i]:TabState{"Tab "+juce::String(i+1)};
  obj->setProperty("tabName"+s,ts.name);
  obj->setProperty("tabTfView"+s,ts.tfView);
  obj->setProperty("tabShowData"+s,ts.showData);
  obj->setProperty("tabShowCtrl"+s,ts.showCtrl);
  obj->setProperty("tabMode"+s,ts.mode);
  auto&pr=presets[i];
  obj->setProperty("presetValid"+s,pr.valid);
  obj->setProperty("presetTfView"+s,pr.tfView);
  obj->setProperty("presetShowData"+s,pr.showData);
  obj->setProperty("presetShowCtrl"+s,pr.showCtrl);
  obj->setProperty("presetShowTab"+s,pr.showTab);
  obj->setProperty("presetShowCommand"+s,pr.showCommand);
  obj->setProperty("presetShowMeters"+s,pr.showMeters);
  obj->setProperty("presetLight"+s,pr.light);
  obj->setProperty("presetMode"+s,pr.mode);
  obj->setProperty("presetDbTop"+s,pr.dbTop);
  obj->setProperty("presetDbBottom"+s,pr.dbBottom);
  obj->setProperty("presetFMin"+s,pr.fMin);
  obj->setProperty("presetFMax"+s,pr.fMax);}
 obj->setProperty("showSpectroFrame",showSpectroFrame);
 obj->setProperty("showArchived",showArchived);
 obj->setProperty("tfMagTop",tfMagTop);obj->setProperty("tfMagBottom",tfMagBottom);
 for(int i=0;i<3;++i)obj->setProperty("tfSlotVisible"+juce::String(i),tfSlotVisible[i]);
 obj->setProperty("dataFolderCount",dataFolders.size());
 for(int i=0;i<dataFolders.size();++i)obj->setProperty("dataFolder"+juce::String(i),dataFolders[i]);
 syncTraceMeta();
 for(int i=0;i<32;++i){obj->setProperty("traceFolder"+juce::String(i),
   i<(int)traceFolder.size()?traceFolder[(size_t)i]:-1);
  obj->setProperty("traceArchived"+juce::String(i),
   i<(int)traceArchived.size()?(bool)traceArchived[(size_t)i]:false);}
 capture.writeTo(*obj);
 juce::String saveError;
 if(settingsStore.save(juce::var(obj),settingsCorrupt,&saveError)){
  settingsCorrupt=false; // chi xoa khi luu that thanh cong (verify sau ghi)
  auto okText=juce::String::fromUTF8("Đã lưu cài đặt.");
  if(result.getText().startsWith(juce::String::fromUTF8("LỖI LƯU CÀI ĐẶT")))
   result.setText(okText,juce::dontSendNotification);
  if(status.getText().startsWith(juce::String::fromUTF8("LỖI LƯU CÀI ĐẶT")))
   status.setText(okText,juce::dontSendNotification);
  return true;
 }
 // Luu loi: bao ro o result + status, giu nguyen settingsCorrupt de lan
 // luu sau van sao luu file hong; khong bao thanh cong gia.
 auto errText=juce::String::fromUTF8("LỖI LƯU CÀI ĐẶT: ")
  +(saveError.isNotEmpty()?saveError:juce::String::fromUTF8("không ghi được settings.json"))
  +juce::String::fromUTF8(" (cài đặt chưa được lưu; bản tốt trên đĩa giữ nguyên)");
 result.setText(errText,juce::dontSendNotification);cursorLabel.setText(errText,juce::dontSendNotification);
 status.setText(errText,juce::dontSendNotification);
 return false;
}
void MainComponent::loadSettings(bool appStart){ loadingSettings=true;
 // Ep tat Generator TRUOC khi ap Trim/settings bat ky: nap settings
 // khi dang phat ma Trim +24 ap truoc lenh tat o duoi gay bung tieng.
 invalidateGenPending();
 engine.setPinkEnabled(false,engine.generatorRequestedLevelDb());
 auto selectById=[this](juce::ComboBox&box,const juce::String&id){
  for(size_t i=0;i<devices.size();++i)if(devices[i].id==id&&box.indexOfItemId((int)i+1)>=0){box.setSelectedId((int)i+1,juce::dontSendNotification);return;}};
 auto doc=settingsStore.load();
 if(!doc.exists){ // import txt PowerShell v0630 canh app (Some chot): thieu truyen rong
  auto exeDir=juce::File::getSpecialLocation(juce::File::currentExecutableFile)
      .getParentDirectory();
  auto readTxt=[&](const char* n){auto f=exeDir.getChildFile(n);
   return f.existsAsFile()?f.loadFileAsString():juce::String();};
  const auto uiT=readTxt("NghiaRTA-settings.txt");
  const auto tfT=readTxt("NghiaRTA-tf-engines.txt");
  const auto spT=readTxt("NghiaRTA-spectrum-engines.txt");
  const auto ioT=readTxt("NghiaRTA-io.txt")+"\n"+readTxt("NghiaRTA-config.txt");
  if(uiT.isNotEmpty()||tfT.isNotEmpty()||spT.isNotEmpty()
     ||ioT.trim().isNotEmpty()){
   juce::var imported;juce::String importError;
   if(mn::SettingsStore::importLegacyV0630(uiT,tfT,spT,ioT,imported,&importError)
      &&settingsStore.save(imported,false,&importError))
    doc=settingsStore.load();
   else loadNotice=juce::String::fromUTF8("Không nhập được settings PowerShell v0630: ")
    +importError+" ";}}
 if(!doc.exists){persistedLightSkin=false;lightSkin=forcedSkinOverride>=0?forcedSkinOverride==1:false;loadingSettings=false;applyForcedSkin();return;}
 if(doc.corrupt){settingsCorrupt=true;persistedLightSkin=false;lightSkin=forcedSkinOverride>=0?forcedSkinOverride==1:false;loadingSettings=false;applyForcedSkin();
  result.setText(juce::String::fromUTF8("Cài đặt hỏng cả settings.json và settings.bak.json (")+doc.error+juce::String::fromUTF8("): dùng mặc định; lần lưu sau sẽ sao lưu file hỏng thành .corrupt.json trước khi ghi."),juce::dontSendNotification);return;}
 auto v=doc.root;
 loadNotice=doc.usedBackup?juce::String::fromUTF8("settings.json hỏng: đã nạp bản dự phòng settings.bak.json. "):"";
 result.setText(loadNotice+juce::String::fromUTF8("Đã nạp ")+juce::String((int)v.getProperty("sessionTraces",0))+juce::String::fromUTF8(" trace đã chụp"),juce::dontSendNotification);
 for(int i=0;i<4;++i){engine.tfSettings[i].delayMs=(double)v.getProperty("tfDelay"+juce::String(i),0.0);
  engine.tfSettings[i].avgDepth=(int)v.getProperty("tfAvg"+juce::String(i),6);
  engine.tfSettings[i].bandsPerOctave=(int)v.getProperty("tfOct"+juce::String(i),6);
  engine.tfSettings[i].phaseBandsPerOctave=(int)v.getProperty("tfPhaseOct"+juce::String(i),12);
  engine.tfSettings[i].tfTopMode=juce::jlimit(0,2,(int)v.getProperty("tfTopMode"+juce::String(i),0));
  engine.tfSettings[i].enabled=(bool)v.getProperty("tfOn"+juce::String(i),true);
  engine.setTfChannels(i,(int)v.getProperty("tfMeaCh"+juce::String(i),0),
                         (int)v.getProperty("tfRefCh"+juce::String(i),1));
  engine.tfSettings[i].specBands=(int)v.getProperty("specBands"+juce::String(i),48);
  engine.tfSettings[i].deviceId=v.getProperty("tfDeviceId"+juce::String(i),"").toString();
  engine.tfSettings[i].specWeight=(int)v.getProperty("specWeight"+juce::String(i),0);
  engine.tfSettings[i].specChan=(int)v.getProperty("specChan"+juce::String(i),0);
  engine.tfSettings[i].specAvg=(int)v.getProperty("specAvg"+juce::String(i),4);
  engine.tfSettings[i].specFft=(int)v.getProperty("specFft"+juce::String(i),8192);
  engine.tfSettings[i].specName=v.getProperty("specName"+juce::String(i),"").toString();
  tfNames[i]=v.getProperty("tfName"+juce::String(i),tfNames[i]).toString();
  tfColors[i]=(int)v.getProperty("tfColor"+juce::String(i),0);
  engine.tfSettings[i].specColor=(int)v.getProperty("specColor"+juce::String(i),tfColors[i]);
  if(engine.tfSettings[i].specName.isEmpty())engine.tfSettings[i].specName=tfNames[i]+" Spectrum";}
 capture.readFrom(v);
 showSpectroFrame=(bool)v.getProperty("showSpectroFrame",false);
 showArchived=(bool)v.getProperty("showArchived",false);
 tfMagTop=(double)v.getProperty("tfMagTop",18.0);
 tfMagBottom=(double)v.getProperty("tfMagBottom",-18.0);
 for(int i=0;i<3;++i)tfSlotVisible[i]=(bool)v.getProperty("tfSlotVisible"+juce::String(i),true);
 dataFolders.clear();
 for(int i=0;i<juce::jlimit(0,32,(int)v.getProperty("dataFolderCount",0));++i)
  dataFolders.add(v.getProperty("dataFolder"+juce::String(i),"").toString());
 traceFolder.clear();traceArchived.clear();
 for(size_t i=0;i<capture.history.size();++i){
  traceFolder.push_back((int)v.getProperty("traceFolder"+juce::String((int)i),-1));
  traceArchived.push_back((bool)v.getProperty("traceArchived"+juce::String((int)i),false));}
 rebuildTraceList();

 // UI/preset/tab (run93): khoi phuc trang thai giao dien da luu.
 mode=(int)v.getProperty("uiMode",0);
 tfView=(bool)v.getProperty("uiTfView",false);
 showData=(bool)v.getProperty("uiShowData",true);
 showCtrl=(bool)v.getProperty("uiShowCtrl",true);
 showTab=(bool)v.getProperty("uiShowTab",true);
 showCommand=(bool)v.getProperty("uiShowCommand",true);
 showMeters=(bool)v.getProperty("uiShowMeters",true);
 persistedLightSkin=(bool)v.getProperty("uiLightSkin",false);
 lightSkin=forcedSkinOverride>=0?forcedSkinOverride==1:persistedLightSkin; // arg thang settings (run105)
 dbTop=(double)v.getProperty("uiDbTop",-12.0);
 dbBottom=(double)v.getProperty("uiDbBottom",-96.0);
 fMin=(double)v.getProperty("uiFMin",20.0);
 fMax=(double)v.getProperty("uiFMax",20000.0);
 for(int i=0;i<2;++i){spectrumFrameType[i]=juce::jlimit(0,1,(int)v.getProperty("specFrameType"+juce::String(i),i));specFrameBox[i].setSelectedId(spectrumFrameType[i]+1,juce::dontSendNotification);}
 {int m=juce::jlimit(0,2,engine.tfSettings[0].tfTopMode);
  tfFrameType[0]=m==0?0:(m==1?3:4);
  {int t1=(int)v.getProperty("tfFrameType1",1),t2=(int)v.getProperty("tfFrameType2",2);
   tfFrameType[1]=tfFrameTypeLoaded(1,t1);
   tfFrameType[2]=tfFrameTypeLoaded(2,t2);}
  tfFrameBox[0].setSelectedId(m+1,juce::dontSendNotification);
  tfFrameBox[1].setSelectedId(tfFrameIndexForType(1,tfFrameType[1])+1,juce::dontSendNotification);
  tfFrameBox[2].setSelectedId(tfFrameIndexForType(2,tfFrameType[2])+1,juce::dontSendNotification);}
 {int tc=juce::jlimit(1,9,(int)v.getProperty("uiTabCount",1));
  tabs.clear();
  for(int i=0;i<tc;++i){juce::String s(i);TabState ts;
   ts.name=v.getProperty("tabName"+s,"Tab "+juce::String(i+1)).toString();
   ts.tfView=(bool)v.getProperty("tabTfView"+s,false);
   ts.showData=(bool)v.getProperty("tabShowData"+s,true);
   ts.showCtrl=(bool)v.getProperty("tabShowCtrl"+s,true);
   ts.mode=(int)v.getProperty("tabMode"+s,0);
   tabs.push_back(ts);}
  activeTab=juce::jlimit(0,tc-1,(int)v.getProperty("uiActiveTab",0));
  tabBox.clear(juce::dontSendNotification);
  for(int i=0;i<tc;++i)tabBox.addItem(tabs[(size_t)i].name,i+1);
  tabBox.setSelectedId(activeTab+1,juce::dontSendNotification);}
 for(int i=0;i<9;++i){juce::String s(i);auto&pr=presets[i];
  pr.valid=(bool)v.getProperty("presetValid"+s,false);
  pr.tfView=(bool)v.getProperty("presetTfView"+s,false);
  pr.showData=(bool)v.getProperty("presetShowData"+s,true);
  pr.showCtrl=(bool)v.getProperty("presetShowCtrl"+s,true);
  pr.showTab=(bool)v.getProperty("presetShowTab"+s,true);
  pr.showCommand=(bool)v.getProperty("presetShowCommand"+s,true);
  pr.showMeters=(bool)v.getProperty("presetShowMeters"+s,true);
  pr.light=(bool)v.getProperty("presetLight"+s,false);
  pr.mode=(int)v.getProperty("presetMode"+s,0);
  pr.dbTop=(double)v.getProperty("presetDbTop"+s,-12.0);
  pr.dbBottom=(double)v.getProperty("presetDbBottom"+s,-96.0);
  pr.fMin=(double)v.getProperty("presetFMin"+s,20.0);
  pr.fMax=(double)v.getProperty("presetFMax"+s,20000.0);}
 if(doc.migrated)loadNotice+=juce::String::fromUTF8("Settings cũ đã chuyển đổi: điền mặc định UI/preset/tab, giữ dữ liệu cũ. ");
 applySkin(); setMode(mode); resized();
 {auto*vo=v.getDynamicObject();
  int legacy=(vo!=nullptr&&vo->hasProperty("engines"))?juce::jlimit(0,4,(int)v.getProperty("engines",0)):0;
  specEngineCount=juce::jlimit(0,4,(int)v.getProperty("specEngines",legacy));
  tfEngineCount=juce::jlimit(0,4,(int)v.getProperty("tfEngines",legacy));}
 syncEngineCount();refreshEngineCards();resized();repaint();
 friendlyInName=v.getProperty("friendlyIn","").toString();
 friendlyOutName=v.getProperty("friendlyOut","").toString();
 engine.setLoopbackEnabled((bool)v.getProperty("loopback",false));
 activeOutputPreset=juce::jlimit(0,8,(int)v.getProperty("activeOutputPreset",0));
 for(int i=0;i<8;++i){juce::String n=v.getProperty("inChanName"+juce::String(i),inChanName[i]).toString();if(n.length()<=64)inChanName[i]=n;
  if(i<2){juce::String o=v.getProperty("outChanName"+juce::String(i),outChanName[i]).toString();if(o.length()<=64)outChanName[i]=o;}
  calOffsetCh[i]=(double)v.getProperty("calOffsetCh"+juce::String(i),0.0);
  if(i<2)engine.setOutputTrimDb(i,(double)v.getProperty("trimDb"+juce::String(i),0.0));
  inChanUse[i]=(bool)v.getProperty("inChanUse"+juce::String(i),false);
  if(i<2)outChanUse[i]=(bool)v.getProperty("outChanUse"+juce::String(i),true);}
 {int m=0;for(int k=0;k<8;++k)if(inChanUse[k])m|=1<<k;engine.setChannelUseMask8(m,(outChanUse[0]?1:0)|(outChanUse[1]?2:0));}
 genTrimEditor.setText(juce::String(engine.outputTrimDb(0),1)+" dB",juce::dontSendNotification);splMeter.calOffset=calOffsetCh[0];
 for(int i=0;i<9;++i){outputPresetNames[i]=v.getProperty("outputPreset"+juce::String(i),"").toString();configNames[i]=v.getProperty("configName"+juce::String(i),"").toString();configValid[i]=(bool)v.getProperty("configValid"+juce::String(i),false);configMode[i]=(int)v.getProperty("configMode"+juce::String(i),0);configTf[i]=(bool)v.getProperty("configTf"+juce::String(i),false);}
 octBox.setSelectedId(juce::jlimit(1,5,(int)v.getProperty("oct",1)),juce::dontSendNotification);
 if(!(bool)v.getProperty("suiteSpectrumV2",false)){
  for(int i=0;i<4;++i)engine.tfSettings[i].specBands=48;
  octBox.setSelectedId(1,juce::dontSendNotification);}
 {int gm=(int)v.getProperty("genOutputMask",3);engine.setGeneratorOutputMask(gm);
  genOutputBox.setSelectedId(gm==1?2:(gm==2?3:1),juce::dontSendNotification);
  // Mo app: muc mac dinh -48 TUYET DOI (Nguyen chot), khong nho muc
  // 0 cua phien truoc; anh tu tang dan. Nap lai settings trong phien
  // (menu) giu muc yeu cau nhung van EP TAT phat.
  invalidateGenPending();
  int gt=mn::clampGenType((int)v.getProperty("genType",0));
  double gf=mn::clampGenFreqHz((double)v.getProperty("genFreq",1000.0));
  double gl=appStart?-48.0:mn::clampGenLevelDb((double)v.getProperty("genLevelDb",-48.0));
  engine.setPinkEnabled(false,gl);engine.setGenerator(gt,gf,gl);
  genBox.setSelectedId(gt+1,juce::dontSendNotification);
  genFreqEditor.setText(juce::String(gf,0),juce::dontSendNotification);
  genLevelEditor.setText(juce::String(gl,std::abs(gl-std::round(gl))<0.05?0:1)+" dB",juce::dontSendNotification);
  {double rmsL=engine.generatorLevelDb(),peakCrestL=engine.crestDbForType(gt);
  double trimL=mn::effectiveTrimDbForActualRmsCapped(rmsL,engine.generatorTrimCrestDb(),
   juce::jmax(engine.outputTrimDb(0),engine.outputTrimDb(1)),engine.generatorHoldOutputDb());
  genLabel.setText(juce::String::fromUTF8("Yêu cầu ")+juce::String(gl,1)
   +juce::String::fromUTF8(" dB • RMS thật ")+juce::String(rmsL,1)
   +juce::String::fromUTF8(" dBFS • peak ")+juce::String(rmsL+peakCrestL+trimL,1)
   +juce::String::fromUTF8(" • Trim hiệu dụng ")+juce::String(trimL,1)+" dB"
   +(engine.levelCappedByCrest()?juce::String::fromUTF8(" • kẹp crest: RMS tối đa ")+juce::String(-0.1-peakCrestL,1)+juce::String::fromUTF8(" dBFS"):juce::String())
   +juce::String::fromUTF8(", không tự phát"),juce::dontSendNotification);}}
 tfDelaySlider.setValue(engine.tfSettings[juce::jlimit(0,3,tfSelBox.getSelectedId()-1)].delayMs,juce::dontSendNotification);
 {auto*vo2=v.getDynamicObject();
  bool hasIn=vo2!=nullptr&&vo2->hasProperty("inputDeviceId")
   &&v.getProperty("inputDeviceId","").toString().isNotEmpty();
  bool hasOut=vo2!=nullptr&&vo2->hasProperty("outputDeviceId")
   &&v.getProperty("outputDeviceId","").toString().isNotEmpty();
  // Settings cu chi co backend mac dinh/migrate: khong khoa, uu tien
  // ASIO->WASAPI->Wave + fallback quyet dinh. Co id/tick da khai thi khoa.
  backendChoiceLocked=mn::settingsBackendChoiceLocked(
   hasIn,hasOut,(bool)v.getProperty("ioInTicked",false),
   (bool)v.getProperty("ioOutTicked",false));}
 {int bid=0;backendBox.setSelectedId(validBackendIdValue(v.getProperty("backend",juce::var()),bid)?bid:0,juce::dontSendNotification);} // Unknown de trong
 rateBox.setSelectedId(juce::jlimit(1,3,(int)v.getProperty("rate",2)),juce::dontSendNotification);
 bufferBox.setSelectedId(juce::jlimit(1,4,(int)v.getProperty("buffer",3)),juce::dontSendNotification);
 {auto ap=v.getProperty("asioPair",0);persistedPairStart=ap.isBool()?0:juce::jlimit(0,6,(int)ap);
  if(persistedPairStart%2)persistedPairStart=0;}
 persistedInputId=v.getProperty("inputDeviceId","").toString();
 bool derivedAsio=false;
 if(persistedInputId.isEmpty()){const auto clsid=v.getProperty("asioClsid","").toString();
  const auto drv=v.getProperty("asioDriver",v.getProperty("legacyDriver","")).toString();
  if(clsid.isNotEmpty())persistedInputId="asio:"+clsid;
  else if(drv.isNotEmpty())persistedInputId="asio:"+drv;
  derivedAsio=persistedInputId.isNotEmpty();}
 {const auto outId=v.getProperty("outputDeviceId","").toString();
  persistedOutputId=outId.isNotEmpty()?outId:(derivedAsio?persistedInputId:juce::String());}
 refreshDevices();
 selectById(inputBox,persistedInputId);
 selectById(outputBox,persistedOutputId);
 ioInTicked=(bool)v.getProperty("ioInTicked",false);
 ioOutTicked=(bool)v.getProperty("ioOutTicked",false);
 tfSelBox.setSelectedId(1,juce::dontSendNotification); if(tfSelBox.onChange)tfSelBox.onChange(); splMeter.calOffset=calOffsetCh[splChannel()]; calOffsetEditor.setText(juce::String(splMeter.calOffset,1),juce::dontSendNotification);
 result.setText(loadNotice+juce::String::fromUTF8("Đã nạp ")+juce::String((int)v.getProperty("sessionTraces",0))+juce::String::fromUTF8(" trace đã chụp"),juce::dontSendNotification);
 loadingSettings=false;
}
