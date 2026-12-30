#include "Stage7.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <complex>
#include <limits>
#include <string>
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
static double rearPlaneY(const SubMapConfig& cfg){
    // Mat phang sau san khau: 10 m sau sub sau nhat, it nhat y=-10.
    // Ban cu co dinh y=-10 nam giua hang End-Fired sau (y toi -30)
    // nen "sau san khau" do ngay trong mang sub.
    double minY=0;
    for(const auto& u:cfg.subs)minY=std::min(minY,u.y);
    return std::min(-10.0,minY-10.0);}
static double rearmostY(const SubMapConfig& cfg){
    double minY=1e100;
    for(const auto& u:cfg.subs)minY=std::min(minY,u.y);
    return cfg.subs.empty()?0:minY;}
static double arrayCenterX(const SubMapConfig& cfg){
    // Tam ngang cua mang: diem do sau/polar theo mang that, khong
    // co dinh x=0 (mang lech x=25 thi do sau o x=+-5 la do ben hong).
    double sum=0;
    for(const auto& u:cfg.subs)sum+=u.x;
    return cfg.subs.empty()?0:sum/(double)cfg.subs.size();}
static double arrayCenterY(const SubMapConfig& cfg){
    double sum=0;
    for(const auto& u:cfg.subs)sum+=u.y;
    return cfg.subs.empty()?0:sum/(double)cfg.subs.size();}
static double arrivalSpreadMs(const SubMapConfig& cfg){
    // Chenh thoi gian toi tam khang gia (duong di/c + delay hieu
    // dung): Arc dong pha tam khi ~0; bo cuc dinh huong co y khac.
    const double c=speedOfSound(cfg.tempC);
    const double ty=cfg.audDist+cfg.audDepth/2.0;
    double lo=1e100,hi=-1e100;
    for(const auto& u:cfg.subs){
        const double r=std::sqrt(u.x*u.x+(u.y-ty)*(u.y-ty)
                                 +(u.z-cfg.earZ)*(u.z-cfg.earZ));
        const double t=r/c*1000.0+effDelay(cfg,u);
        lo=std::min(lo,t);hi=std::max(hi,t);}
    return cfg.subs.empty()?nanValue():hi-lo;}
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
    const double freePlace=layout==4
        ?std::min(effSpacing,60.0/std::max(1,count-1)):effSpacing;
    cand.layout=layout;
    // Tu do co them sub: spacing ghi lai la khoang rai thuc dung cho
    // sub moi (count lon/spacing lon bi kep span +-30). Tu do khong
    // them sub (giu nguyen toa do) thi spacing la so nguoi dung dat
    // cho lan rai sau, khong kep thanh so khac so da nhap (16 sub
    // nhap spacing 5 bi ghi 4 du khong sub nao duoc rai lai).
    cand.spacing=layout==4?(count>(int)cand.subs.size()?freePlace:spacing)
                          :effSpacing;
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
        if(layout==4){s.x=(i-(count-1)/2.0)*freePlace;s.y=0;
            // Sub moi khong chong len sub cu/sub moi da dat (<0,25 m
            // coi nhu chong). Ban cu chi dich hang sau toi y=-30:
            // sub cu o ca vi tri rai va (x,-30) thi sub moi dung
            // trung sub cu o bien. Nay tim diem trong gan vi tri
            // rai nhat tren luoi 0,25 m (chi lui ve sau, khong tien
            // vao khang gia), trong mien x/y config.
            auto clashAt=[&](double px,double py){
                for(int j=0;j<i;++j){
                    const auto& o=cand.subs[(size_t)j];
                    const double dx=px-o.x,dy=py-o.y,dz=s.z-o.z;
                    if(dx*dx+dy*dy+dz*dz<0.0625)return true;}
                return false;};
            if(clashAt(s.x,s.y)){
                double bestX=s.x,bestY=s.y,bestCost=1e100;
                for(int iy=0;iy<=120;++iy){
                    const double py=-0.25*iy;
                    for(int ix=-120;ix<=120;++ix){
                        const double px=0.25*ix;
                        const double cost=(px-s.x)*(px-s.x)+(py-s.y)*(py-s.y);
                        if(cost>=bestCost||clashAt(px,py))continue;
                        bestCost=cost;bestX=px;bestY=py;}}
                s.x=bestX;s.y=bestY;}}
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
    // Thoi gian toi tam (tru hang so chung) cua sub i la
    // effDelay_i-a_i voi a_i=(dmax-d_i)/c, bi kep trong khoang
    // [stackDelay_i-a_i, stackDelay_i+40-a_i] khi chon hang so
    // chung K. K=min(max can duoi, min can tren) la K nho nhat dat
    // chenh toi tam nho nhat: hai khoang giao nhau thi dong pha
    // tuyet doi nhu ban cu; khong giao (stack lech 40 ms, hinh hoc
    // cuc doan) thi chenh con lai nhu ban cu nhung delay hieu dung
    // khong vuot 40 ms oan (ban cu lay K=max can duoi day sub ben
    // kia len tran 40, eff toi 40,79 ms cung mot chenh toi tam).
    double maxLower=-1e100,minUpper=1e100;
    for(size_t i=0;i<cfg.subs.size();++i){
        const double a=(dmax-d[i])/c*1000.0;
        const double st=cfg.stack[cfg.subs[i].stack==1?1:0].delayMs;
        maxLower=std::max(maxLower,st-a);
        minUpper=std::min(minUpper,st+40.0-a);}
    const double kCommon=std::min(maxLower,minUpper);
    for(size_t i=0;i<cfg.subs.size();++i)
        cfg.subs[i].delayMs=clampd((dmax-d[i])/c*1000.0+kCommon
            -cfg.stack[cfg.subs[i].stack==1?1:0].delayMs,0.0,40.0);
}
// Nguon da chuan bi mot lan cho ca luoi: bien do goc (fcGain*gain,
// he so guong) va pha goc delay khong doi theo diem do, ban cu tinh
// lai pow(10,gain/20)/fcGain/pha delay o tung diem tung sub (luoi
// bao cao 315 diem x 16 sub x hang nghin candidate optimize).
struct PreparedSource{double x,y,z,amp0,phase0;int pol;};
struct PreparedField{double k;std::vector<PreparedSource> src;};
static PreparedField prepareField(const SubMapConfig& cfg){
    const double c=speedOfSound(cfg.tempC);
    const double w=2.0*juce::MathConstants<double>::pi*cfg.freq;
    // LPF LR24 bien do dung: 1/(1+(f/fc)^4) (tai fc = 0,5 = -6 dB).
    // Ban cu 1/sqrt(1+(f/fc)^4) la Butterworth bac 2. Pha LPF van bo
    // qua trong mo hinh, report khai ro gioi han nay.
    const double fcRatio=cfg.freq/cfg.fc;
    const double fcRatio2=fcRatio*fcRatio;
    const double fcGain=1.0/(1.0+fcRatio2*fcRatio2);
    PreparedField f;f.k=w/c;f.src.reserve(cfg.subs.size()*2);
    for(auto&s:cfg.subs){
        // Tuong o y=-wallDist: sub sau tuong khong co anh guong
        // (ban cu guong sub y=-20 thanh nguon ao y=+16 giua khang
        // gia). Truc tiep van tinh, report canh bao rieng.
        const bool mirrored=cfg.wallOn&&s.y>-cfg.wallDist;
        const double amp0=fcGain*std::pow(10.0,effGain(cfg,s)/20.0);
        const double phase0=-w*effDelay(cfg,s)/1000.0;
        for(int mir=0;mir<(mirrored?2:1);++mir)
            f.src.push_back({s.x,mir?(-2*cfg.wallDist-s.y):s.y,s.z,
                             (mir?0.7:1.0)*amp0,phase0,effPol(cfg,s)});}
    return f;
}
static std::complex<double> pressurePrepared(const PreparedField& f,
                                             double x,double y,double z,
                                             double* ampSum=nullptr){
    std::complex<double> p=0; double as=0;
    for(const auto&s:f.src){
        const double r=std::max(0.3,std::sqrt((x-s.x)*(x-s.x)
            +(y-s.y)*(y-s.y)+(z-s.z)*(z-s.z)));
        const double amp=s.amp0/r;
        const double ph=-f.k*r+s.phase0;
        p+=s.pol*amp*std::complex<double>(std::cos(ph),std::sin(ph));
        as+=amp;}
    if(ampSum)*ampSum=as;
    return p;
}
static std::complex<double> pressure(const SubMapConfig& cfg,double x,double y,double z,
                                     double* ampSum=nullptr){
    return pressurePrepared(prepareField(cfg),x,y,z,ampSum);
}
static double pressureDbUnchecked(const SubMapConfig& cfg,
                                  double x,double y,double z){
    // Caller da kiem subMapConfigValid mot lan: luoi metrics/heatmap/
    // polar khong kiem lai cfg o tung diem (heatmap 250k diem,
    // optimize hang nghin luoi). Diem do noi bo deu trong mien.
    const double mag=std::abs(pressure(cfg,x,y,z));
    return std::isfinite(mag)?20.0*std::log10(std::max(1e-9,mag)):nanValue();}
double subPressureDb(const SubMapConfig& cfg,double x,double y,double z){
    // Invalid tra NaN ro rang, khong -180 dB gia tu max(1e-9,|p| NaN).
    if(!subMapConfigValid(cfg)||!finiteIn(x,-1000,1000)
       ||!finiteIn(y,-1000,1000)||!finiteIn(z,-1000,1000))
        return nanValue();
    return pressureDbUnchecked(cfg,x,y,z);}
static double medianOf(std::vector<double>& v){
    if(v.empty())return 0;
    // Trung vi dung: luoi chan diem lay trung binh hai diem giua,
    // khong lay diem tren lam lech pctWithin3/rearDb. nth_element
    // tuyen tinh thay sort toan bo (optimize cham hang nghin luoi,
    // moi luoi hai trung vi muc/ti so); thu tu v sau do khong
    // dung o dau khac, gia tri trung vi giu nguyen.
    const size_t mid=v.size()/2;
    std::nth_element(v.begin(),v.begin()+(std::ptrdiff_t)mid,v.end());
    if(v.size()%2)return v[mid];
    const double lower=*std::max_element(v.begin(),
                                         v.begin()+(std::ptrdiff_t)mid);
    return (lower+v[mid])/2.0;}
