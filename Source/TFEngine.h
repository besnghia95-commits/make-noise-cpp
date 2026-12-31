#pragma once
#include <vector>
#include <atomic>
#include <cstdint>
#include <string>
#include "LiveIR.h"
namespace mn {
struct TFFrame{
 std::vector<double> centerHz,magDb,phaseDeg,coherence;
 double delayMs=0; bool valid=false;
};
struct TFRegionStats{
 bool valid=false; int points=0;
 double magAvgDb=0,magDevDb=0,magMinDb=0,magMaxDb=0;
 double phaseAvgDeg=0,phaseDevDeg=0,phaseRmsDeg=0;
 int coh80=0,coh50=0; double magAvgCoh50Db=0; int coh50Points=0;
 double resonanceHz=0,resonanceDb=0,resonanceQ=0;
 double flatRmsDb=0,pctWithin3Db=0,slopeDbPerOct=0,groupDelayMs=0;
};
class TFEngine{
public:
 void prepare(int sampleRate);
 // Doi kenh Mea/Ref (hoac tao/xoa engine): xoa EMA + ring cu,
 // khong de pho cua cap kenh truoc lan sang cap kenh moi.
 void reset();
 // Cong Ref TAM (Electro 2026-12-28, cho do that XS/UMC204HD
 // roi chot lai): dai chi hop le khi Ref manh hon -75 dB so
 // dai Ref manh nhat VA RMS dai Ref tren -88 dBFS.
 static constexpr double kRefGateRelDb=-75.0;
 static constexpr double kRefGateAbsDbFs=-88.0;
 void push(const float* mea,const float* ref,int frames);
 TFFrame compute(int bandsPerOctave,double delayMs,int avgDepth);
 // Magnitude va Phase co Oct rieng (Nguyen 2026-12-27): cap nhat
 // trung binh pho 1 lan, gom dai rieng cho tung khung.
 LiveIrResult liveIr() const;
 void computePair(int magBandsPerOctave,int phaseBandsPerOctave,
                  double delayMs,int avgDepth,TFFrame& mag,TFFrame& phase);
 std::string goldenSelfTest();
 // v0634 keo chon vung Phase+Magnitude: thong ke tren khung TF
 // that, coherence NaN khong tinh, khong bia so.
 static TFRegionStats regionStats(const TFFrame& frame,double loHz,double hiHz);
 // So lan trung binh pho THAT da cap nhat (selftest/UI chan doan):
 // compute() khong du mau moi khong duoc tang so nay.
 uint64_t averageUpdateCount() const {return avgUpdates;}
 // Coherence chi tin khi du trung binh HIEU DUNG: depth>=2,
 // >=4 update o depth hien tai va N_eff=(sum w)^2/sum w^2>=2.75.
 // 2 update/depth vua doi cho coherence gan 100% gia (Electro
 // 2026-12-28) nen truoc nguong coherence=NaN, LiveIR invalid.
 bool coherenceReady() const;
 double effectiveAverages() const;
 static constexpr int hopSize=4096; // fftSize/2, chong lap 50% (Welch)
private:
 int sr=48000; static constexpr int fftSize=8192; static constexpr int ringSize=1<<17;
 std::vector<float> ringMea{std::vector<float>(ringSize,0.0f)},ringRef{std::vector<float>(ringSize,0.0f)};
 std::atomic<uint64_t> writePos{0};
 std::vector<double> avgSxyRe,avgSxyIm,avgSxx,avgSyy; bool avgInit=false;
 // Vi tri cuoi block da dua vao trung binh; chi cap nhat lai khi co
 // it nhat hopSize mau MOI ke tu do, khong lap cung mot block theo
 // nhip UI compute (lap block lam coherence/average gia tao).
 uint64_t lastAvgEndPos=0; uint64_t avgUpdates=0; int lastAvgDepth=0;
 uint64_t updatesAtDepth=0; double effWSum=0,effWSq=0;
 bool updateAverage(int avgDepth);
 TFFrame bandsFrame(int bandsPerOctave,double delayMs) const;
};

// Sweep capture giu full dai: gop bands da quet vao frame capture,
// chi ghi de diem huu han, khong xoa phan thap da quet.
TFFrame mergeSweepCapture(const TFFrame& captured,const TFFrame& swept);

// Cong coherence Find Delay chuan v0638/v0651: Coh trung binh >=30%
// moi tin delay; duoi nguong giu delay cu, khong bia so.
inline bool tfCoherenceGatePass(double avgCoh01){
 return avgCoh01>=0.30;
}
double tfAverageCoherence(const TFFrame& fr);

// Bang TF (CI283): phep toan hai trace TF tren cung luoi tan so.
// Tong/hieu cong/tru vector phuc, tich/thuong cong/tru dB+phase,
// phase wrap ve (-180,180], mono trung binh cong suat magnitude +
// phase vector, L/R la chenh magnitude/phase L so R. Cung co che
// phuc nhu helper tfTrace* trong Stage5.h; TFEngine khong include
// Stage5.h de tranh include vong (Stage5 khong phu thuoc TFEngine
// theo chieu nguoc lai trong cay hien tai), nen co che duoc cai
// tai day tren TFFrame. Diem khong huu han cho NaN, khong bia so.
enum class TfTableOp{Add,Sub,Mul,Div,Phase,LR,Mono};
double tfWrapPhaseDeg(double deg);
TFFrame tfTableCombine(const TFFrame& a,const TFFrame& b,TfTableOp op);
TFFrame tfTableAdd(const TFFrame& a,const TFFrame& b);
TFFrame tfTableSub(const TFFrame& a,const TFFrame& b);
TFFrame tfTableMul(const TFFrame& a,const TFFrame& b);
TFFrame tfTableDiv(const TFFrame& a,const TFFrame& b);
// Bang phase: magnitude giu cua a, phase la chenh a-b da wrap.
TFFrame tfTablePhase(const TFFrame& a,const TFFrame& b);
// Bang phase mot trace: chi wrap phase ve (-180,180].
TFFrame tfTablePhase(const TFFrame& a);
TFFrame tfTableLR(const TFFrame& l,const TFFrame& r);
TFFrame tfTableMono(const TFFrame& a,const TFFrame& b);
}
