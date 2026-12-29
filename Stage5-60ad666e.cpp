#include <limits>
#include "Stage5.h"
#include "SpectrumEngine.h"
namespace mn {
static bool near(double a,double b,double tol){return std::abs(a-b)<=tol;}
bool stage5SelfTest(juce::String& log){
    bool ok=true; auto chk=[&](bool c,const char* name){
        log+=juce::String(c?"PASS stage5 ":"FAIL stage5 ")+name+"\n"; ok=ok&&c; };
    const double sr=48000;
    // Golden Generator: RMS/peak tung dang song o -20 dBFS RMS
    const char* names[8]={"Pink","White","Sine","Square","Sweep","WAV","PinkSweep","SMPTE"};
    for(int t=0;t<8;++t){
        Generator g; g.type=t; g.freq=1000; g.levelDb=-20; g.on=true;
        if(t==5){ g.wav.assign(4800,0.0f);
            for(int i=0;i<4800;++i)g.wav[(size_t)i]=(float)(0.5*std::sin(i*0.13));
            double e=0; for(auto v:g.wav)e+=(double)v*v;
            g.wavNorm=1.0/std::sqrt(e/g.wav.size()); }
        double e=0,peak=0; int n=48000;
        for(int i=0;i<n;++i){float s=g.next(sr); e+=(double)s*s; peak=juce::jmax(peak,(double)std::abs(s));}
        double rmsDb=10*std::log10(e/n), peakDb=20*std::log10(juce::jmax(1e-9,peak));
        log+="GOLDEN gen "+juce::String(names[t])+" RMS "+juce::String(rmsDb,2)
             +" dBFS peak "+juce::String(peakDb,2)+" dBFS\n";
        double tol=(t==6)?2.0:1.5; // quet nhieu hong lowpass: RMS giay dau ~-24.5 o muc -20
        chk(near(rmsDb,(t==6)?-24.5:-20,tol),names[t]);
        if(t==2) chk(near(peakDb,-20+3.01,0.5),"Sine peak=RMS+3.01");
        if(t==3) chk(near(peakDb,-20,0.5),"Square peak=RMS");
    }
    // Quet 1 luot 10s type4+type6: fade 0.1s hai dau, het im+sweepDone
    for(int t:{4,6}){ Generator g; g.type=t; g.levelDb=-20; g.on=true;
      float first=g.next(sr); double e05=0,eMid=0,e995=0; long cnt=1; float last=0;
      while(g.on.load()&&cnt<sr*12){float v=g.next(sr);++cnt;last=v;
        double tt=cnt/sr; if(tt>0.04&&tt<0.06)e05+=(double)v*v;
        if(tt>4.9&&tt<5.1)eMid+=(double)v*v;
        if(tt>9.94&&tt<9.96)e995+=(double)v*v;}
      chk(std::abs(first)<1e-4&&std::abs(last)<0.01,"Quet fade dau/cuoi gan 0");
      chk(e05>0&&eMid>e05&&e995>0&&eMid>e995,"Quet envelope 0.05<giua, 9.95<giua");
      if(t==4)chk(10*e05/eMid>0.10&&10*e05/eMid<0.45&&10*e995/eMid>0.10&&10*e995/eMid<0.45,"Quet envelope ti le ~0.25");
      chk(g.sweepDone.load()&&near(cnt,sr*10,sr*0.05),"Quet one-shot 10s dung");
      chk(g.next(sr)==0.0f,"Quet sau khi dung im lang"); }
    // SPL: A/C/Z, Fast/Slow, Leq/percentile, Cal Offset cong that
    { SplMeter m; m.weight=1; m.fast=true; m.calOffset=94.0;
      std::vector<double> band{-20}, hz{1000};
      auto wA=[](double f){return SpectrumEngine::aWeightDb(f);};
      for(int i=0;i<100;++i)m.update(band,hz,0.05,wA);
      log+="GOLDEN spl "+m.summary()+"\n";
      chk(near(m.current,74.0,1.0),"SPL A 1kHz -20+94=74");
      chk(near(m.leq(),74.0,1.0)&&near(m.percentile(50),74,1.5),"SPL Leq/L50");
      SplMeter slow; slow.fast=false; slow.calOffset=0;
      slow.update(band,hz,0.05,wA);
      chk(slow.current<=-19,"SPL Slow khoi tao theo muc dau");
      SplMeter z; z.weight=0; z.calOffset=10;
      z.update(band,hz,0.05,[](double){return 0.0;});
      chk(near(z.current,-10,0.6),"SPL Z + CalOffset 10"); }
    // Scope trigger + ring khong cap phat khi push
    { ScopeRing ring; std::vector<float> l(8192),r(8192);
      for(int i=0;i<8192;++i){l[(size_t)i]=(float)std::sin(i*2*3.14159265*100/48000.0);r[(size_t)i]=-l[(size_t)i];}
      ring.push(l.data(),r.data(),8192);
      auto w=ring.window(2048,0.0,true);
      chk(w.first.size()==2048&&w.second.size()==2048,"Scope window 2048");
      bool anti=true; for(size_t i=0;i<w.first.size();++i)
          if(std::abs(w.first[i]+w.second[i])>1e-6)anti=false;
      chk(anti,"Scope 2 kenh dong bo thoi gian"); }
    // Polarity bu delay 5ms + cong chat luong
    { std::vector<float> ref(8192),mea(8192,0),inv(8192,0);
      uint32_t s=7; for(int i=0;i<8192;++i){s=s*1664525u+1013904223u;
          ref[(size_t)i]=(float)(((s>>8)/16777216.0)*0.2-0.1);}
      int d=240; // 5ms @48k
      for(int i=0;i+d<8192;++i){mea[(size_t)(i+d)]=ref[(size_t)i];inv[(size_t)(i+d)]=-ref[(size_t)i];}
      auto p1=polarityCheck(mea,ref,5.0,sr);
      auto p2=polarityCheck(inv,ref,5.0,sr);
      auto p0=polarityCheck(mea,ref,0.0,sr);
      log+="GOLDEN polarity corr bu5ms "+juce::String(p1.corr,3)
           +" nguoc "+juce::String(p2.corr,3)+" khong bu "+juce::String(p0.corr,3)+"\n";
      chk(p1.verdict==1&&p2.verdict==-1,"Polarity bu delay dung/nguoc");
      chk(p0.verdict==0,"Polarity khong bu delay thi chua ro (cong chat luong)");
      std::vector<float> quiet(8192,0.0f);
      chk(polarityCheck(quiet,ref,5.0,sr).verdict==0,"Polarity im lang chua ro"); }
    {double v=0;chk(parseGenLevelDb("0 dB",v)&&v==0&&parseGenLevelDb("-48,5",v)&&std::abs(v+48.5)<1e-9&&!parseGenLevelDb("",v)&&!parseGenLevelDb("abc",v)
     &&!parseGenLevelDb("-",v)&&!parseGenLevelDb(".",v)&&!parseGenLevelDb("--48",v)&&!parseGenLevelDb("1.2.3",v)&&!parseGenLevelDb("12,34,56",v)&&!parseGenLevelDb("12dBx",v),"parseGenLevelDb bien");
     chk(genFreqOnlyWhilePendingOrHold(true,-30,-30,0,0)&&!genFreqOnlyWhilePendingOrHold(true,-20,-30,0,0)&&!genFreqOnlyWhilePendingOrHold(false,-30,-30,0,0),"genFreqOnly pending/hold");
     chk(genFreqOnlyCancelsTrimPending(true,-30,-30,3,3)&&!genFreqOnlyCancelsTrimPending(true,-30,-30,0,3),"genFreqOnly huy Trim pending");
     chk(std::abs(genOutputDbCrest(-20,0,3)+17)<1e-9&&genWarningCrestDb(0)==0&&genWarningCrestDb(-3)==0&&genWarningCrestDb(35)==35&&genWarningCrestDb(std::numeric_limits<double>::quiet_NaN())==12&&genWarningCrestDb(std::numeric_limits<double>::infinity())==12&&genWarningCrestDb(-std::numeric_limits<double>::infinity())==12,"genOutputDbCrest/genWarningCrestDb");}
    log+=ok?"SELFTEST PASS stage5 generator/spl/sweep/scope/polarity\n"
           :"SELFTEST FAIL stage5\n";
    return ok;
}
} // namespace mn
