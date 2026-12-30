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
    log+=ok?"SELFTEST PASS stage5 generator/spl/sweep/scope/polarity\n"
           :"SELFTEST FAIL stage5\n";
    return ok;
}
} // namespace mn
