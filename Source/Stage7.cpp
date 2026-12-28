#include "Stage7.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <map>
#include <utility>
namespace mn {
static double clampd(double v,double lo,double hi){return std::max(lo,std::min(hi,v));}
// Chuan SubMap v0630 (Noise chot): c=331.3*sqrt(1+T/273.15), 25C~346.13 m/s.
double speedOfSound(double tempC){return 331.3*std::sqrt(1.0+tempC/273.15);}
static double effDelay(const SubMapConfig& c,const SubUnit& s){
    return s.delayMs+c.stack[s.stack==1?1:0].delayMs;}
static double effGain(const SubMapConfig& c,const SubUnit& s){
    return s.gainDb+c.stack[s.stack==1?1:0].gainDb;}
static int effPol(const SubMapConfig& c,const SubUnit& s){
    return s.polarity*c.stack[s.stack==1?1:0].polarity;}
void applySubLayout(SubMapConfig& cfg,int layout,int count,double spacing){
    count=(int)clampd(count,2,8); spacing=clampd(spacing,0.2,5.0);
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
            s.x=0;s.y=0;s.z=0.5+i*0.6; // v0630: chong tang cach 0.6m tren cao sub
        }else{ // Ngang (2) va mac dinh
            s.x=(i-(count-1)/2.0)*spacing;s.y=0;
        }
        s.stack=s.x<0?0:1;
    }
}
void applyArcDelay(SubMapConfig& cfg){
    double c=speedOfSound(cfg.tempC);
    double tx=cfg.micX,ty=cfg.audDist+cfg.audDepth/2.0,tz=cfg.earZ,dmax=0;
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
    for(auto&s:cfg.subs){
        double r=std::max(0.3,std::sqrt((x-s.x)*(x-s.x)+(y-s.y)*(y-s.y)+(z-s.z)*(z-s.z)));
        double amp=std::pow(10.0,effGain(cfg,s)/20.0)/r;
        double ph=-k*r-w*effDelay(cfg,s)/1000.0;
        p+=effPol(cfg,s)*amp*std::complex<double>(std::cos(ph),std::sin(ph));
        as+=amp;
        if(cfg.wallOn){
            // Guong tuong sau v0630: he so 0.7, tuong cach sub sau
            // nhat wallDist; anh guong qua mat phang tuong.
            double minY=0;for(auto&q:cfg.subs)minY=std::min(minY,q.y);
            const double wallY=minY-cfg.wallDist;
            const double my=2.0*wallY-s.y;
            const double mr=std::max(0.3,std::sqrt((x-s.x)*(x-s.x)
                +(y-my)*(y-my)+(z-s.z)*(z-s.z)));
            const double mamp=0.7*std::pow(10.0,effGain(cfg,s)/20.0)/mr;
            const double mph=-k*mr-w*effDelay(cfg,s)/1000.0;
            p+=effPol(cfg,s)*mamp
                *std::complex<double>(std::cos(mph),std::sin(mph));
            as+=mamp;}}
    if(ampSum)*ampSum=as;
    return p;
}
double subPressureDb(const SubMapConfig& cfg,double x,double y,double z){
    return 20.0*std::log10(std::max(1e-9,std::abs(pressure(cfg,x,y,z))));}
