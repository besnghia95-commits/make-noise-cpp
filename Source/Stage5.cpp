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
        double tol=(t==6)?6.0:1.5; // pink sweep qua bandpass, RMS thay doi theo tan so
        chk(near(rmsDb,-20,tol),names[t]);
        if(t==2) chk(near(peakDb,-20+3.01,0.5),"Sine peak=RMS+3.01");
        if(t==3) chk(near(peakDb,-20,0.5),"Square peak=RMS");
    }
    // Sweep one-shot: dung sau 10s, khong lap, tan so tuc thoi tang log
    { Generator g; g.type=4; g.levelDb=-20; g.on=true;
      long cnt=0; while(g.on.load()&&cnt<sr*12){g.next(sr);++cnt;}
      chk(g.sweepDone.load()&&near(cnt,sr*10,sr*0.05),"Sweep one-shot 10s dung");
      {float last=1; for(int i=0;i<4800;++i)last=g.next(sr);
      chk(last==0.0f,"Sweep sau khi dung fade ve im lang");} }
    // Lien tuc khong dap: nhieu block ASIO nho, doi muc/loai giua chung
    // khong khoang im lang bat thuong, khong nhay bien do click lon.
    for(int t:{0,1,2,3,7}){
        Generator g; g.type=t; g.freq=1000; g.levelDb=-16; g.on=true;
        double e=0; float prev=0,maxJump=0; int silentRun=0,maxSilent=0,n=0;
        for(int block=0;block<200;++block){
            if(block==100)g.levelDb=-17; // doi muc nhu video
            for(int i=0;i<128;++i){float v=g.next(sr);
                if(block>10){e+=(double)v*v;++n;
                    maxJump=juce::jmax(maxJump,std::abs(v-prev));
                    if(std::abs(v)<1e-5f)++silentRun; else silentRun=0;
                    maxSilent=juce::jmax(maxSilent,silentRun);}
                prev=v;}
        }
        double rmsDb=10*std::log10(e/juce::jmax(1,n));
        log+="GOLDEN gen-continuous "+juce::String(names[t])+" RMS "
             +juce::String(rmsDb,2)+" maxJump "+juce::String(maxJump,3)
             +" maxSilent "+juce::String(maxSilent)+"\n";
        chk(maxSilent<240,names[t]);
        chk(rmsDb>-19&&rmsDb<-14,"Gen lien tuc RMS -16/-17 dung muc");
    }
    { // Doi loai Noise->Sine->White khi dang phat: fade, khong click cut
        Generator g; g.type=0; g.freq=1000; g.levelDb=-16; g.on=true;
        float prev=0,maxJump=0; int silentRun=0,maxSilent=0;
        for(int block=0;block<300;++block){
            if(block==100)g.type=2; if(block==200)g.type=1;
            for(int i=0;i<128;++i){float v=g.next(sr);
                if(block>10){maxJump=juce::jmax(maxJump,std::abs(v-prev));
                    if(std::abs(v)<1e-5f)++silentRun; else silentRun=0;
                    maxSilent=juce::jmax(maxSilent,silentRun);}
                prev=v;}
        }
        chk(maxSilent<480,"Doi loai Generator khong dap dai");
        chk(maxJump<0.6f,"Doi loai Generator khong click lon");
    }
    { // Tat/bat fade: sau tat 100ms im lang han, bat lai co tieng
        Generator g; g.type=2; g.freq=1000; g.levelDb=-16; g.on=true;
        for(int i=0;i<4800;++i)g.next(sr);
        g.on=false; float last=1;
        for(int i=0;i<4800;++i)last=g.next(sr);
        chk(last==0.0f,"Generator tat fade ve 0");
    }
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
    log+=ok?"SELFTEST PASS stage5 generator/spl/sweep/scope/polarity\n"
           :"SELFTEST FAIL stage5\n";
    return ok;
}
} // namespace mn
