#include "Stage5.h"
#include "SpectrumEngine.h"
#include <limits>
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
        if(t==5){ std::vector<float> w(4800,0.0f);
            for(int i=0;i<4800;++i)w[(size_t)i]=(float)(0.5*std::sin(i*0.13));
            g.setWavData(std::move(w),sr); }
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
    // Cuc tri Generator: ghi thang vao atomic (bo qua UI) van bi kep
    // o callback; NaN/inf khong lam gain/pha hong vinh vien.
    { const double nan=std::numeric_limits<double>::quiet_NaN();
      const double inf=std::numeric_limits<double>::infinity();
      chk(clampGenLevelDb(100)==-6&&clampGenLevelDb(-100)==-60
          &&clampGenLevelDb(nan)==-48&&clampGenLevelDb(inf)==-48,
          "Kep muc Generator -60..-6, NaN ve -48");
      chk(clampGenFreqHz(0)==10&&clampGenFreqHz(1e9)==20000
          &&clampGenFreqHz(nan)==1000&&clampGenFreqHz(-inf)==1000,
          "Kep tan so Generator 10..20000, NaN ve 1000");
      chk(clampGenType(99)==7&&clampGenType(-5)==0,"Kep loai Generator 0..7");
      chk(clampTrimDb(100)==24&&clampTrimDb(-100)==-24
          &&clampTrimDb(nan)==0&&clampTrimDb(inf)==24,
          "Kep trim -24..24, NaN ve 0");
      auto rmsOf=[&](Generator& g,int n){double e=0;bool fin=true;
          for(int i=0;i<n;++i){float v=g.next(sr);
              if(!std::isfinite(v)||std::abs(v)>0.99f)fin=false;
              e+=(double)v*v;}
          return std::pair<double,bool>{10*std::log10(e/n),fin};};
      {Generator g;g.type=2;g.freq=1000;g.levelDb=100;g.on=true;
       auto r=rmsOf(g,48000);
       chk(r.second&&near(r.first,-6,1.0),"Muc +100 bi kep RMS -6, khong vo loa");}
      {Generator g;g.type=2;g.freq=nan;g.levelDb=nan;g.on=true;
       auto r=rmsOf(g,48000);
       chk(r.second&&near(r.first,-48,1.5),"Freq/level NaN ve 1000Hz/-48, van phat dung");}
      {Generator g;g.type=99;g.freq=inf;g.levelDb=-inf;g.on=true;
       auto r=rmsOf(g,48000);
       chk(r.second&&near(r.first,-48,3.0),"Type/freq/level cuc tri van huu han dung muc");}
      {Generator g;g.type=-5;g.freq=-100;g.levelDb=-20;g.on=true;
       auto r=rmsOf(g,48000);
       chk(r.second&&near(r.first,-20,1.5),"Type am/freq am bi kep, van phat");}
      {Generator g;g.type=2;g.freq=1000;g.levelDb=-20;g.on=true;
       chk(g.next(0)==0.0f&&g.next(nan)==0.0f&&g.next(-48000)==0.0f,
           "Sample rate loi tra im lang, khong chia 0");} }
    // WAV snapshot: nap/doi file giua luc phat, mau NaN/inf bi loc,
    // reset qua co (callback tu ap) khong race state.
    { Generator g; g.type=5; g.levelDb=-20; g.on=true;
      std::vector<float> w(4800);
      for(int i=0;i<4800;++i)w[(size_t)i]=(float)(0.5*std::sin(i*0.13));
      w[10]=std::numeric_limits<float>::quiet_NaN();
      w[11]=std::numeric_limits<float>::infinity();
      g.setWavData(w,std::numeric_limits<double>::quiet_NaN());
      double e=0; bool fin=true;
      for(int i=0;i<24000;++i){float v=g.next(sr);fin=fin&&std::isfinite(v);e+=(double)v*v;}
      chk(fin&&near(10*std::log10(e/24000),-20,1.5),
          "WAV mau NaN/inf + rate NaN van phat dung muc");
      // Doi WAV khac ngay giua luc phat (UI thread mo phong): snapshot
      // moi phai duoc callback nhan, khong doc vector dang sua.
      std::vector<float> w2(4800,0.25f); g.setWavData(w2,sr);
      e=0; for(int i=0;i<24000;++i){float v=g.next(sr);fin=fin&&std::isfinite(v);e+=(double)v*v;}
      chk(fin&&near(10*std::log10(e/24000),-20,1.5),
          "Doi WAV giua luc phat nhan snapshot moi dung muc");
      g.setWavData({},sr); float last=1;
      for(int i=0;i<4800;++i)last=g.next(sr);
      chk(std::isfinite(last),"WAV rong khong crash/NaN"); }
    { // Reset qua co: sweep xong -> reset + bat lai chay lai tu dau,
      // khong tu bat lai khi chua reset.
      Generator g; g.type=4; g.levelDb=-20; g.on=true;
      long cnt=0; while(g.on.load()&&cnt<sr*12){g.next(sr);++cnt;}
      chk(g.sweepDone.load()&&!g.on.load(),"Sweep xong tu tat, giu sweepDone");
      for(int i=0;i<4800;++i)g.next(sr);
      chk(!g.on.load()&&g.sweepDone.load(),"Sweep khong tu bat lai sau khi xong");
      g.reset(); g.on=true;
      double e=0; for(int i=0;i<48000;++i){float v=g.next(sr);e+=(double)v*v;}
      chk(g.on.load()&&!g.sweepDone.load()&&10*std::log10(e/48000)>-23,
          "Reset qua co + bat lai: sweep chay lai tu dau"); }
    { // Scope mono: R=0 that, polarity chua ro thay vi corr 1 gia
      ScopeRing ring; std::vector<float> l(8192);
      for(int i=0;i<8192;++i)l[(size_t)i]=(float)(0.1*std::sin(i*0.13));
      ring.pushMono(l.data(),8192);
      auto w=ring.window(8192,0.0,false);
      bool rZero=true; for(float v:w.second) if(v!=0.0f)rZero=false;
      chk(rZero,"Scope mono R im lang, khong nhan doi L");
      chk(polarityCheck(w.first,w.second,0.0,sr).verdict==0,
          "Polarity mono chua ro, khong bao cung cuc gia"); }
    { // SPL guard: dt loi/NaN band/cal NaN khong hong meter; san
      // -120 cua nhieu band khong cong don thanh muc gia.
      const double nan=std::numeric_limits<double>::quiet_NaN();
      const double inf=std::numeric_limits<double>::infinity();
      auto w0=[](double){return 0.0;};
      SplMeter m; m.weight=0; m.calOffset=94;
      std::vector<double> band{-20},hz{1000};
      m.update(band,hz,0.05,w0);
      double cur=m.current; long cnt=m.leqCount;
      m.update(band,hz,nan,w0); m.update(band,hz,-1,w0);
      m.update(band,hz,0,w0);
      chk(m.current==cur&&m.leqCount==cnt,
          "SPL dt NaN/am/0 bo qua, khong hong meter");
      std::vector<double> nanBand{nan,inf},nanHz{1000,nan};
      m.update(nanBand,nanHz,0.05,w0);
      chk(m.current==cur&&m.leqCount==cnt&&std::isfinite(m.leq()),
          "SPL band/hz NaN bo qua, Leq huu han");
      SplMeter floorM; floorM.weight=0; floorM.calOffset=94;
      std::vector<double> floorBand(31,-120.0),floorHz(31,1000.0);
      floorM.update(floorBand,floorHz,0.05,w0);
      chk(near(floorM.current,-26.0,0.01)&&near(floorM.leq(),-120.0,0.01)
          &&floorM.lmin>900,
          "SPL sentinel im lang: current san, Leq nang luong 0, Lmin khong ghi san");
      SplMeter leqT; leqT.weight=0; leqT.calOffset=0;
      leqT.update(band,hz,1.0,w0); leqT.update(floorBand,floorHz,1.0,w0);
      chk(near(leqT.leq(),-23.01,0.05),
          "SPL Leq theo thoi gian: 1s -20dB + 1s im lang = -23,01");
      SplMeter mix; mix.weight=0; mix.calOffset=0;
      std::vector<double> mixBand(31,-120.0); mixBand[15]=-20;
      mix.update(mixBand,floorHz,0.05,w0);
      chk(near(mix.current,-20.0,0.01),
          "SPL 1 band that + 30 band san = muc band that");
      SplMeter badCal; badCal.weight=0; badCal.calOffset=nan;
      badCal.update(band,hz,0.05,w0);
      chk(std::isfinite(badCal.current)&&near(badCal.current,-20,0.01)
          &&badCal.summary().contains("CalOffset 0.0"),
          "SPL calOffset NaN ve 0, summary huu han");
      SplMeter poison; poison.current=nan; poison.leqEnergy=nan;
      poison.lmax=nan; poison.lmin=nan; poison.calOffset=0;
      poison.update(band,hz,0.05,w0);
      chk(std::isfinite(poison.current)&&std::isfinite(poison.leq())
          &&std::isfinite(poison.percentile(nan)),
          "SPL meter da hong NaN tu khoi phuc o mau ke");
      chk(std::isfinite(m.percentile(inf))&&std::isfinite(m.percentile(-50)),
          "SPL percentile cuc tri kep, khong UB"); }
    { // Scope sanitize NaN/inf thanh 0
      ScopeRing ring; std::vector<float> l(1024,0.1f),r(1024,-0.1f);
      l[100]=std::numeric_limits<float>::quiet_NaN();
      r[101]=std::numeric_limits<float>::infinity();
      ring.push(l.data(),r.data(),1024);
      auto w=ring.window(1024,0.0,false); bool fin=true;
      for(float v:w.first)fin=fin&&std::isfinite(v);
      for(float v:w.second)fin=fin&&std::isfinite(v);
      chk(fin,"Scope NaN/inf sanitize thanh huu han"); }
    log+=ok?"SELFTEST PASS stage5 generator/spl/sweep/scope/polarity\n"
           :"SELFTEST FAIL stage5\n";
    return ok;
}
} // namespace mn
