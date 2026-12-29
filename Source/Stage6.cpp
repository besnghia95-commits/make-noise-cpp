#include "Stage6.h"
#include <algorithm>
#include <cmath>
#include <limits>
namespace mn {
static juce::String U(const char* t) { return juce::String::fromUTF8(t); }
static double clampd(double v,double lo,double hi){
    if(!std::isfinite(v)) return lo;
    return std::max(lo,std::min(hi,v));}
// Trace dung duoc: khung hop le, kich thuoc khop, Hz tang, Mag/Coh
// huu han trong dai vat ly. Diem hong lam trace bi loai (ghi ly do),
// khong noi suy qua diem hong roi bao valid nhu trace sach.
static bool finiteTrace(const TFFrame& f){
    size_t n=f.centerHz.size();
    if(!f.valid||n<4||f.magDb.size()!=n||f.coherence.size()!=n) return false;
    if(!f.phaseDeg.empty()&&f.phaseDeg.size()!=n) return false;
    for(size_t i=0;i<n;++i){
        if(!std::isfinite(f.centerHz[i])||f.centerHz[i]<=0
           ||!std::isfinite(f.magDb[i])
           ||f.magDb[i]<-240.0||f.magDb[i]>240.0
           ||!std::isfinite(f.coherence[i])
           ||f.coherence[i]<0.0||f.coherence[i]>1.0)
            return false;
        if(i>0&&f.centerHz[i]<=f.centerHz[i-1]) return false;
    }
    return true;
}
static bool pointInDomain(const PeqPoint& p){
    return std::isfinite(p.hz)&&p.hz>=40.0&&p.hz<=16000.0
        &&std::isfinite(p.gainDb)&&p.gainDb>=-15.0&&p.gainDb<=15.0
        &&std::isfinite(p.q)&&p.q>=0.4&&p.q<=10.0;
}
bool peqPointsValid(const std::vector<PeqPoint>& pts,juce::String* error){
    if(pts.size()>8){
        if(error)*error=U("Auto PEQ tối đa 8 điểm, đang có ")+juce::String((int)pts.size());
        return false;}
    for(size_t i=0;i<pts.size();++i) if(!pointInDomain(pts[i])){
        if(error)*error=U("Điểm PEQ ")+juce::String((int)i+1)
            +U(" ngoài miền sửa tay (Hz 40..16000, gain -15..+15 dB, Q 0,4..10): ")
            +juce::String(pts[i].hz,1)+" Hz, "+juce::String(pts[i].gainDb,2)
            +" dB, Q "+juce::String(pts[i].q,2);
        return false;}
    return true;
}
double peqTargetDb(double hz,int targetType){
    if(targetType!=1||!std::isfinite(hz)||hz<=0) return 0.0; // Flat
    // House v0652: min(6, 6*max(0,log2(200/f))/3).
    return std::min(6.0,6.0*std::max(0.0,std::log2(200.0/hz))/3.0);
}
double peqResponseDb(double hz,const PeqPoint& p,double sr){
    if(!p.enabled||!pointInDomain(p)||!std::isfinite(hz)||hz<=0
       ||!std::isfinite(sr)||sr<=0||hz>=sr/2.0||p.hz>=sr/2.0
       ||std::abs(p.gainDb)<1e-9) return 0.0;
    double A=std::pow(10.0,p.gainDb/40.0);
    double w0=2.0*juce::MathConstants<double>::pi*p.hz/sr;
    double alpha=std::sin(w0)/(2.0*p.q);
    double cw=std::cos(w0);
    double b0=1+alpha*A, b1=-2*cw, b2=1-alpha*A;
    double a0=1+alpha/A, a1=-2*cw, a2=1-alpha/A;
    double w=2.0*juce::MathConstants<double>::pi*hz/sr;
    auto mag2=[&](double c0,double c1,double c2){
        double re=c0+c1*std::cos(w)+c2*std::cos(2*w);
        double im=-(c1*std::sin(w)+c2*std::sin(2*w));
        return re*re+im*im;};
    double m2=mag2(b0,b1,b2)/std::max(1e-18,mag2(a0,a1,a2));
    double db=10.0*std::log10(std::max(1e-12,m2));
    return std::isfinite(db)?db:0.0;
}
double peqTotalResponseDb(double hz,const std::vector<PeqPoint>& pts){
    double s=0; for(auto&p:pts)s+=peqResponseDb(hz,p); return s;
}
static double boostMaxDb(const std::vector<PeqPoint>& pts){
    double mx=0;
    for(int k=0;k<=416;++k){
        double f=40.0*std::pow(2.0,k/48.0); if(f>16000.0)break;
        double s=0; for(auto&p:pts) if(p.enabled&&p.gainDb>0)s+=peqResponseDb(f,p);
        mx=std::max(mx,s);}
    for(auto&p:pts) if(p.enabled&&p.gainDb>0){
        double s=0; for(auto&q:pts) if(q.enabled&&q.gainDb>0)s+=peqResponseDb(p.hz,q);
        mx=std::max(mx,s);}
    return mx;
}
// --- Luoi 241 diem 40Hz..16kHz + chuan hoa Ref 1kHz (v0652) ---
static constexpr int kGridN=241;
static std::vector<double> gridFreqs(){
    std::vector<double> g(kGridN);
    for(int i=0;i<kGridN;++i)g[i]=40.0*std::pow(400.0,i/240.0);
    return g;
}
struct TraceGrid{
    juce::String name;
    bool ok=false;
    juce::String reason;
    double ref=0;
    std::vector<double> gm,gc;      // Magnitude luoi, Coherence 0..1
    std::vector<bool> valid;
    std::vector<double> resid;      // sai lech muot 1/6 oct
    double mae=0,coveragePct=0;
    int validCount=0;
};
static TraceGrid traceGrid(const PeqTraceInput& t,
                           const std::function<double(double)>& targetFn){
    TraceGrid g; g.name=t.name;
    const auto& f=t.frame;
    if(!finiteTrace(f)){g.reason=U("dữ liệu TF không hợp lệ (kích thước/NaN/Hz không tăng)");return g;}
    if(f.centerHz.size()<16){g.reason=U("dữ liệu TF quá ít");return g;}
    // Cua so Ref +-1/3 oct: TF mac dinh 6 dai/oct (diem quanh 1kHz
    // cach nhau 1/6 oct) chi co 2 diem trong +-1/6 oct, cua so hep
    // loai moi Capture that. +-1/3 oct gom >=3 diem o 6 dai/oct va
    // >=2 diem o 3 dai/oct, van la vung trung quanh 1kHz.
    const double lo1k=1000.0/std::pow(2.0,1.0/3.0),hi1k=1000.0*std::pow(2.0,1.0/3.0);
    double sum=0; int cnt=0;
    for(size_t i=0;i<f.centerHz.size();++i)
        if(f.centerHz[i]>=lo1k&&f.centerHz[i]<=hi1k&&f.coherence[i]>=0.5){
            sum+=std::pow(10.0,f.magDb[i]/10.0);++cnt;}
    if(cnt<3){g.reason=U("quanh 1 kHz không đủ điểm Coherence>=50% để chuẩn hóa");return g;}
    g.ref=10.0*std::log10(sum/cnt);
    auto gf=gridFreqs();
    g.gm.assign(kGridN,0);g.gc.assign(kGridN,0);g.valid.assign(kGridN,false);
    for(int gi=0;gi<kGridN;++gi){
        double wsum=0,msum=0,csum=0,aw=0,gw=0;
        for(size_t i=0;i<f.centerHz.size();++i){
            double ld=std::abs(std::log2(f.centerHz[i]/gf[gi]));
            if(ld>1.0/12.0)continue;
            double tw=1.0-0.5*ld*12.0; aw+=tw;
            if(f.coherence[i]>=0.5){
                gw+=tw; double w=f.coherence[i]*tw;
                wsum+=w; msum+=w*f.magDb[i]; csum+=w*f.coherence[i];}}
        if(wsum>0.05&&aw>0&&(gw/aw)>=0.5){
            g.valid[gi]=true;g.gm[gi]=msum/wsum;g.gc[gi]=csum/wsum;}}
    for(bool v:g.valid)if(v)++g.validCount;
    g.coveragePct=100.0*g.validCount/kGridN;
    if(g.validCount<40){
        g.reason=U("dữ liệu Coherence>=50% trong dải 40 Hz-16 kHz quá ít (")
            +juce::String(g.validCount)+U("/241 điểm, cần >=40)");
        return g;}
    // Sai lech Magnitude-Ref-Target, muot tam giac +-4 diem luoi
    // (~1/6 oct) trong so Coherence, nhu v0652.
    std::vector<double> err(kGridN,0);
    for(int gi=0;gi<kGridN;++gi)if(g.valid[gi]){
        double tgt=targetFn(gf[gi]);
        if(!std::isfinite(tgt)){g.reason=U("hàm target cho giá trị không hữu hạn");return g;}
        err[gi]=(g.gm[gi]-g.ref)-tgt;}
    g.resid.assign(kGridN,0);
    for(int gi=0;gi<kGridN;++gi){
        if(!g.valid[gi])continue;
        double wsum=0,esum=0;
        for(int k=-4;k<=4;++k){int gj=gi+k;
            if(gj<0||gj>=kGridN||!g.valid[gj])continue;
            double w=(5-std::abs(k))*g.gc[gj];wsum+=w;esum+=w*err[gj];}
        g.resid[gi]=wsum>0?esum/wsum:err[gi];}
    double mae=0,wtot=0;
    for(int gi=0;gi<kGridN;++gi)if(g.valid[gi]){
        mae+=g.gc[gi]*std::abs(g.resid[gi]);wtot+=g.gc[gi];}
    g.mae=wtot>0?mae/wtot:0;
    g.ok=std::isfinite(g.mae)&&std::isfinite(g.ref);
    if(!g.ok)g.reason=U("kết quả chuẩn hóa không hữu hạn");
    return g;
}
// --- Fit theo SzAutoPeq v0652 (greedy + refit binh phuong toi thieu
// trong so Coherence, kep gain -9..+3, cap boost dap ung <=+3,5) ---
namespace {
struct FitCtx{
    std::vector<double> gf,gc,err;
    std::vector<bool> vd;
};
double shapeW(double f,double f0,double q){
    double x=2.0*q*std::sinh(std::log(2.0)/2.0*std::log2(f/f0));
    return 1.0/(1.0+x*x);
}
std::vector<double> basisCol(const FitCtx& c,double f0,double q){
    std::vector<double> col(kGridN,0);
    PeqPoint p{f0,6.0,q,true};
    for(int i=0;i<kGridN;++i)if(c.vd[i])col[i]=peqResponseDb(c.gf[i],p)/6.0;
    return col;
}
double fitCost(const FitCtx& c,const std::vector<double>& resid,
               const std::vector<double>& gains){
    double wsum=0,mse=0;
    for(int i=0;i<kGridN;++i)if(c.vd[i]){
        wsum+=c.gc[i];mse+=c.gc[i]*resid[i]*resid[i];}
    if(wsum>0)mse/=wsum;
    double boost=0;for(double g:gains)if(g>0)boost+=g;
    return mse+0.10*boost+0.015*(double)gains.size();
}
double boostMaxFit(const std::vector<PeqPoint>& flt,
                   const std::vector<double>& gains){
    std::vector<PeqPoint> pts;
    for(size_t j=0;j<flt.size();++j)if(gains[j]>0)
        pts.push_back({flt[j].hz,gains[j],flt[j].q,true});
    return pts.empty()?0.0:boostMaxDb(pts);
}
void capBoost(const std::vector<PeqPoint>& flt,std::vector<double>& gains){
    if(boostMaxFit(flt,gains)<=3.5)return;
    double lo=0,hi=1;
    for(int it=0;it<24;++it){
        double mid=(lo+hi)/2;auto scaled=gains;
        for(auto&g:scaled)if(g>0)g*=mid;
        if(boostMaxFit(flt,scaled)<=3.5)lo=mid;else hi=mid;}
    for(auto&g:gains)if(g>0)g*=lo;
}
std::vector<double> solveLin(std::vector<std::vector<double>> A,
                             std::vector<double> b){
    int n=(int)b.size();
    for(int c=0;c<n;++c){
        int p=c;for(int r=c;r<n;++r)if(std::abs(A[r][c])>std::abs(A[p][c]))p=r;
        if(std::abs(A[p][c])<1e-12)continue;
        if(p!=c){std::swap(A[p],A[c]);std::swap(b[p],b[c]);}
        for(int r=0;r<n;++r)if(r!=c&&A[r][c]!=0){
            double fac=A[r][c]/A[c][c];
            for(int k=c;k<n;++k)A[r][k]-=fac*A[c][k];
            b[r]-=fac*b[c];}}
    std::vector<double> x(n,0);
    for(int i=0;i<n;++i)x[i]=std::abs(A[i][i])>1e-12?b[i]/A[i][i]:0.0;
    return x;
}
double refit(const FitCtx& c,const std::vector<PeqPoint>& flt,
             const std::vector<std::vector<double>>& cols,
             std::vector<double>& gains,std::vector<double>& resid){
    int k=(int)flt.size();gains.assign(k,0);resid.assign(kGridN,0);
    if(k==0){resid=c.err;return fitCost(c,resid,gains);}
    double wtot=0;for(int i=0;i<kGridN;++i)if(c.vd[i])wtot+=c.gc[i];
    std::vector<bool> isFixed(k,false);std::vector<double> fixedVal(k,0);
    for(int iter=0;iter<=k;++iter){
        std::vector<int> freeIdx;
        for(int j=0;j<k;++j)if(!isFixed[j])freeIdx.push_back(j);
        if(!freeIdx.empty()){
            int m=(int)freeIdx.size();
            std::vector<std::vector<double>> A(m,std::vector<double>(m,0));
            std::vector<double> b(m,0),rhs(kGridN,0);
            for(int i=0;i<kGridN;++i){rhs[i]=-c.err[i];
                for(int j=0;j<k;++j)if(isFixed[j])rhs[i]-=fixedVal[j]*cols[j][i];}
            for(int a=0;a<m;++a){int ja=freeIdx[a];
                for(int bb=0;bb<m;++bb){int jb=freeIdx[bb];double s=0;
                    for(int i=0;i<kGridN;++i)if(c.vd[i])
                        s+=c.gc[i]*cols[ja][i]*cols[jb][i];
                    A[a][bb]=s;}
                double sb=0;
                for(int i=0;i<kGridN;++i)if(c.vd[i])sb+=c.gc[i]*cols[ja][i]*rhs[i];
                b[a]=sb;
                double lam=flt[ja].gainDb>0?0.30:0.02;
                A[a][a]+=lam*wtot/std::max(1,kGridN)*10.0;}
            auto sol=solveLin(A,b);
            for(int a=0;a<m;++a)gains[freeIdx[a]]=sol[a];}
        for(int j=0;j<k;++j)if(isFixed[j])gains[j]=fixedVal[j];
        bool clamped=false;
        for(int j=0;j<k;++j)if(!isFixed[j]){
            if(gains[j]<-9.0){isFixed[j]=true;fixedVal[j]=-9.0;clamped=true;}
            else if(gains[j]>3.0){isFixed[j]=true;fixedVal[j]=3.0;clamped=true;}}
        if(!clamped)break;}
    capBoost(flt,gains);
    for(int i=0;i<kGridN;++i){
        if(!c.vd[i]){resid[i]=0;continue;}
        double s=c.err[i];
        for(int j=0;j<k;++j){
            PeqPoint p{flt[j].hz,gains[j],flt[j].q,true};
            s+=peqResponseDb(c.gf[i],p);}
        resid[i]=s;}
    return fitCost(c,resid,gains);
}
bool centerValid(const FitCtx& c,double f0){
    int tot=0,ok=0;
    for(int i=0;i<kGridN;++i)
        if(std::abs(std::log2(c.gf[i]/f0))<=1.0/12.0){++tot;if(c.vd[i])++ok;}
    return tot>0&&ok>=0.7*tot;
}
std::vector<PeqPoint> fitPeq(const FitCtx& c,int maxPoints){
    std::vector<PeqPoint> flt;
    std::vector<std::vector<double>> cols;
    std::vector<double> gains,resid;
    double bestCost=refit(c,flt,cols,gains,resid);
    const double qList[]={0.7,1.0,1.4,2.0,2.8,4.0};
    for(int round=0;round<maxPoints;++round){
        struct Cand{double score,f0,q,g;};
        std::vector<Cand> cands;
        for(int gi=0;gi<kGridN;gi+=3){
            double f0=c.gf[gi];
            if(f0<50||f0>12800||!c.vd[gi])continue;
            bool close=false;
            for(auto&fl:flt)if(std::abs(std::log2(f0/fl.hz))<0.25)close=true;
            if(close||!centerValid(c,f0))continue;
            for(double q:qList){
                double num=0,den=0;
                for(int i=0;i<kGridN;++i)if(c.vd[i]){
                    double s=shapeW(c.gf[i],f0,q),wi=c.gc[i];
                    num+=wi*s*(-resid[i]);den+=wi*s*s;}
                if(den<=0)continue;
                double g=num/den,score=num*num/den;
                if(g>0){
                    score*=0.55;
                    bool boostClose=false;
                    for(auto&fl:flt)if(fl.gainDb>0
                        &&std::abs(std::log2(f0/fl.hz))<0.5)boostClose=true;
                    if(boostClose)continue;}
                cands.push_back({score,f0,q,g});}}
        std::sort(cands.begin(),cands.end(),
                  [](const Cand&a,const Cand&b){return a.score>b.score;});
        std::vector<std::pair<double,double>> tried;
        double bestTrial=1e18;
        std::vector<PeqPoint> bestF;std::vector<std::vector<double>> bestC;
        std::vector<double> bestG,bestR;
        for(auto&cand:cands){
            bool dup=false;
            for(auto&t:tried)
                if(std::abs(std::log2(cand.f0/t.first))<1.0/6.0
                   &&std::abs(std::log2(cand.q/t.second))<0.6)dup=true;
            if(dup)continue;
            tried.push_back({cand.f0,cand.q});
            if(tried.size()>14)break;
            auto trial=flt;
            trial.push_back({cand.f0,clampd(cand.g,-9.0,3.0),cand.q,true});
            auto tcols=cols;tcols.push_back(basisCol(c,cand.f0,cand.q));
            std::vector<double> tg,tr;
            double tc=refit(c,trial,tcols,tg,tr);
            if(tc<bestTrial){bestTrial=tc;bestF=trial;bestC=tcols;bestG=tg;bestR=tr;}}
        if(bestF.empty()||bestTrial>=bestCost-0.01)break;
        flt=bestF;cols=bestC;gains=bestG;resid=bestR;bestCost=bestTrial;
        for(size_t j=0;j<flt.size();++j)flt[j].gainDb=gains[j];
        std::vector<PeqPoint> keepF;std::vector<std::vector<double>> keepC;
        for(size_t j=0;j<flt.size();++j)
            if(std::abs(flt[j].gainDb)>=0.4){keepF.push_back(flt[j]);keepC.push_back(cols[j]);}
        if(keepF.size()<flt.size()){
            flt=keepF;cols=keepC;
            if(flt.empty()){bestCost=refit(c,flt,cols,gains,resid);break;}
            bestCost=refit(c,flt,cols,gains,resid);
            for(size_t j=0;j<flt.size();++j)flt[j].gainDb=gains[j];}
        double mx=0;
        for(int i=0;i<kGridN;++i)if(c.vd[i])mx=std::max(mx,std::abs(resid[i]));
        if(mx<0.9)break;}
    const double moves[][2]={{std::pow(2,1.0/24),1},{std::pow(2,-1.0/24),1},
        {std::pow(2,1.0/12),1},{std::pow(2,-1.0/12),1},{1,1.2},{1,1.0/1.2}};
    for(int pass=0;pass<2;++pass){
        bool improved=false;
        for(size_t j=0;j<flt.size();++j)for(auto&mv:moves){
            double nf=clampd(flt[j].hz*mv[0],50,12800);
            double nq=clampd(flt[j].q*mv[1],0.7,4.0);
            bool close=false;
            for(size_t m=0;m<flt.size();++m)if(m!=j){
                if(std::abs(std::log2(nf/flt[m].hz))<0.25)close=true;
                if(flt[j].gainDb>0&&flt[m].gainDb>0
                   &&std::abs(std::log2(nf/flt[m].hz))<0.5)close=true;}
            if(close||!centerValid(c,nf))continue;
            auto trial=flt;trial[j].hz=nf;trial[j].q=nq;
            auto tcols=cols;tcols[j]=basisCol(c,nf,nq);
            std::vector<double> tg,tr;
            double tc=refit(c,trial,tcols,tg,tr);
            if(tc<bestCost-0.002){
                flt=trial;cols=tcols;resid=tr;bestCost=tc;
                for(size_t m=0;m<flt.size();++m)flt[m].gainDb=tg[m];
                improved=true;}}
        if(!improved)break;}
    // Lam tron so nhap tay DSP nhu v0652 roi refit + cap boost.
    std::vector<PeqPoint> out;
    for(auto&fl:flt){
        double rf=fl.hz<100?std::round(fl.hz)
            :(fl.hz<1000?std::round(fl.hz/5.0)*5.0:std::round(fl.hz/10.0)*10.0);
        out.push_back({clampd(rf,50,12800),fl.gainDb,
                       std::round(fl.q*10.0)/10.0,true});}
    if(!out.empty()){
        std::vector<std::vector<double>> ocols;
        for(auto&fl:out)ocols.push_back(basisCol(c,fl.hz,fl.q));
        std::vector<double> og,ores;
        refit(c,out,ocols,og,ores);
        std::vector<PeqPoint> keep;
        for(size_t j=0;j<out.size();++j){
            out[j].gainDb=std::round(clampd(og[j],-9.0,3.0)*10.0)/10.0;
            if(std::abs(out[j].gainDb)>=0.5)keep.push_back(out[j]);}
        out=keep;
        for(int guard=0;guard<40&&!out.empty();++guard){
            std::vector<double> fg;
            for(auto&fl:out)fg.push_back(fl.gainDb);
            if(boostMaxFit(out,fg)<=3.5)break;
            int bj=-1;
            for(size_t j=0;j<out.size();++j)
                if(out[j].gainDb>0&&(bj<0||out[j].gainDb>out[(size_t)bj].gainDb))bj=(int)j;
            if(bj<0)break;
            out[(size_t)bj].gainDb=std::round((out[(size_t)bj].gainDb-0.1)*10.0)/10.0;
            if(out[(size_t)bj].gainDb<0.5)out.erase(out.begin()+bj);}}
    std::sort(out.begin(),out.end(),
              [](const PeqPoint&a,const PeqPoint&b){return a.hz<b.hz;});
    return out;
}
} // namespace
void recomputePeqPredictionCustom(PeqResult& r,const std::vector<PeqTraceInput>& traces,
                                  const std::function<double(double)>& targetFn){
    size_t n=r.gridHz.size();
    bool inputsOk=n==(size_t)kGridN&&r.beforeDb.size()==n&&r.targetDb.size()==n
        &&r.weight.size()==n&&r.validBand.size()==n&&targetFn
        &&r.traceGridDb.size()==r.traceNames.size()
        &&r.traceGridCoh.size()==r.traceNames.size()
        &&r.traceGridValid.size()==r.traceNames.size()
        &&r.traceRefDb.size()==r.traceNames.size();
    if(inputsOk)for(size_t k=0;k<r.traceNames.size();++k){
        inputsOk=inputsOk&&r.traceGridDb[k].size()==n
            &&r.traceGridCoh[k].size()==n&&r.traceGridValid[k].size()==n
            &&std::isfinite(r.traceRefDb[k])
            &&r.traceRefDb[k]>=-240.0&&r.traceRefDb[k]<=240.0;
        if(inputsOk)for(size_t i=0;i<n;++i)
            inputsOk=inputsOk&&std::isfinite(r.traceGridDb[k][i])
                &&r.traceGridDb[k][i]>=-240.0&&r.traceGridDb[k][i]<=240.0
                &&std::isfinite(r.traceGridCoh[k][i])
                &&r.traceGridCoh[k][i]>=0.0&&r.traceGridCoh[k][i]<=1.0;}
    juce::String pointError;
    if(inputsOk)inputsOk=peqPointsValid(r.points,&pointError);
    int validBandCount=0;
    if(inputsOk)for(size_t i=0;i<n;++i){
        if(r.validBand[i])++validBandCount;
        const double target=targetFn(r.gridHz[i]);
        inputsOk=inputsOk&&std::isfinite(r.gridHz[i])
            &&r.gridHz[i]>=40.0&&r.gridHz[i]<=16000.0
            &&(i==0||r.gridHz[i]>r.gridHz[i-1])
            &&(r.validBand[i]
                ?(std::isfinite(r.beforeDb[i])
                    &&r.beforeDb[i]>=-240.0&&r.beforeDb[i]<=240.0)
                :std::isnan(r.beforeDb[i]))
            &&std::isfinite(r.targetDb[i])
            &&r.targetDb[i]>=-60.0&&r.targetDb[i]<=60.0
            &&std::isfinite(target)
            &&std::abs(target-r.targetDb[i])<=1e-9
            &&std::isfinite(r.weight[i])
            &&r.weight[i]>=0.0&&r.weight[i]<=1.0;}
    inputsOk=inputsOk&&validBandCount>=40
        &&std::isfinite(r.anchorRefDb)
        &&r.anchorRefDb>=-240.0&&r.anchorRefDb<=240.0;
    (void)traces; // du lieu luoi da luu trong ket qua la nguon tinh lai
    if(!inputsOk){
        const double nan=std::numeric_limits<double>::quiet_NaN();
        r.valid=false;
        r.error=pointError.isNotEmpty()?pointError
            :U("Auto PEQ: dữ liệu không hữu hạn hoặc lệch kích thước, không dự đoán");
        r.afterDb.assign(n,nan);
        r.coveragePct=nan;
        r.maeBefore=r.maeAfter=r.rmsBefore=r.rmsAfter=nan;
        r.maxDevBefore=r.maxDevAfter=nan;
        r.traceMaeBefore.assign(r.traceNames.size(),nan);
        r.traceMaeAfter.assign(r.traceNames.size(),nan);
        r.traceRmsBefore.assign(r.traceNames.size(),nan);
        r.traceRmsAfter.assign(r.traceNames.size(),nan);
        r.worstTraceName.clear();r.worstTraceMaeAfter=nan;
        r.boostMaxDb=nan;
        r.warnings.clear();
        return;}
    r.afterDb.assign(n,0);
    std::vector<double> resp(n,0);
    for(size_t i=0;i<n;++i){
        resp[i]=peqTotalResponseDb(r.gridHz[i],r.points);
        r.afterDb[i]=r.validBand[i]?r.beforeDb[i]+resp[i]
            :std::numeric_limits<double>::quiet_NaN();}
    // MAE/RMS tren sai lech muot 1/6 oct trong so Coherence.
    auto smoothMae=[&](const std::vector<double>& err,
                       const std::vector<bool>& valid,
                       const std::vector<double>& coh,
                       double& mae,double& rms,double& maxDev){
        std::vector<double> sm(n,0);
        for(size_t i=0;i<n;++i){
            if(!valid[i])continue;
            double wsum=0,esum=0;
            for(int k=-4;k<=4;++k){long j=(long)i+k;
                if(j<0||j>=(long)n||!valid[(size_t)j])continue;
                double w=(5-std::abs(k))*coh[(size_t)j];
                wsum+=w;esum+=w*err[(size_t)j];}
            sm[i]=wsum>0?esum/wsum:err[i];}
        double ma=0,se=0,wtot=0;maxDev=0;
        for(size_t i=0;i<n;++i)if(valid[i]){
            ma+=coh[i]*std::abs(sm[i]);se+=coh[i]*sm[i]*sm[i];wtot+=coh[i];
            maxDev=std::max(maxDev,std::abs(sm[i]));}
        const double nan=std::numeric_limits<double>::quiet_NaN();
        mae=wtot>0?ma/wtot:nan;rms=wtot>0?std::sqrt(se/wtot):nan;
        if(wtot<=0)maxDev=nan;};
    std::vector<double> errB(n,0),errA(n,0);
    for(size_t i=0;i<n;++i)if(r.validBand[i]){
        errB[i]=r.beforeDb[i]-r.targetDb[i];
        errA[i]=r.afterDb[i]-r.targetDb[i];}
    double dummy=0;
    smoothMae(errB,r.validBand,r.weight,r.maeBefore,r.rmsBefore,r.maxDevBefore);
    smoothMae(errA,r.validBand,r.weight,r.maeAfter,r.rmsAfter,r.maxDevAfter);
    int validCount=0;for(bool v:r.validBand)if(v)++validCount;
    r.coveragePct=100.0*validCount/(double)n;
    r.traceMaeBefore.assign(r.traceNames.size(),0);
    r.traceMaeAfter.assign(r.traceNames.size(),0);
    r.traceRmsBefore.assign(r.traceNames.size(),0);
    r.traceRmsAfter.assign(r.traceNames.size(),0);
    r.warnings.clear();
    r.worstTraceName={};r.worstTraceMaeAfter=0;
    for(size_t k=0;k<r.traceNames.size();++k){
        std::vector<double> eB(n,0),eA(n,0);
        for(size_t i=0;i<n;++i)if(r.traceGridValid[k][i]){
            eB[i]=(r.traceGridDb[k][i]-r.traceRefDb[k])-r.targetDb[i];
            eA[i]=eB[i]+resp[i];}
        smoothMae(eB,r.traceGridValid[k],r.traceGridCoh[k],
                  r.traceMaeBefore[k],r.traceRmsBefore[k],dummy);
        smoothMae(eA,r.traceGridValid[k],r.traceGridCoh[k],
                  r.traceMaeAfter[k],r.traceRmsAfter[k],dummy);
        if(k==0||r.traceMaeAfter[k]>r.worstTraceMaeAfter){
            r.worstTraceMaeAfter=r.traceMaeAfter[k];
            r.worstTraceName=r.traceNames[k];}
        if(r.traceMaeAfter[k]>r.traceMaeBefore[k]+0.05)
            r.warnings.add(U("Cảnh báo vị trí xấu đi: ")+r.traceNames[k]
                +U(" sai lệch ")+juce::String(r.traceMaeBefore[k],2)+" -> "
                +juce::String(r.traceMaeAfter[k],2)+" dB");}
    r.boostMaxDb=boostMaxDb(r.points);
    if(r.boostMaxDb>3.5)
        r.warnings.add(U("Cảnh báo boost sửa tay: đáp ứng tăng tổng ")
            +juce::String(r.boostMaxDb,2)
            +U(" dB vượt +3,5 dB, nguy cơ hết headroom/clip"));
    bool finiteResult=std::isfinite(r.coveragePct)
        &&std::isfinite(r.maeBefore)&&std::isfinite(r.maeAfter)
        &&std::isfinite(r.rmsBefore)&&std::isfinite(r.rmsAfter)
        &&std::isfinite(r.maxDevBefore)&&std::isfinite(r.maxDevAfter)
        &&std::isfinite(r.worstTraceMaeAfter)
        &&std::isfinite(r.boostMaxDb);
    for(size_t i=0;i<n;++i)
        finiteResult=finiteResult&&std::isfinite(resp[i])
            &&(r.validBand[i]?std::isfinite(r.afterDb[i])
                              :std::isnan(r.afterDb[i]));
    for(size_t k=0;k<r.traceNames.size();++k)
        finiteResult=finiteResult&&std::isfinite(r.traceMaeBefore[k])
            &&std::isfinite(r.traceMaeAfter[k])
            &&std::isfinite(r.traceRmsBefore[k])
            &&std::isfinite(r.traceRmsAfter[k]);
    if(!finiteResult){
        const double nan=std::numeric_limits<double>::quiet_NaN();
        r.valid=false;r.error=U("Auto PEQ: kết quả không hữu hạn");
        r.afterDb.assign(n,nan);r.coveragePct=nan;
        r.maeBefore=r.maeAfter=r.rmsBefore=r.rmsAfter=nan;
        r.maxDevBefore=r.maxDevAfter=nan;
        r.traceMaeBefore.assign(r.traceNames.size(),nan);
        r.traceMaeAfter.assign(r.traceNames.size(),nan);
        r.traceRmsBefore.assign(r.traceNames.size(),nan);
        r.traceRmsAfter.assign(r.traceNames.size(),nan);
        r.worstTraceName.clear();r.worstTraceMaeAfter=nan;
        r.boostMaxDb=nan;r.warnings.clear();
        return;}
    r.error.clear();
    r.valid=true;
}
void recomputePeqPrediction(PeqResult& r,const std::vector<PeqTraceInput>& traces,int targetType){
    recomputePeqPredictionCustom(r,traces,
        [targetType](double hz){return peqTargetDb(hz,targetType);});
}
PeqResult runAutoPeqCustom(const std::vector<PeqTraceInput>& traces,
                           const std::function<double(double)>& targetFn,
                           const juce::String& targetName,int maxPoints){
    PeqResult r;r.targetName=targetName;
    auto initInvalidGrid=[&](){
        const double nan=std::numeric_limits<double>::quiet_NaN();
        r.gridHz=gridFreqs();r.beforeDb.assign(kGridN,nan);
        r.afterDb.assign(kGridN,nan);r.targetDb.assign(kGridN,nan);
        r.weight.assign(kGridN,0);r.validBand.assign(kGridN,false);};
    initInvalidGrid();
    if(maxPoints<1||maxPoints>8){
        r.error=U("Auto PEQ: số điểm tối đa phải từ 1 đến 8");
        return r;}
    if(traces.empty()||traces.size()>8){
        r.error=U("Auto PEQ cần chọn 1-8 trace Capture (không dùng TF live)");
        return r;}
    if(!targetFn){r.error=U("Auto PEQ: thiếu hàm target");return r;}
    for(size_t i=0;i<traces.size();++i)
        for(size_t j=i+1;j<traces.size();++j)
            if(traces[i].name==traces[j].name){
                r.error=U("Auto PEQ: trùng tên trace ")+traces[i].name;
                return r;}
    std::vector<TraceGrid> used;
    for(auto&t:traces){
        auto g=traceGrid(t,targetFn);
        if(g.ok)used.push_back(std::move(g));
        else r.excludedTraces.push_back(t.name+": "+g.reason);}
    if(used.empty()){
        r.error=U("Không trace nào đủ điều kiện Auto PEQ")
            +(r.excludedTraces.empty()?juce::String()
              :U(" (")+r.excludedTraces[0]+")");
        return r;}
    auto gf=gridFreqs();
    r.gridHz=gf;
    r.anchorName=used[0].name;r.anchorRefDb=used[0].ref;
    r.beforeDb.assign(kGridN,std::numeric_limits<double>::quiet_NaN());r.targetDb.assign(kGridN,0);
    r.weight.assign(kGridN,0);r.validBand.assign(kGridN,false);
    for(auto&g:used){
        r.traceNames.push_back(g.name);
        r.traceCoveragePct.push_back(g.coveragePct);
        r.traceGridDb.push_back(g.gm);
        r.traceGridCoh.push_back(g.gc);
        r.traceGridValid.push_back(g.valid);
        r.traceRefDb.push_back(g.ref);}
    for(int i=0;i<kGridN;++i){
        // Do thi Auto PEQ la dB tuong doi quanh Ref 1kHz: target Flat
        // o 0dB va before cua trace lech -30dB van quanh 0dB. Khong
        // neo before/target vao Magnitude tuyet doi cua trace.
        r.targetDb[i]=targetFn(gf[i]);
        if(used.size()==1){
            r.validBand[i]=used[0].valid[i];
            if(r.validBand[i]){
                r.beforeDb[i]=used[0].gm[i]-used[0].ref;
                r.weight[i]=used[0].gc[i];}}
        else{
            int cntV=0;double wsum=0,psum=0,csum=0;
            for(auto&g:used)if(g.valid[i]){
                ++cntV;double w=g.gc[i];wsum+=w;
                psum+=w*std::pow(10.0,(g.gm[i]-g.ref)/10.0);
                csum+=w*g.gc[i];}
            if(cntV>=2&&wsum>0){
                r.validBand[i]=true;
                r.beforeDb[i]=10.0*std::log10(psum/wsum);
                r.weight[i]=csum/wsum;}}}
    int validCount=0;for(bool v:r.validBand)if(v)++validCount;
    r.coveragePct=100.0*validCount/kGridN;
    if(validCount<40){
        const double nan=std::numeric_limits<double>::quiet_NaN();
        r.afterDb.assign(kGridN,nan);r.coveragePct=nan;
        r.traceMaeBefore.assign(r.traceNames.size(),nan);
        r.traceMaeAfter.assign(r.traceNames.size(),nan);
        r.traceRmsBefore.assign(r.traceNames.size(),nan);
        r.traceRmsAfter.assign(r.traceNames.size(),nan);
        r.error=U("Vùng hợp lệ chung quá ít (khi tính chung cần ít nhất 2 trace hợp lệ tại mỗi tần số, Coherence>=50%, tổng >=40 điểm) - đo/Chụp lại hoặc bỏ tick trace yếu");
        return r;}
    // Err muot chung cho fit.
    std::vector<double> err(kGridN,0),resid(kGridN,0);
    for(int i=0;i<kGridN;++i)if(r.validBand[i])
        err[i]=r.beforeDb[i]-r.targetDb[i];
    for(int i=0;i<kGridN;++i){
        if(!r.validBand[i])continue;
        double wsum=0,esum=0;
        for(int k=-4;k<=4;++k){int j=i+k;
            if(j<0||j>=kGridN||!r.validBand[j])continue;
            double w=(5-std::abs(k))*r.weight[j];wsum+=w;esum+=w*err[j];}
        resid[i]=wsum>0?esum/wsum:err[i];}
    FitCtx ctx{gf,r.weight,resid,r.validBand};
    r.points=fitPeq(ctx,maxPoints);
    recomputePeqPredictionCustom(r,traces,targetFn);
    return r;
}
PeqResult runAutoPeq(const std::vector<PeqTraceInput>& traces,int targetType,int maxPoints){
    return runAutoPeqCustom(traces,
        [targetType](double hz){return peqTargetDb(hz,targetType);},
        targetType==1?"House +6":"Flat",maxPoints);
}
PeqCompareResult compareAutoPeq(const PeqTraceInput& before,
                                const PeqTraceInput& after,int targetType){
    PeqCompareResult r;r.beforeName=before.name;r.afterName=after.name;
    if(before.name==after.name){
        r.error=U("Trước và Sau cùng một trace - chọn hai trace khác nhau");
        return r;}
    auto fn=[targetType](double hz){return peqTargetDb(hz,targetType);};
    auto gb=traceGrid(before,fn),ga=traceGrid(after,fn);
    if(!gb.ok){r.error=U("trace Trước ")+before.name+": "+gb.reason;return r;}
    if(!ga.ok){r.error=U("trace Sau ")+after.name+": "+ga.reason;return r;}
    int cnt=0;double maeB=0,maeA=0,wtot=0;
    for(int i=0;i<kGridN;++i)if(gb.valid[i]&&ga.valid[i]){
        ++cnt;double w=std::min(gb.gc[i],ga.gc[i]);wtot+=w;
        maeB+=w*std::abs(gb.resid[i]);maeA+=w*std::abs(ga.resid[i]);}
    const double coverage=100.0*cnt/kGridN;
    if(cnt<40||wtot<=0){
        r.error=U("vùng chung quá ít (")+juce::String(coverage,0)
            +U("% dải, cần Coh>=50% cả hai và >=40 điểm) - Chụp lại Coh cao hơn");
        return r;}
    r.coveragePct=coverage;
    r.maeBefore=maeB/wtot;r.maeAfter=maeA/wtot;
    r.delta=r.maeAfter-r.maeBefore;
    r.verdict=r.delta<-0.1?U("tốt hơn"):(r.delta>0.1?U("tệ hơn"):U("gần như cũ"));
    r.valid=true;
    return r;
}
static std::vector<PeqPoint> enabledSorted(const PeqResult& r){
    std::vector<PeqPoint> pts;
    for(auto&p:r.points)if(p.enabled&&pointInDomain(p))pts.push_back(p);
    std::sort(pts.begin(),pts.end(),
              [](const PeqPoint&a,const PeqPoint&b){return a.hz<b.hz;});
    return pts;
}
static juce::String cleanExportField(const juce::String& value){
    // Ten trace/target do nguoi dung dat: khong cho xuong dong hay
    // dau cham phay chen dong/metadata gia vao file xuat.
    return value.replace("\r"," ").replace("\n"," ")
                .replace(";", ",");
}
static juce::String traceList(const PeqResult& r){
    juce::String s;for(size_t i=0;i<r.traceNames.size();++i){
        if(i)s+="; ";
        s+=cleanExportField(r.traceNames[i]);}
    return s;
}
juce::String peqExportText(const PeqResult& r){
    if(!r.valid)
        return U("Auto PEQ KHÔNG HỢP LỆ, không xuất điểm: ")+cleanExportField(r.error)+"\n";
    auto pts=enabledSorted(r);
    juce::String s=U("Auto PEQ - Make Noise (nhập tay vào vang số/DSP, chưa import thẳng)\n");
    s+=U("Trace tính (")+juce::String((int)r.traceNames.size())+"): "+traceList(r)
      +U(" (neo dự đoán: ")+cleanExportField(r.anchorName)+")\n";
    s+=U("Mục tiêu: ")+cleanExportField(r.targetName)+U(" · Độ bao phủ vùng hợp lệ: ")
      +juce::String(r.coveragePct,0)+U("% · Sai lệch trung bình trước ")
      +juce::String(r.maeBefore,1)+U(" dB -> dự đoán sau ")
      +juce::String(r.maeAfter,1)+U(" dB · Trace xấu nhất: ")
      +cleanExportField(r.worstTraceName)+" "+juce::String(r.worstTraceMaeAfter,1)+" dB\n";
    for(size_t i=0;i<r.traceNames.size();++i)
        s+="  "+cleanExportField(r.traceNames[i])+U(": bao phủ ")
          +juce::String(i<r.traceCoveragePct.size()?r.traceCoveragePct[i]:0,0)
          +U("% · sai lệch trước ")
          +juce::String(i<r.traceMaeBefore.size()?r.traceMaeBefore[i]:0,1)
          +U(" dB -> dự đoán ")
          +juce::String(i<r.traceMaeAfter.size()?r.traceMaeAfter[i]:0,1)+" dB\n";
    for(auto&ex:r.excludedTraces)s+=U("Trace bị loại: ")+cleanExportField(ex)+"\n";
    s+=U("Chỉ gồm ")+juce::String((int)pts.size())
      +U(" điểm đang bật, sắp xếp theo Hz tăng dần:\n");
    for(size_t i=0;i<pts.size();++i){auto&p=pts[i];
        s+=juce::String((int)i+1)+". "+juce::String(p.hz,0)+" Hz / "
          +(p.gainDb>=0?"+":"")+juce::String(p.gainDb,1)+" dB / Q "
          +juce::String(p.q,1)+" / "
          +(p.gainDb>0?U("Tăng"):(p.gainDb<0?U("Cắt"):U("Phẳng")))+"\n";}
    for(auto&w:r.warnings)s+=cleanExportField(w)+"\n";
    s+=U("Lưu ý: nếu vang số dùng BW (băng thông) thay cho Q thì không nhập số Q thẳng; đo lại sau khi nhập.\n");
    return s;
}
juce::String peqExportCsv(const PeqResult& r){
    if(!r.valid)
        return "# Auto PEQ INVALID, no points exported: "
            +cleanExportField(r.error)+"\n"
            +"Index,FrequencyHz,GainDb,Q,Type,Enabled\n";
    auto pts=enabledSorted(r);
    auto clean=[](const juce::String& v){return cleanExportField(v);};
    juce::String s="# Auto PEQ - Make Noise; Traces: "+clean(traceList(r))
        +"; AnchorTrace: "+clean(r.anchorName)
        +"; Target: "+clean(r.targetName)
        +"; CoveragePct: "+juce::String(r.coveragePct,0)
        +"; MaeBeforeDb: "+juce::String(r.maeBefore,1)
        +"; MaePredictedDb: "+juce::String(r.maeAfter,1)
        +"; WorstTrace: "+clean(r.worstTraceName)
        +"; WorstMaePredictedDb: "+juce::String(r.worstTraceMaeAfter,1)
        +"; EnabledOnly: 1; SortedByHz: 1\n";
    for(size_t i=0;i<r.traceNames.size();++i)
        s+="# PerTrace: "+clean(r.traceNames[i])
          +"; CoveragePct: "+juce::String(i<r.traceCoveragePct.size()?r.traceCoveragePct[i]:0,0)
          +"; MaeBeforeDb: "+juce::String(i<r.traceMaeBefore.size()?r.traceMaeBefore[i]:0,1)
          +"; MaePredictedDb: "+juce::String(i<r.traceMaeAfter.size()?r.traceMaeAfter[i]:0,1)+"\n";
    s+="Index,FrequencyHz,GainDb,Q,Type,Enabled\n";
    for(size_t i=0;i<pts.size();++i){auto&p=pts[i];
        s+=juce::String((int)i+1)+","+juce::String(p.hz,0)+","
          +juce::String(p.gainDb,1)+","+juce::String(p.q,1)+","
          +(p.gainDb>0?"Boost":(p.gainDb<0?"Cut":"Flat"))+",1\n";}
    return s;
}
// --- Golden ---
static TFFrame synthTrace(const std::vector<std::pair<double,double>>& bumps,
                          double cohBase,double cohDipHz=-1,double offsetDb=0,
                          double cohLoHz=0,double cohHiHz=1e9){
    TFFrame f;f.valid=true;
    for(double hz=25;hz<=16000;hz*=std::pow(2.0,1.0/24.0)){
        double mag=offsetDb;
        for(auto&b:bumps){double oct=std::log2(hz/b.first);
            mag+=b.second*std::exp(-oct*oct/(2*0.35*0.35));}
        f.centerHz.push_back(hz);f.magDb.push_back(mag);f.phaseDeg.push_back(0);
        double coh=(hz>=cohLoHz&&hz<=cohHiHz)?cohBase:0.2;
        if(cohDipHz>0){double oct=std::log2(hz/cohDipHz);
            coh=cohBase-(cohBase-0.2)*std::exp(-oct*oct/(2*0.3*0.3));}
        f.coherence.push_back(clampd(coh,0,1));
    }
    return f;
}
bool stage6SelfTest(juce::String& log){
    bool ok=true;auto chk=[&](bool c,const char*name){
        log+=juce::String(c?"PASS stage6 ":"FAIL stage6 ")+name+"\n";ok=ok&&c;};
    std::vector<PeqTraceInput> traces={
        {"Vi tri 1",synthTrace({{100,7},{140,5},{1000,-5},{6000,4}},0.95)},
        {"Vi tri 2",synthTrace({{110,6},{160,4},{900,-4},{6000,3}},0.9)},
        {"Vi tri 3",synthTrace({{90,8},{1000,-6},{5000,5}},0.92)}};
    auto flat=runAutoPeq(traces,0);
    log+="GOLDEN stage6 flat points="+juce::String((int)flat.points.size())
        +" mae "+juce::String(flat.maeBefore,2)+"->"+juce::String(flat.maeAfter,2)
        +" coverage "+juce::String(flat.coveragePct,0)+"%\n";
    chk(flat.valid&&!flat.points.empty()&&flat.points.size()<=8
        &&flat.gridHz.size()==241
        &&std::abs(flat.gridHz.front()-40.0)<0.01
        &&std::abs(flat.gridHz.back()-16000.0)<1.0,
        "golden luoi 241 diem 40Hz-16kHz co diem PEQ");
    chk(flat.maeAfter<flat.maeBefore*0.7&&flat.rmsAfter<flat.rmsBefore,
        "golden MAE/RMS sau giam ro");
    bool anyCut=false,fitDomain=true;
    for(auto&p:flat.points){if(p.gainDb<-1)anyCut=true;
        if(p.hz<50||p.hz>12800||p.q<0.7||p.q>4.0
           ||p.gainDb<-9.0||p.gainDb>3.0)fitDomain=false;}
    chk(anyCut&&fitDomain&&flat.boostMaxDb<=3.51,
        "fit tam 50-12800 Q0.7-4 gain-9..+3 boost dap ung<=3.5");
    // Trace phang lech toan dai -20dB: chuan hoa Ref 1kHz -> da phang,
    // khong sinh PEQ keo ve 0dB nhu ban cu.
    {
        auto shifted=runAutoPeq({{"Lech -20",synthTrace({},0.95,-1,-20.0)}},0);
        chk(shifted.valid&&shifted.points.empty()&&shifted.maeBefore<0.2,
            "trace phang lech -20dB khong sinh PEQ (Ref 1kHz)");
        auto shifted30=runAutoPeq({{"Lech -30",synthTrace({{500,6}},0.95,-1,-30.0)}},0);
        bool relativeGraph=shifted30.valid
            &&std::abs(shifted30.anchorRefDb+30.0)<0.5;
        for(size_t i=0;i<shifted30.beforeDb.size();++i)
            if(shifted30.validBand[i])
                relativeGraph=relativeGraph
                    &&shifted30.beforeDb[i]>-12.0&&shifted30.beforeDb[i]<12.0
                    &&std::abs(shifted30.targetDb[i])<0.01;
        chk(relativeGraph,
            "trace lech -30dB before/target tuong doi quanh 0dB");
        auto shiftedBand=runAutoPeq({{"Lech -30 hep",synthTrace({{500,6}},0.95,-1,-30.0,200,8000)}},0);
        bool invalidNan=shiftedBand.valid&&shiftedBand.beforeDb.size()==241
            &&shiftedBand.afterDb.size()==241;
        for(size_t i=0;i<shiftedBand.beforeDb.size();++i){
            if(shiftedBand.validBand[i])
                invalidNan=invalidNan&&shiftedBand.beforeDb[i]>-12.0
                    &&shiftedBand.beforeDb[i]<12.0
                    &&std::isfinite(shiftedBand.afterDb[i]);
            else
                invalidNan=invalidNan&&std::isnan(shiftedBand.beforeDb[i])
                    &&std::isnan(shiftedBand.afterDb[i]);}
        chk(invalidNan,
            "trace -30dB vung invalid before/after NaN toan mang, khong vot +30dB");
    }
    // House dung cong thuc v0652 tai 25/50/100/200Hz.
    chk(std::abs(peqTargetDb(25,1)-6.0)<0.01
        &&std::abs(peqTargetDb(50,1)-4.0)<0.01
        &&std::abs(peqTargetDb(100,1)-2.0)<0.01
        &&std::abs(peqTargetDb(200,1)-0.0)<0.01
        &&peqTargetDb(1000,1)==0.0,
        "House 25/50/100/200Hz = 6/4/2/0dB");
    std::vector<PeqTraceInput> houseTr={{"House",synthTrace({{50,-1},{1000,5}},0.95)}};
    auto house=runAutoPeq(houseTr,1);
    chk(house.valid&&house.maeAfter<house.maeBefore,"golden House MAE giam");
    // Trace yeu bi loai ghi ly do, trace tot van tinh.
    {
        auto weak=synthTrace({{1000,5}},0.2);
        auto mixed=runAutoPeq({traces[0],{"Yeu",weak}},0);
        chk(mixed.valid&&mixed.traceNames.size()==1
            &&mixed.excludedTraces.size()==1
            &&mixed.excludedTraces[0].contains("Yeu"),
            "trace yeu bi loai ghi ly do, trace tot van tinh");
    }
    // Coverage 39/40: trace chi Coh cao trong dai hep quanh 1kHz.
    {
        // Dai 700-1400Hz tren luoi 241 ~ 24 diem <40 -> loai.
        auto narrow=runAutoPeq({{"Hep",synthTrace({},0.95,-1,0,700,1400)}},0);
        // Dai 200-8000Hz ~ 129 diem >=40 -> tinh duoc.
        auto wide=runAutoPeq({{"Rong",synthTrace({{500,6}},0.95,-1,0,200,8000)}},0);
        chk(!narrow.valid&&wide.valid,
            "coverage duoi 40 diem bi loai, tren 40 tinh duoc");
    }
    // Coherence thap tai dinh 300Hz: khong dat diem tai do.
    std::vector<PeqTraceInput> lowCoh={
        {"Coh thap",synthTrace({{300,9},{2000,6}},0.95,300)}};
    auto lc=runAutoPeq(lowCoh,0);
    bool noPoint300=true;
    for(auto&p:lc.points)if(p.hz>240&&p.hz<375)noPoint300=false;
    chk(lc.valid&&noPoint300,"coherence thap khong dat PEQ tai 300Hz");
    // Sua/bat-tat: tat het thi after=before; diem ngoai mien invalid.
    auto edited=flat;
    for(auto&p:edited.points)p.enabled=false;
    recomputePeqPrediction(edited,traces,0);
    chk(edited.valid&&std::abs(edited.maeAfter-edited.maeBefore)<0.01,
        "tat het diem thi du doan ve before");
    {
        auto bad=flat;bad.points={{1000,20.0,2.0,true}};
        recomputePeqPrediction(bad,traces,0);
        auto badQ=flat;badQ.points={{1000,3.0,0.1,true}};
        recomputePeqPrediction(badQ,traces,0);
        auto many=flat;many.points.assign(9,{1000,-3.0,2.0,true});
        recomputePeqPrediction(many,traces,0);
        auto boost=flat;boost.points={{1000,6.0,1.0,true}};
        recomputePeqPrediction(boost,traces,0);
        chk(!bad.valid&&!badQ.valid&&!many.valid
            &&boost.valid&&boost.boostMaxDb>3.5
            &&boost.warnings.size()>0,
            "sua tay gain/Q/so diem ngoai mien invalid, boost>3.5 canh bao");
        chk(peqResponseDb(1000,{1000,6.0,0.1,true})==0.0
            &&peqResponseDb(1000,{1000,std::numeric_limits<double>::quiet_NaN(),2.0,true})==0.0,
            "peqResponse Q ngoai mien/NaN tra 0, khong kep am tham");
    }
    // Xuat chi diem bat sap Hz kem coverage/MAE/worst/per-trace;
    // invalid khong xuat diem.
    {
        auto ex=flat;
        if(!ex.points.empty())ex.points[0].enabled=false;
        recomputePeqPrediction(ex,traces,0);
        auto csv=peqExportCsv(ex);
        int dataLines=0;
        for(auto line:juce::StringArray::fromLines(csv))
            if(line.isNotEmpty()&&!line.startsWith("#")
               &&!line.startsWith("Index"))++dataLines;
        chk(csv.contains("CoveragePct:")&&csv.contains("MaeBeforeDb:")
            &&csv.contains("WorstTrace:")&&csv.contains("# PerTrace:")
            &&csv.contains("EnabledOnly: 1")
            &&dataLines==(int)ex.points.size()-1,
            "CSV chi diem bat kem coverage/MAE/worst/per-trace");
        PeqResult badError;badError.error="x\n999,1,2,3,Boost,1;CoveragePct: 999";
        chk(!peqExportText(badError).contains("\n999,1,2,3,Boost,1")
            &&!peqExportText(badError).contains(";CoveragePct: 999"),
            "export text invalid lam sach error xuong dong/cham phay");
        chk(peqExportText(ex).contains("nhập tay")
            &&peqExportText(ex).contains("bao phủ"),
            "text nhap tay DSP kem bao phu");
        PeqResult invalid;invalid.error="ly do thu";
        invalid.points={{1000,-6.0,2.0,true}};
        chk(peqExportCsv(invalid).contains("INVALID")
            &&!peqExportCsv(invalid).contains("1000,-6")
            &&peqExportText(invalid).contains("KHÔNG HỢP LỆ"),
            "export invalid khong xuat diem");
    }
    {
        auto nanGrid=flat;
        nanGrid.traceGridDb[0][10]=std::numeric_limits<double>::quiet_NaN();
        recomputePeqPrediction(nanGrid,traces,0);
        chk(!nanGrid.valid&&nanGrid.error.isNotEmpty()
            &&!std::isfinite(nanGrid.maeBefore)
            &&!std::isfinite(nanGrid.rmsAfter)
            &&!std::isfinite(nanGrid.traceMaeAfter[0]),
            "NaN traceGrid recompute invalid, chi so NaN khong phai 0 gia");
        auto injected=flat;
        injected.traceNames[0]="X\n999,1,2,3,Boost,1";
        injected.anchorName="A;CoveragePct: 999";
        auto csv=peqExportCsv(injected);
        chk(!csv.contains("\n999,1,2,3,Boost,1")
            &&!csv.contains("A;CoveragePct: 999"),
            "CSV ten trace xuong dong/cham phay khong chen dong metadata gia");
    }
    // So truoc/sau chuan hoa 1kHz.
    {
        auto cmp=compareAutoPeq(
            {"Truoc",synthTrace({{500,8}},0.95)},
            {"Sau",synthTrace({{500,2}},0.95)},0);
        auto same=compareAutoPeq(traces[0],traces[0],0);
        chk(cmp.valid&&cmp.maeAfter<cmp.maeBefore&&cmp.coveragePct>50
            &&!same.valid,
            "so truoc/sau MAE giam, cung trace bi tu choi");
    }
    {
        auto none=runAutoPeq({},0);
        auto weakOnly=runAutoPeq({{"Yeu",synthTrace({},0.2)}},0);
        auto dup=runAutoPeq({traces[0],traces[0]},0);
        auto badMax=runAutoPeq(traces,0,0);
        auto badMax9=runAutoPeq(traces,0,9);
        chk(!none.valid&&none.afterDb.size()==241
            &&std::isnan(none.coveragePct)&&std::isnan(none.maeBefore)
            &&std::isnan(none.worstTraceMaeAfter)&&std::isnan(none.boostMaxDb)
            &&!weakOnly.valid&&weakOnly.afterDb.size()==241
            &&std::isnan(weakOnly.maeAfter)
            &&!dup.valid&&!badMax.valid&&!badMax9.valid,
            "invalid som metrics NaN/after 241, trung ten/maxPoints ngoai 1-8 tu choi");
    }
    {
        auto nanMag=synthTrace({{1000,5}},0.95);
        nanMag.magDb[10]=std::numeric_limits<double>::quiet_NaN();
        auto nanCoh=synthTrace({{1000,5}},0.95);
        nanCoh.coherence[10]=std::numeric_limits<double>::quiet_NaN();
        auto shortMag=synthTrace({{1000,5}},0.95);
        shortMag.magDb.pop_back();
        chk(!runAutoPeq({{"NaN mag",nanMag}},0).valid
            &&!runAutoPeq({{"NaN coh",nanCoh}},0).valid
            &&!runAutoPeq({{"Lech kich thuoc",shortMag}},0).valid,
            "trace NaN/Inf/lech kich thuoc bi loai");
    }
    log+=ok?"SELFTEST PASS stage6 auto-peq v0652 grid241/ref1k/coverage/house/fit/export/compare\n"
           :"SELFTEST FAIL stage6\n";
    return ok;
}
} // namespace mn
