#pragma once
#include <cstdint>
#include <cmath>
namespace mn {
// Paul Kellet pink filter; deterministic seed for repeatable loopback.
class PinkNoise{
public:
 explicit PinkNoise(uint32_t seed=42):state(seed?seed:1){}
 void reset(uint32_t seed=42){state=seed?seed:1;b0=b1=b2=b3=b4=b5=b6=0;}
 float next(){ // returns approx unit-RMS pink sample before gain
  state=state*1664525u+1013904223u;
  float white=((state>>9)&0x7fffff)/4194304.0f-1.0f;
  b0=0.99886f*b0+white*0.0555179f; b1=0.99332f*b1+white*0.0750759f;
  b2=0.96900f*b2+white*0.1538520f; b3=0.86650f*b3+white*0.3104856f;
  b4=0.55000f*b4+white*0.5329522f; b5=-0.7616f*b5-white*0.0168980f;
  float pink=b0+b1+b2+b3+b4+b5+b6+white*0.5362f; b6=white*0.115926f;
  return pink*0.11f; // calibrated approx RMS 0.33; engine normalizes by target RMS factor
 }
private: uint32_t state; float b0=0,b1=0,b2=0,b3=0,b4=0,b5=0,b6=0;
};
inline float dbToGain(double db){return (float)std::pow(10.0,db/20.0);}
}
