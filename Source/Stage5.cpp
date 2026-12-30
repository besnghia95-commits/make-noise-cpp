#include <limits>
#include <thread>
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
        if(t==5){ std::vector<float> w(4800,0.0f);
            for(int i=0;i<4800;++i)w[(size_t)i]=(float)(0.5*std::sin(i*0.13));
            g.setWavData(std::move(w),48000); }
        double e=0,peak=0; int n=48000;
        for(int i=0;i<n;++i){float s=g.next(sr); e+=(double)s*s; peak=juce::jmax(peak,(double)std::abs(s));}
        double rmsDb=10*std::log10(e/n), peakDb=20*std::log10(juce::jmax(1e-9,peak));
        log+="GOLDEN gen "+juce::String(names[t])+" RMS "+juce::String(rmsDb,2)
             +" dBFS peak "+juce::String(peakDb,2)+" dBFS\n";
        chk(near(rmsDb,-20,1.5),names[t]); // PinkSweep da bu gain theo ft, RMS giay dau ~muc dat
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
     chk(std::abs(genOutputDbCrest(-20,0,3)+17)<1e-9&&genWarningCrestDb(0)==0&&genWarningCrestDb(-3)==0&&genWarningCrestDb(35)==35&&genWarningCrestDb(std::numeric_limits<double>::quiet_NaN())==14&&genWarningCrestDb(std::numeric_limits<double>::infinity())==14&&genWarningCrestDb(-std::numeric_limits<double>::infinity())==14,"genOutputDbCrest/genWarningCrestDb");}

    // Vong B: mac dinh -48/tat, sanitize next(), crest Pink trung thuc
    { Generator g;
      chk(g.levelDb.load()==-48&&!g.on.load()&&g.next(sr)==0.0f,
          "Mac dinh -48 dBFS tat khong tu phat");
      chk(Generator::crestDb(0)>=13.5&&Generator::crestDb(6)>=13.5
          &&Generator::crestDb(1)>4.7&&Generator::crestDb(1)<4.85,
          "Crest Pink >=13.5 (do that 12.8@10s), White 4.77");
      chk(clampTrimDb(std::numeric_limits<double>::quiet_NaN())==0
          &&clampTrimDb(std::numeric_limits<double>::infinity())==12&&clampTrimDb(24)==12&&clampTrimDb(12)==12
          &&clampTrimDb(-std::numeric_limits<double>::infinity())==-60
          &&clampGenLevelDb(std::numeric_limits<double>::quiet_NaN())==-48
          &&clampGenLevelDb(std::numeric_limits<double>::infinity())==-48,
          "clampTrimDb/clampGenLevelDb non-finite giu nguyen chot");
      const double nan=std::numeric_limits<double>::quiet_NaN();
      const double inf=std::numeric_limits<double>::infinity();
      bool finite=true;
      for(double badLevel:{nan,inf,-inf}){
        Generator b; b.type=2; b.freq=nan; b.levelDb=badLevel; b.on=true;
        for(int i=0;i<4800;++i){float v=b.next(sr);
          if(!std::isfinite(v)||std::abs(v)>0.99f)finite=false;} }
      for(double badSr:{nan,inf,0.0,-48000.0,100.0}){
        Generator b; b.type=0; b.levelDb=-20; b.on=true;
        if(b.next(badSr)!=0.0f)finite=false;
        // sr sai khong dau doc trang thai: sr dung sau do van phat tot
        double e=0; for(int i=0;i<48000;++i){float v=b.next(sr);e+=(double)v*v;}
        if(!(10*std::log10(e/48000)>-23&&10*std::log10(e/48000)<-17))finite=false; }
      for(int badType:{-5,99}){
        Generator b; b.type=badType; b.levelDb=-20; b.on=true;
        for(int i=0;i<4800;++i){float v=b.next(sr);
          if(!std::isfinite(v)||std::abs(v)>0.99f)finite=false;} }
      chk(finite,"next() sanitize level/freq/sr/type NaN/inf");
      // Tran headroom: dat Pink 0 dB RMS thi RMS hieu dung bi kep
      // theo crest 14 (<= -14,1+tol), peak khong qua 0,99, co bao kep
      Generator hot; hot.type=0; hot.levelDb=0; hot.on=true;
      double e=0,peak=0; int n=96000;
      for(int i=0;i<n;++i){float v=hot.next(sr);e+=(double)v*v;
        peak=juce::jmax(peak,(double)std::abs(v));}
      double hotRms=10*std::log10(e/n);
      log+="GOLDEN pink 0dB req RMS hieu dung "+juce::String(hotRms,2)
           +" peak "+juce::String(20*std::log10(juce::jmax(1e-9,peak)),2)
           +" clipped "+juce::String((int)hot.clippedSamples.load())+"\n";
      chk(hotRms<-12.5&&peak<=0.99&&hot.levelCappedByCrest(),
          "Pink muc cao kep RMS theo crest, khong clip im lang"); }
    // Vong B: nap WAV khi dang phat (snapshot nguyen tu, khong UAF),
    // mau NaN/inf trong file, resample theo rate file
    { Generator g; g.type=5; g.levelDb=-20; g.on=true;
      std::vector<float> a(4800,0.25f), b(2400,-0.5f);
      g.setWavData(a,48000);
      for(int i=0;i<4800;++i)g.next(sr); // qua fade bat/lam mem muc
      bool finite=true; double e1=0;
      for(int i=0;i<4800;++i){float v=g.next(sr);e1+=(double)v*v;
        if(!std::isfinite(v))finite=false;}
      g.setWavData(b,48000); // doi file giua luc dang phat
      double e2=0;
      for(int i=0;i<4800;++i){float v=g.next(sr);e2+=(double)v*v;
        if(!std::isfinite(v))finite=false;}
      chk(finite&&near(10*std::log10(e1/4800),-20,1.0)
          &&near(10*std::log10(e2/4800),-20,1.0),
          "Nap WAV khi dang phat, RMS chuan hoa ca hai file");
      // Thread nap lien tuc trong khi thread phat doc mau
      Generator race; race.type=5; race.levelDb=-20; race.on=true;
      race.setWavData(std::vector<float>(4800,0.25f),48000);
      std::atomic<bool> stop{false}; std::atomic<bool> raceOk{true};
      std::thread loader([&]{
        for(int k=0;k<200&&!stop.load();++k)
          race.setWavData(std::vector<float>((size_t)(1200+k*7),
              (k%2)?0.4f:-0.3f),48000); });
      for(int i=0;i<200000;++i){float v=race.next(sr);
        if(!std::isfinite(v)||std::abs(v)>0.99f)raceOk=false;}
      stop=true; loader.join();
      chk(raceOk.load(),"Nap WAV dong thoi khi phat khong UAF/NaN");
      // Mau NaN/inf + rate NaN trong file: sanitize, khong lot NaN
      Generator bad; bad.type=5; bad.levelDb=-20; bad.on=true;
      std::vector<float> bw(480,0.5f);
      bw[0]=std::numeric_limits<float>::quiet_NaN();
      bw[1]=std::numeric_limits<float>::infinity();
      bad.setWavData(bw,std::numeric_limits<double>::quiet_NaN());
      bool badFinite=true;
      for(int i=0;i<4800;++i)if(!std::isfinite(bad.next(sr)))badFinite=false;
      chk(badFinite&&bad.wavSnapshot()&&bad.wavSnapshot()->rate==48000,
          "WAV mau/rate NaN sanitize");
      // Resample: file 24kHz sine 1kHz (24 mau/chu ky) phat o 48k
      // phai giu cao do: dem diem qua 0 trong 1 giay ~2000
      Generator rs; rs.type=5; rs.levelDb=-20; rs.on=true;
      std::vector<float> sine24(24000);
      for(int i=0;i<24000;++i)
        sine24[(size_t)i]=(float)std::sin(i*2*3.141592653589793*1000.0/24000.0);
      rs.setWavData(sine24,24000);
      int crossings=0; float prev=rs.next(sr);
      for(int i=1;i<48000;++i){float v=rs.next(sr);
        if(prev<0&&v>=0)++crossings;
        prev=v;}
      chk(crossings>990&&crossings<1010,"WAV resample 24k->48k giu cao do"); }
    // Vong B: SplMeter dt that / NaN / gap / clip
    { auto w0=[](double){return 0.0;};
      SplMeter m; // 80 dB trong 1s + 60 dB trong 9s
      m.update({80},{1000},1.0,w0);
      m.update({60},{1000},9.0,w0); // dt>2 = gap: khong cong 9s gia
      chk(near(m.leq(),80,0.6)&&m.gapUpdates==1,
          "SPL gap dt>2 khong cong Leq gia");
      SplMeter m2;
      m2.update({80},{1000},1.0,w0);
      for(int i=0;i<9;++i)m2.update({60},{1000},1.0,w0);
      double expect=10*std::log10((std::pow(10.0,8.0)+9*std::pow(10.0,6.0))/10.0);
      chk(near(m2.leq(),expect,0.3)&&near(m2.leqTimeSec,10,1e-9)
          &&near(m2.percentile(50),60,0.1)&&near(m2.percentile(10),80,0.1),
          "SPL Leq/L10/L50 trong so dt that");
      SplMeter m3; m3.update({70},{1000},0.05,w0);
      double cur=m3.current, leq=m3.leq();
      const double nan=std::numeric_limits<double>::quiet_NaN();
      m3.update({nan},{1000},0.05,w0);
      m3.update({70},{nan},0.05,w0);
      m3.update({70},{1000},nan,w0);
      m3.update({70},{1000},0.0,w0);
      m3.update({70},{1000},-1.0,w0);
      m3.update({70},{1000},0.05,w0,false,false); // valid=false
      chk(std::isfinite(m3.current)&&near(m3.current,cur,1e-9)
          &&near(m3.leq(),leq,1e-9)&&m3.rejectedUpdates>=4,
          "SPL NaN/dt sai/valid=false khong doi trang thai");
      SplMeter m4; m4.calOffset=nan;
      m4.update({70},{1000},0.05,w0);
      chk(m4.current<=-119&&m4.rejectedUpdates==1,"SPL calOffset NaN tu choi");
      SplMeter m5; m5.update({70},{1000},1.0,w0);
      double cur5=m5.current,lmax5=m5.lmax,lmin5=m5.lmin,leq5=m5.leq();
      m5.update({90},{1000},1.0,w0,true); // clip cao: giu nguyen
      m5.update({40},{1000},1.0,w0,true); // clip thap: giu nguyen
      chk(near(m5.leq(),leq5,1e-9)&&m5.current==cur5
          &&m5.lmax==lmax5&&m5.lmin==lmin5&&m5.clippedUpdates==2,
          "SPL clip khong cap nhat current/Lmax/Lmin/Leq");
      long rej5=m5.rejectedUpdates;
      m5.update({90},{1000},0.0,w0); // pause/demo dt=0: giu nguyen
      chk(m5.current==cur5&&m5.lmax==lmax5&&m5.lmin==lmin5
          &&near(m5.leq(),leq5,1e-9)&&m5.rejectedUpdates==rej5,
          "SPL dt=0 giu nguyen khong rejected"); }
    // Vong B: PinkNoise theo sr + dbToGain mien an toan + bien Scope/Polarity
    { bool pinkOk=true;
      for(double rate:{44100.0,48000.0,96000.0}){
        PinkNoise p{42}; double e=0; int n=(int)rate;
        for(int i=0;i<n;++i){float v=p.next(rate);e+=(double)v*v;
          if(!std::isfinite(v))pinkOk=false;}
        double rms=std::sqrt(e/n);
        log+="GOLDEN pink sr "+juce::String((int)rate)+" RMS "
             +juce::String(rms,4)+"\n";
        if(rms<0.08||rms>0.30)pinkOk=false; }
      PinkNoise p{42}; float before=p.next(48000);
      float afterBad=p.next(std::numeric_limits<double>::quiet_NaN());
      chk(pinkOk&&std::isfinite(before)&&std::isfinite(afterBad)
          &&p.sampleRate()==48000,
          "PinkNoise next(sr) 44.1/48/96k, sr NaN giu sr cu");
      chk(dbToGain(std::numeric_limits<double>::quiet_NaN())==0
          &&dbToGain(std::numeric_limits<double>::infinity())==0
          &&near(dbToGain(-20),0.1,1e-6),"dbToGain NaN/inf -> 0");
      ScopeRing ring; ring.push(nullptr,nullptr,-5); ring.pushMono(nullptr,-1);
      auto w0=ring.window(0,0.0,true); auto wNeg=ring.window(-100,0.0,true);
      chk(w0.first.empty()&&wNeg.first.empty(),"Scope bien n<=0 an toan");
      std::vector<float> ref(8192,0.1f), mea(8192,0.1f);
      chk(polarityCheck(mea,ref,std::numeric_limits<double>::quiet_NaN(),sr).verdict==0
          &&polarityCheck(mea,ref,5.0,std::numeric_limits<double>::quiet_NaN()).verdict==0,
          "Polarity delay/sr NaN chua ro, khong UB"); }
    // Vong E: fade bat/tat/doi loai/doi muc ngoai Sweep/PinkSweep
    { Generator g; g.type=2; g.freq=1000; g.levelDb=-20; g.on=true;
      float first=g.next(sr);
      double peakEarly=0; for(int i=0;i<96;++i)peakEarly=juce::jmax(peakEarly,(double)std::abs(g.next(sr)));
      for(int i=0;i<4800;++i)g.next(sr);
      double peakFull=0; for(int i=0;i<4800;++i)peakFull=juce::jmax(peakFull,(double)std::abs(g.next(sr)));
      chk(std::abs(first)<0.01f&&peakEarly<peakFull*0.6&&peakFull>0.1,
          "Fade bat 10ms khong click, sau fade du muc");
      g.on=false; double tail=0; int tailN=0; float v=0;
      do{ v=g.next(sr); tail=juce::jmax(tail,(double)std::abs(v)); ++tailN; }
      while(v!=0.0f&&tailN<4800);
      chk(tail>0&&tailN>100&&tailN<960&&g.next(sr)==0.0f,
          "Fade tat 10ms roi im lang");
      // Doi loai khi dang nghe: khong nhay bien do cung
      Generator sw; sw.type=3; sw.freq=1000; sw.levelDb=-20; sw.on=true;
      for(int i=0;i<4800;++i)sw.next(sr);
      sw.type=2; double dip=1e9;
      for(int i=0;i<960;++i){double pk=0; // cua so 20 mau quanh diem chuyen
        for(int k=0;k<20;++k)pk=juce::jmax(pk,(double)std::abs(sw.next(sr)));
        if(i>20)dip=juce::jmin(dip,pk);}
      chk(dip<0.02,"Doi loai fade xuong gan 0 roi loai moi fade len");
      // Doi muc lam mem: nhay -48 -> -20 khong vot ngay mau dau
      Generator lv; lv.type=3; lv.freq=1000; lv.levelDb=-48; lv.on=true;
      for(int i=0;i<4800;++i)lv.next(sr);
      lv.levelDb=-20; float jumpV=lv.next(sr);
      chk(std::abs(jumpV)<0.02f,"Doi muc lam mem tau 10ms");
      chk(near(pinkSweepGain(20),2.08,0.15)&&pinkSweepGain(20000)<1.05
          &&near(genExpectedRmsDb(-20,14),-20,1e-9)
          &&near(genExpectedRmsDb(0,14),-14.1,1e-9),
          "pinkSweepGain bu thap/cao, RMS ky vong sau kep crest"); }
    // Vong E: PinkSweep RMS tung giay quanh muc dat (nhan RMS that)
    { Generator g; g.type=6; g.levelDb=-20; g.on=true;
      bool winOk=true; double worst=0;
      for(int w=0;w<10;++w){ double e=0; int n=48000;
        for(int i=0;i<n;++i){float v=g.next(sr);e+=(double)v*v;}
        double db=10*std::log10(e/n);
        log+="GOLDEN pinksweep giay "+juce::String(w)+" RMS "+juce::String(db,2)+" dBFS\n";
        worst=juce::jmax(worst,std::abs(db+20));
        if(std::abs(db+20)>2.0)winOk=false; }
      chk(winOk,"PinkSweep RMS tung giay quanh muc dat +-2dB"); }
    // Vong G: SMPTE sr thap khong alias 7k, Square PolyBLEP RMS,
    // Sweep bat lai sau het luot, AGC Pink doi sr, SPL L0/L100,
    // Scope NaN, Polarity Mea im
    { Generator sm; sm.type=7; sm.levelDb=-20; sm.on=true;
      double e=0,peak=0; int n=8000;
      for(int i=0;i<n;++i){float v=sm.next(8000);e+=(double)v*v;peak=juce::jmax(peak,(double)std::abs(v));}
      chk(near(10*std::log10(e/n),-20,1.5)&&peak<=0.99,"SMPTE sr8000 bo 7k alias RMS giu muc");
      Generator sq; sq.type=3; sq.freq=1000; sq.levelDb=-20; sq.on=true;
      e=0;peak=0; for(int i=0;i<48000;++i){float v=sq.next(sr);e+=(double)v*v;peak=juce::jmax(peak,(double)std::abs(v));}
      chk(near(10*std::log10(e/48000),-20,0.7)&&peak<0.13,"Square PolyBLEP RMS/peak ~1");
      Generator sw; sw.type=4; sw.levelDb=-20; sw.on=true;
      long cnt=0; while(sw.on.load()&&cnt<sr*12){sw.next(sr);++cnt;}
      chk(sw.sweepDone.load(),"Sweep het luot truoc bat lai");
      sw.on=true; double e2=0; for(int i=0;i<48000;++i){float v=sw.next(sr);e2+=(double)v*v;}
      chk(sw.on.load()&&e2>0,"Sweep bat lai quet moi khong done ngay");
      Generator pk; pk.type=0; pk.levelDb=-20; pk.on=true;
      for(int i=0;i<48000;++i)pk.next(sr);
      e=0; for(int i=0;i<96000;++i){float v=pk.next(96000);e+=(double)v*v;}
      chk(near(10*std::log10(e/96000),-20,2.0),"Pink AGC doi sr 48k->96k giu muc");
      chk(PinkNoise::approxRawRms(44100)>0.17&&PinkNoise::approxRawRms(96000)<0.15
          &&PinkNoise::approxRawRms(std::numeric_limits<double>::quiet_NaN())>0.17,
          "approxRawRms theo sr, NaN ve 44.1k");
      auto w0=[](double){return 0.0;};
      SplMeter m; m.update({60},{1000},1.0,w0); m.update({80},{1000},1.0,w0);
      chk(m.percentile(0)==80&&m.percentile(100)==60,"SPL L0=max L100=min");
      long sk=m.skippedBands; m.update({60,70},{1000},1.0,w0);
      chk(m.skippedBands==sk+1,"SPL band/hz lech dem skipped");
      ScopeRing ring; float bad[3]={std::numeric_limits<float>::quiet_NaN(),
          std::numeric_limits<float>::infinity(),0.5f};
      ring.pushMono(bad,3); auto w=ring.window(3,0.0,false);
      bool fin=true; for(float v:w.first)if(!std::isfinite(v))fin=false;
      chk(fin,"Scope push NaN/inf sanitize");
      std::vector<float> ref(8192),mea(8192,0.0f); uint32_t sd=7;
      for(int i=0;i<8192;++i){sd=sd*1664525u+1013904223u;
          ref[(size_t)i]=(float)(((sd>>8)/16777216.0)*0.2-0.1);
          mea[(size_t)i]=ref[(size_t)i]*1e-5f;}
      auto pr=polarityCheck(mea,ref,0.0,sr);
      chk(pr.verdict==0&&pr.quality<0.1,"Polarity Mea gan im quality thap chua ro"); }
    // Vong H: Pink AGC sr ngoai 44.1-96k, WAV crest>60, SPL doi
    // cau hinh/chua co du lieu, Scope trigger khong doc tuong lai,
    // Polarity khu DC + delay le mau
    { chk(PinkNoise::approxRawRms(8000)>0.35
          &&PinkNoise::approxRawRms(192000)<0.12
          &&PinkNoise::approxRawRms(384000)>0.05
          &&PinkNoise::approxRawRms(384000)<0.10,
          "approxRawRms ngoai 44.1-96k khong kep phang");
      Generator pk; pk.type=0; pk.levelDb=-20; pk.on=true;
      double e=0; for(int i=0;i<8000;++i){float v=pk.next(8000);e+=(double)v*v;}
      chk(near(10*std::log10(e/8000),-20,3.0),
          "Pink sr8000 AGC khoi tao khong vot muc");
      Generator imp; imp.type=5; imp.levelDb=0; imp.on=true;
      std::vector<float> w(1200000,0.0f); w[0]=1.0f;
      imp.setWavData(w,48000);
      double peak=0; for(int i=0;i<48000;++i)
          peak=juce::jmax(peak,(double)std::abs(imp.next(sr)));
      chk(imp.wavSnapshot()&&imp.wavSnapshot()->crestDb>60
          &&peak<=0.99&&imp.levelCappedByCrest(),
          "WAV xung thua crest>60 cap RMS khong kep cung peak");
      auto w0=[](double){return 0.0;};
      SplMeter empty;
      chk(empty.summary().contains("--")
          &&!empty.summary().contains("-120"),
          "SPL chua co du lieu summary -- khong bia -120");
      SplMeter m; m.weight=1; m.update({80},{1000},1.0,w0);
      double leqA=m.leq();
      m.weight=2; m.update({60},{1000},1.0,w0);
      chk(near(leqA,80,0.1)&&near(m.leq(),60,0.1)&&near(m.leqTimeSec,1,1e-9),
          "SPL doi Weight reset Leq khong tron thang cu");
      m.calOffset=10; m.update({60},{1000},1.0,w0);
      chk(near(m.leq(),70,0.1)&&near(m.leqTimeSec,1,1e-9),
          "SPL doi Cal reset Leq khong tron offset cu");
      m.fast=false; m.update({50},{1000},1.0,w0);
      chk(near(m.leqTimeSec,2,1e-9)&&near(m.percentile(50),60,0.1),
          "SPL doi Fast/Slow giu Leq reset histogram");
      ScopeRing ring;
      std::vector<float> zeros(16384,0.0f),zr(16384,0.0f);
      ring.push(zeros.data(),zr.data(),16384);
      std::vector<float> sig(2048,0.5f),sr2(2048,-0.5f);
      for(int i=0;i<400;++i)sig[(size_t)i]=-0.5f;
      ring.push(sig.data(),sr2.data(),2048);
      auto win=ring.window(2048,0.0,true);
      chk(win.first.size()==2048&&win.first[511]<0&&win.first[512]>=0
          &&win.first[2047]==0.5f&&win.second[2047]==-0.5f,
          "Scope trigger tai 1/4 cua so khong doc mau tuong lai");
      // DC chung + nhieu khong lien quan: corr phai gan 0
      std::vector<float> ref(8192),mea(8192);
      uint32_t s1=11,s2=999;
      for(int i=0;i<8192;++i){
          s1=s1*1664525u+1013904223u; s2=s2*1664525u+1013904223u;
          ref[(size_t)i]=(float)(0.5+(((s1>>8)/16777216.0)-0.5)*0.02);
          mea[(size_t)i]=(float)(0.5+(((s2>>8)/16777216.0)-0.5)*0.02); }
      auto pdc=polarityCheck(mea,ref,0.0,sr);
      chk(pdc.verdict==0&&std::abs(pdc.corr)<0.2,
          "Polarity khu DC chung khong corr gia");
      // Delay le mau: sine 5kHz Mea tre 0,5 mau @48k
      std::vector<float> sref(8192),smea(8192);
      for(int i=0;i<8192;++i){
          double ph=i*2*3.141592653589793*5000.0/48000.0;
          sref[(size_t)i]=(float)(0.2*std::sin(ph));
          smea[(size_t)i]=(float)(0.2*std::sin(ph
              -0.5*2*3.141592653589793*5000.0/48000.0)); }
      auto pfrac=polarityCheck(smea,sref,0.5/48.0,sr);
      chk(pfrac.verdict==1&&pfrac.corr>0.95,
          "Polarity noi suy delay le mau corr cao");
      Generator ps; ps.type=6; ps.levelDb=-20; ps.on=true;
      long cnt=0; while(ps.on.load()&&cnt<sr*12){ps.next(sr);++cnt;}
      ps.on=true; double e2=0;
      for(int i=0;i<48000;++i){float v=ps.next(sr);e2+=(double)v*v;}
      chk(ps.on.load()&&near(10*std::log10(e2/48000),-20,2.5),
          "PinkSweep bat lai luot moi RMS giay dau dung muc"); }
    // Vong I: helper NaN, WAV restore trung gen, Sweep bat lai sau
    // sr loi, SPL Cal hong giu thong ke, Scope n=5 khong doc tuong
    // lai, Polarity do phu NaN, Pink/AGC sr jitter
    { const double nan=std::numeric_limits<double>::quiet_NaN();
      const double inf=std::numeric_limits<double>::infinity();
      chk(std::isfinite(genTrimOutputDb(nan,14,0))
          &&std::isfinite(genTrimOutputDbCapped(-20,14,0,nan))
          &&std::isfinite(effectiveTrimDbForActualRmsCapped(nan,14,0,inf))
          &&near(genOutputDbCrest(nan,nan,nan),-48+14,1e-9),
          "Helper Trim/crest NaN/inf khong lot NaN");
      Generator g; g.type=5; g.levelDb=-20; g.on=true;
      g.setWavData(std::vector<float>(4800,0.25f),48000);
      auto snapA=g.wavSnapshot();
      for(int i=0;i<1000;++i)g.next(sr);
      g.setWavData(std::vector<float>(4800,-0.5f),48000);
      for(int i=0;i<1000;++i)g.next(sr);
      g.restoreWavSnapshot(snapA); // gen cu, danh tinh khac ban dang phat
      g.next(sr);
      chk(g.wavPosLocal<2.0,"WAV restore snapshot phat tu dau du trung gen");
      Generator sw; sw.type=4; sw.levelDb=-20; sw.activeType=4;
      sw.sweepT=10.0; sw.sweepDone=true; sw.prevWantOn=true; sw.on=true;
      chk(sw.next(nan)==0.0f&&sw.sweepDone.load(),
          "Sweep bat lai trung sr loi chua chay, khong mat luot");
      double e=0; for(int i=0;i<48000;++i){float v=sw.next(sr);e+=(double)v*v;}
      chk(sw.on.load()&&!sw.sweepDone.load()&&e>0,
          "Sweep bat lai sau sr loi quet moi");
      auto w0=[](double){return 0.0;};
      SplMeter m; m.update({80},{1000},1.0,w0);
      double leqBefore=m.leq();
      m.calOffset=nan; m.update({60},{1000},1.0,w0);
      chk(near(m.leq(),leqBefore,1e-9)&&m.summary().contains("CalOffset --"),
          "SPL Cal NaN giu thong ke, summary CalOffset --");
      m.calOffset=500.0; m.update({60},{1000},1.0,w0);
      chk(near(m.leq(),leqBefore,1e-9),
          "SPL Cal ngoai mien giu thong ke");
      ScopeRing ring;
      std::vector<float> sig(100,0.0f),sigr(100,0.0f);
      sig[97]=0.5f; sig[98]=0.5f; sig[99]=0.5f;
      ring.push(sig.data(),sigr.data(),100);
      auto win=ring.window(5,0.0,true);
      chk(win.first.size()==5&&win.first[4]==0.5f,
          "Scope trigger n=5 khong doc mau tuong lai");
      auto win1=ring.window(1,0.0,true);
      chk(win1.first.size()==1&&win1.first[0]==0.5f,
          "Scope window n=1 la mau moi nhat da ghi");
      ring.clear();
      auto winClear=ring.window(4,0.0,false);
      chk(winClear.first.size()==4&&winClear.first[3]==0.0f
          &&ring.writePos.load()==0,"Scope clear xoa song cu");
      std::vector<float> ref(8192),mea(8192);
      uint32_t sd=7;
      for(int i=0;i<8192;++i){sd=sd*1664525u+1013904223u;
          ref[(size_t)i]=(float)(((sd>>8)/16777216.0)*0.2-0.1);
          mea[(size_t)i]=(i%10==0)?ref[(size_t)i]:nan;}
      auto pr=polarityCheck(mea,ref,0.0,sr);
      chk(pr.verdict==0&&pr.quality<0.2,
          "Polarity phu 10% NaN chua ro du corr dep");
      PinkNoise pk{42}; pk.next(48000); pk.next(48000.4);
      chk(pk.sampleRate()==48000,"Pink sr jitter khong tinh lai he so");
      Generator pg; pg.type=0; pg.levelDb=-20; pg.on=true;
      for(int i=0;i<4800;++i)pg.next(sr);
      double gainBefore=pg.pinkAgcGain;
      pg.next(48000.4);
      chk(std::abs(pg.pinkAgcGain-gainBefore)<0.05,
          "Pink AGC sr jitter khong reset gain"); }
    // Vong J: helper crest/parse tran, sr loi xoa fade, doi loai
    // dung cuoi luot quet, SPL muc rat thap, Scope dem dau cua so,
    // Pink approxRawRms moc do
    { const double nan=std::numeric_limits<double>::quiet_NaN();
      const double inf=std::numeric_limits<double>::infinity();
      chk(genTrimCrestDbForState(nan,3.01,true)==14.0
          &&genTrimCrestDbForState(3.01,inf,false)==14.0,
          "Helper crest NaN/inf sanitize");
      Generator g; g.type=3; g.freq=1000; g.levelDb=-20; g.on=true;
      for(int i=0;i<4800;++i)g.next(sr);
      chk(g.next(nan)==0.0f&&g.fadeGain==0&&!g.audible(),
          "Sr loi im lang va xoa fade cu");
      float resume=g.next(sr);
      chk(g.on.load()&&std::abs(resume)<0.02f,
          "Sr dung tro lai fade len tu 0 khong vot");
      Generator sw; sw.type=2; sw.activeType=4; sw.sweepT=10.0;
      sw.levelDb=-20; sw.on=true;
      float switched=sw.next(sr);
      chk(sw.on.load()&&sw.activeType==2&&std::isfinite(switched),
          "Doi loai dung cuoi luot quet khong bi tat on");
      auto w0=[](double){return 0.0;};
      SplMeter m; m.update({-130},{1000},1.0,w0);
      chk(near(m.current,-130,0.1)&&near(m.lmax,-130,0.1)
          &&near(m.lmin,-130,0.1),
          "SPL muc -130 Lmax/Lmin that khong sentinel -120");
      m.update({-140},{1000},0.05,w0);
      chk(m.current<-130.5&&m.current>-133,
          "SPL muc rat thap van lam mem Fast khong reset sentinel");
      ScopeRing ring; float sig[3]={0.1f,0.2f,0.3f};
      ring.pushMono(sig,3);
      auto win=ring.window(8,0.0,false);
      chk(win.first.size()==8&&win.first[4]==0.0f
          &&win.first[5]==0.1f&&win.first[7]==0.3f,
          "Scope chua du mau dem 0 o dau, mau moi nhat o cuoi");
      ScopeRing trig; float tsig[8]={-0.5f,0.5f,0.5f,0.5f,0.5f,0.5f,0.5f,0.5f};
      trig.pushMono(tsig,8);
      auto twin=trig.window(8,0.0,true);
      chk(twin.first[0]==0.0f&&twin.first[1]==-0.5f&&twin.first[2]==0.5f,
          "Scope trigger crossing som tai 1/4 cua so dem dau");
      chk(near(PinkNoise::approxRawRms(8000),0.420,1e-9)
          &&near(PinkNoise::approxRawRms(48000),0.182,1e-9)
          &&near(PinkNoise::approxRawRms(384000),0.085,1e-9)
          &&PinkNoise::approxRawRms(24000)>PinkNoise::approxRawRms(44100),
          "Pink approxRawRms dung moc do 8k/48k/384k"); }
    // Vong K: crest tran 120, quet log sr thap khong dung yen
    // tan so tran, WAV rong fade/audible, SPL histogram ngoai
    // +-120, Polarity delay >1000ms, Pink approxRawRms kep sr
    { chk(genWarningCrestDb(1e6)==120.0
          &&near(clampGenLevelDbForCrest(0,1e6),-120.1,1e-9)
          &&genWarningCrestDb(35)==35,
          "Crest helper tran 120 khong keo cap xuong -1e6");
      Generator sw; sw.type=4; sw.levelDb=-20; sw.on=true;
      int cross=0; float prev=0;
      for(int i=0;i<80000;++i){float v=sw.next(8000);
          if(i>=72000&&prev<0&&v>=0)++cross;
          prev=v;}
      chk(cross>2400&&cross<3200,
          "Sweep sr8000 quet log toi 3.6k khong dung yen tran");
      chk(near(sweepFreqHz(0,48000),20,1e-9)
          &&near(sweepFreqHz(10,48000),20000,1.0)
          &&near(sweepFreqHz(10,8000),3600,1.0),
          "sweepFreqHz dau/cuoi theo sr");
      Generator w; w.type=5; w.activeType=5; w.fadeGain=1.0; w.on=false;
      w.next(sr);
      chk(near(w.fadeGain,1.0-1.0/480.0,1e-9),
          "WAV rong tat fade dung 10ms khong tru hai lan");
      Generator w2; w2.type=5; w2.levelDb=-20; w2.on=true;
      for(int i=0;i<4800;++i)w2.next(sr);
      chk(w2.fadeGain==0&&!w2.audible(),
          "WAV chua nap khong bao audible dang phat");
      Generator c; c.type=0; c.levelDb=0; c.on=true;
      for(int i=0;i<4800;++i)c.next(sr);
      bool capOn=c.levelCappedByCrest(); c.on=false; c.next(sr);
      chk(capOn&&c.levelCappedByCrest()&&c.audible(),
          "Co kep crest giu trong luc fade tat con nghe");
      auto w0=[](double){return 0.0;};
      SplMeter m; m.update({-130},{1000},1.0,w0);
      chk(m.percentile(50)==-130&&m.percentile(0)==-130
          &&m.percentile(100)==-130,
          "SPL L50/L0/L100 dung muc -130 khong kep -120");
      SplMeter hi; hi.update({130},{1000},1.0,w0);
      chk(hi.percentile(50)==130,"SPL L50 dung muc 130 khong kep 120");
      int N=200000; std::vector<float> ref(N),mea(N,0.0f); uint32_t sd=7;
      for(int i=0;i<N;++i){sd=sd*1664525u+1013904223u;
          ref[(size_t)i]=(float)(((sd>>8)/16777216.0)*0.2-0.1);}
      for(int i=0;i+48000<N;++i)mea[(size_t)(i+48000)]=ref[(size_t)i];
      chk(polarityCheck(mea,ref,2000.0,sr).verdict==0
          &&polarityCheck(mea,ref,1000.0,sr).verdict==1,
          "Polarity delay khai >1000ms chua ro khong kep 1000");
      chk(near(PinkNoise::approxRawRms(1000),0.420,1e-9)
          &&near(PinkNoise::approxRawRms(1e6),0.085,1e-9)
          &&near(PinkNoise::approxRawRms(
              std::numeric_limits<double>::quiet_NaN()),0.189,1e-9),
          "Pink approxRawRms sr ngoai dai kep moc gan nhat"); }
    // Vong L: parse muc chuoi khong lo, sweepFreqHz sr loi, WAV
    // ngan rate cao wrap vi tri, SPL doi cau hinh chi reset o
    // frame chap nhan, Pink approxRawRms sr vo cuc
    { const double nan=std::numeric_limits<double>::quiet_NaN();
      const double inf=std::numeric_limits<double>::infinity();
      double v=123.0; std::string huge(400,'9');
      chk(!parseGenLevelDb(huge.c_str(),v)&&v==123.0
          &&parseGenLevelDb("-48,5",v)&&std::abs(v+48.5)<1e-9,
          "Parse muc chuoi >64 tu choi giu out, muc thuong van dung");
      chk(std::isfinite(sweepFreqHz(5,nan))
          &&near(sweepFreqHz(10,nan),20000,1.0)
          &&near(sweepFreqHz(10,inf),20000,1.0)
          &&near(sweepFreqHz(10,-inf),20000,1.0)
          &&near(sweepFreqHz(10,0.0),20000,1.0)
          &&near(sweepFreqHz(10,-48000.0),20000,1.0)
          &&near(sweepFreqHz(10,8000),3600,1.0),
          "sweepFreqHz sr loi ve 48k khong NaN/0");
      Generator w; w.type=5; w.levelDb=-20; w.on=true;
      w.setWavData(std::vector<float>(10,0.25f),384000);
      bool posOk=true;
      for(int i=0;i<100;++i){w.next(8000);
          if(!(w.wavPosLocal>=0&&w.wavPosLocal<10)
             ||w.wavPos.load()>=10)posOk=false;}
      chk(posOk,"WAV ngan rate cao vi tri wrap trong do dai file");
      auto w0=[](double){return 0.0;};
      bool keepOk=true;
      for(int mode=0;mode<4;++mode){
          SplMeter m; m.weight=1; m.update({80},{1000},1.0,w0);
          m.weight=2;
          if(mode==0)m.update({60},{1000},0.0,w0);
          else if(mode==1)m.update({60},{1000},1.0,w0,true);
          else if(mode==2)m.update({nan},{1000},1.0,w0);
          else m.update({60},{1000},1.0,w0,false,false);
          if(!near(m.leq(),80,1e-9)||!near(m.current,80,1e-9)
             ||!near(m.leqTimeSec,1,1e-9)||!m.hasCurrent)keepOk=false;
          m.update({60},{1000},1.0,w0); // frame chap nhan: reset that
          if(!near(m.leq(),60,1e-9)||!near(m.leqTimeSec,1,1e-9))
              keepOk=false; }
      chk(keepOk,"SPL doi Weight frame dt0/clip/hong giu thong ke, frame dung moi reset");
      chk(near(PinkNoise::approxRawRms(inf),0.085,1e-9)
          &&near(PinkNoise::approxRawRms(-inf),0.420,1e-9)
          &&near(PinkNoise::approxRawRms(nan),0.189,1e-9),
          "Pink approxRawRms +/-inf kep moc, NaN ve 44.1k"); }
    // Vong M: parse chuoi khoang trang khong lo, helper Sweep
    // vo cuc, WAV im lang, percentile/trig vo cuc, sanitize
    // fallback hong, Polarity diem cuoi le mau
    { const double nan=std::numeric_limits<double>::quiet_NaN();
      const double inf=std::numeric_limits<double>::infinity();
      double v=123.0; std::string spaces(100000,' ');
      chk(!parseGenLevelDb((spaces+"-48").c_str(),v)&&v==123.0
          &&parseGenLevelDb("  -48,5 dB  ",v)&&std::abs(v+48.5)<1e-9,
          "Parse muc chuoi tho >128 tu choi truoc trim giu out");
      chk(pinkSweepGain(inf)<1.05&&pinkSweepGain(-inf)>2.0
          &&pinkSweepGain(nan)>2.0
          &&near(sweepFreqHz(inf,48000),20000,1.0)
          &&near(sweepFreqHz(-inf,48000),20,1e-9)
          &&near(sweepFreqHz(nan,48000),20,1e-9),
          "pinkSweepGain/sweepFreqHz vo cuc kep dung dau thang");
      Generator w; w.type=5; w.levelDb=0; w.on=true;
      w.setWavData(std::vector<float>(4800,0.0f),48000);
      for(int i=0;i<4800;++i)w.next(sr);
      chk(w.fadeGain==0&&!w.audible()&&!w.levelCappedByCrest(),
          "WAV im lang RMS=0 khong audible/kep crest gia");
      Generator w2; w2.type=5; w2.levelDb=-20; w2.on=true;
      std::vector<float> nanw(480,nan);
      w2.setWavData(nanw,48000);
      for(int i=0;i<4800;++i)w2.next(sr);
      chk(w2.fadeGain==0&&!w2.audible(),
          "WAV toan NaN sanitize ve im lang khong audible");
      auto w0=[](double){return 0.0;};
      SplMeter m; m.update({60},{1000},1.0,w0);
      m.update({80},{1000},1.0,w0);
      chk(m.percentile(inf)==60&&m.percentile(-inf)==80
          &&m.percentile(nan)==-120,
          "SPL percentile +/-inf kep L100/L0, NaN -120");
      ScopeRing ring; float sig[8]={-0.5f,0.5f,0.5f,0.5f,0.5f,0.5f,0.5f,0.25f};
      ring.pushMono(sig,8);
      auto winInf=ring.window(8,inf,true);
      auto winNeg=ring.window(8,-inf,true);
      chk(winInf.first[0]==-0.5f&&winInf.first[7]==0.25f
          &&winNeg.first[0]==-0.5f&&winNeg.first[7]==0.25f,
          "Scope trig +/-inf khong crossing gia muc 0");
      chk(PinkNoise::sanitizeSampleRate(nan,nan)==44100
          &&PinkNoise::sanitizeSampleRate(inf,-1)==44100
          &&PinkNoise::sanitizeSampleRate(nan,48000)==48000
          &&PinkNoise::sanitizeSampleRate(96000,nan)==96000,
          "sanitizeSampleRate fallback hong ve 44.1k");
      // Delay le mau sat bien cuoi: cap cuoi khong bi bo, do phu du
      std::vector<float> ref(300),mea(300,0.0f);
      for(int i=0;i<300;++i){
          double ph=i*2*3.141592653589793*1000.0/48000.0;
          ref[(size_t)i]=(float)(0.2*std::sin(ph));
          mea[(size_t)i]=(float)(0.2*std::sin(ph
              -1.5*2*3.141592653589793*1000.0/48000.0)); }
      auto pr=polarityCheck(mea,ref,1.5/48.0,sr);
      chk(pr.verdict==1&&pr.quality>0.8,
          "Polarity delay le mau diem cuoi kep mau khong mat phu"); }
    // Vong N: parse Unicode/format vo hinh, WAV RMS cuc nho
    // chuan hoa du muc, Scope block > ring, Polarity bien dau
    { double v=123.0;
      chk(parseGenLevelDb("\u221248,5",v)&&std::abs(v+48.5)<1e-9
          &&parseGenLevelDb("\u00A0-30\u200B dB\u202F",v)
          &&std::abs(v+30)<1e-9
          &&!parseGenLevelDb("-48x",v),
          "Parse muc dau tru Unicode/NBSP/format vo hinh");
      Generator w; w.type=5; w.levelDb=-20; w.on=true;
      w.setWavData(std::vector<float>(4800,1e-20f),48000);
      double e=0; for(int i=0;i<48000;++i){float x=w.next(sr);e+=(double)x*x;}
      chk(w.audible()&&near(10*std::log10(e/48000),-20,1.0),
          "WAV RMS cuc nho chuan hoa du muc khong im gia");
      Generator wn; wn.type=5; wn.levelDb=-20; wn.on=true;
      auto snap=std::make_shared<Generator::WavData>();
      snap->samples={0.5f,-0.5f}; snap->norm=0; snap->silent=false;
      wn.restoreWavSnapshot(snap);
      // Vong O: norm khai sai bi dung lai tu mau khi restore,
      // snapshot phat dung muc thay vi im lang/audible gia.
      double ew=0; for(int i=0;i<48000;++i){float x=wn.next(sr);ew+=(double)x*x;}
      chk(wn.audible()&&near(10*std::log10(ew/48000),-20,1.0),
          "WAV snapshot norm=0 dung lai chuan hoa dung muc");
      ScopeRing ring; std::vector<float> big(20000,0.0f);
      for(int i=0;i<20000;++i)big[(size_t)i]=(float)(i%1000)/1000.0f;
      ring.pushMono(big.data(),20000);
      auto win=ring.window(4,0.0,false);
      chk(ring.writePos.load()==20000&&win.first[3]==big[19999]
          &&win.first[0]==big[19996],
          "Scope block lon hon ring giu N mau cuoi dung vi tri");
      std::vector<float> ref(300),mea(300);
      for(int i=0;i<300;++i){
          double ph=i*2*3.141592653589793*1000.0/48000.0;
          ref[(size_t)i]=(float)(0.2*std::sin(ph));
          mea[(size_t)i]=(float)(0.2*std::sin(ph
              +1.5*2*3.141592653589793*1000.0/48000.0)); }
      auto pr=polarityCheck(mea,ref,-1.5/48.0,sr);
      chk(pr.verdict==1&&pr.quality>0.8,
          "Polarity delay am le mau kep mau dau khong mat phu"); }
    // Vong O: parse khoang trang/format vong O + dBFS, snapshot
    // WAV thu cong sanitize, Square PolyBLEP bu RMS tan cao
    { double v=123.0;
      chk(parseGenLevelDb("\u1680-48",v)&&v==-48
          &&parseGenLevelDb("-48\u3000dB",v)&&v==-48
          &&parseGenLevelDb("-48\uFFFC\uFDD0",v)&&v==-48
          &&parseGenLevelDb("-48 dBFS",v)&&v==-48
          &&!parseGenLevelDb("-48 dBFSx",v),
          "Parse muc khoang trang/format vong O va hau to dBFS");
      Generator blast; blast.type=5; blast.levelDb=-20; blast.on=true;
      auto snap=std::make_shared<Generator::WavData>();
      snap->samples={1e30f,-1e30f}; snap->norm=1; snap->silent=false;
      blast.restoreWavSnapshot(snap);
      double e=0,peak=0;
      for(int i=0;i<48000;++i){float x=blast.next(sr);e+=(double)x*x;
          peak=juce::jmax(peak,(double)std::abs(x));}
      chk(near(10*std::log10(e/48000),-20,1.0)&&peak<0.2
          &&blast.clippedSamples.load()==0,
          "Snapshot WAV mau cuc tri sanitize khong no tieng");
      Generator tiny; tiny.type=5; tiny.levelDb=-20; tiny.on=true;
      auto snap2=std::make_shared<Generator::WavData>();
      snap2->samples={0.5f,-0.5f}; snap2->norm=1e-300; snap2->silent=false;
      tiny.restoreWavSnapshot(snap2);
      e=0; for(int i=0;i<48000;++i){float x=tiny.next(sr);e+=(double)x*x;}
      chk(tiny.audible()&&near(10*std::log10(e/48000),-20,1.0),
          "Snapshot WAV norm cuc nho dung lai chuan hoa du muc");
      for(double f:{8000.0,20000.0}){
          Generator sq; sq.type=3; sq.freq=f; sq.levelDb=-20; sq.on=true;
          e=0;peak=0;
          for(int i=0;i<480000;++i){float x=sq.next(sr);
              if(i>=48000){e+=(double)x*x;
                  peak=juce::jmax(peak,(double)std::abs(x));}}
          double rmsDb=10*std::log10(e/432000);
          log+="GOLDEN square "+juce::String((int)f)+"Hz RMS "
               +juce::String(rmsDb,2)+" peak "
               +juce::String(20*std::log10(juce::jmax(1e-9,peak)),2)+"\n";
          chk(near(rmsDb,-20,1.0)&&peak<0.2,
              f<10000?"Square 8kHz bu RMS PolyBLEP dung muc"
                     :"Square 20kHz bu RMS PolyBLEP gan muc"); }
      Generator hot; hot.type=3; hot.freq=8000; hot.levelDb=0; hot.on=true;
      peak=0; for(int i=0;i<48000;++i)
          peak=juce::jmax(peak,(double)std::abs(hot.next(sr)));
      chk(peak<=0.99&&hot.levelCappedByCrest()
          &&hot.clippedSamples.load()==0,
          "Square tan cao muc cao cap crest khong kep cung"); }
    // Vong P: parse format vong P + dau to hop, crest Square/
    // SMPTE theo tan so/sr cho UI/Trim truoc khi phat
    { double v=123.0;
      chk(parseGenLevelDb("-48\u180B\uFFF0",v)&&v==-48
          &&parseGenLevelDb("\u0301-48",v)&&v==-48
          &&parseGenLevelDb("-48\u0301 dBFS",v)&&v==-48
          &&!parseGenLevelDb("-48x",v),
          "Parse muc format vong P va dau to hop mo coi");
      Generator g;
      chk(near(g.crestForType(3,8000,48000),squareCrestDb(8000,48000),1e-9)
          &&g.crestForType(3,8000,48000)>1.5
          &&g.crestForType(3,20000,48000)>5.9
          &&g.crestForType(3)==0.0,
          "Crest Square theo f/sr, ban khong sr la danh nghia");
      chk(near(g.crestForType(7,1000,8000),3.01,1e-9)
          &&near(g.crestForType(7,1000,48000),4.69,1e-9)
          &&near(Generator::crestDb(7,1000,
              std::numeric_limits<double>::quiet_NaN()),4.69,1e-9),
          "Crest SMPTE sr thap bo 7k la 3.01, sr hong giu 4.69"); }
    // Vong Q: parse tach dong/doan + dau to hop U+0483..0489,
    // SMPTE sr thap cap crest trong next() khop crestForType
    { double v=123.0;
      chk(parseGenLevelDb("-48\u2028dB",v)&&v==-48
          &&parseGenLevelDb("-48\u2029dBFS",v)&&v==-48
          &&parseGenLevelDb("-48\u0483",v)&&v==-48
          &&parseGenLevelDb("\u0489-48",v)&&v==-48
          &&!parseGenLevelDb("-48x",v),
          "Parse muc tach dong doan va dau to hop 0483");
      Generator g; g.type=7; g.levelDb=-3.5; g.on=true;
      double e=0,peak=0;
      for(int i=0;i<48000;++i){float x=g.next(8000);
          if(i>=8000){e+=(double)x*x;
              peak=juce::jmax(peak,(double)std::abs(x));}}
      chk(near(10*std::log10(e/40000),-3.5,0.3)&&peak<=0.99
          &&!g.levelCappedByCrest()
          &&near(g.activeCachedCrestDb(),3.01,1e-9)
          &&g.clippedSamples.load()==0,
          "SMPTE sr thap cap crest 3.01 khop UI khong kep oan"); }
    // Vong R: parse format Cf con sot dong bo AudioTypes R
    { double v=123.0;
      chk(parseGenLevelDb("-48\u0600",v)&&v==-48
          &&parseGenLevelDb("\U00013430-48",v)&&v==-48
          &&parseGenLevelDb("-48\u06DD dBFS",v)&&v==-48
          &&!parseGenLevelDb("-48x",v),
          "Parse muc format Cf con sot vong R"); }
    // Vong S: parse dau to hop Hebrew/Arabic/kana + fullwidth
    { double v=123.0;
      chk(parseGenLevelDb("-48\u05B0",v)&&v==-48
          &&parseGenLevelDb("\u3099-48",v)&&v==-48
          &&parseGenLevelDb("-48\u064B dBFS",v)&&v==-48
          &&parseGenLevelDb("\uFF0D\uFF14\uFF18\uFF0C\uFF15 \uFF44\uFF22",v)
          &&std::abs(v+48.5)<1e-9
          &&!parseGenLevelDb("-48x",v),
          "Parse muc dau to hop/fullwidth vong S"); }
    // Vong T: parse dau accent Hebrew/Arabic dong bo AudioTypes T
    { double v=123.0;
      chk(parseGenLevelDb("-48\u0591",v)&&v==-48
          &&parseGenLevelDb("\u05AF-48",v)&&v==-48
          &&parseGenLevelDb("-48\u0610 dBFS",v)&&v==-48
          &&parseGenLevelDb("\u061A-48,5",v)
          &&std::abs(v+48.5)<1e-9
          &&!parseGenLevelDb("-48x",v),
          "Parse muc dau accent vong T"); }
    // Vong U: parse dau Arabic Extended/Indic stress dong bo AudioTypes U
    { double v=123.0;
      chk(parseGenLevelDb("-48\u0898",v)&&v==-48
          &&parseGenLevelDb("\u08CA-48",v)&&v==-48
          &&parseGenLevelDb("-48\u0951 dBFS",v)&&v==-48
          &&parseGenLevelDb("\u1CD0-48,5",v)
          &&std::abs(v+48.5)<1e-9
          &&parseGenLevelDb("-48\uA8E0",v)&&v==-48
          &&!parseGenLevelDb("-48x",v),
          "Parse muc dau Arabic Extended/Indic stress vong U"); }
    // Fix277: preset/thiet bi loi khong ghi de, duong dan tuong doi
    // neo thu muc du an, ten file cham/an giu nguyen.
    { auto same=[](const juce::String& a,const juce::String& b){
          if(a.length()!=b.length())return false;
          for(int i=0;i<a.length();++i)if(a[i]!=b[i])return false;
          return true; };
      PresetFileState st;
      st.path="D:/DuAn/preset-dang-mo.mnpreset"; st.deviceId="umc-in";
      chk(!st.selectDevice("xs-in",false)
              &&same(st.path,"D:/DuAn/preset-dang-mo.mnpreset")
              &&same(st.deviceId,"umc-in"),
          "chon thiet bi khi mo that bai giu nguyen duong dan preset");
      chk(!st.loadPreset("D:/DuAn","preset-moi",true,false)
              &&same(st.path,"D:/DuAn/preset-dang-mo.mnpreset"),
          "preset nap khi thiet bi loi van giu duong dan preset");
      chk(!st.loadPreset("D:/DuAn","preset-hong.mnpreset",false,true)
              &&same(st.path,"D:/DuAn/preset-dang-mo.mnpreset"),
          "preset loi khong ghi de file preset dang mo");
      chk(same(resolvePresetPath("D:/DuAn","presets/dan-cuoi"),
               "D:/DuAn/presets/dan-cuoi.mnpreset")
              &&same(resolvePresetPath("D:/DuAn/","dan-cuoi"),
                     "D:/DuAn/dan-cuoi.mnpreset"),
          "preset duong dan tuong doi neo theo thu muc du an");
      chk(same(resolvePresetPath("D:/DuAn","dan-cuoi.txt"),
               "D:/DuAn/dan-cuoi.txt"),
          "preset ten file co dau cham giu nguyen phan mo rong");
      chk(same(resolvePresetPath("D:/DuAn","dan.cuoi.2026.mnpreset"),
               "D:/DuAn/dan.cuoi.2026.mnpreset")
              &&same(resolvePresetPath("D:/DuAn","a.b.c"),
                     "D:/DuAn/a.b.c"),
          "preset ten file nhieu dau cham giu nguyen");
      chk(same(resolvePresetPath("D:/DuAn","dan-cuoi"),
               "D:/DuAn/dan-cuoi.mnpreset"),
          "preset ten file khong duoi tu them.mnpreset");
      chk(same(resolvePresetPath("D:/DuAn",".mnpreset"),
               "D:/DuAn/.mnpreset"),
          "preset ten file an.mnpreset giu nguyen"); }
    log+=ok?"SELFTEST PASS stage5 generator/spl/sweep/scope/polarity\n"
           :"SELFTEST FAIL stage5\n";
    return ok;
}
} // namespace mn
