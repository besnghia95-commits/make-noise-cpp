#pragma once
#include <vector>
#include <atomic>
#include <cstdint>
#include <string>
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
 std::string goldenSelfTest();
private:
 int sr=48000; static constexpr int fftSize=8192; static constexpr int ringSize=1<<17;
 std::vector<float> ringMea{std::vector<float>(ringSize,0.0f)},ringRef{std::vector<float>(ringSize,0.0f)};
 std::atomic<uint64_t> writePos{0};
 std::vector<double> avgSxyRe,avgSxyIm,avgSxx,avgSyy; bool avgInit=false;
};
}