SubMapMetrics subAudienceMetrics(const SubMapConfig& cfg,int nx,int ny){
    SubMapMetrics m; std::vector<double> v;
    for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
        double x=nx>1?-cfg.audWidth/2+cfg.audWidth*i/(nx-1):0;
        double y=ny>1?cfg.audDist+cfg.audDepth*j/(ny-1):cfg.audDist;
        v.push_back(subPressureDb(cfg,x,y,cfg.earZ));}
    auto sorted=v; std::sort(sorted.begin(),sorted.end());
    m.medianDb=sorted.empty()?0:sorted[sorted.size()/2];
    double mean=0; for(double d:v)mean+=d; mean/=std::max<size_t>(1,v.size());
    double var=0; int within=0;
    for(double d:v){var+=(d-mean)*(d-mean);if(std::abs(d-m.medianDb)<=3.0)++within;}
    m.stdDb=std::sqrt(var/std::max<size_t>(1,v.size()));
    m.pctWithin3=v.empty()?0:100.0*within/(double)v.size();
    double rear=0; int rn=0;
    for(double x=-5;x<=5.01;x+=2.5){rear+=subPressureDb(cfg,x,-10,cfg.earZ);++rn;}
    m.rearDb=rear/std::max(1,rn)-m.medianDb;
    double as=0; auto p=pressure(cfg,cfg.micX,cfg.audDist+cfg.audDepth/2,cfg.earZ,&as);
    m.coherenceCenter=as>0?std::abs(p)/as:0;
    return m;
}
std::vector<double> subHeatmap(const SubMapConfig& cfg,int nx,int ny,
                               double& x0,double& x1,double& y0,double& y1){
    x0=-15;x1=15;y0=-12;y1=cfg.audDist+cfg.audDepth+5;
    std::vector<double> g((size_t)nx*ny);
    for(int j=0;j<ny;++j)for(int i=0;i<nx;++i)
        g[(size_t)j*nx+i]=subPressureDb(cfg,x0+(x1-x0)*i/std::max(1,nx-1),
                                        y0+(y1-y0)*j/std::max(1,ny-1),cfg.earZ);
    return g;
}
std::vector<double> subPolarDb(const SubMapConfig& cfg){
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

// Nap preset SubMap v0630 (NghiaRTA-submap-presets.txt): moi dong
// ten|Mode|N|D|F|Anim|MicX|MicFront|Temp|Steer|AudW|AudL|Fc|WallOn|
// WallDist|LROn|LRDist|SubH|MicH|DelayL|GainL|DelayR|GainR|ArcR|
// Layout|FreePos|Edits. Preset cu toi thieu 8 truong, truong thieu lay
// mac dinh nhu Read-SubMapPresets v0630. Anh xa Mode/Layout:
//   Mode 0 End-Fired / 1 Cardioid giu delay+cuc tung sub explicit;
//   Layout 0 Doc -> layout C++ 0 (Mode0) hoac 1 (Mode1),
//   Layout 1 Ngang -> 2, Layout 2 Chong -> 3, Layout 3 Tu do -> 4.
// Toa do v0630: X ngang, Z sau (xa khan gia), H cao -> C++ x=X, y=-Z, z=H.
// Anim/Fc/Wall/MicX giu trong SubMapConfig va serialize lai day du.

static juce::StringArray splitKeepEmpty(const juce::String& s,char sep){
    juce::StringArray out;int start=0;
    for(int i=0;i<=s.length();++i)
        if(i==s.length()||s[i]==sep){out.add(s.substring(start,i));start=i+1;}
    return out;
}
static bool parseSubMapV0630(const juce::String& text,SubMapConfig& cfg){
    for(auto rawLine:juce::StringArray::fromLines(text)){
        auto line=rawLine.trim();
        if(line.isEmpty())continue;
        auto p=splitKeepEmpty(line,'|');
        if(p.size()<8||p[0].trim().isEmpty())return false;
        auto num=[&](int i,double def){
            if(i>=p.size()||p[i].trim().isEmpty())return def;
            return p[i].trim().replace(",",".").getDoubleValue();};
        const int mode=(int)clampd(num(1,0),0,1);
        const int n=(int)clampd(num(2,4),2,8);
        const double d=clampd(num(3,1.0),0.2,5.0);
        SubMapConfig c;
        c.spacing=d;
        c.freq=clampd(num(4,63.0),20,200);
        c.anim=num(5,1)!=0;
        c.micX=clampd(num(6,0.0),-15,15);
        c.audDist=clampd(num(7,10.0),1,60);          // MicFront
        c.tempC=clampd(num(8,20.0),-10,50);
        const double steerDeg=num(9,0.0);
        c.audWidth=clampd(num(10,20.0),2,80);
        c.audDepth=clampd(num(11,15.0),2,80);
        c.fc=clampd(num(12,100.0),20,300);
        c.wallOn=num(13,0)!=0;
        c.wallDist=clampd(num(14,3.0),0.5,10);
        const bool lrOn=num(15,0)!=0;
        const double lrDist=num(16,8.0);
        const double subH=num(17,0.5);
        c.earZ=clampd(num(18,1.6),0.5,3);
        const double arcR=num(23,0.0);
        const int layout=(int)clampd(num(24,0),0,3);
        c.layout=layout==1?2:layout==2?3:layout==3?4:(mode==1?1:0);
        if(lrOn){
            c.stack[0].delayMs=clampd(num(19,0),-20,40);
            c.stack[0].gainDb=clampd(num(20,0),-12,12);
            c.stack[1].delayMs=clampd(num(21,0),-20,40);
            c.stack[1].gainDb=clampd(num(22,0),-12,12);
        }
        const double snd=speedOfSound(c.tempC);
        const double steerRad=steerDeg*juce::MathConstants<double>::pi/180.0;
        struct Row{double x=0,depth=0,h=0.5,delay=0;int pol=1;};
        std::vector<Row> rows;
        if(mode==0){
            for(int i=0;i<n;++i){
                Row r;r.depth=i*d;r.h=subH;
                r.delay=(n-1-i)*d*std::cos(steerRad)/snd*1000.0;
                rows.push_back(r);}
        }else{
            const int pairs=n/2,cols=pairs+(n%2);
            for(int pair=0;pair<pairs;++pair){
                const double x=(pair-(cols-1)/2.0)*d;
                Row front;front.x=x;front.h=subH;rows.push_back(front);
                Row rear;rear.x=x;rear.depth=d;rear.h=subH;
                rear.delay=d/snd*1000.0;rear.pol=-1;rows.push_back(rear);}
            if(n%2==1){
                Row r;r.x=(pairs-(cols-1)/2.0)*d;r.h=subH;rows.push_back(r);}
            if(steerDeg!=0){
                double minD=1e18;
                for(auto&r:rows){r.delay+=r.x*std::sin(steerRad)/snd*1000.0;
                    minD=std::min(minD,r.delay);}
                for(auto&r:rows)r.delay-=minD;}
        }
        // Layout v0630 chi doi vi tri, giu delay/cuc theo Mode.
        std::vector<std::pair<double,double>> freePos;
        if(p.size()>=26)
            for(auto seg:splitKeepEmpty(p[25],';')){
                auto xz=splitKeepEmpty(seg,':');
                if(xz.size()>=2)freePos.push_back(
                    {clampd(xz[0].replace(",",".").getDoubleValue(),-8,8),
                     clampd(xz[1].replace(",",".").getDoubleValue(),-3,12)});}
        for(int i=0;i<(int)rows.size();++i){
            auto&r=rows[(size_t)i];r.h=subH;
            if(layout==1){r.x=(i-(n-1)/2.0)*d;r.depth=0;}
            else if(layout==2){r.x=0;r.depth=0;r.h=subH+i*0.6;}
            else if(layout==3&&i<(int)freePos.size()){
                r.x=freePos[(size_t)i].first;r.depth=freePos[(size_t)i].second;}
        }
        // Edits: khoa L1/R1/-1 : delay cong -20..20 : gain -12..12 : lat cuc.
        struct Edit{double delay=0,gain=0;bool flip=false;};
        std::map<juce::String,Edit> edits;
        if(p.size()>=27)
            for(auto seg:splitKeepEmpty(p[26],';')){
                auto e=splitKeepEmpty(seg,':');
                if(e.size()>=4&&e[0].length()==2){
                    Edit ed;
                    ed.delay=clampd(e[1].replace(",",".").getDoubleValue(),-20,20);
                    ed.gain=clampd(e[2].replace(",",".").getDoubleValue(),-12,12);
                    ed.flip=e[3].trim()=="1";
                    edits[e[0]]=ed;}}
        const int sides=lrOn?2:1;
        if(n*sides>16)return false; // LR 2 chong x toi da 8 = 16 sub tong
        for(int side=0;side<sides;++side)
            for(int i=0;i<n;++i){
                const auto&r=rows[(size_t)i];
                SubUnit s;
                s.x=r.x+(lrOn?(side==0?-lrDist/2.0:lrDist/2.0):0.0);
                s.y=-r.depth;s.z=r.h;s.delayMs=r.delay;s.polarity=r.pol;
                s.stack=lrOn?side:(s.x<0?0:1);
                const juce::String key=(lrOn?(side==0?"L":"R"):"-")
                    +juce::String(i+1);
                auto it=edits.find(key);
                if(it!=edits.end()){
                    s.delayMs+=it->second.delay;
                    s.gainDb+=it->second.gain;
                    if(it->second.flip)s.polarity=-s.polarity;}
                if(arcR>0){
                    const double rr=std::max(2.0,arcR);
                    s.delayMs+=(std::sqrt(rr*rr+s.x*s.x)-rr)/snd*1000.0;}
                c.subs.push_back(s);}
        // Trim delay hieu dung am nhu Apply-SubMapArc v0630: dich len min=0.
        double minEff=1e18;
        for(auto&s:c.subs)minEff=std::min(minEff,effDelay(c,s));
        if(minEff<0)for(auto&s:c.subs)s.delayMs-=minEff;
        cfg=c;return true;
    }
    return false;
}
juce::String subMapSerialize(const SubMapConfig& cfg){
    juce::String t="MAKE-NOISE-SUBMAP 1\n";
    auto kv=[&](const char*k,double v){t+=juce::String(k)+"="+juce::String(v,4)+"\n";};
    kv("layout",cfg.layout);kv("spacing",cfg.spacing);kv("freq",cfg.freq);
    kv("tempC",cfg.tempC);kv("audWidth",cfg.audWidth);kv("audDepth",cfg.audDepth);
    kv("audDist",cfg.audDist);kv("earZ",cfg.earZ);
    kv("micX",cfg.micX);kv("anim",cfg.anim?1:0);kv("fc",cfg.fc);
    kv("wallOn",cfg.wallOn?1:0);kv("wallDist",cfg.wallDist);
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
    if(!text.startsWith("MAKE-NOISE-SUBMAP"))return parseSubMapV0630(text,cfg);
    SubMapConfig c; bool anySub=false;
    for(auto line:juce::StringArray::fromLines(text)){
        line=line.trim(); if(line.isEmpty()||line.startsWith("MAKE"))continue;
        auto key=line.upToFirstOccurrenceOf("=",false,false);
        auto val=line.fromFirstOccurrenceOf("=",false,false);
        auto parts=juce::StringArray::fromTokens(val,",","");
        if(key=="layout")c.layout=(int)clampd(val.getDoubleValue(),0,4);
        else if(key=="spacing")c.spacing=clampd(val.getDoubleValue(),0.2,5);
        else if(key=="freq")c.freq=clampd(val.getDoubleValue(),20,200);
        else if(key=="tempC")c.tempC=clampd(val.getDoubleValue(),-10,50);
        else if(key=="audWidth")c.audWidth=clampd(val.getDoubleValue(),2,80);
        else if(key=="audDepth")c.audDepth=clampd(val.getDoubleValue(),2,80);
        else if(key=="audDist")c.audDist=clampd(val.getDoubleValue(),1,60);
        else if(key=="earZ")c.earZ=clampd(val.getDoubleValue(),0.5,3);
        else if(key=="micX")c.micX=clampd(val.getDoubleValue(),-15,15);
        else if(key=="anim")c.anim=val.getDoubleValue()!=0;
        else if(key=="fc")c.fc=clampd(val.getDoubleValue(),20,300);
        else if(key=="wallOn")c.wallOn=val.getDoubleValue()!=0;
        else if(key=="wallDist")c.wallDist=clampd(val.getDoubleValue(),0.5,10);
        else if((key=="stack0"||key=="stack1")&&parts.size()>=3){
            int i=key=="stack1"?1:0;
            c.stack[i].delayMs=clampd(parts[0].getDoubleValue(),-20,40);
            c.stack[i].gainDb=clampd(parts[1].getDoubleValue(),-12,12);
            c.stack[i].polarity=parts[2].getIntValue()<0?-1:1;}
        else if(key=="sub"&&parts.size()>=7){
            SubUnit s;s.x=clampd(parts[0].getDoubleValue(),-30,30);
            s.y=clampd(parts[1].getDoubleValue(),-30,30);
            s.z=clampd(parts[2].getDoubleValue(),0,12);
            s.delayMs=clampd(parts[3].getDoubleValue(),-20,40);
            s.gainDb=clampd(parts[4].getDoubleValue(),-12,12);
            s.polarity=parts[5].getIntValue()<0?-1:1;
            s.stack=parts[6].getIntValue()==1?1:0;
            c.subs.push_back(s);anySub=true;}
    }
    if(!anySub||c.subs.size()<2||c.subs.size()>16)return false;
    cfg=c; return true;
}
juce::String subMapExportCsv(const SubMapConfig& cfg){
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
    static const char* names[]={"End-Fired","Cardioid","Ngang","Chong","Tu do"};
    juce::String t=juce::String::fromUTF8("BÁO CÁO SUBMAP — Make Noise\n");
    t+=juce::String::fromUTF8("Kiểu xếp: ")+names[juce::jlimit(0,4,cfg.layout)]
      +" | "+juce::String((int)cfg.subs.size())+" sub | spacing "
      +juce::String(cfg.spacing,2)+" m | "+juce::String(cfg.freq,0)+" Hz | "
      +juce::String(cfg.tempC,0)+juce::String::fromUTF8("°C, c=")
      +juce::String(speedOfSound(cfg.tempC),1)+" m/s\n";
    t+=juce::String::fromUTF8("Khán giả: rộng ")+juce::String(cfg.audWidth,1)
      +juce::String::fromUTF8(" m, sâu ")+juce::String(cfg.audDepth,1)
      +juce::String::fromUTF8(" m, cách ")+juce::String(cfg.audDist,1)+" m\n";
    t+=juce::String::fromUTF8("Trong ±3 dB: ")+juce::String(m.pctWithin3,1)
      +"% | "+juce::String::fromUTF8("lệch chuẩn ")+juce::String(m.stdDb,2)
      +juce::String::fromUTF8(" dB | sau sân khấu ")+juce::String(m.rearDb,1)
      +" dB\n\n"+subMapExportCsv(cfg)+"\n";
    t+=juce::String::fromUTF8(
      "Mô hình điểm nguồn đẳng hướng, không gồm thùng loa/phòng/phản xạ. "
      "Chỉ đề xuất nhập tay DSP, không tự ghi DSP; nhập xong bắt buộc "
      "kiểm chứng TF (Find Delay/Phase/Coherence) trên hệ sub thật.\n");
    return t;
}
bool stage7SelfTest(juce::String& log){
    bool ok=true;auto chk=[&](bool c,const char*name){
        log+=juce::String(c?"PASS stage7 ":"FAIL stage7 ")+name+"\n";ok=ok&&c;};
    chk(std::abs(speedOfSound(25)-346.13)<0.01,"c=331.3*sqrt(1+T/273.15), 25C~346.13m/s");
    // Moi so luong 2..8, moi bo cuc.
    bool counts=true;
    for(int n=2;n<=8;++n)for(int lay=0;lay<4;++lay){
        SubMapConfig c;applySubLayout(c,lay,n,1.0);
        if((int)c.subs.size()!=n)counts=false;
        for(auto&s:c.subs)if(!std::isfinite(s.x+s.y+s.z+s.delayMs))counts=false;}
    chk(counts,"2-8 sub moi so luong x End-Fired/Cardioid/Ngang/Chong");
    SubMapConfig chong;applySubLayout(chong,3,4,0.7);
    chk(std::abs(chong.subs[3].z-(0.5+3*0.6))<1e-9,"chong tang cach 0.6m v0630");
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
    arc.stack[1].delayMs=1.5;arc.subs[0].x=-3.25;arc.micX=1.5;arc.anim=false;arc.fc=90;arc.wallOn=true;arc.wallDist=2.5;
    SubMapConfig back;
    chk(subMapParse(subMapSerialize(arc),back)&&back.subs.size()==6
        &&std::abs(back.subs[0].x+3.25)<1e-6
        &&std::abs(back.stack[1].delayMs-1.5)<1e-6
        &&std::abs(back.micX-1.5)<1e-6&&!back.anim
        &&std::abs(back.fc-90)<1e-6&&back.wallOn
        &&std::abs(back.wallDist-2.5)<1e-6,"preset luu/nap vong tron MicX/Anim/Fc/Wall");
    chk(!subMapParse("khong phai preset",back),"preset sai bi tu choi");
    // Preset v0630 cu 8 truong + du 27 truong (LR/FreePos/Edits am).
    SubMapConfig vOld;
    chk(subMapParse("Cu|0|4|1|63|1|0|10",vOld)&&vOld.subs.size()==4
        &&vOld.layout==0&&vOld.subs[0].delayMs>vOld.subs[3].delayMs,
        "preset v0630 cu 8 truong End-Fired");
    SubMapConfig vFull;
    chk(subMapParse("Day|1|4|1.2|63|0|2.5|12|25|0|20|15|80|1|4|1|8|0.5|1.6"
        "|-2|-3|1.5|2|0|3|-3:0;-1:1.2;1:1.2;3:0|L1:-5:-4:1;R2:3:2:0",vFull)
        &&vFull.subs.size()==8&&vFull.layout==4
        &&std::abs(vFull.stack[0].delayMs+2)<1e-9
        &&vFull.subs[0].polarity==-1 // edit L1 lat cuc sub truoc Cardioid
        &&std::abs(vFull.subs[0].gainDb+4)<1e-9
        &&std::abs((vFull.subs[0].delayMs+vFull.stack[0].delayMs))<1e-9 // trim min eff=0
        &&!vFull.anim&&std::abs(vFull.micX-2.5)<1e-9
        &&std::abs(vFull.fc-80)<1e-9&&vFull.wallOn
        &&std::abs(vFull.wallDist-4)<1e-9
        ,"preset v0630 du truong LR/FreePos/Edits am");
    SubMapConfig vLR16;
    chk(subMapParse("LR16|0|8|1|63|1|0|10|20|0|20|15|100|0|3|1|8|0.5|1.6",vLR16)
        &&vLR16.subs.size()==16,"preset v0630 LR N=8 tong 16 sub");
    // Auto-optimization khong lam xau, cai thien cau hinh lech delay.
    SubMapConfig bad;bad.freq=63;applySubLayout(bad,2,4,1.2);
    bad.subs[1].delayMs=6;bad.subs[2].gainDb=-8;
    double sc0=score(bad,0);auto mo=optimizeSubMap(bad,0);
    log+="GOLDEN stage7 auto-opt pct="+juce::String(mo.pctWithin3,1)
        +"% std="+juce::String(mo.stdDb,2)+"dB\n";
    chk(score(bad,0)>=sc0-1e-6,"auto-optimization khong lam xau muc tieu");
    chk(subMapReport(arc,ma).contains(juce::String::fromUTF8("điểm nguồn"))
        &&subMapReport(arc,ma).contains(juce::String::fromUTF8("nhập tay DSP")),
        "bao cao ghi mo hinh diem nguon + nhap tay DSP");
    log+=ok?"SELFTEST PASS stage7 submap geometry/arc/heatmap/audience/preset/export\n"
           :"SELFTEST FAIL stage7\n";
    return ok;
}
} // namespace mn
