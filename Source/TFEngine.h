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
class TFEngine{
public:
 void prepare(int sampleRate);
 void push(const float* mea,const float* ref,int frames);
 TFFrame compute(int bandsPerOctave,double delayMs,int avgDepth);
 // Magnitude va Phase co Oct rieng (Nguyen 2026-12-27): cap nhat
 // trung binh pho 1 lan, gom dai rieng cho tung khung.
 void computePair(int magBandsPerOctave,int phaseBandsPerOctave,
                  double delayMs,int avgDepth,TFFrame& mag,TFFrame& phase);
 std::string goldenSelfTest();
 // Live IR tu pho phuc trung binh Sxy/Sxx (khong bu delayMs: dinh
 // IR la delay tong that). Chua co du lieu -> valid=false.
 LiveIrResult liveIr() const;
private:
 int sr=48000; static constexpr int fftSize=8192; static constexpr int ringSize=1<<17;
 std::vector<float> ringMea{std::vector<float>(ringSize,0.0f)},ringRef{std::vector<float>(ringSize,0.0f)};
 std::atomic<uint64_t> writePos{0};
 std::vector<double> avgSxyRe,avgSxyIm,avgSxx,avgSyy; bool avgInit=false;
 bool updateAverage(int avgDepth);
 TFFrame bandsFrame(int bandsPerOctave,double delayMs) const;
};
}
