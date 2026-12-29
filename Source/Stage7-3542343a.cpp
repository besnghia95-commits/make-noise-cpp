#include "Stage7.h"
#include <algorithm>
#include <cmath>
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
    return std::isfinite(tempC)?331.3+0.606*tempC:nanValue();}
static double effDelay(const SubMapConfig& c,const SubUnit& s){
    return s.delayMs+c.stack[s.stack==1?1:0].delayMs;}
static double effGain(const SubMapConfig& c,const SubUnit& s){
    return s.gainDb+c.stack[s.stack==1?1:0].gainDb;}
static int effPol(const SubMapConfig& c,const SubUnit& s){
    return s.polarity*c.stack[s.stack==1?1:0].polarity;}
void applySubLayout(SubMapConfig& cfg,int layout,int count,double spacing){
    // Cua vao sai (layout 99, count/spacing NaN/ngoai mien, scalar cfg
    // hong, sub Tu do cu hong): giu nguyen cfg, khong kep am tham roi
    // serialize ra file ma chinh subMapParse tu choi.
    if(layout<0||layout>4||count<2||count>16||!finiteIn(spacing,0.2,5.0)
       ||!finiteIn(cfg.tempC,-10,50)||!finiteIn(cfg.freq,20,200)
       ||!finiteIn(cfg.audWidth,2,80)||!finiteIn(cfg.audDepth,2,80)
       ||!finiteIn(cfg.audDist,1,60)||!finiteIn(cfg.earZ,0.5,3)
       ||!finiteIn(cfg.micX,-15,15)||!finiteIn(cfg.fc,20,300)
       ||!finiteIn(cfg.wallDist,0.5,10))
        return;
    if(layout==4)
        for(const auto& s:cfg.subs)
            if(!finiteIn(s.x,-30,30)||!finiteIn(s.y,-30,30)
               ||!finiteIn(s.z,0,12)||!finiteIn(s.delayMs,0,40)
               ||!finiteIn(s.gainDb,-12,6)
               ||(s.polarity!=-1&&s.polarity!=1)
               ||(s.stack!=0&&s.stack!=1))
                return;
    cfg.layout=layout; cfg.spacing=spacing;
    std::vector<SubUnit> old=cfg.subs;
    cfg.subs.assign((size_t)count,SubUnit{});
    double c=speedOfSound(cfg.tempC);
    for(int i=0;i<count;++i){
        auto& s=cfg.subs[(size_t)i];
        if(layout==4&&i<(int)old.size()){s=old[(size_t)i];continue;}
        s.delayMs=0;s.gainDb=0;s.polarity=1;s.z=0.5;
        if(layout==0){ // End-Fired: hang doc, sub truoc tre dan
            s.x=0;s.y=-i*spacing;s.delayMs=(count-1-i)*spacing/c*1000.0; // sub truoc gan khang gia tre nhieu nhat
        }else if(layout==1){ // Cardioid: hang truoc thuong, hang sau dao cuc + tre
            int front=(count+1)/2;
            if(i<front){s.x=(i-(front-1)/2.0)*spacing;s.y=0;}
            else{int j=i-front,rear=count-front;
                s.x=(j-(rear-1)/2.0)*spacing;s.y=-spacing;
                s.polarity=-1;s.delayMs=spacing/c*1000.0;}
        }else if(layout==3){ // Chong: chong doc theo z
            s.x=0;s.y=0;s.z=0.5+i*spacing;
        }else{ // Ngang (2) va mac dinh
            s.x=(i-(count-1)/2.0)*spacing;s.y=0;
        }
        s.stack=s.x<0?0:1; // x=0 (End-Fired/Chong/tam) vao stack R; report khai ro khi stack L trong
    }
}
void applyArcDelay(SubMapConfig& cfg){
    if(!subMapConfigValid(cfg))return; // cfg hong: khong ghi delay gia
    // Luu y: delay ghi la delay tung sub, chua tru stack delay/polarity
    // dao; stack hai ben lech nhau thi report canh bao, khong tu bu.
    double c=speedOfSound(cfg.tempC);
    double tx=0,ty=cfg.audDist+cfg.audDepth/2.0,tz=cfg.earZ,dmax=0;
    std::vector<double> d;
    for(auto&s:cfg.subs){
        double r=std::sqrt((s.x-tx)*(s.x-tx)+(s.y-ty)*(s.y-ty)+(s.z-tz)*(s.z-tz));
        d.push_back(r);dmax=std::max(dmax,r);}
    for(size_t i=0;i<cfg.subs.size();++i)
        cfg.subs[i].delayMs=(dmax-d[i])/c*1000.0; // gan dich -> tre nhieu hon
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
    if(!subMapConfigValid(cfg)||!std::isfinite(x)||!std::isfinite(y)
       ||!std::isfinite(z))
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
    m.medianDb=sorted.empty()?0:sorted[sorted.size()/2];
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
        g[(size_t)j*nx+i]=subPressureDb(cfg,x0+(x1-x0)*i/std::max(1,nx-1),
                                        y0+(y1-y0)*j/std::max(1,ny-1),cfg.earZ);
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
static double score(const SubMapConfig& cfg,int objective){
    auto m=subAudienceMetrics(cfg,15,11);
    if(objective==1)return -m.rearDb+0.5*m.pctWithin3-m.stdDb;
    if(objective==2)return m.pctWithin3-2*m.stdDb-0.8*std::max(0.0,m.rearDb+6.0);
    return m.pctWithin3-2*m.stdDb;
}
SubMapMetrics optimizeSubMap(SubMapConfig& cfg,int objective){
    // Objective la/cfg hong: giu nguyen cfg, metrics NaN, khong roi ve
    // mac dinh im lang. Score luoi 15x11, metrics bao cao 21x15: "khong
    // lam xau" chi dung tren luoi score, stack khong duoc toi uu.
    if(objective<0||objective>2||!subMapConfigValid(cfg))
        return invalidMetrics();
    double best=score(cfg,objective);
    const double dSteps[]={2.0,1.0,0.5,0.25,0.125};
    for(double step:dSteps){
        bool improved=true; int guard=0;
        while(improved&&guard++<4){
            improved=false;
            for(auto&s:cfg.subs){
                for(int var=0;var<2;++var)for(int dir=-1;dir<=1;dir+=2){
                    double old=var==0?s.delayMs:s.gainDb;
                    double nv=var==0?clampd(old+dir*step,0,40)
                                     :clampd(old+dir*step*0.5,-12,6);
                    if(std::abs(nv-old)<1e-9)continue;
                    if(var==0)s.delayMs=nv;else s.gainDb=nv;
                    double sc=score(cfg,objective);
                    if(sc>best+1e-6){best=sc;improved=true;}
                    else if(var==0)s.delayMs=old;else s.gainDb=old;
                }
            }
        }
    }
    return subAudienceMetrics(cfg);
}
juce::String subMapSerialize(const SubMapConfig& cfg){
    // cfg invalid (NaN/layout ngoai mien...): tra chuoi rong ro rang,
    // khong ghi "nan"/layout=99 roi parse lai bi tu choi. Caller phai
    // kiem rong + subMapConfigValid de bao loi cho nguoi dung.
    if(!subMapConfigValid(cfg))return {};
    juce::String t="MAKE-NOISE-SUBMAP 1\n";
    auto kv=[&](const char*k,double v){t+=juce::String(k)+"="+juce::String(v,4)+"\n";};
    kv("layout",cfg.layout);kv("spacing",cfg.spacing);kv("freq",cfg.freq);
    kv("tempC",cfg.tempC);kv("audWidth",cfg.audWidth);kv("audDepth",cfg.audDepth);
    kv("audDist",cfg.audDist);kv("earZ",cfg.earZ);kv("anim",cfg.anim?1:0);kv("micX",cfg.micX);kv("fc",cfg.fc);kv("wallOn",cfg.wallOn?1:0);kv("wallDist",cfg.wallDist);
    for(int i=0;i<2;++i)
        t+="stack"+juce::String(i)+"="+juce::String(cfg.stack[i].delayMs,4)+","
          +juce::String(cfg.stack[i].gainDb,4)+","+juce::String(cfg.stack[i].polarity)+"\n";
    for(auto&s:cfg.subs)
        t+="sub="+juce::String(s.x,4)+","+juce::String(s.y,4)+","+juce::String(s.z,4)
          +","+juce::String(s.delayMs,4)+","+juce::String(s.gainDb,4)+","
          +juce::String(s.polarity)+","+juce::String(s.stack)+"\n";
    return t;
}
bool subMapParse(const juce::String& text,SubMapConfig& cfg){
    auto lines=juce::StringArray::fromLines(text);
    if(lines.isEmpty()||lines[0].trim()!="MAKE-NOISE-SUBMAP 1")return false;
    auto num=[](const juce::String&s,double&out){auto t=s.trim();if(t.isEmpty())return false;char*end=nullptr;out=std::strtod(t.toRawUTF8(),&end);return end&&*end=='\0'&&std::isfinite(out);};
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
    if(!std::isfinite(m.pctWithin3)||!std::isfinite(m.stdDb)
       ||!std::isfinite(m.medianDb)||!std::isfinite(m.rearDb)
       ||!std::isfinite(m.coherenceCenter)||!std::isfinite(m.micDb))
        return juce::String::fromUTF8(
            "SubMap không hợp lệ: metrics không hữu hạn, không báo số giả\n");
    static const char* names[]={"End-Fired","Cardioid","Ngang","Chồng","Tự do"};
    juce::String t=juce::String::fromUTF8("BÁO CÁO SUBMAP — Make Noise\n");
    t+=juce::String::fromUTF8("Kiểu xếp: ")
      +juce::String::fromUTF8(names[cfg.layout])
      +" | "+juce::String((int)cfg.subs.size())+" sub | spacing "
      +juce::String(cfg.spacing,2)+" m | "+juce::String(cfg.freq,1)+" Hz | "
      +juce::String(cfg.tempC,1)+juce::String::fromUTF8("°C, c=")
      +juce::String(speedOfSound(cfg.tempC),1)+" m/s\n";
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
            " (stack L không điều khiển sub nào: sub x=0 xếp vào R)");
    t+="\n";
    if(cfg.stack[0].delayMs!=0||cfg.stack[1].delayMs!=0
       ||cfg.stack[0].polarity!=1||cfg.stack[1].polarity!=1)
        t+=juce::String::fromUTF8(
            "Lưu ý: stack có delay/đảo cực riêng; Arc delay ghi delay từng "
            "sub chưa trừ stack, đồng pha tâm có thể lệch.\n");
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

    chk(subMapReport(arc,ma).contains(juce::String::fromUTF8("điểm nguồn"))
        &&subMapReport(arc,ma).contains(juce::String::fromUTF8("nhập tay DSP")),
        "bao cao ghi mo hinh diem nguon + nhap tay DSP");
    log+=ok?"SELFTEST PASS stage7 submap geometry/arc/heatmap/audience/preset/export\n"
           :"SELFTEST FAIL stage7\n";
    return ok;
}
} // namespace mn
