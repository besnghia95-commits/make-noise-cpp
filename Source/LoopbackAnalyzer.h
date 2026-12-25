#pragma once
#include <JuceHeader.h>
#include <vector>
#include <atomic>
#include <mutex>
namespace mn {
struct LoopbackResult{ bool valid=false; double delayMs=0,magnitudeDb=0,phaseDeg=0,coherence=0;
 double meaDbfs=-120,refDbfs=-120; uint64_t dropped=0; juce::String summary; };
class LoopbackAnalyzer{
public:
 void prepare(int sampleRate);
 void push(const float* mea,const float* ref,int frames); // audio thread: ring only
 LoopbackResult analyze(); LoopbackResult goldenSelfTest(); // synthetic known delay
 void clear();
private:
 int sampleRate=48000; std::vector<float> meaRing,refRing; std::atomic<uint64_t> writePos{0}; std::atomic<uint64_t> clearGen{0}; std::mutex ringMutex; std::atomic<uint64_t> dropped{0};
 static constexpr int ringSize=1<<20; // 1048576 samples: >=5s up to 192kHz (960000), >5s at 96kHz
};
}