static SubMapMetrics audienceMetricsImpl(const SubMapConfig& cfg,
                                         int nx,int ny,bool extras,
                                         double* levelRatioDb=nullptr){
    if(!subMapConfigValid(cfg)||nx<1||ny<1||nx>201||ny>201)
        return invalidMetrics();
    SubMapMetrics m; std::vector<double> v,ratios;
    v.reserve((size_t)nx*(size_t)ny);
    const auto field=prepareField(cfg);
    auto dbAt=[&](double x,double y,double z){
        const double mag=std::abs(pressurePrepared(field,x,y,z));
        return std::isfinite(mag)?20.0*std::log10(std::max(1e-9,mag))
                                 :nanValue();};
    if(levelRatioDb)ratios.reserve((size_t)nx*(size_t)ny);
    for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
        double x=(nx>1?-cfg.audWidth/2+cfg.audWidth*i/(nx-1):0);
        double y=ny>1?cfg.audDist+cfg.audDepth*j/(ny-1)
                        :cfg.audDist+cfg.audDepth/2.0;
        if(levelRatioDb){
            // Ti so muc that / tong bien do tung sub (khong phu thuoc
            // khoang cach/fc/gain chung): trung vi ti so rat thap la
            // triet tieu deu khap khang gia, pct/std dep gia vi im.
            double ampSum=0;
            const double mag=std::abs(pressurePrepared(field,x,y,cfg.earZ,&ampSum));
            v.push_back(std::isfinite(mag)
                ?20.0*std::log10(std::max(1e-9,mag)):nanValue());
            ratios.push_back(ampSum>0
                ?20.0*std::log10(std::max(mag,1e-12)/ampSum):-60.0);
        }else v.push_back(dbAt(x,y,cfg.earZ));}
    if(levelRatioDb)*levelRatioDb=clampd(medianOf(ratios),-60.0,0.0);
    m.medianDb=medianOf(v);
    double mean=0; for(double d:v)mean+=d; mean/=std::max<size_t>(1,v.size());
    double var=0; int within=0;
    for(double d:v){var+=(d-mean)*(d-mean);if(std::abs(d-m.medianDb)<=3.0)++within;}
    m.stdDb=std::sqrt(var/std::max<size_t>(1,v.size()));
    m.pctWithin3=v.empty()?0:100.0*within/(double)v.size();
    // rearDb: trung binh CONG SUAT (khong trung binh dB) cua 5 diem
    // tren mat phang sau sub sau nhat (it nhat y=-10), tam ngang theo
    // tam mang (mang lech x thi do sau sau mang, khong do ben hong
    // o x=+-5), so trung vi khang gia; report khai ro diem do.
    const double rearY=rearPlaneY(cfg);
    const double rearCx=arrayCenterX(cfg);
    double rearPower=0; int rn=0;
    for(double dx=-5;dx<=5.01;dx+=2.5){
        rearPower+=std::pow(10.0,dbAt(rearCx+dx,rearY,cfg.earZ)/10.0);++rn;}
    m.rearDb=10.0*std::log10(rearPower/std::max(1,rn))-m.medianDb;
    if(extras){
        double as=0; auto p=pressurePrepared(field,0,cfg.audDist+cfg.audDepth/2,cfg.earZ,&as);
        m.micDb=dbAt(cfg.micX,cfg.audDist,cfg.earZ);
        m.coherenceCenter=as>0?std::abs(p)/as:0;}
    return m;
}
SubMapMetrics subAudienceMetrics(const SubMapConfig& cfg,int nx,int ny){
    return audienceMetricsImpl(cfg,nx,ny,true);
}
std::vector<double> subHeatmap(const SubMapConfig& cfg,int nx,int ny,
                               double& x0,double& x1,double& y0,double& y1){
    if(!subMapConfigValid(cfg)||nx<1||ny<1||nx>401||ny>401
       ||(long long)nx*(long long)ny>250000){
        x0=x1=y0=y1=nanValue();return {};}
    // Bien bao phu khang gia + sub + mat phang sau: ban cu x +-15/
    // y>=-12 cat khang gia rong 80 m va sub x=+-30/y=-30 ra ngoai
    // khung (marker/khung khang gia UI ve ngoai heatmap). Mac dinh
    // khang gia 20 m/sub trong +-10 giu nguyen x +-15, y0=-12.
    // Bien x bat doi xung theo phia can mo rong: mang lech x=25..27
    // ban cu mo +-32, nua khung trong rong giam do phan giai phia
    // mang/khang gia. Mac dinh can giua giu nguyen x +-15.
    x0=std::min(-15.0,-cfg.audWidth/2.0-5.0);
    x1=std::max(15.0,cfg.audWidth/2.0+5.0);
    double minY=-2.0,maxY=0.0;
    for(const auto& u:cfg.subs){
        x0=std::min(x0,u.x-5.0);
        x1=std::max(x1,u.x+5.0);
        minY=std::min(minY,u.y);
        maxY=std::max(maxY,u.y);}
    y0=std::min(-12.0,std::min(minY-5.0,rearPlaneY(cfg)-2.0));
    // Sub keo ve phia khang gia (y toi 30, Tu do) cung phai trong
    // khung: ban cu y1 chi theo khang gia cat sub truoc ra ngoai.
    y1=std::max(cfg.audDist+cfg.audDepth+5,maxY+5.0);
    std::vector<double> g((size_t)nx*ny);
    const auto field=prepareField(cfg);
    for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
        // Luoi 1 cot/1 hang lay tam vung, khong lay mep trai/duoi.
        const double mag=std::abs(pressurePrepared(field,
            nx>1?x0+(x1-x0)*i/(nx-1):(x0+x1)/2.0,
            ny>1?y0+(y1-y0)*j/(ny-1):(y0+y1)/2.0,cfg.earZ));
        g[(size_t)j*nx+i]=std::isfinite(mag)
            ?20.0*std::log10(std::max(1e-9,mag)):nanValue();}
    return g;
}
std::vector<double> subPolarDb(const SubMapConfig& cfg){
    if(!subMapConfigValid(cfg))return {};
    // Tam polar = tam mang, ban kinh 15 m: mang lech/sau khong do
    // vong tron quanh goc toa do nam ngoai mang.
    const double cx=arrayCenterX(cfg),cy=arrayCenterY(cfg);
    std::vector<double> v;
    // Ti so bien do tho, kep +-60 dB: huong truoc triet tieu thi
    // hieu dB qua san -180 cua pressureDb cho so +160 gia, con moi
    // huong cung triet tieu (hai sub chong nhau dao cuc) ban cu cho
    // 0 dB moi huong nhu vong tron cuc dai du khong co tieng.
    const auto field=prepareField(cfg);
    const double frontAmp=std::abs(pressurePrepared(field,cx,cy+15,cfg.earZ));
    for(int i=0;i<72;++i){
        double a=i*5.0*juce::MathConstants<double>::pi/180.0;
        const double amp=std::abs(pressurePrepared(field,cx+15*std::sin(a),
                                  cy+15*std::cos(a),cfg.earZ));
        v.push_back(frontAmp<=1e-12?(amp<=1e-12?-60.0:60.0)
            :clampd(20.0*std::log10(std::max(amp,1e-12)/frontAmp),
                    -60.0,60.0));}
    return v;
}
static double scoreMetrics(const SubMapMetrics& m,int objective){
    if(objective==1)return -m.rearDb+0.5*m.pctWithin3-m.stdDb;
    if(objective==2)return m.pctWithin3-2*m.stdDb-0.8*std::max(0.0,m.rearDb+6.0);
    return m.pctWithin3-2*m.stdDb;
}
struct ScoreParts{double base,total,ratio;};
static ScoreParts scoreParts(const SubMapConfig& cfg,int objective,
                             int nx,int ny){
    // Score chi can pct/std/rear + ti so muc: bo mic/coherence tam
    // moi candidate. Phat ti so muc trung vi duoi -6 dB (2 diem moi
    // dB): ban cu chi cham pct/std/rear nen triet tieu deu khap
    // khang gia (pct 100, std 0, trung vi -180) la diem toi da,
    // optimize giu nguyen cap sub dao cuc chong nhau va co ca keo
    // delay sai lam trung vi tut 28 dB de pct dep hon.
    double ratioDb=0;
    const auto m=audienceMetricsImpl(cfg,nx,ny,false,&ratioDb);
    const double base=scoreMetrics(m,objective);
    return {base,base+2.0*std::min(0.0,ratioDb+6.0),ratioDb};
}
static double score(const SubMapConfig& cfg,int objective){
    return scoreParts(cfg,objective,15,11).total;
}
// Cache cham diem optimize: vi tri sub/tan so/vung khang gia
// khong doi trong mot luot optimize, chi delay/gain/cuc tung
// sub doi. Ban cu tinh lai sqrt/cos/sin hinh hoc o tung diem
// tung sub cho hang nghin candidate (16 sub ~1,6 s tren UI
// thread vong M). Cache r^-1 va cos/sin pha hinh hoc -k*r
// tung diem/nguon mot lan; moi candidate chi cos/sin pha
// delay tung sub roi nhan phuc. Metrics bao cao cuoi van
// tinh bang duong thuong subAudienceMetrics.
struct CachedSource{double factor,cosGeo,sinGeo;int sub;};
struct ScoreGridCache{
    std::vector<std::vector<CachedSource>> points,rear;};
