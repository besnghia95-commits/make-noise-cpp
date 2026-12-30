#include "Stage7.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <complex>
#include <limits>
namespace mn {
static double clampd(double v,double lo,double hi){return std::max(lo,std::min(hi,v));}
static bool finiteIn(double v,double lo,double hi){
    return std::isfinite(v)&&v>=lo&&v<=hi;}
static double nanValue(){return std::numeric_limits<double>::quiet_NaN();}
static SubMapMetrics invalidMetrics(){
    SubMapMetrics m;const double n=nanValue();
    m.pctWithin3=n;m.stdDb=n;m.medianDb=n;m.rearDb=n;
    m.coherenceCenter=n;m.micDb=n;return m;}
// Kiem mien dung bang mien subMapParse: cua vao UI/cfg sua tay ngoai
// mien/NaN bi bao invalid, khong kep thanh so gia. Loi dau tien ghi
// vao error (neu co) de UI/report hien ro truong nao sai.
bool subMapConfigValid(const SubMapConfig& cfg,juce::String* error){
    auto fail=[&](const char* what){
        if(error)*error=juce::String::fromUTF8("SubMap không hợp lệ: ")
                        +juce::String::fromUTF8(what);
        return false;};
    if(cfg.layout<0||cfg.layout>4)return fail("layout ngoài 0..4");
    if(!finiteIn(cfg.spacing,0.2,5.0))return fail("spacing ngoài 0,2..5 m");
    if(!finiteIn(cfg.freq,20,200))return fail("freq ngoài 20..200 Hz");
    if(!finiteIn(cfg.tempC,-10,50))return fail("tempC ngoài -10..50 °C");
    if(!finiteIn(cfg.audWidth,2,80)||!finiteIn(cfg.audDepth,2,80)
       ||!finiteIn(cfg.audDist,1,60))return fail("vùng khán giả ngoài miền");
    if(!finiteIn(cfg.earZ,0.5,3))return fail("earZ ngoài 0,5..3 m");
    if(!finiteIn(cfg.micX,-15,15))return fail("micX ngoài -15..15 m");
    if(!finiteIn(cfg.fc,20,300))return fail("fc ngoài 20..300 Hz");
    if(!finiteIn(cfg.wallDist,0.5,10))return fail("wallDist ngoài 0,5..10 m");
    for(int i=0;i<2;++i){
        const auto& st=cfg.stack[i];
        if(!finiteIn(st.delayMs,0,40)||!finiteIn(st.gainDb,-12,6)
           ||(st.polarity!=-1&&st.polarity!=1))
            return fail("stack delay/gain/polarity ngoài miền");}
    if(cfg.subs.size()<2||cfg.subs.size()>16)
        return fail("số sub ngoài 2..16");
    for(const auto& s:cfg.subs){
        if(!finiteIn(s.x,-30,30)||!finiteIn(s.y,-30,30)
           ||!finiteIn(s.z,0,12)||!finiteIn(s.delayMs,0,40)
           ||!finiteIn(s.gainDb,-12,6)
           ||(s.polarity!=-1&&s.polarity!=1)
           ||(s.stack!=0&&s.stack!=1))
            return fail("sub vị trí/delay/gain/polarity/stack ngoài miền");}
    return true;
}
double speedOfSound(double tempC){
    // Chi trong mien nhiet do config -10..50 C; ngoai mien tra NaN
    // ro rang thay vi toc do am/gia tu ngoai suy tuyen tinh.
    return finiteIn(tempC,-10,50)?331.3+0.606*tempC:nanValue();}
static double effDelay(const SubMapConfig& c,const SubUnit& s){
    return s.delayMs+c.stack[s.stack==1?1:0].delayMs;}
static double effGain(const SubMapConfig& c,const SubUnit& s){
    return s.gainDb+c.stack[s.stack==1?1:0].gainDb;}
static int effPol(const SubMapConfig& c,const SubUnit& s){
    return s.polarity*c.stack[s.stack==1?1:0].polarity;}
void applySubLayout(SubMapConfig& cfg,int layout,int count,double spacing){
    // Cua vao sai (layout 99, count/spacing NaN/ngoai mien, scalar cfg
    // hong): giu nguyen cfg, khong kep am tham roi serialize ra file
    // ma chinh subMapParse tu choi.
    if(layout<0||layout>4||count<2||count>16||!finiteIn(spacing,0.2,5.0)
       ||!finiteIn(cfg.tempC,-10,50)||!finiteIn(cfg.freq,20,200)
       ||!finiteIn(cfg.audWidth,2,80)||!finiteIn(cfg.audDepth,2,80)
       ||!finiteIn(cfg.audDist,1,60)||!finiteIn(cfg.earZ,0.5,3)
       ||!finiteIn(cfg.micX,-15,15)||!finiteIn(cfg.fc,20,300)
       ||!finiteIn(cfg.wallDist,0.5,10))
        return;
    // Candidate rieng: chi ghi vao cfg khi toan bo candidate (ke ca
    // stack giu nguyen va sub Tu do cu) dung mien config. Layout tu
    // sinh khong duoc phep tao x/y/z/delay ngoai mien nhu ban cu
    // (16 sub spacing 5: Ngang x=+-37,5, Chong z=75,5, End-Fired
    // y=-75/delay >200 ms deu lam cfg invalid ngay sau khi dung).
    SubMapConfig cand=cfg;
    const double c=speedOfSound(cfg.tempC);
    double effSpacing=spacing;
    if(layout!=4&&count>1){
        const double span=(double)(count-1);
        if(layout==0) // End-Fired: y=-(count-1)*s>=-30 va delay tran<=40ms
            effSpacing=std::min({spacing,30.0/span,c*0.040/span});
        else if(layout==1){ // Cardioid: hang rong nhat (truoc/sau) x trong +-30
            const int front=(count+1)/2,rear=count-front;
            const int widest=std::max(front,rear);
            if(widest>1)effSpacing=std::min(spacing,60.0/(widest-1));
        }else if(layout==3) // Chong: z=0,5+(count-1)*s<=12
            effSpacing=std::min(spacing,11.5/span);
        else // Ngang: x=+-(count-1)/2*s trong +-30
            effSpacing=std::min(spacing,60.0/span);
    }
    if(effSpacing<spacing)effSpacing*=1.0-1e-9; // tranh vuot bien 40ms/30m/12m do lam tron so thuc
    // effSpacing van phai trong mien spacing config 0,2..5; voi
    // count<=16 cac tran tren deu >=0,76 m nen khong cham san 0,2,
    // nhung van kiem candidate o duoi thay vi tin phep tinh nay.
    cand.layout=layout; cand.spacing=effSpacing;
    std::vector<SubUnit> old=cfg.subs;
    cand.subs.assign((size_t)count,SubUnit{});
    for(int i=0;i<count;++i){
        auto& s=cand.subs[(size_t)i];
        if(layout==4&&i<(int)old.size()){s=old[(size_t)i];continue;}
        s.delayMs=0;s.gainDb=0;s.polarity=1;s.z=0.5;
        if(layout==0){ // End-Fired: hang doc, sub truoc tre dan
            s.x=0;s.y=-i*effSpacing;
            s.delayMs=clampd((count-1-i)*effSpacing/c*1000.0,0.0,40.0);
        }else if(layout==1){ // Cardioid: hang truoc thuong, hang sau dao cuc + tre
            int front=(count+1)/2;
            if(i<front){s.x=(i-(front-1)/2.0)*effSpacing;s.y=0;}
            else{int j=i-front,rear=count-front;
                s.x=(j-(rear-1)/2.0)*effSpacing;s.y=-effSpacing;
                s.polarity=-1;s.delayMs=clampd(effSpacing/c*1000.0,0.0,40.0);}
        }else if(layout==3){ // Chong: chong doc theo z
            s.x=0;s.y=0;s.z=0.5+i*effSpacing;
        }else if(layout==2){ // Ngang
            s.x=(i-(count-1)/2.0)*effSpacing;s.y=0;
        }
        // Tu do them sub moi: rai theo spacing quanh tam thay vi don
        // het ve (0,0,0,5) chong len nhau/sub cu o goc.
        if(layout==4){const double place=std::min(effSpacing,60.0/std::max(1,count-1));
            s.x=(i-(count-1)/2.0)*place;s.y=0;}
        // Stack theo phia: x<0 L, x>0 R; layout doc x=0 (End-Fired/
        // Chong) chia nua dau L/nua sau R de stack L khong chet han
        // (ban cu don het vao R, dieu khien stack L khong tac dung).
        s.stack=s.x<0?0:(s.x>0?1:(i<count/2?0:1));
        if(layout==4&&i<(int)old.size())s.stack=old[(size_t)i].stack;
    }
    if(!subMapConfigValid(cand))return; // stack/sub cu hong: giu nguyen cfg
    cfg=cand;
}
void applyArcDelay(SubMapConfig& cfg){
    if(!subMapConfigValid(cfg))return; // cfg hong: khong ghi delay gia
    // Delay hieu dung (sub+stack) phai bang (dmax-d_i)/c+K. Chon K
    // nho nhat de delay tung sub >=0 sau khi tru stack delay cua no:
    // stack hai ben lech nhau van dong pha tam (ban cu ghi delay sub
    // khong tru stack nen lech dung bang chenh stack). Dao cuc stack
    // khong bu bang delay duoc, report canh bao rieng.
    double c=speedOfSound(cfg.tempC);
    double tx=0,ty=cfg.audDist+cfg.audDepth/2.0,tz=cfg.earZ,dmax=0;
    std::vector<double> d;
    for(auto&s:cfg.subs){
        double r=std::sqrt((s.x-tx)*(s.x-tx)+(s.y-ty)*(s.y-ty)+(s.z-tz)*(s.z-tz));
        d.push_back(r);dmax=std::max(dmax,r);}
    double kMin=0;
    for(size_t i=0;i<cfg.subs.size();++i)
        kMin=std::max(kMin,cfg.stack[cfg.subs[i].stack==1?1:0].delayMs
                           -(dmax-d[i])/c*1000.0);
    for(size_t i=0;i<cfg.subs.size();++i)
        cfg.subs[i].delayMs=clampd((dmax-d[i])/c*1000.0+kMin
            -cfg.stack[cfg.subs[i].stack==1?1:0].delayMs,0.0,40.0);
}
static std::complex<double> pressure(const SubMapConfig& cfg,double x,double y,double z,
                                     double* ampSum=nullptr){
    double c=speedOfSound(cfg.tempC);
    double k=2.0*juce::MathConstants<double>::pi*cfg.freq/c;
    double w=2.0*juce::MathConstants<double>::pi*cfg.freq;
    std::complex<double> p=0; double as=0;
    // LPF LR24 bien do dung: 1/(1+(f/fc)^4) (tai fc = 0,5 = -6 dB).
    // Ban cu 1/sqrt(1+(f/fc)^4) la Butterworth bac 2. Pha LPF van bo
    // qua trong mo hinh, report khai ro gioi han nay.
    double fcRatio=cfg.freq/cfg.fc;
    double fcGain=1.0/(1.0+std::pow(fcRatio,4.0));
    for(auto&s:cfg.subs){
        for(int mir=0;mir<(cfg.wallOn?2:1);++mir){
        double sy=mir?(-2*cfg.wallDist-s.y):s.y; double coef=mir?0.7:1.0;
        double r=std::max(0.3,std::sqrt((x-s.x)*(x-s.x)+(y-sy)*(y-sy)+(z-s.z)*(z-s.z)));
        double amp=coef*fcGain*std::pow(10.0,effGain(cfg,s)/20.0)/r;
        double ph=-k*r-w*effDelay(cfg,s)/1000.0;
        p+=effPol(cfg,s)*amp*std::complex<double>(std::cos(ph),std::sin(ph));
        as+=amp;}}
    if(ampSum)*ampSum=as;
    return p;
}
double subPressureDb(const SubMapConfig& cfg,double x,double y,double z){
    // Invalid tra NaN ro rang, khong -180 dB gia tu max(1e-9,|p| NaN).
    if(!subMapConfigValid(cfg)||!finiteIn(x,-1000,1000)
       ||!finiteIn(y,-1000,1000)||!finiteIn(z,-1000,1000))
        return nanValue();
    const double mag=std::abs(pressure(cfg,x,y,z));
    return std::isfinite(mag)?20.0*std::log10(std::max(1e-9,mag)):nanValue();}
SubMapMetrics subAudienceMetrics(const SubMapConfig& cfg,int nx,int ny){
    if(!subMapConfigValid(cfg)||nx<1||ny<1||nx>201||ny>201)
        return invalidMetrics();
    SubMapMetrics m; std::vector<double> v;
    for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
        double x=(nx>1?-cfg.audWidth/2+cfg.audWidth*i/(nx-1):0);
        double y=ny>1?cfg.audDist+cfg.audDepth*j/(ny-1):cfg.audDist;
        v.push_back(subPressureDb(cfg,x,y,cfg.earZ));}
    auto sorted=v; std::sort(sorted.begin(),sorted.end());
    // Trung vi dung: luoi chan diem lay trung binh hai diem giua,
    // khong lay diem tren lam lech pctWithin3/rearDb.
    m.medianDb=sorted.empty()?0:(sorted.size()%2
        ?sorted[sorted.size()/2]
        :(sorted[sorted.size()/2-1]+sorted[sorted.size()/2])/2.0);
    double mean=0; for(double d:v)mean+=d; mean/=std::max<size_t>(1,v.size());
    double var=0; int within=0;
    for(double d:v){var+=(d-mean)*(d-mean);if(std::abs(d-m.medianDb)<=3.0)++within;}
    m.stdDb=std::sqrt(var/std::max<size_t>(1,v.size()));
    m.pctWithin3=v.empty()?0:100.0*within/(double)v.size();
    // rearDb: trung binh CONG SUAT (khong trung binh dB) cua 5 diem
    // co dinh y=-10 m, so trung vi khang gia; report khai ro dinh nghia.
    double rearPower=0; int rn=0;
    for(double x=-5;x<=5.01;x+=2.5){
        rearPower+=std::pow(10.0,subPressureDb(cfg,x,-10,cfg.earZ)/10.0);++rn;}
    m.rearDb=10.0*std::log10(rearPower/std::max(1,rn))-m.medianDb;
    double as=0; auto p=pressure(cfg,0,cfg.audDist+cfg.audDepth/2,cfg.earZ,&as);
    m.micDb=subPressureDb(cfg,cfg.micX,cfg.audDist,cfg.earZ); m.coherenceCenter=as>0?std::abs(p)/as:0;
    return m;
}
std::vector<double> subHeatmap(const SubMapConfig& cfg,int nx,int ny,
                               double& x0,double& x1,double& y0,double& y1){
    if(!subMapConfigValid(cfg)||nx<1||ny<1||nx>401||ny>401
       ||(long long)nx*(long long)ny>250000){
        x0=x1=y0=y1=nanValue();return {};}
    x0=-15;x1=15;y0=-12;y1=cfg.audDist+cfg.audDepth+5;
    std::vector<double> g((size_t)nx*ny);
    for(int j=0;j<ny;++j)for(int i=0;i<nx;++i)
        // Luoi 1 cot/1 hang lay tam vung, khong lay mep trai/duoi.
        g[(size_t)j*nx+i]=subPressureDb(cfg,
            nx>1?x0+(x1-x0)*i/(nx-1):(x0+x1)/2.0,
            ny>1?y0+(y1-y0)*j/(ny-1):(y0+y1)/2.0,cfg.earZ);
    return g;
}
std::vector<double> subPolarDb(const SubMapConfig& cfg){
    if(!subMapConfigValid(cfg))return {};
    std::vector<double> v; double front=subPressureDb(cfg,0,15,cfg.earZ);
    for(int i=0;i<72;++i){
        double a=i*5.0*juce::MathConstants<double>::pi/180.0;
        v.push_back(subPressureDb(cfg,15*std::sin(a),15*std::cos(a),cfg.earZ)-front);}
    return v;
}
static double scoreMetrics(const SubMapMetrics& m,int objective){
    if(objective==1)return -m.rearDb+0.5*m.pctWithin3-m.stdDb;
    if(objective==2)return m.pctWithin3-2*m.stdDb-0.8*std::max(0.0,m.rearDb+6.0);
    return m.pctWithin3-2*m.stdDb;
}
static double score(const SubMapConfig& cfg,int objective){
    return scoreMetrics(subAudienceMetrics(cfg,15,11),objective);
}
SubMapMetrics optimizeSubMap(SubMapConfig& cfg,int objective){
    // Objective la/cfg hong: giu nguyen cfg, metrics NaN, khong roi ve
    // mac dinh im lang. Score luoi 15x11, metrics bao cao 21x15: "khong
    // lam xau" chi dung tren luoi score, stack khong duoc toi uu.
    if(objective<0||objective>2||!subMapConfigValid(cfg))
        return invalidMetrics();
    const SubMapConfig original=cfg;
    const double reportBefore=scoreMetrics(subAudienceMetrics(cfg),objective);
    double best=score(cfg,objective);
    const double dSteps[]={2.0,1.0,0.5,0.25,0.125};
    for(double step:dSteps){
        bool improved=true; int guard=0;
        while(improved&&guard++<4){
            improved=false;
            for(auto&s:cfg.subs){
                for(int var=0;var<2;++var)for(int dir=-1;dir<=1;dir+=2){
                    double old=var==0?s.delayMs:s.gainDb;
                    // Kep theo HIEU DUNG sub+stack: delay hieu dung
                    // khong vuot 40 ms, gain hieu dung trong -12..6,
                    // de de xuat nhap DSP khong vuot mien tung kenh.
                    const auto& st=cfg.stack[s.stack==1?1:0];
                    // Hieu dung da vuot mien san: khong tang them,
                    // chi giam dan ve mien, khong nhay mot buoc lon.
                    double nv=var==0?clampd(old+dir*step,0,
                                            std::max(old,40.0-st.delayMs))
                                     :clampd(old+dir*step*0.5,
                                             std::min(old,-12.0-st.gainDb),
                                             std::max(old,6.0-st.gainDb));
                    nv=var==0?clampd(nv,0,40):clampd(nv,-12,6);
                    if(std::abs(nv-old)<1e-9)continue;
                    if(var==0)s.delayMs=nv;else s.gainDb=nv;
                    double sc=score(cfg,objective);
                    if(sc>best+1e-6){best=sc;improved=true;}
                    else if(var==0)s.delayMs=old;else s.gainDb=old;
                }
            }
        }
    }
    // Luoi score 15x11 cai thien nhung luoi bao cao 21x15 xau di la
    // toi uu theo luoi tho: hoan nguyen cfg thay vi giao ket qua
    // metrics bao cao te hon ban dau.
    if(scoreMetrics(subAudienceMetrics(cfg),objective)<reportBefore-1e-6)
        cfg=original;
    return subAudienceMetrics(cfg);
}
juce::String subMapSerialize(const SubMapConfig& cfg){
    // cfg invalid (NaN/layout ngoai mien...): tra chuoi rong ro rang,
    // khong ghi "nan"/layout=99 roi parse lai bi tu choi. Caller phai
    // kiem rong + subMapConfigValid de bao loi cho nguoi dung.
    if(!subMapConfigValid(cfg))return {};
    juce::String t="MAKE-NOISE-SUBMAP 1\n";
    auto kv=[&](const char*k,double v){t+=juce::String(k)+"="+juce::String(v,6)+"\n";};
    kv("layout",cfg.layout);kv("spacing",cfg.spacing);kv("freq",cfg.freq);
    kv("tempC",cfg.tempC);kv("audWidth",cfg.audWidth);kv("audDepth",cfg.audDepth);
    kv("audDist",cfg.audDist);kv("earZ",cfg.earZ);kv("anim",cfg.anim?1:0);kv("micX",cfg.micX);kv("fc",cfg.fc);kv("wallOn",cfg.wallOn?1:0);kv("wallDist",cfg.wallDist);
    for(int i=0;i<2;++i)
        t+="stack"+juce::String(i)+"="+juce::String(cfg.stack[i].delayMs,6)+","
          +juce::String(cfg.stack[i].gainDb,6)+","+juce::String(cfg.stack[i].polarity)+"\n";
    for(auto&s:cfg.subs)
        t+="sub="+juce::String(s.x,6)+","+juce::String(s.y,6)+","+juce::String(s.z,6)
          +","+juce::String(s.delayMs,6)+","+juce::String(s.gainDb,6)+","
          +juce::String(s.polarity)+","+juce::String(s.stack)+"\n";
    return t;
}
bool subMapParse(const juce::String& text,SubMapConfig& cfg){
    // Preset that chi ~2 KB: chan file phinh/hong lon truoc khi tach
    // dong, va bo BOM UTF-8 (Notepad Windows hay ghi) o dau file.
    if(text.length()>65536)return false;
    juce::String body=text;
    if(body.startsWith(juce::String::fromUTF8("\xef\xbb\xbf")))
        body=body.substring(1);
    auto lines=juce::StringArray::fromLines(body);
    if(lines.isEmpty()||lines[0].trim()!="MAKE-NOISE-SUBMAP 1")return false;
    auto num=[](const juce::String&s,double&out){auto t=s.trim();if(t.isEmpty())return false;
        // Chi so thap phan: strtod con nhan hex float 0x1p4 va
        // 1e-999 thanh 0 (ERANGE) gia; ca hai khong phai preset that.
        for(const char* p=t.toRawUTF8();*p;++p){
            const char ch=*p;
            if(!(ch>='0'&&ch<='9')&&ch!='.'&&ch!='e'&&ch!='E'
               &&ch!='+'&&ch!='-')return false;}
        errno=0;char*end=nullptr;out=std::strtod(t.toRawUTF8(),&end);
        return end&&*end=='\0'&&errno!=ERANGE&&std::isfinite(out);};
    SubMapConfig c; bool anySub=false; juce::StringArray seen;
    for(int li=1;li<lines.size();++li){
        auto line=lines[li].trim(); if(line.isEmpty())continue;
        if(!line.contains("="))return false;
        auto key=line.upToFirstOccurrenceOf("=",false,false).trim();
        auto val=line.fromFirstOccurrenceOf("=",false,false).trim();
        if(key!="sub"){if(seen.contains(key))return false;seen.add(key);}
        auto parts=juce::StringArray::fromTokens(val,",","");
        double v=0;
        auto scalar=[&](double lo,double hi,double&dst){return num(val,v)&&v>=lo&&v<=hi&&(dst=v,true);};
        if(key=="layout"){if(!num(val,v)||v!=std::floor(v)||v<0||v>4)return false;c.layout=(int)v;}
        else if(key=="spacing"){if(!scalar(0.2,5,c.spacing))return false;}
        else if(key=="freq"){if(!scalar(20,200,c.freq))return false;}
        else if(key=="tempC"){if(!scalar(-10,50,c.tempC))return false;}
        else if(key=="audWidth"){if(!scalar(2,80,c.audWidth))return false;}
        else if(key=="audDepth"){if(!scalar(2,80,c.audDepth))return false;}
        else if(key=="audDist"){if(!scalar(1,60,c.audDist))return false;}
        else if(key=="earZ"){if(!scalar(0.5,3,c.earZ))return false;}
        else if(key=="anim"){if(!num(val,v)||(v!=0&&v!=1))return false;c.anim=v==1;}
        else if(key=="micX"){if(!scalar(-15,15,c.micX))return false;}
        else if(key=="fc"){if(!scalar(20,300,c.fc))return false;}
        else if(key=="wallOn"){if(!num(val,v)||(v!=0&&v!=1))return false;c.wallOn=v==1;}
        else if(key=="wallDist"){if(!scalar(0.5,10,c.wallDist))return false;}
        else if(key=="stack0"||key=="stack1"){
            if(parts.size()!=3)return false;int i=key=="stack1"?1:0;double a,b,pol;
            if(!num(parts[0],a)||a<0||a>40||!num(parts[1],b)||b<-12||b>6||!num(parts[2],pol)||(pol!=-1&&pol!=1))return false;
            c.stack[i].delayMs=a;c.stack[i].gainDb=b;c.stack[i].polarity=(int)pol;}
        else if(key=="sub"){
            if(parts.size()!=7)return false;double a[7];
            for(int k=0;k<7;++k)if(!num(parts[k],a[k]))return false;
            if(a[0]<-30||a[0]>30||a[1]<-30||a[1]>30||a[2]<0||a[2]>12||a[3]<0||a[3]>40||a[4]<-12||a[4]>6||(a[5]!=-1&&a[5]!=1)||(a[6]!=0&&a[6]!=1))return false;
            if(c.subs.size()>=16)return false; // chan ngay, khong nap phinh roi moi kiem
            SubUnit s;s.x=a[0];s.y=a[1];s.z=a[2];s.delayMs=a[3];s.gainDb=a[4];s.polarity=(int)a[5];s.stack=(int)a[6];
            c.subs.push_back(s);anySub=true;}
        else return false;
    }
    if(!anySub||c.subs.size()<2||c.subs.size()>16)return false;
    // Thieu khoa la file cat cut/thieu du lieu: tu choi ro, khong nap
    // mac dinh im lang khac ban da luu. cfg dang dung giu nguyen.
    for(auto* required:{"layout","spacing","freq","tempC","audWidth",
                        "audDepth","audDist","earZ","anim","micX","fc",
                        "wallOn","wallDist","stack0","stack1"})
        if(!seen.contains(required))return false;
    if(!subMapConfigValid(c))return false;
    cfg=c; return true;
}
juce::String subMapExportCsv(const SubMapConfig& cfg){
    juce::String err;
    if(!subMapConfigValid(cfg,&err))return err+"\n";
    juce::String t="sub,stack,x_m,y_m,z_m,delay_ms,gain_db,polarity,"
                   "eff_delay_ms,eff_gain_db,eff_polarity\n";
    for(size_t i=0;i<cfg.subs.size();++i){auto&s=cfg.subs[i];
        t+=juce::String((int)i+1)+","+(s.stack?"R":"L")+","+juce::String(s.x,3)+","
          +juce::String(s.y,3)+","+juce::String(s.z,3)+","+juce::String(s.delayMs,3)
          +","+juce::String(s.gainDb,2)+","+juce::String(s.polarity)+","
          +juce::String(effDelay(cfg,s),3)+","+juce::String(effGain(cfg,s),2)+","
          +juce::String(effPol(cfg,s))+"\n";}
    return t;
}
juce::String subMapReport(const SubMapConfig& cfg,const SubMapMetrics& m){
    juce::String err;
    if(!subMapConfigValid(cfg,&err))return err+"\n";
    // Mien metrics theo dinh nghia/mo hinh: pct la %, coherence la
    // ti so 0..1, std khong am; muc dB mo hinh san -180 (max(1e-9,|p|))
    // va tran ~+53 dB (16 sub x guong tuong x gain hieu dung toi da
    // +12 dB o r=0,3 m), rear la hieu hai muc nen dai gap doi.
    if(!finiteIn(m.pctWithin3,0,100)||!finiteIn(m.stdDb,0,120)
       ||!finiteIn(m.medianDb,-180,60)||!finiteIn(m.rearDb,-240,240)
       ||!finiteIn(m.coherenceCenter,0,1)||!finiteIn(m.micDb,-180,60))
        return juce::String::fromUTF8(
            "SubMap không hợp lệ: metrics ngoài miền, không báo số giả\n");
    // Doi chieu cfg/layout: metrics phai la cua chinh cfg nay (luoi
    // mac dinh 21x15 nhu subAudienceMetrics/optimizeSubMap tra ve),
    // sai lech qua do chinh xac in (0,1% / 0,01 dB / 0,001) la
    // metrics cu hoac cua layout/cfg khac: bao loi thay vi in so
    // khong khop nhan layout o dong dau bao cao.
    {
        const auto expected=subAudienceMetrics(cfg);
        auto close=[](double a,double b,double tol){
            return std::isfinite(a)&&std::isfinite(b)&&std::abs(a-b)<=tol;};
        if(!close(m.pctWithin3,expected.pctWithin3,0.05)
           ||!close(m.stdDb,expected.stdDb,0.005)
           ||!close(m.medianDb,expected.medianDb,0.05)
           ||!close(m.rearDb,expected.rearDb,0.05)
           ||!close(m.coherenceCenter,expected.coherenceCenter,0.0005)
           ||!close(m.micDb,expected.micDb,0.05))
            return juce::String::fromUTF8(
                "SubMap không hợp lệ: metrics không khớp cấu hình/layout "
                "hiện tại, tính lại metrics rồi xuất báo cáo\n");
    }
    static const char* names[]={"End-Fired","Cardioid","Ngang","Chồng","Tự do"};
    juce::String t=juce::String::fromUTF8("BÁO CÁO SUBMAP — Make Noise\n");
    t+=juce::String::fromUTF8("Kiểu xếp: ")
      +juce::String::fromUTF8(names[cfg.layout])
      +" | "+juce::String((int)cfg.subs.size())+" sub | spacing "
      +juce::String(cfg.spacing,2)+" m | "+juce::String(cfg.freq,1)+" Hz | "
      +juce::String(cfg.tempC,1)+juce::String::fromUTF8("°C, c=")
      +juce::String(speedOfSound(cfg.tempC),1)+" m/s\n";
    t+="fc "+juce::String(cfg.fc,1)+" Hz | earZ "+juce::String(cfg.earZ,2)
      +" m | micX "+juce::String(cfg.micX,2)+" m | "
      +(cfg.wallOn?juce::String::fromUTF8("tường gương cách ")
                   +juce::String(cfg.wallDist,2)+" m"
                 :juce::String::fromUTF8("không tường gương"))+"\n";
    t+=juce::String::fromUTF8("Khán giả: rộng ")+juce::String(cfg.audWidth,1)
      +juce::String::fromUTF8(" m, sâu ")+juce::String(cfg.audDepth,1)
      +juce::String::fromUTF8(" m, cách ")+juce::String(cfg.audDist,1)+" m\n";
    t+=juce::String::fromUTF8("Trong ±3 dB: ")+juce::String(m.pctWithin3,1)
      +"% | "+juce::String::fromUTF8("lệch chuẩn ")+juce::String(m.stdDb,2)
      +juce::String::fromUTF8(" dB | trung vị ")+juce::String(m.medianDb,1)
      +juce::String::fromUTF8(" dB | sau sân khấu ")+juce::String(m.rearDb,1)
      +juce::String::fromUTF8(" dB (trung bình công suất 5 điểm y=-10 m so trung vị)\n");
    t+=juce::String::fromUTF8("Đồng pha mô hình tại tâm ")
      +juce::String(m.coherenceCenter,3)
      +juce::String::fromUTF8(" (không phải Coherence TF đo thật) | mức tại mic ")
      +juce::String(m.micDb,1)+" dB\n";
    int stackL=0,stackR=0;
    for(const auto& s:cfg.subs)(s.stack==0?stackL:stackR)++;
    t+="Stack L: "+juce::String(stackL)+" sub, stack R: "
      +juce::String(stackR)+" sub";
    if(stackL==0)
        t+=juce::String::fromUTF8(
            " (stack L không điều khiển sub nào trong cấu hình này)");
    t+="\n";
    for(int i=0;i<2;++i)
        t+="Stack "+juce::String(i==0?"L":"R")+": delay "
          +juce::String(cfg.stack[i].delayMs,2)+" ms, gain "
          +juce::String(cfg.stack[i].gainDb,2)+" dB, "
          +(cfg.stack[i].polarity<0?juce::String::fromUTF8("đảo cực")
                                   :juce::String::fromUTF8("cực thường"))
          +"\n";
    if(cfg.stack[0].polarity!=1||cfg.stack[1].polarity!=1)
        t+=juce::String::fromUTF8(
            "Lưu ý: stack có đảo cực riêng; Arc delay bù được delay stack "
            "nhưng không bù đảo cực, đồng pha tâm có thể lệch.\n");
    {
        double maxEffDelay=0,minEffGain=0,maxEffGain=0;
        for(const auto& s:cfg.subs){
            maxEffDelay=std::max(maxEffDelay,effDelay(cfg,s));
            minEffGain=std::min(minEffGain,effGain(cfg,s));
            maxEffGain=std::max(maxEffGain,effGain(cfg,s));}
        if(maxEffDelay>40.0||minEffGain<-12.0||maxEffGain>6.0)
            t+=juce::String::fromUTF8(
                "Lưu ý: delay/gain hiệu dụng (sub+stack) vượt miền từng "
                "sub (delay tới ")+juce::String(maxEffDelay,2)
              +juce::String::fromUTF8(" ms, gain ")
              +juce::String(minEffGain,2)+".."+juce::String(maxEffGain,2)
              +juce::String::fromUTF8(
                " dB); kiểm giới hạn DSP thật trước khi nhập.\n");
    }
    t+="\n"+subMapExportCsv(cfg)+"\n";
    t+=juce::String::fromUTF8(
      "Mô hình điểm nguồn đẳng hướng, không gồm thùng loa/phòng/phản xạ. "
      "Cận gần trường r ≥ 0,3 m; LPF LR24 chỉ mô hình biên độ "
      "1/(1+(f/fc)^4), bỏ qua pha LPF");
    if(cfg.wallOn)
        t+=juce::String::fromUTF8("; tường gương hệ số 0,7");
    t+=juce::String::fromUTF8(
      ". Chỉ đề xuất nhập tay DSP, không tự ghi DSP; nhập xong bắt buộc "
      "kiểm chứng TF (Find Delay/Phase/Coherence) trên hệ sub thật.\n");
    return t;
}
bool stage7SelfTest(juce::String& log){
    bool ok=true;auto chk=[&](bool c,const char*name){
        log+=juce::String(c?"PASS stage7 ":"FAIL stage7 ")+name+"\n";ok=ok&&c;};
    chk(std::abs(speedOfSound(25)-346.45)<0.01,"c=331.3+0.606T, 25C=346.45m/s");
    // Moi so luong 2..8, moi bo cuc.
    bool counts=true;
    for(int n=2;n<=8;++n)for(int lay=0;lay<4;++lay){
        SubMapConfig c;applySubLayout(c,lay,n,1.0);
        if((int)c.subs.size()!=n)counts=false;
        for(auto&s:c.subs)if(!std::isfinite(s.x+s.y+s.z+s.delayMs))counts=false;}
    chk(counts,"2-8 sub moi so luong x End-Fired/Cardioid/Ngang/Chong");
    SubMapConfig chong;applySubLayout(chong,3,4,0.7);
    chk(chong.subs[3].z>chong.subs[0].z+2.0,"chong doc z tang dan");
    // Arc delay dung dau: sub giua gan dich hon -> delay lon hon sub bien.
    SubMapConfig arc;arc.freq=63;applySubLayout(arc,2,6,1.2);
    double cohBefore=subAudienceMetrics(arc).coherenceCenter;
    applyArcDelay(arc);
    auto ma=subAudienceMetrics(arc);
    log+="GOLDEN stage7 arc delay bien="+juce::String(arc.subs.front().delayMs,3)
        +"ms giua="+juce::String(arc.subs[2].delayMs,3)+"ms coh "
        +juce::String(cohBefore,3)+"->"+juce::String(ma.coherenceCenter,3)+"\n";
    chk(arc.subs[2].delayMs>arc.subs.front().delayMs+0.05
        &&std::abs(arc.subs.front().delayMs)<1e-6,
        "arc delay sub giua lon hon sub bien=0 (dung dau)");
    chk(ma.coherenceCenter>0.99&&ma.coherenceCenter>=cohBefore,
        "arc dong pha tai tam khang gia, khong lech them");
    // End-Fired spacing=lambda/4: truoc manh hon sau ro.
    SubMapConfig ef;ef.freq=63;double lam=speedOfSound(25)/63;
    applySubLayout(ef,0,4,lam/4);
    double efFront=subPressureDb(ef,0,15,1.6),efRear=subPressureDb(ef,0,-15,1.6);
    log+="GOLDEN stage7 end-fired truoc-sau="+juce::String(efFront-efRear,1)+"dB\n";
    chk(efFront-efRear>10.0,"End-Fired giam sau >10dB tai tan so thiet ke");
    // Cardioid: sau thap hon truoc.
    SubMapConfig card;card.freq=63;applySubLayout(card,1,4,lam/4);
    double cardDiff=subPressureDb(card,0,15,1.6)-subPressureDb(card,0,-15,1.6);
    log+="GOLDEN stage7 cardioid truoc-sau="+juce::String(cardDiff,1)+"dB\n";
    chk(cardDiff>6.0,"Cardioid giam sau >6dB");
    // Heatmap/audience/polar.
    double x0,x1,y0,y1;auto hm=subHeatmap(arc,31,25,x0,x1,y0,y1);
    chk(hm.size()==31*25&&x0==-15&&y0==-12,"heatmap luoi + bien toa do");
    chk(ma.pctWithin3>=0&&ma.pctWithin3<=100&&ma.stdDb>0,
        "audience % trong +-3dB va lech chuan");
    auto polar=subPolarDb(ef);
    chk(polar.size()==72&&std::abs(polar[0])<0.01&&polar[36]<-10,
        "polar 72 goc, sau 180 do thap hon truoc");
    // Stack L/R cong vao delay/gain/polarity hieu dung.
    SubMapConfig st;applySubLayout(st,2,2,2.0);
    st.stack[0].delayMs=3;st.stack[0].gainDb=-2;st.stack[0].polarity=-1;
    auto csv=subMapExportCsv(st);
    chk(csv.contains("eff_delay_ms")&&csv.contains("3.000,-2.00,-1"),
        "stack L delay/gain/polarity hieu dung trong CSV");
    // Preset luu/nap vong tron + tu choi file sai.
    arc.stack[1].delayMs=1.5;arc.subs[0].x=-3.25;
    SubMapConfig back;
    chk(subMapParse(subMapSerialize(arc),back)&&back.subs.size()==6
        &&std::abs(back.subs[0].x+3.25)<1e-6
        &&std::abs(back.stack[1].delayMs-1.5)<1e-6,"preset luu/nap vong tron");
    chk(!subMapParse("khong phai preset",back),"preset sai bi tu choi");
    {auto good=subMapSerialize(arc);SubMapConfig t;
     auto replaceFirst=[](juce::String s,const juce::String& from,const juce::String& to){
         const int i=s.indexOf(from);
         return i>=0?s.replaceSection(i,from.length(),to):s;};
     chk(!subMapParse(good.replace("MAKE-NOISE-SUBMAP 1","MAKE-NOISE-SUBMAP 2"),t),"header hau to sai bi tu choi");
     chk(!subMapParse(good+"la=1\n",t),"khoa la bi tu choi");
     chk(!subMapParse(good+"layout=1\n",t),"khoa trung bi tu choi");
     chk(!subMapParse(good.replace("layout=","layout=1.5 #"),t),"layout thap phan bi tu choi");
     chk(!subMapParse(replaceFirst(good,",1,0\n",",2,0\n"),t),"polarity ngoai -1/1 bi tu choi");
     chk(!subMapParse(replaceFirst(good,",1,0\n",",1,2\n"),t),"stack ngoai 0/1 bi tu choi");
     chk(!subMapParse(good.replace("spacing=","spacing=abc"),t),"so hong bi tu choi");}
    // Auto-optimization khong lam xau, cai thien cau hinh lech delay.
    SubMapConfig bad;bad.freq=63;applySubLayout(bad,2,4,1.2);
    bad.subs[1].delayMs=6;bad.subs[2].gainDb=-8;
    double sc0=score(bad,0);auto mo=optimizeSubMap(bad,0);
    log+="GOLDEN stage7 auto-opt pct="+juce::String(mo.pctWithin3,1)
        +"% std="+juce::String(mo.stdDb,2)+"dB\n";
    chk(score(bad,0)>=sc0-1e-6,"auto-optimization khong lam xau muc tieu");
    {SubMapConfig lr;applySubLayout(lr,2,16,1.0);chk(lr.subs.size()==16,"LR 8/chong tong 16 sub");
     lr.anim=true;lr.micX=2.5;lr.fc=80;lr.wallOn=true;lr.wallDist=3;
     SubMapConfig lb;chk(subMapParse(subMapSerialize(lr),lb)&&lb.subs.size()==16&&lb.anim&&std::abs(lb.micX-2.5)<1e-6&&std::abs(lb.fc-80)<1e-6&&lb.wallOn&&std::abs(lb.wallDist-3)<1e-6,"preset anim/micX/fc/wall vong tron 16 sub");
     SubMapConfig w=lr;w.wallOn=false;chk(std::abs(subPressureDb(lr,0,15,1.6)-subPressureDb(w,0,15,1.6))>0.01,"tuong guong doi muc mo phong");
     {SubMapConfig m1;applySubLayout(m1,2,4,1.2);auto a=subAudienceMetrics(m1);m1.micX=5;auto b=subAudienceMetrics(m1);
      chk(std::abs(a.pctWithin3-b.pctWithin3)<1e-9&&std::abs(a.micDb-b.micDb)>0.01,"micX doi muc mic khong doi coverage");}
     SubMapConfig f=lr;f.fc=300;chk(subPressureDb(f,0,15,1.6)>subPressureDb(lr,0,15,1.6),"fc cao hon muc cao hon");}

    { // Sanitize cua vao: NaN/layout/polarity/stack ngoai mien khong thanh so gia.
     const double nan=std::numeric_limits<double>::quiet_NaN();
     SubMapConfig g;applySubLayout(g,2,4,1.2);
     const auto before=g.subs.size();
     applySubLayout(g,99,4,1.2);
     chk(g.layout==2&&g.subs.size()==before,"layout 99 bi tu choi giu nguyen cfg");
     applySubLayout(g,2,4,nan);
     chk(g.layout==2&&std::abs(g.spacing-1.2)<1e-9,"spacing NaN bi tu choi giu nguyen cfg");
     SubMapConfig badPol=g;badPol.subs[0].polarity=0;
     chk(std::isnan(subPressureDb(badPol,0,15,1.6)),"polarity 0 cho NaN khong so gia");
     SubMapConfig badStack=g;badStack.subs[0].stack=2;
     chk(std::isnan(subPressureDb(badStack,0,15,1.6)),"stack 2 cho NaN khong so gia");
     SubMapConfig badFreq=g;badFreq.freq=nan;
     chk(std::isnan(subAudienceMetrics(badFreq).medianDb)
         &&subMapSerialize(badFreq).isEmpty()
         &&subHeatmap(badFreq,5,5,x0,x1,y0,y1).empty(),
         "freq NaN metrics/serialize/heatmap invalid ro");
     chk(subHeatmap(g,-1,5,x0,x1,y0,y1).empty()
         &&subHeatmap(g,0,5,x0,x1,y0,y1).empty()
         &&std::isnan(subAudienceMetrics(g,0,5).pctWithin3),
         "luoi am/0 bi tu choi khong cap phat khung");
     SubMapConfig optBad=g;const double d0=optBad.subs[0].delayMs;
     chk(std::isnan(optimizeSubMap(optBad,9).pctWithin3)
         &&optBad.subs[0].delayMs==d0,"objective la giu nguyen cfg");
     // Preset thieu khoa/cat cut bi tu choi, cfg dang dung giu nguyen.
     const auto full=subMapSerialize(g);
     SubMapConfig keep=g;
     auto dropLine=[&](const juce::String& text,const juce::String& prefix){
         juce::String out;
         for(auto line:juce::StringArray::fromLines(text))
             if(!line.startsWith(prefix))out+=line+"\n";
         return out;};
     chk(!subMapParse(dropLine(full,"freq="),keep)&&keep.freq==g.freq,
         "preset thieu freq bi tu choi");
     chk(!subMapParse(dropLine(full,"stack1="),keep),
         "preset thieu stack1 bi tu choi");
     chk(!subMapParse(full.substring(0,full.length()/2),keep),
         "preset cat cut bi tu choi");
     // fcGain LR24: tai f=fc bien do 0,5 (-6,02 dB so fc rat cao).
     SubMapConfig fcCfg=g;fcCfg.freq=100;fcCfg.fc=100;
     SubMapConfig fcHigh=fcCfg;fcHigh.fc=300;
     const double fcDiff=subPressureDb(fcCfg,0,15,1.6)
                         -subPressureDb(fcHigh,0,15,1.6);
     chk(fcDiff<-5.8&&fcDiff>-6.2,"fcGain LR24 tai fc giam ~6dB");
     const auto rep=subMapReport(g,subAudienceMetrics(g));
     chk(rep.contains("LR24")&&rep.contains(juce::String::fromUTF8("0,3 m"))
         &&rep.contains(juce::String::fromUTF8("không phải Coherence TF"))
         &&rep.contains(juce::String::fromUTF8("mức tại mic")),
         "report khai LR24/can r/coherence mo hinh/mic");
     chk(subMapReport(badFreq,invalidMetrics())
             .contains(juce::String::fromUTF8("không hợp lệ")),
         "report cfg invalid bao ro khong so gia");}

    { // Layout tu sinh cuc doan khong ra ngoai mien config.
     bool layoutsValid=true;
     for(int lay=0;lay<4;++lay)for(int n=2;n<=16;++n)
      for(double sp:{0.2,1.0,5.0})for(double tc:{-10.0,50.0}){
        SubMapConfig c;c.tempC=tc;applySubLayout(c,lay,n,sp);
        SubMapConfig back2;
        if(!subMapConfigValid(c)||(int)c.subs.size()!=n||c.layout!=lay
           ||!subMapParse(subMapSerialize(c),back2))layoutsValid=false;
        for(const auto& u:c.subs)
            if(u.x<-30||u.x>30||u.y<-30||u.y>30||u.z<0||u.z>12
               ||u.delayMs<0||u.delayMs>40)layoutsValid=false;}
     chk(layoutsValid,"layout tu sinh 2-16 sub spacing 0,2/1/5 trong mien config");
     SubMapConfig wide;applySubLayout(wide,2,16,5.0);
     chk(std::abs(wide.spacing-4.0)<1e-6
         &&std::abs(wide.subs.front().x+30.0)<1e-6
         &&std::abs(wide.subs.back().x-30.0)<1e-6,
         "Ngang 16 sub spacing 5 ha spacing thuc dung 4m x trong +-30");
     SubMapConfig tall;applySubLayout(tall,3,16,5.0);
     chk(tall.subs.back().z<=12.0&&std::abs(tall.spacing-11.5/15)<1e-6,
         "Chong 16 sub spacing 5 z khong vuot 12m");
     SubMapConfig deep;deep.tempC=-10;applySubLayout(deep,0,16,5.0);
     chk(deep.subs.back().y>=-30.0&&deep.subs.front().delayMs<=40.0
         &&subMapConfigValid(deep),
         "End-Fired 16 sub spacing 5 y/delay trong mien");
     SubMapConfig badStackCfg;applySubLayout(badStackCfg,2,4,1.2);
     badStackCfg.stack[0].delayMs=99;
     const auto keepSubs=badStackCfg.subs.size();
     applySubLayout(badStackCfg,2,8,1.0);
     chk(badStackCfg.subs.size()==keepSubs&&badStackCfg.layout==2,
         "stack hong applySubLayout giu nguyen cfg");
     // Arc delay kep 40ms o hinh hoc cuc doan, cfg van hop le.
     SubMapConfig arcFar;applySubLayout(arcFar,2,2,1.0);
     arcFar.audDist=60;arcFar.audDepth=80;arcFar.earZ=3;
     arcFar.subs[0].x=-30;arcFar.subs[0].y=-30;arcFar.subs[0].z=0;
     arcFar.subs[1].x=0;arcFar.subs[1].y=30;arcFar.subs[1].z=3;
     applyArcDelay(arcFar);
     chk(subMapConfigValid(arcFar)
         &&std::abs(arcFar.subs[1].delayMs-40.0)<1e-9
         &&std::abs(arcFar.subs[0].delayMs)<1e-9,
         "Arc delay cuc doan kep dung 40ms cfg van hop le");
     // Report: metrics ngoai mien / cu / khac layout bi tu choi.
     SubMapConfig rc;applySubLayout(rc,2,4,1.2);
     const auto rm=subAudienceMetrics(rc);
     auto badReport=[&](SubMapMetrics mm){
         return subMapReport(rc,mm).contains(
             juce::String::fromUTF8("không hợp lệ"));};
     {auto mm=rm;mm.pctWithin3=101;chk(badReport(mm),"report pct>100 bi tu choi");}
     {auto mm=rm;mm.coherenceCenter=1.1;chk(badReport(mm),"report coherence>1 bi tu choi");}
     {auto mm=rm;mm.stdDb=-1;chk(badReport(mm),"report std am bi tu choi");}
     {auto mm=rm;mm.medianDb=999;chk(badReport(mm),"report median ngoai dai mo hinh bi tu choi");}
     {auto mm=rm;mm.pctWithin3=std::min(100.0,rm.pctWithin3+10.0);
      if(mm.pctWithin3==rm.pctWithin3)mm.pctWithin3=rm.pctWithin3-10.0;
      chk(badReport(mm),"report metrics khong khop cfg bi tu choi");}
     SubMapConfig other;applySubLayout(other,0,4,1.2);
     chk(subMapReport(rc,subAudienceMetrics(other)).contains(
             juce::String::fromUTF8("không khớp")),
         "report metrics layout khac bi tu choi");
     bool labels=true;
     static const char* labelNames[]={"End-Fired","Cardioid","Ngang",
                                      "Chồng","Tự do"};
     for(int lay=0;lay<5;++lay){
        SubMapConfig c;applySubLayout(c,lay,4,1.2);
        const auto rep2=subMapReport(c,subAudienceMetrics(c));
        if(!rep2.contains(juce::String::fromUTF8("Kiểu xếp: "))
           ||!rep2.contains(juce::String::fromUTF8(labelNames[lay])))
            labels=false;}
     chk(labels,"report nhan layout khop cfg ca 5 kieu xep");}
    { // Vong E: Arc bu stack delay, stack layout doc, preset BOM/6 so.
     SubMapConfig as;applySubLayout(as,2,6,1.2);
     as.stack[0].delayMs=5;as.stack[1].delayMs=0;
     applyArcDelay(as);
     chk(subAudienceMetrics(as).coherenceCenter>0.99
         &&subMapConfigValid(as),
         "Arc bu chenh stack delay van dong pha tam");
     SubMapConfig efStack;applySubLayout(efStack,0,4,1.0);
     int lCount=0;for(auto&u:efStack.subs)if(u.stack==0)++lCount;
     SubMapConfig chStack;applySubLayout(chStack,3,4,0.7);
     int lChong=0;for(auto&u:chStack.subs)if(u.stack==0)++lChong;
     chk(lCount==2&&lChong==2,"End-Fired/Chong chia stack L/R khong don R");
     SubMapConfig prec;applySubLayout(prec,3,16,5.0);
     SubMapConfig precBack;
     chk(subMapParse(subMapSerialize(prec),precBack)
         &&std::abs(precBack.spacing-prec.spacing)<1e-6
         &&std::abs(precBack.subs.back().z-prec.subs.back().z)<1e-6,
         "preset 6 so thap phan giu spacing/z chinh xac");
     SubMapConfig bomBack;
     chk(subMapParse(juce::String::fromUTF8("\xef\xbb\xbf")
                     +subMapSerialize(prec),bomBack)
         &&bomBack.subs.size()==16,"preset BOM UTF-8 nap duoc");
     juce::String many=subMapSerialize(prec);
     for(int i=0;i<4;++i)many+="sub=0,0,0.5,0,0,1,1\n";
     chk(!subMapParse(many,bomBack),"preset hon 16 sub bi tu choi");
     chk(std::isnan(speedOfSound(-100))&&std::isnan(speedOfSound(100)),
         "speedOfSound ngoai -10..50 tra NaN");
     double hx0,hx1,hy0,hy1;auto one=subHeatmap(prec,1,1,hx0,hx1,hy0,hy1);
     chk(one.size()==1&&std::abs(one[0]-subPressureDb(prec,0,(hy0+hy1)/2,prec.earZ))<1e-9,
         "heatmap 1x1 lay tam vung");
     SubMapConfig eff;applySubLayout(eff,2,2,2.0);
     eff.stack[0].delayMs=30;eff.subs[0].delayMs=30;
     const auto effRep=subMapReport(eff,subAudienceMetrics(eff));
     chk(effRep.contains("fc ")&&effRep.contains(juce::String::fromUTF8("giới hạn DSP")),
         "report ghi fc va canh bao delay hieu dung vuot 40ms");}
    { // Vong F: Arc kep chia sai so, optimize hieu dung, parse chat.
     SubMapConfig ac;applySubLayout(ac,2,2,1.0);
     ac.audDist=60;ac.audDepth=80;ac.earZ=3;
     ac.subs[0].x=-30;ac.subs[0].y=-30;ac.subs[0].z=0;
     ac.subs[1].x=0;ac.subs[1].y=30;ac.subs[1].z=3;
     applyArcDelay(ac);
     chk(subMapConfigValid(ac)&&ac.subs[1].delayMs<=40.0
         &&ac.subs[0].delayMs>=0.0,
         "Arc kep cuc doan delay trong 0..40 cfg hop le");
     SubMapConfig oc;oc.freq=63;applySubLayout(oc,2,4,1.2);
     oc.stack[0].delayMs=35;oc.stack[1].delayMs=35;
     oc.stack[0].gainDb=5;oc.stack[1].gainDb=5;
     oc.subs[1].delayMs=6;oc.subs[2].gainDb=-8;
     const double rep0=scoreMetrics(subAudienceMetrics(oc),0);
     optimizeSubMap(oc,0);
     bool effOk=true;
     for(auto&u:oc.subs)
         if(effDelay(oc,u)>40.0+1e-9||effGain(oc,u)>6.0+1e-9
            ||effGain(oc,u)<-12.0-1e-9)effOk=false;
     chk(effOk,"optimize khong day delay/gain hieu dung vuot mien DSP");
     chk(scoreMetrics(subAudienceMetrics(oc),0)>=rep0-1e-6,
         "optimize khong lam xau diem luoi bao cao 21x15");
     SubMapConfig pc;applySubLayout(pc,2,4,1.2);
     const auto ptxt=subMapSerialize(pc);SubMapConfig pb;
     chk(!subMapParse(ptxt.replace("micX=0.000000","micX=0x1p4"),pb),
         "preset so hex bi tu choi");
     chk(!subMapParse(ptxt.replace("micX=0.000000","micX=1e-999"),pb),
         "preset 1e-999 ERANGE khong thanh 0 gia");
     SubMapConfig freeCfg;applySubLayout(freeCfg,2,2,1.0);
     applySubLayout(freeCfg,4,6,1.0);
     bool spread=true;
     for(size_t i=2;i<freeCfg.subs.size();++i)
         if(std::abs(freeCfg.subs[i].x)<1e-9&&std::abs(freeCfg.subs[i].y)<1e-9)
             spread=false;
     chk(spread&&subMapConfigValid(freeCfg),
         "Tu do them sub rai theo spacing khong don goc");
     const auto stackRep=subMapReport(pc,subAudienceMetrics(pc));
     chk(stackRep.contains("Stack L: delay")
         &&stackRep.contains("Stack R: delay"),
         "report ghi delay/gain/cuc tinh tung stack");}
    chk(subMapReport(arc,subAudienceMetrics(arc)).contains(juce::String::fromUTF8("điểm nguồn"))
        &&subMapReport(arc,subAudienceMetrics(arc)).contains(juce::String::fromUTF8("nhập tay DSP")),
        "bao cao ghi mo hinh diem nguon + nhap tay DSP");
    log+=ok?"SELFTEST PASS stage7 submap geometry/arc/heatmap/audience/preset/export\n"
           :"SELFTEST FAIL stage7\n";
    return ok;
}
} // namespace mn
