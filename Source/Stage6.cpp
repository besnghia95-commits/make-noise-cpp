#include "Stage6.h"
#include <algorithm>
#include <cmath>
namespace mn {
static double clampd(double v,double lo,double hi){return std::max(lo,std::min(hi,v));}
double peqTargetDb(double hz,int targetType){
    if(targetType!=1||hz<=0) return 0.0;             // Flat
    if(hz<=60.0) return 6.0;                          // House +6 tram
    if(hz>=250.0) return 0.0;
    double t=std::log2(hz/60.0)/std::log2(250.0/60.0);
    return 6.0*(1.0-t);                               // tap log ve 0
}
double peqResponseDb(double hz,const PeqPoint& p,double sr){
    if(!p.enabled||std::abs(p.gainDb)<1e-9||hz<=0||p.hz<=0) return 0.0;
    // Peaking biquad RBJ, magnitude chinh xac tren vong don vi.
    double A=std::pow(10.0,p.gainDb/40.0);
    double w0=2.0*juce::MathConstants<double>::pi*p.hz/sr;
    double alpha=std::sin(w0)/(2.0*std::max(0.1,p.q));
    double cw=std::cos(w0);
    double b0=1+alpha*A, b1=-2*cw, b2=1-alpha*A;
    double a0=1+alpha/A, a1=-2*cw, a2=1-alpha/A;
    double w=2.0*juce::MathConstants<double>::pi*hz/sr;
    auto mag2=[&](double c0,double c1,double c2){
        double re=c0+c1*std::cos(w)+c2*std::cos(2*w);
        double im=-(c1*std::sin(w)+c2*std::sin(2*w));
        return re*re+im*im;};
    double m2=mag2(b0,b1,b2)/std::max(1e-18,mag2(a0,a1,a2));
    return 10.0*std::log10(std::max(1e-12,m2));
}
double peqTotalResponseDb(double hz,const std::vector<PeqPoint>& pts){
    double s=0; for(auto&p:pts)s+=peqResponseDb(hz,p); return s;
}
// Noi suy log-Hz mot trace len luoi chung; ngoai dai tra false.
static bool interpTrace(const TFFrame& f,double hz,double& mag,double& coh){
    if(f.centerHz.size()<2||hz<f.centerHz.front()||hz>f.centerHz.back())return false;
    size_t i=1; while(i<f.centerHz.size()&&f.centerHz[i]<hz)++i;
    if(i>=f.centerHz.size())i=f.centerHz.size()-1;
    double x0=std::log2(f.centerHz[i-1]),x1=std::log2(f.centerHz[i]),x=std::log2(hz);
    double t=(x1>x0)?(x-x0)/(x1-x0):0;
    mag=f.magDb[i-1]+t*(f.magDb[i]-f.magDb[i-1]);
    coh=f.coherence[i-1]+t*(f.coherence[i]-f.coherence[i-1]);
    return true;
}
static void buildGrid(PeqResult& r,const std::vector<PeqTraceInput>& traces,
                      const std::function<double(double)>& targetFn,
                      const juce::String& targetName){
    r.targetName=targetName;
    r.traceNames.clear(); for(auto&t:traces)r.traceNames.push_back(t.name);
    // Luoi 1/6 oct 25Hz..16kHz.
    r.gridHz.clear();
    for(double hz=25.0;hz<=16000.0;hz*=std::pow(2.0,1.0/6.0))r.gridHz.push_back(hz);
    size_t n=r.gridHz.size();
    r.beforeDb.assign(n,0);r.targetDb.assign(n,0);r.weight.assign(n,0);
    r.validBand.assign(n,false);
    std::vector<std::vector<double>> mags(traces.size(),std::vector<double>(n,0));
    std::vector<std::vector<double>> cohs(traces.size(),std::vector<double>(n,0));
    std::vector<std::vector<char>> has(traces.size(),std::vector<char>(n,0));
    for(size_t k=0;k<traces.size();++k)
        for(size_t i=0;i<n;++i){double m=0,c=0;
            if(interpTrace(traces[k].frame,r.gridHz[i],m,c)){
                mags[k][i]=m;cohs[k][i]=clampd(c,0,1);has[k][i]=1;}}
    for(size_t i=0;i<n;++i){
        r.targetDb[i]=targetFn(r.gridHz[i]);
        // Coherence lan can: trung binh trace va +-1 dai (1/6 oct moi ben).
        double wsum=0,msum=0; int cnt=0; double cohMin=1.0;
        for(size_t k=0;k<traces.size();++k){
            if(!has[k][i])continue;
            double csum=0;int cc=0;
            for(int d=-1;d<=1;++d){long j=(long)i+d;
                if(j>=0&&j<(long)n&&has[k][(size_t)j]){csum+=cohs[k][(size_t)j];++cc;cohMin=std::min(cohMin,cohs[k][(size_t)j]);}}
            double cohN=cc?csum/cc:0;
            double w=std::max(0.05,cohN);   // trace coh thap van gop, trong so nho
            wsum+=w;msum+=w*mags[k][i];++cnt;
            r.weight[i]+=cohN;
        }
        if(cnt>0){r.beforeDb[i]=msum/wsum;r.weight[i]/=cnt;}
        // Vung hop le chung: moi trace co du lieu, 31.5Hz..16kHz,
        // Coherence lan can trung binh >=0.5.
        bool all=cnt==(int)traces.size();
        r.validBand[i]=all&&r.gridHz[i]>=31.5&&r.weight[i]>=0.5&&cohMin>=0.5;
    }
    r.traceRmsBefore.assign(traces.size(),0);
    for(size_t k=0;k<traces.size();++k){
        double se=0,wsum=0;
        for(size_t i=0;i<n;++i)if(r.validBand[i]&&has[k][i]){
            double e=mags[k][i]-r.targetDb[i];double w=std::max(0.05,cohs[k][i]);
            se+=w*e*e;wsum+=w;}
        r.traceRmsBefore[k]=wsum?std::sqrt(se/wsum):0;
    }
}
static double costOf(const PeqResult& r,const std::vector<PeqPoint>& pts){
    double se=0,wsum=0;
    for(size_t i=0;i<r.gridHz.size();++i)if(r.validBand[i]){
        double e=r.beforeDb[i]+peqTotalResponseDb(r.gridHz[i],pts)-r.targetDb[i];
        double w=std::max(0.05,r.weight[i]);se+=w*e*e;wsum+=w;}
    double rms=wsum?std::sqrt(se/wsum):1e9;
    // Uu tien cut: phat boost (tong va tung diem) de tranh nang tram/treble
    // gay het headroom; cut khong bi phat.
    double boost=0;for(auto&p:pts)if(p.enabled&&p.gainDb>0)boost+=p.gainDb;
    return rms+0.08*boost+0.02*(double)pts.size();
}
void recomputePeqPredictionCustom(PeqResult& r,const std::vector<PeqTraceInput>& traces,
                                  const std::function<double(double)>& targetFn){
    size_t n=r.gridHz.size();r.afterDb.assign(n,0);
    double seB=0,seA=0,wsum=0;r.maxDevBefore=0;r.maxDevAfter=0;
    for(size_t i=0;i<n;++i){
        r.afterDb[i]=r.beforeDb[i]+peqTotalResponseDb(r.gridHz[i],r.points);
        if(!r.validBand[i])continue;
        double w=std::max(0.05,r.weight[i]);
        double eb=r.beforeDb[i]-r.targetDb[i],ea=r.afterDb[i]-r.targetDb[i];
        seB+=w*eb*eb;seA+=w*ea*ea;wsum+=w;
        r.maxDevBefore=std::max(r.maxDevBefore,std::abs(eb));
        r.maxDevAfter=std::max(r.maxDevAfter,std::abs(ea));
    }
    r.rmsBefore=wsum?std::sqrt(seB/wsum):0;
    r.rmsAfter=wsum?std::sqrt(seA/wsum):0;
    r.traceRmsAfter.assign(traces.size(),0);r.warnings.clear();
    for(size_t k=0;k<traces.size();++k){
        double se=0,ws=0;
        for(size_t i=0;i<n;++i)if(r.validBand[i]){
            double m=0,c=0;if(!interpTrace(traces[k].frame,r.gridHz[i],m,c))continue;
            double e=m+peqTotalResponseDb(r.gridHz[i],r.points)-targetFn(r.gridHz[i]);
            double w=std::max(0.05,clampd(c,0,1));se+=w*e*e;ws+=w;}
        r.traceRmsAfter[k]=ws?std::sqrt(se/ws):0;
        if(k<r.traceRmsBefore.size()&&r.traceRmsAfter[k]>r.traceRmsBefore[k]+0.2)
            r.warnings.add(juce::String::fromUTF8("Cảnh báo vị trí xấu đi: ")
                +(k<r.traceNames.size()?r.traceNames[k]:juce::String((int)k+1))
                +" RMS "+juce::String(r.traceRmsBefore[k],2)+" -> "
                +juce::String(r.traceRmsAfter[k],2)+" dB");
    }
    r.valid=true;
}
void recomputePeqPrediction(PeqResult& r,const std::vector<PeqTraceInput>& traces,int targetType){
    recomputePeqPredictionCustom(r,traces,
        [targetType](double hz){return peqTargetDb(hz,targetType);});
}
PeqResult runAutoPeqCustom(const std::vector<PeqTraceInput>& traces,
                           const std::function<double(double)>& targetFn,
                           const juce::String& targetName,int maxPoints){
    PeqResult r;
    if(traces.empty()||traces.size()>8){
        r.error=juce::String::fromUTF8("Auto PEQ cần chọn 1-8 trace Capture (không dùng TF live)");
        return r;}
    for(auto&t:traces)if(!t.frame.valid||t.frame.centerHz.size()<4){
        r.error=juce::String::fromUTF8("Trace Capture không hợp lệ: ")+t.name;return r;}
    buildGrid(r,traces,targetFn,targetName);
    int validCount=0;for(bool v:r.validBand)if(v)++validCount;
    if(validCount<8){
        r.error=juce::String::fromUTF8("Vùng hợp lệ chung quá ít (Coherence lân cận <50% hoặc trace không chồng dải)");
        return r;}
    maxPoints=juce::jlimit(1,8,maxPoints);
    const double qs[]={0.7,1.0,1.4,2.0,2.8,4.0,6.0,8.0};
    std::vector<PeqPoint> pts;
    // Greedy toan cuc: moi vong thu moi Hz hop le x moi Q x gain, chon
    // diem giam cost nhieu nhat (khong quet thap->cao lay dinh dau).
    for(int iter=0;iter<maxPoints;++iter){
        double base=costOf(r,pts),bestCost=base;bool found=false;PeqPoint best;
        double boostSoFar=0;for(auto&p:pts)if(p.gainDb>0)boostSoFar+=p.gainDb;
        for(size_t i=0;i<r.gridHz.size();++i)if(r.validBand[i]){
            double resid=r.beforeDb[i]+peqTotalResponseDb(r.gridHz[i],pts)-r.targetDb[i];
            if(std::abs(resid)<1.0)continue;
            for(double q:qs){
                // Gain bien thien: thu nhieu muc quanh nghich dao mot phan.
                for(double frac:{0.5,0.7,0.85,1.0}){
                    double g=clampd(-resid*frac,-12.0,3.0);
                    if(g>0)g=std::min(g,3.5-boostSoFar); // tong boost <=3.5dB
                    if(std::abs(g)<0.5)continue;
                    auto trial=pts;trial.push_back({r.gridHz[i],g,q,true});
                    double c=costOf(r,trial);
                    if(c<bestCost-0.03){bestCost=c;best=trial.back();found=true;}
                }
            }
        }
        if(!found)break;
        pts.push_back(best);
    }
    // Lap tinh chinh toa do: dich Hz/Q/gain tung diem voi dap ung chong
    // lan cua cac diem con lai (mo phong PEQ chong lan that).
    for(int round=0;round<3;++round){
        bool improved=false;
        for(size_t k=0;k<pts.size();++k){
            double base=costOf(r,pts);
            PeqPoint cur=pts[k],best=cur;double bestCost=base;
            for(double hzMul:{0.89,0.94,1.0,1.06,1.12})
            for(double q:qs)
            for(double dg:{-1.5,-1.0,-0.5,-0.25,0.0,0.25,0.5,1.0,1.5}){
                PeqPoint cand=cur;cand.hz=clampd(cur.hz*hzMul,25,16000);
                cand.q=q;cand.gainDb=clampd(cur.gainDb+dg,-12.0,3.0);
                auto trial=pts;trial[k]=cand;
                double boost=0;for(auto&p:trial)if(p.gainDb>0)boost+=p.gainDb;
                if(boost>3.5)continue;
                double c=costOf(r,trial);
                if(c<bestCost-0.005){bestCost=c;best=cand;}
            }
            if(bestCost<base-0.005){pts[k]=best;improved=true;}
        }
        if(!improved)break;
    }
    std::sort(pts.begin(),pts.end(),[](const PeqPoint&a,const PeqPoint&b){return a.hz<b.hz;});
    r.points=pts;
    recomputePeqPredictionCustom(r,traces,targetFn);
    return r;
}
PeqResult runAutoPeq(const std::vector<PeqTraceInput>& traces,int targetType,int maxPoints){
    return runAutoPeqCustom(traces,
        [targetType](double hz){return peqTargetDb(hz,targetType);},
        targetType==1?"House +6":"Flat",maxPoints);
}
static juce::String traceList(const PeqResult& r){
    juce::String s;for(size_t i=0;i<r.traceNames.size();++i){
        if(i)s+="; ";s+=r.traceNames[i];}return s;
}
juce::String peqExportText(const PeqResult& r){
    juce::String s="Auto PEQ Make Noise (chi de xuat, nhap tay DSP - khong tu ghi DSP)\n";
    s+="Target: "+r.targetName+"\nTrace nguon: "+traceList(r)+"\n";
    s+="RMS lech target truoc/sau du doan: "+juce::String(r.rmsBefore,2)
      +" -> "+juce::String(r.rmsAfter,2)+" dB\n";
    for(size_t i=0;i<r.points.size();++i){auto&p=r.points[i];
        s+="PEQ"+juce::String((int)i+1)+": "+juce::String(p.hz,1)+" Hz, "
          +(p.gainDb>=0?"+":"")+juce::String(p.gainDb,2)+" dB, Q "
          +juce::String(p.q,2)+", "+(p.enabled?"bat":"tat")+"\n";}
    for(auto&w:r.warnings)s+=w+"\n";
    return s;
}
juce::String peqExportCsv(const PeqResult& r){
    juce::String s="hz,gain_db,q,enable,target,trace\n";
    for(auto&p:r.points){
        s+=juce::String(p.hz,1)+","+juce::String(p.gainDb,2)+","
          +juce::String(p.q,2)+","+(p.enabled?"1":"0")+","
          +r.targetName+",\""+traceList(r).replace("\"","'")+"\"\n";}
    return s;
}
// --- Golden ---
static TFFrame synthTrace(const std::vector<std::pair<double,double>>& bumps,
                          double cohBase,double cohDipHz=-1){
    TFFrame f;f.valid=true;
    for(double hz=25;hz<=16000;hz*=std::pow(2.0,1.0/6.0)){
        double mag=0;
        for(auto&b:bumps){double oct=std::log2(hz/b.first);
            mag+=b.second*std::exp(-oct*oct/(2*0.35*0.35));}
        f.centerHz.push_back(hz);f.magDb.push_back(mag);f.phaseDeg.push_back(0);
        double coh=cohBase;
        if(cohDipHz>0){double oct=std::log2(hz/cohDipHz);
            coh=cohBase-(cohBase-0.2)*std::exp(-oct*oct/(2*0.3*0.3));}
        f.coherence.push_back(clampd(coh,0,1));
    }
    return f;
}
bool stage6SelfTest(juce::String& log){
    bool ok=true;auto chk=[&](bool c,const char*name){
        log+=juce::String(c?"PASS stage6 ":"FAIL stage6 ")+name+"\n";ok=ok&&c;};
    // Nhieu trace vi tri khac nhau, dinh chong lan 100/140Hz + lom 1k.
    std::vector<PeqTraceInput> traces={
        {"Vi tri 1",synthTrace({{100,7},{140,5},{1000,-5},{6000,4}},0.95)},
        {"Vi tri 2",synthTrace({{110,6},{160,4},{900,-4},{6000,3}},0.9)},
        {"Vi tri 3",synthTrace({{90,8},{1000,-6},{5000,5}},0.92)}};
    auto flat=runAutoPeq(traces,0);
    log+="GOLDEN stage6 flat points="+juce::String((int)flat.points.size())
        +" rms "+juce::String(flat.rmsBefore,2)+"->"+juce::String(flat.rmsAfter,2)+"\n";
    chk(flat.valid&&!flat.points.empty()&&flat.points.size()<=8,"golden nhieu trace co diem PEQ");
    chk(flat.rmsAfter<flat.rmsBefore*0.6,"golden RMS sau giam ro");
    bool anyCut=false,boostOk=true;double boost=0;
    for(auto&p:flat.points){if(p.gainDb<-1)anyCut=true;if(p.gainDb>0)boost+=p.gainDb;
        if(p.q<0.6||p.q>8.1)boostOk=false;}
    chk(anyCut&&boost<=3.51&&boostOk,"uu tien cut, tong boost<=3.5, Q bien thien trong dai");
    // Coherence thap tai dinh 300Hz: vung do khong hop le, khong dat diem tai do.
    std::vector<PeqTraceInput> lowCoh={
        {"Coh thap",synthTrace({{300,9},{2000,6}},0.95,300)}};
    auto lc=runAutoPeq(lowCoh,0);
    bool noPoint300=true;
    for(auto&p:lc.points)if(p.hz>220&&p.hz<420)noPoint300=false;
    chk(lc.valid&&noPoint300,"coherence thap khong dat PEQ tai 300Hz");
    // House +6: tram thap hon target phai duoc nang/cut it hon Flat.
    std::vector<PeqTraceInput> houseTr={{"House",synthTrace({{50,-1},{1000,5}},0.95)}};
    auto house=runAutoPeq(houseTr,1);
    chk(std::abs(peqTargetDb(50,1)-6.0)<0.01&&peqTargetDb(1000,1)==0.0,
        "target House +6 tram, 0 o trung/cao");
    chk(house.valid&&house.rmsAfter<house.rmsBefore,"golden House RMS giam");
    // Sua/bat-tat tung diem: tat het thi after=before.
    auto edited=flat;
    for(auto&p:edited.points)p.enabled=false;
    recomputePeqPrediction(edited,traces,0);
    chk(std::abs(edited.rmsAfter-edited.rmsBefore)<0.01,"tat het diem thi du doan ve before");
    // Xuat CSV co cau truc.
    auto csv=peqExportCsv(flat);
    chk(csv.startsWith("hz,gain_db,q,enable,target,trace")
        &&csv.contains("Flat")&&csv.contains("Vi tri 1"),"CSV Hz/gain/Q/enable/target/trace");
    chk(peqExportText(flat).contains("nhap tay DSP"),"text ghi chi nhap tay DSP");
    // Khong trace / qua 8 trace bi tu choi (khong dung TF live).
    chk(!runAutoPeq({},0).valid,"khong Capture thi tu choi");
    log+=ok?"SELFTEST PASS stage6 auto-peq multi-trace/target/overlap/coherence/export\n"
           :"SELFTEST FAIL stage6\n";
    return ok;
}
} // namespace mn