static ScoreGridCache buildScoreGridCache(const SubMapConfig& cfg,
                                          int nx,int ny){
    const double c=speedOfSound(cfg.tempC);
    const double w=2.0*juce::MathConstants<double>::pi*cfg.freq;
    const double k=w/c;
    const double fcRatio=cfg.freq/cfg.fc;
    const double fcRatio2=fcRatio*fcRatio;
    const double fcGain=1.0/(1.0+fcRatio2*fcRatio2);
    struct SrcPos{double x,y,z,factor;int sub;};
    std::vector<SrcPos> srcs;
    for(size_t i=0;i<cfg.subs.size();++i){
        const auto& u=cfg.subs[i];
        const bool mirrored=cfg.wallOn&&u.y>-cfg.wallDist;
        for(int mir=0;mir<(mirrored?2:1);++mir)
            srcs.push_back({u.x,mir?(-2*cfg.wallDist-u.y):u.y,u.z,
                            (mir?0.7:1.0)*fcGain,(int)i});}
    auto buildPoint=[&](double x,double y,double z){
        std::vector<CachedSource> pt;pt.reserve(srcs.size());
        for(const auto& sp:srcs){
            const double r=std::max(0.3,std::sqrt((x-sp.x)*(x-sp.x)
                +(y-sp.y)*(y-sp.y)+(z-sp.z)*(z-sp.z)));
            const double geo=-k*r;
            pt.push_back({sp.factor/r,std::cos(geo),std::sin(geo),
                          sp.sub});}
        return pt;};
    ScoreGridCache cache;
    cache.points.reserve((size_t)nx*(size_t)ny);
    for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
        const double x=nx>1?-cfg.audWidth/2+cfg.audWidth*i/(nx-1):0;
        const double y=ny>1?cfg.audDist+cfg.audDepth*j/(ny-1)
                           :cfg.audDist+cfg.audDepth/2.0;
        cache.points.push_back(buildPoint(x,y,cfg.earZ));}
    const double rearY=rearPlaneY(cfg),rearCx=arrayCenterX(cfg);
    for(double dx=-5;dx<=5.01;dx+=2.5)
        cache.rear.push_back(buildPoint(rearCx+dx,rearY,cfg.earZ));
    return cache;
}
static ScoreParts scorePartsCached(const SubMapConfig& cfg,int objective,
                                   const ScoreGridCache& cache){
    const double w=2.0*juce::MathConstants<double>::pi*cfg.freq;
    struct SubState{double amp,cosD,sinD;int pol;};
    std::vector<SubState> st;st.reserve(cfg.subs.size());
    for(const auto& u:cfg.subs){
        const double ph=-w*effDelay(cfg,u)/1000.0;
        st.push_back({std::pow(10.0,effGain(cfg,u)/20.0),
                      std::cos(ph),std::sin(ph),effPol(cfg,u)});}
    auto pointDb=[&](const std::vector<CachedSource>& pt,
                     double* ratioDb){
        double re=0,im=0,ampSum=0;
        for(const auto& src:pt){
            const auto& u=st[(size_t)src.sub];
            const double amp=src.factor*u.amp;
            const double cosPh=src.cosGeo*u.cosD-src.sinGeo*u.sinD;
            const double sinPh=src.sinGeo*u.cosD+src.cosGeo*u.sinD;
            re+=u.pol*amp*cosPh;im+=u.pol*amp*sinPh;ampSum+=amp;}
        const double mag=std::sqrt(re*re+im*im);
        if(ratioDb)*ratioDb=ampSum>0
            ?20.0*std::log10(std::max(mag,1e-12)/ampSum):-60.0;
        return std::isfinite(mag)
            ?20.0*std::log10(std::max(1e-9,mag)):nanValue();};
    std::vector<double> v,ratios;
    v.reserve(cache.points.size());ratios.reserve(cache.points.size());
    for(const auto& pt:cache.points){
        double ratioDb=-60.0;
        v.push_back(pointDb(pt,&ratioDb));ratios.push_back(ratioDb);}
    const double levelRatioDb=clampd(medianOf(ratios),-60.0,0.0);
    SubMapMetrics m;
    m.medianDb=medianOf(v);
    double mean=0;for(double d:v)mean+=d;
    mean/=std::max<size_t>(1,v.size());
    double var=0;int within=0;
    for(double d:v){var+=(d-mean)*(d-mean);
        if(std::abs(d-m.medianDb)<=3.0)++within;}
    m.stdDb=std::sqrt(var/std::max<size_t>(1,v.size()));
    m.pctWithin3=v.empty()?0:100.0*within/(double)v.size();
    double rearPower=0;
    for(const auto& pt:cache.rear)
        rearPower+=std::pow(10.0,pointDb(pt,nullptr)/10.0);
    m.rearDb=10.0*std::log10(rearPower
        /std::max<size_t>(1,cache.rear.size()))-m.medianDb;
    const double base=scoreMetrics(m,objective);
    return {base,base+2.0*std::min(0.0,levelRatioDb+6.0),
            levelRatioDb};
}
SubMapMetrics optimizeSubMap(SubMapConfig& cfg,int objective){
    // Objective la/cfg hong: giu nguyen cfg, metrics NaN, khong roi ve
    // mac dinh im lang. Score luoi 15x11, metrics bao cao 21x15: "khong
    // lam xau" chi dung tren luoi score, stack khong duoc toi uu.
    if(objective<0||objective>2||!subMapConfigValid(cfg))
        return invalidMetrics();
    // Giu ban tot nhat tren LUOI BAO CAO 21x15 gap trong qua trinh
    // (ke ca ban dau): ban cu chi hoan nguyen ban dau khi ket qua
    // cuoi xau hon, bo mat buoc trung gian da cai thien bao cao.
    // De xuat nhap DSP phai trong mien hieu dung: kep delay/gain
    // tung sub vao mien sub+stack ngay tu dau (ban cu chi giam dan
    // khi score cai thien, ket qua con eff gain 8,5 dB/delay 60 ms
    // ngoai mien DSP). Moc "khong lam xau" tinh tu ban da kep nay.
    for(auto&s:cfg.subs){
        const auto& st=cfg.stack[s.stack==1?1:0];
        s.delayMs=clampd(s.delayMs,0.0,std::max(0.0,40.0-st.delayMs));
        s.gainDb=clampd(s.gainDb,std::max(-12.0,-12.0-st.gainDb),
                        std::min(6.0,6.0-st.gainDb));}
    const auto reportCache=buildScoreGridCache(cfg,21,15);
    const auto coarseCache=buildScoreGridCache(cfg,15,11);
    SubMapConfig bestReportCfg=cfg;
    const auto initialReport=scorePartsCached(cfg,objective,reportCache);
    double bestReport=initialReport.total;
    const double initialReportBase=initialReport.base;
    const double initialReportRatio=initialReport.ratio;
    double best=scorePartsCached(cfg,objective,coarseCache).total;
    const double dSteps[]={2.0,1.0,0.5,0.25,0.125};
    // Ha toa do delay/gain + dao cuc tung sub. Tach lambda de sau
    // khi dao cuc mot CAP (duoi) con chay lai buoc nho tinh chinh:
    // dao cuc tung sub mot khong qua duoc diem yen ma chi dao ca
    // cap moi cai thien (probe ngau nhien vong J: sau optimize van
    // con cap dao cuc cai thien diem bao cao toi ~3 diem).
    auto coordinateDescent=[&](const double* steps,int nSteps){
    for(int si=0;si<nSteps;++si){const double step=steps[si];
        bool improved=true; int guard=0;
        while(improved&&guard++<4){
            improved=false;
            for(auto&s:cfg.subs){
                for(int var=0;var<3;++var)for(int dir=-1;dir<=1;dir+=2){
                    if(var==2&&dir>0)continue; // dao cuc chi thu 1 lan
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
                    if(var<2&&std::abs(nv-old)<1e-9)continue;
                    // var=2: thu dao cuc tung sub (sub dao cuc sai
                    // khong sua duoc bang delay/gain); stack giu nguyen.
                    if(var==0)s.delayMs=nv;
                    else if(var==1)s.gainDb=nv;
                    else s.polarity=-s.polarity;
                    double sc=scorePartsCached(cfg,objective,coarseCache).total;
                    // Dao cuc: chap nhan ca khi luoi tho khong cai
                    // thien nhung luoi bao cao 21x15 cai thien (hai
                    // luoi lech nhau thi ban cu bo buoc dung tren
                    // bao cao). Giu best luoi tho khong ha xuong de
                    // lat nguoc lai khong thanh "cai thien" vong lap.
                    const bool coarseBetter=sc>best+1e-6;
                    double rep=-1e100,repBase=-1e100,repRatio=-60.0;
                    if(coarseBetter||var==2){
                        const auto parts=scorePartsCached(cfg,objective,reportCache);
                        rep=parts.total;repBase=parts.base;
                        repRatio=parts.ratio;}
                    if(coarseBetter||rep>bestReport+1e-6){
                        if(coarseBetter)best=sc;
                        improved=true;
                        // Snapshot ban tot nhat phai giu diem goc
                        // pct/std/rear tren luoi bao cao khong te hon
                        // ban dau da kep qua muc ti so muc cai thien:
                        // triet tieu deu co diem goc toi da (pct 100,
                        // std 0) nen cam tuyet doi se khoa luon ban
                        // im lang, con danh doi lon hon cai thien muc
                        // thi khong duoc hy sinh muc tieu da chon.
                        if(rep>bestReport+1e-6
                           &&repBase>=initialReportBase
                               -std::max(0.0,repRatio-initialReportRatio)
                               -1e-6){
                            bestReport=rep;bestReportCfg=cfg;}
                        // Huong nguoc lai chi quay ve cfg truoc buoc
                        // nay (score thap hon best) nen khong thu nua.
                        break;}
                    else if(var==0)s.delayMs=old;
                    else if(var==1)s.gainDb=old;
                    else s.polarity=-s.polarity;
                }
            }
        }
    }
    };
    // Tinh chinh delay/gain tung sub truc tiep tren luoi bao cao
    // 21x15: ha toa do o tren chi nhan buoc delay/gain khi luoi tho
    // 15x11 cai thien (chi dao cuc moi xet luoi bao cao), nen buoc
    // dung tren bao cao ma luoi tho khong thay bi bo. Probe ngau
    // nhien xac dinh 120 cau hinh sau optimize vong K: 41 cau hinh
    // con cap delay dong thoi cai thien diem bao cao >0,9 (toi da
    // 5,47), phan lon do buoc delay/gain don tren bao cao bi bo.
    // Chi nhan buoc khi diem tong bao cao cai thien that va diem
    // goc pct/std/rear van trong guard ti so muc nhu snapshot;
    // snapshot tot nhat chi tien len, khong bao gio lui so voi
    // ket qua vong K truoc luot nay. Buoc delay nho nhat 0,0625 ms
    // (gain 0,03125 dB) de qua diem yen buoc 0,125 ms con lai.
    auto refineReport=[&](const double* steps,int nSteps){
        const auto cur0=scorePartsCached(cfg,objective,reportCache);
        if(cur0.total<bestReport-1e-6
           ||cur0.base<initialReportBase
               -std::max(0.0,cur0.ratio-initialReportRatio)-1e-6)
            cfg=bestReportCfg;
        double curTotal=scorePartsCached(cfg,objective,reportCache).total;
        for(int si=0;si<nSteps;++si){const double step=steps[si];
            bool improved=true;int guard=0;
            while(improved&&guard++<2){
                improved=false;
                for(auto&s:cfg.subs){
                    const auto& st=cfg.stack[s.stack==1?1:0];
                    for(int var=0;var<2;++var)
                     for(int dir=-1;dir<=1;dir+=2){
                        const double old=var==0?s.delayMs:s.gainDb;
                        const double nv=var==0
                            ?clampd(old+dir*step,0.0,
                                    std::max(0.0,40.0-st.delayMs))
                            :clampd(old+dir*step*0.5,
                                    std::max(-12.0,-12.0-st.gainDb),
                                    std::min(6.0,6.0-st.gainDb));
                        if(std::abs(nv-old)<1e-9)continue;
                        if(var==0)s.delayMs=nv;else s.gainDb=nv;
                        const auto parts=scorePartsCached(cfg,objective,reportCache);
                        if(parts.total>curTotal+1e-6
                           &&parts.base>=initialReportBase
                               -std::max(0.0,parts.ratio
                                             -initialReportRatio)-1e-6){
                            curTotal=parts.total;improved=true;
                            if(parts.total>bestReport+1e-6){
                                bestReport=parts.total;
                                bestReportCfg=cfg;}}
                        else if(var==0)s.delayMs=old;
                        else s.gainDb=old;
                    }
                }
            }
        }
        best=scorePartsCached(cfg,objective,coarseCache).total;
    };
    // Dao cuc tung cap tren luoi bao cao 21x15: chi nhan cap tot
    // nhat khi diem tong cai thien va diem goc pct/std/rear van
    // trong guard ti so muc nhu snapshot. 16 sub = 120 cap/luot,
    // moi luot ~0,04-0,07 s O2 may Make; khong cap nao cai thien
    // thi dung ngay sau luot dau.
    const double refineSteps[]={0.25,0.125};
    auto pairPolarityRounds=[&](int maxRounds){
    bool anyPair=false;
    for(int pairRound=0;pairRound<maxRounds;++pairRound){
        const auto cur0=scorePartsCached(cfg,objective,reportCache);
        if(cur0.total<bestReport-1e-6
           ||cur0.base<initialReportBase
               -std::max(0.0,cur0.ratio-initialReportRatio)-1e-6)
            cfg=bestReportCfg;
        const auto cur=scorePartsCached(cfg,objective,reportCache);
        SubMapConfig bestPairCfg=cfg;double bestPair=cur.total;
        for(size_t i=0;i<cfg.subs.size();++i)
            for(size_t j=i+1;j<cfg.subs.size();++j){
                SubMapConfig cand=cfg;
                cand.subs[i].polarity=-cand.subs[i].polarity;
                cand.subs[j].polarity=-cand.subs[j].polarity;
                const auto parts=scorePartsCached(cand,objective,reportCache);
                if(parts.total>bestPair+1e-6
                   &&parts.base>=initialReportBase
                       -std::max(0.0,parts.ratio-initialReportRatio)
                       -1e-6){
                    bestPair=parts.total;bestPairCfg=cand;}}
        if(bestPair<=cur.total+1e-6)break;
        anyPair=true;
        cfg=bestPairCfg;bestReport=bestPair;bestReportCfg=cfg;
        best=scorePartsCached(cfg,objective,coarseCache).total;
        coordinateDescent(refineSteps,2);}
    return anyPair;
    };
    // Buoc delay/gain DONG THOI hai sub tren luoi bao cao: tinh
    // chinh tung sub (refineReport) dung o diem yen ma chi doi ca
    // cap moi qua duoc. Probe xac dinh seed 12345/120 cau hinh sau
    // optimize vong L con 1 cau hinh cap delay dong thoi cai thien
    // diem tong bao cao 8,41 (hai sub cung giam delay 0,25 ms),
    // cap gain toi da 0,55. Quet moi cap/var/buoc 0,25 ms (gain
    // 0,125 dB)/4 to hop huong, nhan ngay buoc cap cai thien diem
    // tong va diem goc trong guard ti so muc nhu snapshot (quet
    // tuan tu nhu refineReport, khong quet lai tu dau sau moi buoc
    // nhan); toi da 2 luot quet, khong cai thien thi dung sau luot
    // dau. 16 sub = 120 cap x 2 var x 4 huong = 960 luoi bao cao/
    // luot quet; quet ca buoc 0,5/0,125 hoac nhan buoc tot nhat
    // roi quet lai day optimize 16 sub len 2,3-4,2 s tren UI
    // thread nen chi giu buoc 0,25 ms quet tuan tu.
    auto pairMoveRounds=[&](int maxPasses,double pairStep=0.25){
    bool anyMove=false;
    for(int pass=0;pass<maxPasses;++pass){
        const auto cur0=scorePartsCached(cfg,objective,reportCache);
        if(cur0.total<bestReport-1e-6
           ||cur0.base<initialReportBase
               -std::max(0.0,cur0.ratio-initialReportRatio)-1e-6)
            cfg=bestReportCfg;
        double curTotal=scorePartsCached(cfg,objective,reportCache).total;
        bool passMove=false;
        const int n=(int)cfg.subs.size();
        for(int var=0;var<2;++var)
         for(int i=0;i<n;++i)for(int j=i+1;j<n;++j){
            auto& a=cfg.subs[(size_t)i];auto& b=cfg.subs[(size_t)j];
            const auto& stA=cfg.stack[a.stack==1?1:0];
            const auto& stB=cfg.stack[b.stack==1?1:0];
            for(int di=-1;di<=1;di+=2)for(int dj=-1;dj<=1;dj+=2){
                const double oldA=var==0?a.delayMs:a.gainDb;
                const double oldB=var==0?b.delayMs:b.gainDb;
                const double nvA=var==0
                    ?clampd(oldA+di*pairStep,0.0,
                            std::max(0.0,40.0-stA.delayMs))
                    :clampd(oldA+di*pairStep*0.5,
                            std::max(-12.0,-12.0-stA.gainDb),
                            std::min(6.0,6.0-stA.gainDb));
                const double nvB=var==0
                    ?clampd(oldB+dj*pairStep,0.0,
                            std::max(0.0,40.0-stB.delayMs))
                    :clampd(oldB+dj*pairStep*0.5,
                            std::max(-12.0,-12.0-stB.gainDb),
                            std::min(6.0,6.0-stB.gainDb));
                if(std::abs(nvA-oldA)<1e-9&&std::abs(nvB-oldB)<1e-9)
                    continue;
                if(var==0){a.delayMs=nvA;b.delayMs=nvB;}
                else{a.gainDb=nvA;b.gainDb=nvB;}
                const auto parts=scorePartsCached(cfg,objective,reportCache);
                if(parts.total>curTotal+1e-6
                   &&parts.base>=initialReportBase
                       -std::max(0.0,parts.ratio-initialReportRatio)
                       -1e-6){
                    curTotal=parts.total;passMove=true;anyMove=true;
                    if(parts.total>bestReport+1e-6){
                        bestReport=parts.total;bestReportCfg=cfg;}}
                else if(var==0){a.delayMs=oldA;b.delayMs=oldB;}
                else{a.gainDb=oldA;b.gainDb=oldB;}
            }
          }
        if(!passMove)break;
        best=scorePartsCached(cfg,objective,coarseCache).total;}
    return anyMove;
    };
    // Buoc delay DONG THOI BA sub tren luoi bao cao: probe xac
    // dinh seed 12345/60 cau hinh sau optimize vong N, buoc cap
    // 0,5/0,125 ms con toi da 0,31/0,46 nhung buoc ba sub delay
    // 0,25 ms con 5/60 cau hinh cai thien tren 0,3, toi da 0,60
    // (buoc ba sub gain khong vuot buoc ba sub delay o cau hinh
    // nao). Chi quet delay, mot luot duy nhat, nhan bo ba tot
    // nhat (16 sub = 560 bo ba x 8 to hop huong = 4480 luoi bao
    // cao, do O2 may Make ~0,27 s khi co tuong guong), cung
    // guard/snapshot nhu buoc cap; khong quet lai sau khi nhan.
    auto tripleDelayRound=[&](){
        const auto cur0=scorePartsCached(cfg,objective,reportCache);
        if(cur0.total<bestReport-1e-6
           ||cur0.base<initialReportBase
               -std::max(0.0,cur0.ratio-initialReportRatio)-1e-6)
            cfg=bestReportCfg;
        const double curTotal=scorePartsCached(cfg,objective,reportCache).total;
        SubMapConfig bestTripleCfg=cfg;double bestTriple=curTotal;
        const int n=(int)cfg.subs.size();
        for(int i=0;i<n;++i)for(int j=i+1;j<n;++j)
         for(int k=j+1;k<n;++k)for(int mask=0;mask<8;++mask){
            SubMapConfig cand=cfg;const int idx[3]={i,j,k};
            for(int t=0;t<3;++t){
                auto& u=cand.subs[(size_t)idx[t]];
                const auto& st=cand.stack[u.stack==1?1:0];
                u.delayMs=clampd(u.delayMs+((mask>>t)&1?0.25:-0.25),
                                 0.0,std::max(0.0,40.0-st.delayMs));}
            const auto parts=scorePartsCached(cand,objective,reportCache);
            if(parts.total>bestTriple+1e-6
               &&parts.base>=initialReportBase
                   -std::max(0.0,parts.ratio-initialReportRatio)-1e-6){
                bestTriple=parts.total;bestTripleCfg=cand;}}
        if(bestTriple<=curTotal+1e-6)return false;
        cfg=bestTripleCfg;bestReport=bestTriple;bestReportCfg=cfg;
        best=scorePartsCached(cfg,objective,coarseCache).total;
        return true;
    };
    coordinateDescent(dSteps,5);
    pairPolarityRounds(3);
    // Sau ket qua vong K moi tinh chinh bao cao, roi thu dao cuc
    // cap lai tren diem yen moi va tinh chinh buoc nho lan cuoi:
    // snapshot tot nhat giu diem bao cao khong lui o moi luot.
    const double reportSteps[]={2.0,1.0,0.5,0.25,0.125,0.0625};
    refineReport(reportSteps,6);
    // Chi tinh chinh buoc nho lan cuoi khi luot dao cuc cap thu
    // hai that su nhan cap; khong nhan cap thi luot tinh chinh
    // day du o tren da xet cac buoc nho nay tren cung cfg.
    const double reportSmallSteps[]={0.5,0.25,0.125,0.0625};
    if(pairPolarityRounds(2))
        refineReport(reportSmallSteps,4);
    // Buoc cap delay/gain dong thoi tren diem yen cuoi, roi tinh
    // chinh buoc nho + thu dao cuc cap mot luot nua khi buoc cap
    // that su duoc nhan (diem yen moi co the mo buoc dao cuc cap).
    if(pairMoveRounds(2)){
        refineReport(reportSmallSteps,4);
        if(pairPolarityRounds(1))
            refineReport(reportSmallSteps,4);
        // Tinh chinh don sau buoc cap co the mo diem yen cap moi:
        // mot luot quet cap nua roi tinh chinh cuoi, van gioi han
        // tong so luot quet cap de khong phinh thoi gian UI.
        if(pairMoveRounds(1))
            refineReport(reportSmallSteps,4);}
    // Buoc cap 0,5 ms mot luot quet cuoi: probe xac dinh seed
    // 12345/60 cau hinh sau optimize vong M con 1 cau hinh cap
    // delay/gain cung buoc 0,5 ms cai thien diem tong bao cao
    // 1,82 (buoc 0,25 ms dau tien xau di nen hai luot 0,25 ms
    // lien tiep khong qua duoc thung lung nay). Chi mot luot
    // quet tuan tu nhu buoc 0,25 (16 sub ~960 luoi bao cao),
    // cung guard/snapshot; nhan duoc thi tinh chinh buoc nho,
    // thu dao cuc cap va buoc cap 0,25 mot luot nua tren diem
    // yen moi, tat ca co gioi han de khong phinh thoi gian UI.
    if(pairMoveRounds(1,0.5)){
        refineReport(reportSmallSteps,4);
        if(pairPolarityRounds(1))
            refineReport(reportSmallSteps,4);
        if(pairMoveRounds(1))
            refineReport(reportSmallSteps,4);}
    // Buoc ba sub delay mot luot cuoi tren diem yen sau buoc cap
    // 0,5 ms; nhan duoc thi tinh chinh buoc nho va mot luot buoc
    // cap 0,25 ms tren diem yen moi, tat ca co gioi han.
    // Vong P: probe xac dinh seed 12345/60 cau hinh sau optimize
    // vong O, buoc ba sub thu hai con cai thien toi da 0,66
    // (2/60 tren 0,3) tren diem yen moi sau bo ba dau; them
    // dung mot luot quet ba sub thu hai khi luot dau duoc nhan
    // (luot dau khong nhan thi cfg khong doi, quet lai vo ich),
    // nhan duoc thi tinh chinh/buoc cap mot luot nua. Toi da 2
    // luot quet ba sub, khong lap vo han; 16 sub moi luot them
    // 4480 luoi bao cao chi khi luot dau da nhan.
    if(tripleDelayRound()){
        refineReport(reportSmallSteps,4);
        if(pairMoveRounds(1))
            refineReport(reportSmallSteps,4);
        if(tripleDelayRound()){
            refineReport(reportSmallSteps,4);
            if(pairMoveRounds(1))
                refineReport(reportSmallSteps,4);
            // Vong Q: diem yen bo ba thu ba con toi da ~0,28
            // tren probe vong P; them dung mot luot quet ba
            // sub thu ba khi luot thu hai duoc nhan, cung
            // guard/snapshot/kep hieu dung, toi da 3 luot.
            if(tripleDelayRound()){
                refineReport(reportSmallSteps,4);
                if(pairMoveRounds(1))
                    refineReport(reportSmallSteps,4);}}}
    // Ket qua cuoi tren luoi bao cao xau hon ban tot nhat da gap
    // (toi uu theo luoi tho 15x11) thi tra ban tot nhat do, khong
    // giao metrics bao cao te hon ban dau.
    const auto finalReport=scorePartsCached(cfg,objective,reportCache);
    if(finalReport.total<bestReport-1e-6
       ||finalReport.base<initialReportBase
           -std::max(0.0,finalReport.ratio-initialReportRatio)-1e-6)
        cfg=bestReportCfg;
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
// Preset sua tay/dan tu tai lieu/web: dau tru Unicode U+2212,
// gach noi U+2010..U+2015, khoang trang Unicode (NBSP/ogham/
// en-em/thin/narrow/medium/ideographic) va ky tu format vo hinh/
// variation selector cung mien AudioTypes/Menu/Capture vong O truoc day
// lam parse tu choi ca file du so dung. Chuan hoa ve ASCII/bo
// format truoc khi tach dong; UTF-8 hong/NUL/ky tu la khac giu
// nguyen de cac kiem tra duoi tu choi ro, khong nap so gia.
static bool normalizePresetText(juce::String& body){
    const char* raw=body.toRawUTF8();
    std::string out;out.reserve(body.length()>0?(size_t)body.length():0);
    for(size_t i=0;raw[i];){
        const auto c0=(unsigned char)raw[i];
        unsigned cp=0;size_t len=0;
        if(c0<0x80){cp=c0;len=1;}
        else if((c0&0xE0)==0xC0){cp=c0&0x1F;len=2;}
        else if((c0&0xF0)==0xE0){cp=c0&0x0F;len=3;}
        else if(c0>=0xF0&&c0<=0xF4){cp=c0&0x07;len=4;}
        else return false;
        for(size_t k=1;k<len;++k){
            const auto ck=(unsigned char)raw[i+k];
            if((ck&0xC0)!=0x80)return false;
            cp=(cp<<6)|(ck&0x3F);}
        if(cp==0||(len==2&&cp<0x80)||(len==3&&cp<0x800)
           ||(len==4&&cp<0x10000))return false;
        i+=len;
        // Vong R (dong bo AudioTypes/Stage5/Config R): surrogate
        // le dang CESU (ED A0..ED BF) va cp qua U+10FFFF dang
        // F4 90.. khong mang nghia trong preset khoa/so ASCII,
        // bo nhu format vo hinh thay vi chan ca file; UTF-8 hong
        // that (byte dau F5..FF/thieu byte tiep/overlong/NUL)
        // van bi tu choi o tren. Hangul ED 80..ED 9F la
        // U+D000..U+D7FF hop le, giu nguyen de parse tu choi ro.
        if((cp>=0xD800&&cp<=0xDFFF)||cp>0x10FFFF)continue;
        // Chu/so/dau fullwidth U+FF01..U+FF5E dan tu web/tai
        // lieu (khoa/so/dau =/dau phay/dau tru fullwidth) chuan
        // hoa ve ASCII tuong ung truoc khi tach dong/khoa.
        if(cp>=0xFF01&&cp<=0xFF5E){out+=(char)(cp-0xFEE0);continue;}
        if(cp==0x2212||(cp>=0x2010&&cp<=0x2015)){out+='-';continue;}
        if(cp==0x00A0||cp==0x1680||(cp>=0x2000&&cp<=0x200A)
           ||cp==0x202F||cp==0x205F||cp==0x3000){out+=' ';continue;}
        // Tach dong/doan U+2028/U+2029 (dan tu web/tai lieu,
        // cung Stage5/Capture vong Q): thanh xuong dong that
        // truoc khi tach dong, khong gop hai khoa vao mot dong
        // lam parse tu choi ca file.
        if(cp==0x2028||cp==0x2029){out+='\n';continue;}
        // Dau to hop (cung mien isCombiningMarkChar AudioTypes
        // vong P): preset chi co khoa/so ASCII, dau to hop mo
        // coi sau khoang trang/dau =/so hay sau khoa deu khong
        // mang nghia, bo nhu format vo hinh; khoa la/rac that
        // van bi tu choi o parse duoi.
        if((cp>=0x0300&&cp<=0x036F)||(cp>=0x0483&&cp<=0x0489)
           // Vong R: dau Hebrew/Arabic/Indic/Tibetan/kana cung
           // mien isCombiningMark Config R, bo nhu dau Latin.
           // Vong S: dau accent Hebrew U+0591..U+05AF + Arabic
           // U+0610..U+061A (no vong R, dong bo Config S).
           // Vong T: dau Arabic Extended-B U+0898..U+089F,
           // Extended-A U+08CA..U+08E1/U+08E3..U+08FF (U+08E2
           // format Cf da bo rieng o duoi) + Indic stress
           // Devanagari U+0951..U+0954/Bengali U+09FE/Gurmukhi
           // U+0A51/Oriya U+0B55/Vedic U+1CD0..U+1CD2/
           // U+1CD4..U+1CE0/U+1CE2..U+1CE8/U+1CED/U+1CF4/
           // U+1CF8..U+1CF9 (tru U+1CE1 Mc) + Devanagari Ext
           // U+A8E0..U+A8F1 (no vong S, dong bo Config T).
           ||(cp>=0x0591&&cp<=0x05AF)||(cp>=0x0610&&cp<=0x061A)
           ||(cp>=0x0898&&cp<=0x089F)
           ||(cp>=0x08CA&&cp<=0x08E1)||(cp>=0x08E3&&cp<=0x08FF)
           ||(cp>=0x0951&&cp<=0x0954)||cp==0x09FE||cp==0x0A51
           ||cp==0x0B55
           ||(cp>=0x1CD0&&cp<=0x1CD2)||(cp>=0x1CD4&&cp<=0x1CE0)
           ||(cp>=0x1CE2&&cp<=0x1CE8)||cp==0x1CED||cp==0x1CF4
           ||(cp>=0x1CF8&&cp<=0x1CF9)
           ||(cp>=0xA8E0&&cp<=0xA8F1)
           ||(cp>=0x05B0&&cp<=0x05BD)||cp==0x05BF
           ||(cp>=0x05C1&&cp<=0x05C2)||(cp>=0x05C4&&cp<=0x05C7)
           ||(cp>=0x064B&&cp<=0x065F)||cp==0x0670
           ||(cp>=0x06D6&&cp<=0x06DC)||(cp>=0x06DF&&cp<=0x06E4)
           ||(cp>=0x06E7&&cp<=0x06E8)||(cp>=0x06EA&&cp<=0x06ED)
           ||cp==0x093C||cp==0x09BC||cp==0x0A3C||cp==0x0B3C
           ||cp==0x0C56||cp==0x0DCA||(cp>=0x0F71&&cp<=0x0F84)
           ||cp==0x3099||cp==0x309A
           ||(cp>=0x1AB0&&cp<=0x1AFF)||(cp>=0x1DC0&&cp<=0x1DFF)
           ||(cp>=0x20D0&&cp<=0x20FF)||(cp>=0xFE20&&cp<=0xFE2F))
            continue;
        // Format Cf con sot (dong bo Menu/Config vong Q):
        // U+0600..U+0605/U+06DD/U+070F/U+0890..U+0891/U+08E2/
        // U+110BD/U+110CD/U+13430..U+1343F khong mang nghia
        // trong preset khoa/so ASCII, bo nhu format vo hinh.
        if((cp>=0x0600&&cp<=0x0605)||cp==0x06DD||cp==0x070F
           ||(cp>=0x0890&&cp<=0x0891)||cp==0x08E2
           ||cp==0x110BD||cp==0x110CD
           ||(cp>=0x13430&&cp<=0x1343F))continue;
        if(cp==0x00AD||cp==0x034F||cp==0x061C||cp==0x115F
           ||cp==0x1160||cp==0x17B4||cp==0x17B5
           ||(cp>=0x180B&&cp<=0x180D)||cp==0x180E||cp==0x180F
           ||(cp>=0x200B&&cp<=0x200F)
           ||(cp>=0x202A&&cp<=0x202E)||(cp>=0x2060&&cp<=0x206F)
           ||(cp>=0xFDD0&&cp<=0xFDEF)
           ||(cp>=0xFE00&&cp<=0xFE0F)||cp==0xFEFF
           ||(cp>=0xFFF0&&cp<=0xFFF8)||(cp>=0xFFF9&&cp<=0xFFFB)
           ||cp==0xFFFC||(cp&0xFFFE)==0xFFFE
           ||(cp>=0x1BCA0&&cp<=0x1BCA3)
           ||(cp>=0x1D173&&cp<=0x1D17A)||cp==0xE0001
           ||(cp>=0xE0020&&cp<=0xE00FF)
           ||(cp>=0xE0100&&cp<=0xE01EF))continue;
        // Giu nguyen byte goc cua ky tu con lai (khoa la/rac duoi
        // van bi tu choi o cac kiem tra parse nhu ban cu).
        out.append(raw+i-len,len);}
    body=juce::String::fromUTF8(out.c_str());
    return true;
}
bool subMapParse(const juce::String& text,SubMapConfig& cfg){
    // Preset that chi ~2 KB: chan file phinh/hong lon truoc khi tach
    // dong, va bo BOM UTF-8 (Notepad Windows hay ghi) o dau file.
    if(text.length()>65536)return false;
    juce::String body=text;
    if(body.startsWith(juce::String::fromUTF8("\xef\xbb\xbf")))
        body=body.substring(1);
    if(!normalizePresetText(body))return false;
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
        // Delay 4 thap phan/gain 5 thap phan: buoc tinh chinh
        // optimize nho nhat 0,0625 ms/0,03125 dB khong bi CSV
        // lam tron mat khi nhap tay DSP tu bao cao (ban cu gain
        // 2 thap phan bien 0,03125 thanh 0,03).
        t+=juce::String((int)i+1)+","+(s.stack?"R":"L")+","+juce::String(s.x,4)+","
          +juce::String(s.y,4)+","+juce::String(s.z,4)+","+juce::String(s.delayMs,4)
          +","+juce::String(s.gainDb,5)+","+juce::String(s.polarity)+","
          +juce::String(effDelay(cfg,s),4)+","+juce::String(effGain(cfg,s),5)+","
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
    double levelRatioDb=-60.0;
    {
        const auto expected=audienceMetricsImpl(cfg,21,15,true,
                                                &levelRatioDb);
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
      +" | "+juce::String((int)cfg.subs.size())
      +juce::String::fromUTF8(" sub | spacing cấu hình ")
      +juce::String(cfg.spacing,3)+" m"
      +(cfg.layout==4?juce::String::fromUTF8(
            " (Tự do: không phải khoảng cách thực giữa các sub, "
            "xem tọa độ CSV)"):juce::String())
      +" | "+juce::String(cfg.freq,1)+" Hz | "
      +juce::String(cfg.tempC,1)+juce::String::fromUTF8("°C, c=")
      +juce::String(speedOfSound(cfg.tempC),1)+" m/s\n";
    {
        const double ratio=cfg.freq/cfg.fc;
        const double ratio2=ratio*ratio;
        const double fcGainDb=20.0*std::log10(1.0/(1.0+ratio2*ratio2));
        t+="fc "+juce::String(cfg.fc,1)
          +juce::String::fromUTF8(" Hz (suy hao LPF tại tần số mô phỏng ")
          +juce::String(fcGainDb,1)+" dB) | earZ "
          +juce::String(cfg.earZ,2);
    }
    t+=" m | micX "+juce::String(cfg.micX,2)+" m | "
      +(cfg.wallOn?juce::String::fromUTF8("tường gương cách ")
                   +juce::String(cfg.wallDist,2)+" m"
                 :juce::String::fromUTF8("không tường gương"))+"\n";
    t+=juce::String::fromUTF8("Khán giả: rộng ")+juce::String(cfg.audWidth,1)
      +juce::String::fromUTF8(" m, sâu ")+juce::String(cfg.audDepth,1)
      +juce::String::fromUTF8(" m, cách ")+juce::String(cfg.audDist,1)
      +juce::String::fromUTF8(" m (metrics trên lưới 21×15, bước x ")
      +juce::String(cfg.audWidth/20.0,2)
      +juce::String::fromUTF8(" m, bước y ")
      +juce::String(cfg.audDepth/14.0,2)
      +juce::String::fromUTF8(" m; vệt triệt tiêu hẹp hơn bước lưới "
                              "có thể không hiện trong phần trăm)\n");
    t+=juce::String::fromUTF8("Trong ±3 dB: ")+juce::String(m.pctWithin3,1)
      +"% | "+juce::String::fromUTF8("lệch chuẩn ")+juce::String(m.stdDb,2)
      +juce::String::fromUTF8(" dB | trung vị ")
      +(m.medianDb<=-179.95?juce::String::fromUTF8("≤-180.0")
                            :juce::String(m.medianDb,1))
      +juce::String::fromUTF8(" dB | sau sân khấu ")+juce::String(m.rearDb,1)
      +juce::String::fromUTF8(" dB (trung bình công suất 5 điểm x=")
      +juce::String(arrayCenterX(cfg)-5.0,1)+".."
      +juce::String(arrayCenterX(cfg)+5.0,1)
      +juce::String::fromUTF8(" m, y=")
      +juce::String(rearPlaneY(cfg),1)
      +juce::String::fromUTF8(" m, cách sub sau nhất ")
      +juce::String(rearmostY(cfg)-rearPlaneY(cfg),1)
      +juce::String::fromUTF8(" m, so trung vị")
      // Trung vi cham san -180 (triet tieu deu): rear tuong doi
      // tinh tu hai muc deu cham san cho ~0 dB gia, khong phai
      // muc sau san khau that; khai ro ngay tren dong rear.
      +(m.medianDb<=-179.95?juce::String::fromUTF8(
            "; trung vị chạm sàn nên rear tương đối không đại diện "
            "mức thật"):juce::String())
      +")\n";
    t+=juce::String::fromUTF8("Chênh thời gian tới tâm khán giả (đường trực tiếp) ")
      +juce::String(arrivalSpreadMs(cfg),2)
      +juce::String::fromUTF8(
        " ms (Arc đồng pha tâm khi chênh ~0; bố cục định hướng cố ý "
        "có thể khác, Arc bị kẹp 40 ms thì chênh còn lại)\n");
    t+=juce::String::fromUTF8("Đồng pha mô hình tại tâm ")
      +juce::String(m.coherenceCenter,3)
      +juce::String::fromUTF8(" (không phải Coherence TF đo thật)")
      +juce::String::fromUTF8(" | tỉ số mức trung vị/tổng biên độ ")
      +(levelRatioDb<=-59.95?juce::String::fromUTF8("≤-60.0")
                             :juce::String(levelRatioDb,1))
      +juce::String::fromUTF8(" dB | mức tại mic ")
      +(m.micDb<=-179.95?juce::String::fromUTF8("≤-180.0")
                         :juce::String(m.micDb,1))+" dB\n";
    int stackL=0,stackR=0;
    for(const auto& s:cfg.subs)(s.stack==0?stackL:stackR)++;
    t+="Stack L: "+juce::String(stackL)+" sub, stack R: "
      +juce::String(stackR)+" sub";
    if(stackL==0)
        t+=juce::String::fromUTF8(
            " (stack L không điều khiển sub nào trong cấu hình này)");
    if(stackR==0)
        t+=juce::String::fromUTF8(
            " (stack R không điều khiển sub nào trong cấu hình này)");
    t+="\n";
    for(int i=0;i<2;++i)
        // Stack delay/gain in du thap phan nhu CSV (delay 4/gain
        // 5): ban cu 2 thap phan lam tron stack delay 1,23456 ms
        // thanh 1,23 khi nhap tay DSP tu dong stack cua bao cao.
        t+="Stack "+juce::String(i==0?"L":"R")+": delay "
          +juce::String(cfg.stack[i].delayMs,4)+" ms, gain "
          +juce::String(cfg.stack[i].gainDb,5)+" dB, "
          +(cfg.stack[i].polarity<0?juce::String::fromUTF8("đảo cực")
                                   :juce::String::fromUTF8("cực thường"))
          +"\n";
    {
        int overlapPairs=0,inAudience=0;
        for(size_t i=0;i<cfg.subs.size();++i){
            const auto& a=cfg.subs[i];
            if(std::abs(a.x)<=cfg.audWidth/2.0
               &&a.y>=cfg.audDist&&a.y<=cfg.audDist+cfg.audDepth)
                ++inAudience;
            for(size_t j=i+1;j<cfg.subs.size();++j){
                const auto& b=cfg.subs[j];
                const double dx=a.x-b.x,dy=a.y-b.y,dz=a.z-b.z;
                if(dx*dx+dy*dy+dz*dz<0.0625)++overlapPairs;}}
        if(overlapPairs>0)
            t+=juce::String::fromUTF8("Lưu ý: ")+juce::String(overlapPairs)
              +juce::String::fromUTF8(
                " cặp sub chồng nhau (khoảng cách < 0,25 m), mô hình "
                "cộng áp suất như hai nguồn tại một điểm; kiểm vị trí "
                "kéo thả/preset.\n");
        if(inAudience>0)
            t+=juce::String::fromUTF8("Lưu ý: ")+juce::String(inAudience)
              +juce::String::fromUTF8(
                " sub nằm trong vùng khán giả theo mặt phẳng x/y; mức "
                "gần sub bị cận gần trường r ≥ 0,3 m chi phối, kiểm "
                "vị trí đặt sub thật.\n");
        if(std::abs(cfg.micX)>cfg.audWidth/2.0)
            t+=juce::String::fromUTF8(
                "Lưu ý: micX nằm ngoài bề rộng vùng khán giả, mức tại "
                "mic là mức tại điểm ngoài vùng, không phải trong vùng.\n");
        // Mic trung/sat sub (ke ca anh guong tuong): muc tai mic bi
        // can gan truong r>=0,3 m chi phoi, khong dai dien khang gia.
        double micNear=1e100;
        for(const auto& a:cfg.subs){
            const bool mirrored=cfg.wallOn&&a.y>-cfg.wallDist;
            for(int mir=0;mir<(mirrored?2:1);++mir){
                const double sy=mir?(-2*cfg.wallDist-a.y):a.y;
                const double dx=cfg.micX-a.x,dy=cfg.audDist-sy,
                             dz=cfg.earZ-a.z;
                micNear=std::min(micNear,
                                 std::sqrt(dx*dx+dy*dy+dz*dz));}}
        if(micNear<0.3)
            t+=juce::String::fromUTF8(
                "Lưu ý: mic cách sub/ảnh gương gần nhất ")
              +juce::String(micNear,2)
              +juce::String::fromUTF8(
                " m (< 0,3 m), mức tại mic bị cận gần trường "
                "r ≥ 0,3 m chi phối, không đại diện vùng khán giả.\n");
    }
    if(cfg.wallOn){
        int behind=0;
        for(const auto& s:cfg.subs)if(s.y<=-cfg.wallDist)++behind;
        if(behind>0)
            t+=juce::String::fromUTF8("Lưu ý: ")+juce::String(behind)
              +juce::String::fromUTF8(
                " sub nằm sau tường gương (y ≤ -wallDist) không có ảnh "
                "gương trong mô hình; kiểm vị trí tường/sub thật.\n");}
    // Stack khong co sub nao thi dao cuc cua no khong tac dung:
    // ban cu canh bao ca stack rong lam nguoi dung tim loi o stack
    // khong dieu khien sub nao.
    if((stackL>0&&cfg.stack[0].polarity!=1)
       ||(stackR>0&&cfg.stack[1].polarity!=1))
        t+=juce::String::fromUTF8(
            "Lưu ý: stack có đảo cực riêng; Arc delay bù được delay stack "
            "nhưng không bù đảo cực, đồng pha tâm có thể lệch.\n");
    {
        // Khoang gain hieu dung that: khoi tao 0 lam report in
        // "gain 0..12 dB" khi moi sub eff gain deu 12 dB.
        double maxEffDelay=-1e100,minEffGain=1e100,maxEffGain=-1e100;
        for(const auto& s:cfg.subs){
            maxEffDelay=std::max(maxEffDelay,effDelay(cfg,s));
            minEffGain=std::min(minEffGain,effGain(cfg,s));
            maxEffGain=std::max(maxEffGain,effGain(cfg,s));}
        if(maxEffDelay>40.0||minEffGain<-12.0||maxEffGain>6.0)
            // Du thap phan nhu CSV/stack (delay 4/gain 5): ban cu
            // 2 thap phan in delay hieu dung 41,1111 thanh 41,11
            // va gain -12,03125 thanh -12,03 trong canh bao vuot
            // mien DSP.
            t+=juce::String::fromUTF8(
                "Lưu ý: delay/gain hiệu dụng (sub+stack) vượt miền từng "
                "sub (delay tới ")+juce::String(maxEffDelay,4)
              +juce::String::fromUTF8(" ms, gain ")
              +juce::String(minEffGain,5)+".."+juce::String(maxEffGain,5)
              +juce::String::fromUTF8(
                " dB); kiểm giới hạn DSP thật trước khi nhập.\n");
    }
    if(m.coherenceCenter<0.1)
        t+=juce::String::fromUTF8(
            "Lưu ý: đồng pha mô hình tại tâm rất thấp (< 0,1), tâm "
            "khán giả gần triệt tiêu; phần trăm trong ±3 dB đẹp có "
            "thể là triệt tiêu đều, kiểm cực/delay từng sub.\n");
    // Ti so muc trung vi rat thap la triet tieu/phan tan manh
    // khap khang gia ke ca khi tam khong triet tieu (coherence tam
    // >=0,1) va trung vi chua cham -100: cap sub chong nhau dao
    // cuc lech gain 3 dB cho ti so -15,3 dB, trung vi -36,4 dB,
    // coherence tam 0,171, ban cu khong canh bao nao.
    if(levelRatioDb<-12.0)
        t+=juce::String::fromUTF8(
            "Lưu ý: tỉ số mức trung vị/tổng biên độ rất thấp "
            "(< -12 dB), khán giả bị triệt tiêu/phân tán mạnh; "
            "phần trăm trong ±3 dB đẹp có thể là mức thấp đều, "
            "kiểm cực/delay/gain từng sub.\n");
    if(m.medianDb<=-100.0)
        t+=juce::String::fromUTF8(
            "Lưu ý: mức trung vị mô hình rất thấp (≤ -100 dB), kiểm "
            "tần số mô phỏng so với fc, gain và cực/delay; số phủ "
            "đều không có nghĩa là đủ mức.\n");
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
    chk(csv.contains("eff_delay_ms")&&csv.contains("3.0000,-2.00000,-1"),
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
    { // Vong G: rear/heatmap hinh hoc, tuong sau sub, Tu do chong,
      // optimize dao cuc + ban luoi bao cao tot nhat, report chenh toi tam.
     SubMapConfig deep2;applySubLayout(deep2,0,8,2.0); // y toi -14
     const auto deepRep=subMapReport(deep2,subAudienceMetrics(deep2));
     chk(deepRep.contains("y=-23."),"rear mat phang 10m sau sub sau nhat");
     double gx0,gx1,gy0,gy1;
     SubMapConfig wide2;wide2.audWidth=80;applySubLayout(wide2,2,16,5.0);
     auto ghm=subHeatmap(wide2,5,5,gx0,gx1,gy0,gy1);
     chk(ghm.size()==25&&gx0<=-40&&gx1>=40,"heatmap bao phu khang gia rong 80m");
     subHeatmap(deep2,5,5,gx0,gx1,gy0,gy1);
     chk(gy0<=-19,"heatmap y0 bao phu hang End-Fired sau");
     SubMapConfig wallCfg;applySubLayout(wallCfg,0,4,2.0);
     wallCfg.wallOn=true;wallCfg.wallDist=2; // sub y=-4,-6 sau tuong
     SubMapConfig wallOff=wallCfg;wallOff.wallOn=false;
     // Anh guong sub sau tuong bi bo: muc khac ban guong moi sub,
     // report canh bao so sub sau tuong.
     chk(subMapReport(wallCfg,subAudienceMetrics(wallCfg))
             .contains(juce::String::fromUTF8("sau tường gương")),
         "report canh bao sub sau tuong guong");
     SubMapConfig onlyBehind;applySubLayout(onlyBehind,2,2,1.0);
     onlyBehind.subs[0].y=-20;onlyBehind.subs[1].y=-20;
     onlyBehind.wallOn=true;onlyBehind.wallDist=2;
     SubMapConfig onlyBehindOff=onlyBehind;onlyBehindOff.wallOn=false;
     chk(std::abs(subPressureDb(onlyBehind,0,15,1.6)
                  -subPressureDb(onlyBehindOff,0,15,1.6))<1e-9,
         "sub sau tuong khong sinh nguon ao giua khang gia");
     SubMapConfig free2;applySubLayout(free2,2,2,1.0);
     free2.subs[0].x=-2.5;free2.subs[1].x=2.5; // trung vi tri rai moi
     applySubLayout(free2,4,6,1.0);
     bool noClash=true;
     for(size_t i=0;i<free2.subs.size();++i)
      for(size_t j=i+1;j<free2.subs.size();++j){
        const double dx=free2.subs[i].x-free2.subs[j].x;
        const double dy=free2.subs[i].y-free2.subs[j].y;
        const double dz=free2.subs[i].z-free2.subs[j].z;
        if(dx*dx+dy*dy+dz*dz<0.0625)noClash=false;}
     chk(noClash&&subMapConfigValid(free2),
         "Tu do them sub khong chong sub cu");
     SubMapConfig freeWide;applySubLayout(freeWide,4,16,5.0);
     chk(std::abs(freeWide.spacing-4.0)<1e-9,
         "Tu do spacing ghi khoang rai thuc dung");
     SubMapConfig polBad;polBad.freq=63;applySubLayout(polBad,2,4,1.2);
     polBad.subs[1].polarity=-1; // mot sub dao cuc sai
     const double polRep0=scoreMetrics(subAudienceMetrics(polBad),0);
     optimizeSubMap(polBad,0);
     chk(polBad.subs[1].polarity==1
         &&scoreMetrics(subAudienceMetrics(polBad),0)>=polRep0,
         "optimize thu dao cuc sua sub dao sai");
     chk(deepRep.contains(juce::String::fromUTF8("Chênh thời gian tới tâm")),
         "report ghi chenh thoi gian toi tam");}
    { // Vong H: heatmap sub truoc, rear/polar tam mang, Tu do bien,
      // metrics 1 hang tam sau, stack R trong, optimize 3 objective.
     SubMapConfig frontSub;applySubLayout(frontSub,2,2,1.0);
     frontSub.audDist=1;frontSub.audDepth=2;
     frontSub.subs[0].y=30;frontSub.subs[1].y=30;
     double hx0,hx1,hy0,hy1;
     subHeatmap(frontSub,5,5,hx0,hx1,hy0,hy1);
     chk(hy1>=35.0,"heatmap bao phu sub keo ve phia khang gia");
     SubMapConfig offset;applySubLayout(offset,2,2,2.0);
     offset.subs[0].x=25;offset.subs[1].x=27;offset.subs[0].y=5;offset.subs[1].y=5;
     const auto offRep=subMapReport(offset,subAudienceMetrics(offset));
     chk(offRep.contains("x=21.0..31.0")
         &&offRep.contains(juce::String::fromUTF8("cách sub sau nhất 15.0 m")),
         "report rear theo tam mang va khoang cach that");
     auto offPolar=subPolarDb(offset);
     chk(offPolar.size()==72&&std::abs(offPolar[0])<0.01,
         "polar tam mang lech x van chuan huong truoc");
     SubMapConfig oneRow;applySubLayout(oneRow,2,4,1.2);
     chk(std::abs(subAudienceMetrics(oneRow,1,1).medianDb
                  -subPressureDb(oneRow,0,oneRow.audDist+oneRow.audDepth/2,
                                 oneRow.earZ))<1e-9,
         "metrics luoi 1x1 lay tam vung khang gia");
     SubMapConfig freeEdge;applySubLayout(freeEdge,2,2,1.0);
     freeEdge.subs[0].x=2.5;freeEdge.subs[0].y=0;
     freeEdge.subs[1].x=2.5;freeEdge.subs[1].y=-30;
     applySubLayout(freeEdge,4,6,1.0);
     bool edgeNoClash=true;
     for(size_t i=0;i<freeEdge.subs.size();++i)
      for(size_t j=i+1;j<freeEdge.subs.size();++j){
        const double dx=freeEdge.subs[i].x-freeEdge.subs[j].x;
        const double dy=freeEdge.subs[i].y-freeEdge.subs[j].y;
        const double dz=freeEdge.subs[i].z-freeEdge.subs[j].z;
        if(dx*dx+dy*dy+dz*dz<0.0625)edgeNoClash=false;}
     chk(edgeNoClash&&subMapConfigValid(freeEdge),
         "Tu do sub cu chan ca vi tri rai va bien y=-30 khong chong");
     SubMapConfig onlyL;applySubLayout(onlyL,2,2,1.0);
     onlyL.subs[0].stack=0;onlyL.subs[1].stack=0;
     chk(subMapReport(onlyL,subAudienceMetrics(onlyL))
             .contains(juce::String::fromUTF8("stack R không điều khiển")),
         "report canh bao stack R trong");
     bool optObjectives=true;
     for(int obj=0;obj<3;++obj){
        SubMapConfig oc2;oc2.freq=63;applySubLayout(oc2,2,4,1.2);
        oc2.subs[1].polarity=-1;oc2.subs[2].delayMs=5;
        const double before=scoreMetrics(subAudienceMetrics(oc2),obj);
        optimizeSubMap(oc2,obj);
        if(scoreMetrics(subAudienceMetrics(oc2),obj)<before-1e-6)
            optObjectives=false;}
     chk(optObjectives,"optimize 3 objective khong lam xau luoi bao cao");}
    { // Vong I: Arc stack lech eff<=40, optimize kep eff, heatmap
      // lech mang, report canh bao/suy hao LPF, spacing Tu do.
     SubMapConfig arcStack;applySubLayout(arcStack,2,6,1.2);
     arcStack.stack[0].delayMs=40;applyArcDelay(arcStack);
     double maxEff=0;
     for(auto&u:arcStack.subs)maxEff=std::max(maxEff,effDelay(arcStack,u));
     chk(maxEff<=40.0+1e-9
         &&subAudienceMetrics(arcStack).coherenceCenter>0.99
         &&arrivalSpreadMs(arcStack)<0.85,
         "Arc stack L 40ms eff delay khong vuot 40 cung chenh toi tam");
     SubMapConfig effBad;effBad.freq=63;applySubLayout(effBad,2,4,1.2);
     effBad.stack[0].gainDb=6;effBad.stack[1].gainDb=6;
     effBad.stack[0].delayMs=30;effBad.stack[1].delayMs=30;
     effBad.subs[0].gainDb=6;effBad.subs[0].delayMs=30;
     optimizeSubMap(effBad,0);
     bool effInDomain=true;
     for(auto&u:effBad.subs)
         if(effDelay(effBad,u)>40.0+1e-9||effGain(effBad,u)>6.0+1e-9
            ||effGain(effBad,u)<-12.0-1e-9)effInDomain=false;
     chk(effInDomain,"optimize kep eff delay/gain vao mien DSP ngay tu dau");
     SubMapConfig offsetHm;applySubLayout(offsetHm,2,2,2.0);
     offsetHm.subs[0].x=25;offsetHm.subs[1].x=27;
     double ox0,ox1,oy0,oy1;
     auto ohm=subHeatmap(offsetHm,5,5,ox0,ox1,oy0,oy1);
     chk(ohm.size()==25&&ox0==-15.0&&ox1==32.0
         &&std::abs(ohm[12]-subPressureDb(offsetHm,(ox0+ox1)/2,
                                          (oy0+oy1)/2,offsetHm.earZ))<1e-9,
         "heatmap mang lech bien x bat doi xung, tam khop subPressureDb");
     SubMapConfig warnCfg;applySubLayout(warnCfg,2,2,1.0);
     warnCfg.audWidth=2;warnCfg.micX=15;
     warnCfg.subs[0].x=warnCfg.subs[1].x=0;
     warnCfg.subs[0].y=warnCfg.subs[1].y=10;
     const auto warnRep=subMapReport(warnCfg,subAudienceMetrics(warnCfg));
     chk(warnRep.contains(juce::String::fromUTF8("cặp sub chồng nhau"))
         &&warnRep.contains(juce::String::fromUTF8("trong vùng khán giả"))
         &&warnRep.contains(juce::String::fromUTF8("ngoài bề rộng")),
         "report canh bao chong sub/sub trong khang gia/mic ngoai vung");
     SubMapConfig fcRep;applySubLayout(fcRep,2,4,1.2);
     fcRep.freq=200;fcRep.fc=20;
     chk(subMapReport(fcRep,subAudienceMetrics(fcRep))
             .contains(juce::String::fromUTF8("suy hao LPF"))
         &&subMapReport(fcRep,subAudienceMetrics(fcRep)).contains("-80.0 dB"),
         "report ghi suy hao LPF tai tan so mo phong");
     SubMapConfig freeSpacing;applySubLayout(freeSpacing,4,16,1.0);
     const double keptX=freeSpacing.subs[15].x;
     applySubLayout(freeSpacing,4,16,5.0);
     chk(std::abs(freeSpacing.spacing-5.0)<1e-9
         &&std::abs(freeSpacing.subs[15].x-keptX)<1e-9,
         "Tu do khong them sub giu spacing yeu cau va toa do");
     SubMapConfig freeAdd;applySubLayout(freeAdd,4,6,1.0);
     applySubLayout(freeAdd,4,16,5.0);
     chk(std::abs(freeAdd.spacing-4.0)<1e-9&&subMapConfigValid(freeAdd),
         "Tu do them sub ghi khoang rai thuc dung");}
    { // Vong J: optimize khong giu triet tieu deu, polar san, report.
     SubMapConfig nullCfg;applySubLayout(nullCfg,2,2,1.0);
     nullCfg.subs[0].x=nullCfg.subs[1].x=0;nullCfg.subs[1].polarity=-1;
     const auto nullMetrics=subAudienceMetrics(nullCfg);
     chk(nullMetrics.medianDb<=-179.0&&nullMetrics.pctWithin3==100.0
         &&nullMetrics.coherenceCenter<0.01,
         "cap sub chong nhau dao cuc triet tieu deu pct dep gia");
     auto nullPolar=subPolarDb(nullCfg);
     bool polarFloor=true;
     for(double v:nullPolar)if(v!=-60.0)polarFloor=false;
     chk(polarFloor,"polar moi huong triet tieu o san -60 khong 0dB gia");
     const auto nullRep=subMapReport(nullCfg,nullMetrics);
     chk(nullRep.contains(juce::String::fromUTF8("đồng pha mô hình tại tâm rất thấp"))
         &&nullRep.contains(juce::String::fromUTF8("mức trung vị mô hình rất thấp")),
         "report canh bao triet tieu/muc trung vi rat thap");
     auto nullOpt=nullCfg;const auto nullOptMetrics=optimizeSubMap(nullOpt,0);
     chk(nullOpt.subs[0].polarity==nullOpt.subs[1].polarity
         &&nullOptMetrics.medianDb>-60.0
         &&nullOptMetrics.coherenceCenter>0.9,
         "optimize dao cuc sua cap triet tieu deu");
     SubMapConfig delayBad;delayBad.freq=20;
     applySubLayout(delayBad,2,4,1.2);delayBad.subs[1].delayMs=40;
     const auto delayBefore=subAudienceMetrics(delayBad);
     const auto delayAfter=optimizeSubMap(delayBad,0);
     chk(delayAfter.medianDb>=delayBefore.medianDb-6.0
         &&scoreMetrics(delayAfter,0)>=scoreMetrics(delayBefore,0)-1e-6,
         "optimize delay sai 40ms khong keo trung vi tut sau");
     SubMapConfig frontNull;applySubLayout(frontNull,2,2,1.0);
     frontNull.subs[0].x=-1;frontNull.subs[1].x=1;
     frontNull.subs[0].y=frontNull.subs[1].y=0;
     frontNull.subs[1].delayMs=1000.0/(2*frontNull.freq); // truoc cach deu, lech nua chu ky
     auto frontPolar=subPolarDb(frontNull);
     bool polarCapped=true;double polarMax=-60.0;
     for(double v:frontPolar){
        if(v<-60.0||v>60.0)polarCapped=false;
        polarMax=std::max(polarMax,v);}
     chk(polarCapped&&frontPolar[0]==-60.0&&polarMax==60.0,
         "polar huong truoc triet tieu kep +-60dB");}
    { // Vong K: dao cuc cap, report ti so muc/stack rong/spacing Tu do.
     SubMapConfig pairCfg;pairCfg.freq=114.17;
     applySubLayout(pairCfg,0,6,1.615);
     const double pairDelay[]={14.35,3.24,13.35,15.58,1.66,19.08};
     const double pairGain[]={-3.43,2.67,-1.09,-0.48,2.87,-5.94};
     const int pairPol[]={1,1,1,1,-1,-1};
     for(int i=0;i<6;++i){pairCfg.subs[(size_t)i].delayMs=pairDelay[i];
        pairCfg.subs[(size_t)i].gainDb=pairGain[i];
        pairCfg.subs[(size_t)i].polarity=pairPol[i];}
     optimizeSubMap(pairCfg,2);
     // Vong J dung o diem tong 76,59, dao cap sub 1+6 con cai
     // thien 2,65 diem; vong K phai nhan cap do (tong ~79,24).
     chk(scoreParts(pairCfg,2,21,15).total>78.0
         &&pairCfg.subs[0].polarity==-1&&pairCfg.subs[5].polarity==1,
         "optimize dao cuc cap qua diem yen tung sub");
     SubMapConfig nearNull;applySubLayout(nearNull,2,2,1.0);
     nearNull.subs[0].x=nearNull.subs[1].x=0;
     nearNull.subs[1].polarity=-1;nearNull.subs[1].gainDb=-3;
     const auto nearRep=subMapReport(nearNull,subAudienceMetrics(nearNull));
     chk(nearRep.contains(juce::String::fromUTF8("tỉ số mức trung vị/tổng biên độ -15.3 dB"))
         &&nearRep.contains(juce::String::fromUTF8("tỉ số mức trung vị/tổng biên độ rất thấp")),
         "report canh bao ti so muc triet tieu khap khang gia");
     SubMapConfig emptyStack;applySubLayout(emptyStack,2,4,1.2);
     for(auto&s:emptyStack.subs)s.stack=0;
     emptyStack.stack[1].polarity=-1;
     chk(!subMapReport(emptyStack,subAudienceMetrics(emptyStack))
            .contains(juce::String::fromUTF8("stack có đảo cực riêng")),
         "report khong canh bao dao cuc stack khong co sub");
     SubMapConfig freeCfg;applySubLayout(freeCfg,4,4,2.5);
     freeCfg.subs[0].x=-10;freeCfg.subs[1].x=10;
     freeCfg.subs[2].x=-10;freeCfg.subs[2].y=-10;
     freeCfg.subs[3].x=10;freeCfg.subs[3].y=-10;
     chk(subMapReport(freeCfg,subAudienceMetrics(freeCfg))
            .contains(juce::String::fromUTF8("spacing cấu hình 2.500 m"))
         &&subMapReport(freeCfg,subAudienceMetrics(freeCfg))
            .contains(juce::String::fromUTF8("không phải khoảng cách thực")),
         "report spacing Tu do ghi ro khong phai khoang cach thuc");}
    { // Vong L: tinh chinh delay/gain tren luoi bao cao, report
      // luoi/san/khoang gain hieu dung/mic sat sub.
     SubMapConfig repCfg;repCfg.freq=100;
     applySubLayout(repCfg,2,16,1.0);
     for(int i=0;i<16;++i){
        repCfg.subs[(size_t)i].delayMs=(i*37%20);
        repCfg.subs[(size_t)i].gainDb=-((i*13)%9);
        if(i%5==0)repCfg.subs[(size_t)i].polarity=-1;}
     optimizeSubMap(repCfg,0);
     // Vong K dung o diem tong bao cao 63,94 vi buoc delay/gain
     // don chi nhan theo luoi tho; vong L tinh chinh tren luoi
     // bao cao dat ~77,79, van trong mien hieu dung DSP.
     bool repEff=true;
     for(auto&u:repCfg.subs)
         if(effDelay(repCfg,u)>40.0+1e-9||effGain(repCfg,u)>6.0+1e-9
            ||effGain(repCfg,u)<-12.0-1e-9)repEff=false;
     chk(scoreParts(repCfg,0,21,15).total>70.0&&repEff,
         "optimize tinh chinh delay/gain tren luoi bao cao");
     SubMapConfig gainCfg;applySubLayout(gainCfg,2,4,1.2);
     gainCfg.stack[0].gainDb=6;gainCfg.stack[1].gainDb=6;
     for(auto&s:gainCfg.subs)s.gainDb=6;
     const auto gainRep=subMapReport(gainCfg,subAudienceMetrics(gainCfg));
     chk(gainRep.contains(juce::String::fromUTF8("gain 12.00000..12.00000 dB"))
         &&gainRep.contains(juce::String::fromUTF8("metrics trên lưới 21×15")),
         "report khoang gain hieu dung that va luoi metrics");
     SubMapConfig nullRepCfg;applySubLayout(nullRepCfg,2,2,1.0);
     nullRepCfg.subs[0].x=nullRepCfg.subs[1].x=0;
     nullRepCfg.subs[1].polarity=-1;
     const auto floorRep=subMapReport(nullRepCfg,
                                      subAudienceMetrics(nullRepCfg));
     chk(floorRep.contains(juce::String::fromUTF8("trung vị ≤-180.0 dB"))
         &&floorRep.contains(juce::String::fromUTF8(
             "tỉ số mức trung vị/tổng biên độ ≤-60.0 dB")),
         "report san trung vi/ti so muc ghi dang nho hon san");
     SubMapConfig micCfg;applySubLayout(micCfg,2,2,2.0);
     micCfg.micX=micCfg.subs[0].x;
     micCfg.subs[0].y=micCfg.audDist;micCfg.subs[0].z=micCfg.earZ;
     chk(subMapReport(micCfg,subAudienceMetrics(micCfg))
            .contains(juce::String::fromUTF8("mic cách sub/ảnh gương")),
         "report canh bao mic sat sub can gan truong");}
    { // Vong M: buoc cap delay dong thoi qua diem yen tung sub,
      // report rear khi trung vi cham san.
     SubMapConfig pairMoveCfg;pairMoveCfg.layout=0;
     pairMoveCfg.freq=125.823;pairMoveCfg.spacing=1.1785;
     const double pmDelay[]={6.5355,3.9585,16.065,13.5293,
                             17.7554,7.3353,2.6418,9.6034};
     const double pmGain[]={-2.8701,-9.1967,-0.4744,-3.9705,
                            -3.8714,-9.465,1.3708,-7.0326};
     const int pmPol[]={1,1,1,1,1,-1,1,1};
     for(int i=0;i<8;++i){SubUnit s;s.x=0;s.y=-1.1785*i;s.z=0.5;
        s.delayMs=pmDelay[i];s.gainDb=pmGain[i];s.polarity=pmPol[i];
        s.stack=i<4?0:1;pairMoveCfg.subs.push_back(s);}
     // Diem yen vong L: diem tong bao cao 73,75, buoc don delay/
     // gain khong qua duoc, hai sub 0 va 7 cung giam delay 0,25 ms
     // len 82,16. Optimize vong M phai qua diem yen nay.
     optimizeSubMap(pairMoveCfg,1);
     bool pmEff=true;
     for(auto&u:pairMoveCfg.subs)
         if(effDelay(pairMoveCfg,u)>40.0+1e-9
            ||effGain(pairMoveCfg,u)>6.0+1e-9
            ||effGain(pairMoveCfg,u)<-12.0-1e-9)pmEff=false;
     chk(scoreParts(pairMoveCfg,1,21,15).total>80.0&&pmEff,
         "optimize buoc cap delay dong thoi qua diem yen");
     SubMapConfig rearFloorCfg;applySubLayout(rearFloorCfg,2,2,1.0);
     rearFloorCfg.subs[0].x=rearFloorCfg.subs[1].x=0;
     rearFloorCfg.subs[1].polarity=-1;
     chk(subMapReport(rearFloorCfg,subAudienceMetrics(rearFloorCfg))
            .contains(juce::String::fromUTF8(
                "rear tương đối không đại diện")),
         "report rear trung vi cham san khai ro khong dai dien");}
    { // Vong N: buoc cap 0,5 ms qua thung lung buoc 0,25 ms,
      // preset Unicode, CSV giu buoc gain optimize nho nhat.
     SubMapConfig pair50Cfg;pair50Cfg.layout=0;
     pair50Cfg.freq=141.3986704691373;pair50Cfg.spacing=1.5397777762380003;
     const double p50Delay[]={2.4659485886652934,11.964743383094214,
        17.378775504264095,0.0,10.431599739618589,8.3028273162561703,
        8.6956371554887308,11.254944745919364,4.0386383338827665,0.0};
     const double p50Gain[]={-9.8386231535605084,-7.3052566668190728,
        -2.3228639900268426,-5.1175125977593456,-0.64263171962060461,
        3.2885524913379776,-4.7745693678223109,4.0907478823318453,
        -3.3504255883343923,-1.8023374876804628};
     const int p50Pol[]={-1,1,1,-1,-1,1,-1,1,1,1};
     for(int i=0;i<10;++i){SubUnit u;u.x=0;
        u.y=-1.5397777762380003*i;u.z=0.5;
        u.delayMs=p50Delay[i];u.gainDb=p50Gain[i];u.polarity=p50Pol[i];
        u.stack=i<5?0:1;pair50Cfg.subs.push_back(u);}
     // Diem yen vong M: diem tong bao cao 92,80, cap buoc
     // 0,25 ms khong qua duoc, cap buoc 0,5 ms cai thien 1,82.
     optimizeSubMap(pair50Cfg,2);
     bool p50Eff=true;
     for(auto&u:pair50Cfg.subs)
         if(effDelay(pair50Cfg,u)>40.0+1e-9
            ||effGain(pair50Cfg,u)>6.0+1e-9
            ||effGain(pair50Cfg,u)<-12.0-1e-9)p50Eff=false;
     chk(scoreParts(pair50Cfg,2,21,15).total>94.0&&p50Eff,
         "optimize buoc cap 0,5ms qua thung lung");
     SubMapConfig uniCfg;applySubLayout(uniCfg,2,2,1.0);
     uniCfg.subs[0].gainDb=-1.23456;
     auto uniText=subMapSerialize(uniCfg)
         .replace("-1.234560",juce::String::fromUTF8("\xe2\x88\x92" "1.234560"))
         .replace("freq=",juce::String::fromUTF8("freq=\xc2\xa0"));
     SubMapConfig uniBack;
     chk(subMapParse(uniText,uniBack)
         &&std::abs(uniBack.subs[0].gainDb+1.23456)<1e-6,
         "preset dau tru/khoang trang Unicode nap dung");
     uniCfg.subs[1].gainDb=0.03125;
     chk(subMapExportCsv(uniCfg).contains("0.03125"),
         "CSV giu gain buoc optimize 0,03125dB");}
    { // Vong O: buoc ba sub delay, preset format vong O,
      // report stack du thap phan.
     SubMapConfig tripleCfg;tripleCfg.layout=1;
     tripleCfg.freq=54.354984605990197;
     tripleCfg.spacing=1.0909774896127087;
     const double trX[]={-2.1819549792254174,-1.0909774896127087,0,
        1.0909774896127087,2.1819549792254174,-1.636466234419063,
        -0.54548874480635434,0.54548874480635434,1.636466234419063};
     const double trY[]={0,0,0,0,0,-1.0909774896127087,
        -1.0909774896127087,-1.0909774896127087,-1.0909774896127087};
     const double trDelay[]={0,0.1875,0.3125,1.125,0,4.2099744396404315,
        1.4392391908037006,3.0478792395249119,4.5809251397122983};
     const double trGain[]={-3.1015066972069718,2.943017191944171,
        4.8215499836969276,-3.9578602396259512,-0.90088717543077745,
        3.8800806122686513,1.2004824061155244,3.5032388392761051,
        1.0865955659549655};
     const int trPol[]={1,1,1,1,1,-1,-1,-1,-1};
     const int trStack[]={0,0,0,1,1,0,0,1,1};
     for(int i=0;i<9;++i){SubUnit u;u.x=trX[i];u.y=trY[i];u.z=0.5;
        u.delayMs=trDelay[i];u.gainDb=trGain[i];u.polarity=trPol[i];
        u.stack=trStack[i];tripleCfg.subs.push_back(u);}
     // Diem yen vong N: diem tong bao cao 72,18, buoc don/cap
     // khong qua duoc, buoc ba sub delay 0,25 ms cai thien 0,60.
     optimizeSubMap(tripleCfg,1);
     chk(scoreParts(tripleCfg,1,21,15).total>72.5,
         "optimize buoc ba sub delay qua diem yen");
     SubMapConfig fmtCfg;applySubLayout(fmtCfg,2,2,1.0);
     auto fmtText=subMapSerialize(fmtCfg)
         .replace("freq=",juce::String::fromUTF8("freq=\xef\xbf\xbc"))
         .replace("spacing=",juce::String::fromUTF8("spacing=\xe1\xa0\x8b"));
     SubMapConfig fmtBack;
     chk(subMapParse(fmtText,fmtBack)
         &&std::abs(fmtBack.freq-fmtCfg.freq)<1e-6,
         "preset format vong O nap dung");
     SubMapConfig stackCfg;applySubLayout(stackCfg,2,2,1.0);
     stackCfg.stack[0].delayMs=1.23456;
     stackCfg.stack[0].gainDb=-0.03125;
     const auto stackRep=subMapReport(stackCfg,
                                      subAudienceMetrics(stackCfg));
     chk(stackRep.contains("delay 1.2346 ms")
         &&stackRep.contains("gain -0.03125 dB"),
         "report stack delay/gain du thap phan");}
    { // Vong P: buoc ba sub thu hai, preset dau to hop,
      // canh bao hieu dung du thap phan.
     SubMapConfig tr2Cfg;tr2Cfg.layout=0;
     tr2Cfg.freq=73.781061775166506;tr2Cfg.spacing=0.6221530427316756;
     const double t2Delay[]={7.5615174435577828,0.89744127818414321,
        7.5810820280456142,8.1169820479969417,10.882227553920497,
        1.7057161784278256};
     const double t2Gain[]={-0.99650720904612378,4.2865710561206765,
        -4.3979355499667809,3.7807478952506148,-9.5244821262866672,
        5.9481592714875298};
     const int t2Pol[]={-1,-1,-1,1,1,1};
     for(int i=0;i<6;++i){SubUnit u;u.x=0;
        u.y=-0.6221530427316756*i;u.z=0.5;
        u.delayMs=t2Delay[i];u.gainDb=t2Gain[i];u.polarity=t2Pol[i];
        u.stack=i<3?0:1;tr2Cfg.subs.push_back(u);}
     // Diem yen vong O: diem tong bao cao 68,67, buoc ba sub
     // thu hai con cai thien 0,66.
     optimizeSubMap(tr2Cfg,1);
     chk(scoreParts(tr2Cfg,1,21,15).total>69.0,
         "optimize buoc ba sub thu hai qua diem yen");
     SubMapConfig combCfg;applySubLayout(combCfg,2,2,1.0);
     auto combText=subMapSerialize(combCfg)
         .replace("freq=",juce::String::fromUTF8("freq=\xcc\x81"))
         .replace("layout",juce::String::fromUTF8("layout\xcc\x81"));
     SubMapConfig combBack;
     chk(subMapParse(combText,combBack)
         &&std::abs(combBack.freq-combCfg.freq)<1e-6,
         "preset dau to hop nap dung");
     SubMapConfig effCfg;applySubLayout(effCfg,2,2,1.0);
     effCfg.stack[0].delayMs=1.23456;effCfg.stack[0].gainDb=6.0;
     effCfg.subs[0].delayMs=39.87654;effCfg.subs[0].gainDb=6.0;
     effCfg.subs[1].gainDb=-12.0;effCfg.stack[1].gainDb=-0.03125;
     const auto effRep=subMapReport(effCfg,subAudienceMetrics(effCfg));
     chk(effRep.contains(juce::String::fromUTF8("delay tới 41.1111 ms"))
         &&effRep.contains("gain -12.03125..12.00000 dB"),
         "report canh bao hieu dung du thap phan");}
    { // Vong Q: preset format Cf con sot + tach dong U+2028.
     SubMapConfig cfCfg;applySubLayout(cfCfg,2,2,1.0);
     auto cfText=subMapSerialize(cfCfg)
         .replace("freq=",juce::String::fromUTF8("freq=\xd8\x80"))
         .replace("spacing",juce::String::fromUTF8("spacing\xf0\x93\x90\xb0"))
         .replace("\nfreq=",juce::String::fromUTF8("\xe2\x80\xa8" "freq="));
     SubMapConfig cfBack;
     chk(subMapParse(cfText,cfBack)
         &&std::abs(cfBack.freq-cfCfg.freq)<1e-6
         &&std::abs(cfBack.spacing-cfCfg.spacing)<1e-6,
         "preset format Cf con sot/tach dong U+2028 nap dung");}
    { // Vong R: dau Hebrew/kana, surrogate le CESU, fullwidth.
     SubMapConfig rCfg;applySubLayout(rCfg,2,2,1.0);
     auto rText=subMapSerialize(rCfg)
         .replace("freq=",juce::String::fromUTF8(
             "\xef\xbd\x86\xef\xbd\x92\xef\xbd\x85\xef\xbd\x91\xef\xbc\x9d"
             "\xd6\xb0\xe3\x82\x99\xed\xa0\x80"));
     SubMapConfig rBack;
     chk(subMapParse(rText,rBack)
         &&std::abs(rBack.freq-rCfg.freq)<1e-6,
         "preset dau Hebrew/kana surrogate le fullwidth nap dung");}
    { // Vong S: dau accent Hebrew U+0591 + Arabic U+0610.
     SubMapConfig sCfg;applySubLayout(sCfg,2,2,1.0);
     auto sText=subMapSerialize(sCfg)
         .replace("freq=",juce::String::fromUTF8(
             "freq=\xd6\x91\xd8\x90"));
     SubMapConfig sBack;
     chk(subMapParse(sText,sBack)
         &&std::abs(sBack.freq-sCfg.freq)<1e-6,
         "preset dau accent Hebrew/Arabic nap dung");}
    { // Vong T: dau Arabic Extended U+08CA/U+0898 + Indic
      // stress U+0951 + Devanagari Ext U+A8E0.
     SubMapConfig tCfg;applySubLayout(tCfg,2,2,1.0);
     auto tText=subMapSerialize(tCfg)
         .replace("freq=",juce::String::fromUTF8(
             "freq=\xe0\xa3\x8a\xe0\xa2\x98\xe0\xa5\x91\xea\xa3\xa0"));
     SubMapConfig tBack;
     chk(subMapParse(tText,tBack)
         &&std::abs(tBack.freq-tCfg.freq)<1e-6,
         "preset dau Arabic Extended/Indic stress nap dung");}
    chk(subMapReport(arc,subAudienceMetrics(arc)).contains(juce::String::fromUTF8("điểm nguồn"))
        &&subMapReport(arc,subAudienceMetrics(arc)).contains(juce::String::fromUTF8("nhập tay DSP")),
        "bao cao ghi mo hinh diem nguon + nhap tay DSP");
    log+=ok?"SELFTEST PASS stage7 submap geometry/arc/heatmap/audience/preset/export\n"
           :"SELFTEST FAIL stage7\n";
    return ok;
}
} // namespace mn
