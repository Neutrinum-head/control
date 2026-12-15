#include "simple_demod.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include <limits>
using namespace neptun_indicator::simple_demod;
int main(){
    constexpr double pi=3.14159265358979323846;
    unsigned cases=0;double worst=1.0;
    for(unsigned fs:{2500000u,5000000u,10000000u,20000000u}){
        for(Mode mode:{Mode::AM,Mode::FM}){
            for(unsigned hz:{500u,1000u,2000u,3000u}){
                Demod d;assert(d.begin(mode,fs));
                double phase=0,ss=0,cc=0,yy=0;unsigned n=0,valid=0;
                for(unsigned j=0;j<fs/10;++j){
                    const double mod=std::sin(2*pi*hz*j/fs);
                    const double amp=mode==Mode::AM?60+25*mod:60;
                    if(mode==Mode::FM)phase+=2*pi*25000*mod/fs;
                    float i=float(amp*std::cos(phase)),q=float(amp*std::sin(phase)),p=i*i+q*q;
                    int16_t y=123;bool ready=false;
                    assert(d.push(i,q,p,uint32_t(std::sqrt(p)*256+0.5f),y,ready));
                    if(ready){++n;if(n>480){double a=2*pi*hz*n/24000;ss+=y*std::sin(a);cc+=y*std::cos(a);yy+=double(y)*y;++valid;}}
                }
                assert(n==2400&&yy>0);const double score=std::sqrt(2*(ss*ss+cc*cc)/(valid*yy));
                assert(score>0.97);if(score<worst)worst=score;++cases;
            }
            // Constant carrier / constant envelope, no fabricated modulation.
            Demod d;assert(d.begin(mode,fs));unsigned n=0;
            for(unsigned j=0;j<2048;++j){int16_t y=123;bool ready=false;assert(d.push(32,0,1024,8192,y,ready));if(ready){assert(y==0);++n;}}
            assert(n==uint64_t(2048)*24000/fs);++cases;
            // Reset between capture blocks; no carry of phase or DC.
            assert(d.begin(mode,fs));int16_t y=123;bool ready=true;
            assert(d.push(32,0,1024,8192,y,ready)&&!ready);
            assert(!d.push(32,0,std::numeric_limits<float>::quiet_NaN(),8192,y,ready)&&!ready);
            assert(!d.push(32,0,1024,8192,y,ready));++cases;
        }
    }
    // Fixed 384k native window kernel must remain sample-for-sample exact.
    unsigned fixed_checks=0;
    for(Mode mode:{Mode::AM,Mode::FM}){
        Demod ref;WindowDemod fixed;
        assert(!fixed.begin(mode,5000000));
        for(unsigned pass=0;pass<8;++pass){
            assert(ref.begin(mode,384000)&&fixed.begin(mode,384000));
            for(unsigned j=0;j<38400+pass;++j){
                const float i=float(int((j*37u+pass)%201u)-100),q=float(int((j*53u+3*pass)%201u)-100);
                const float p=i*i+q*q;
                const uint32_t env=uint32_t(std::sqrt(p)*256+0.5f);
                int16_t a=0,b=0;bool ra=false,rb=false;
                assert(ref.push(i,q,p,env,a,ra)&&fixed.push(i,q,p,env,b,rb));
                assert(ra==rb&&a==b);++fixed_checks;
            }
            int16_t a=0,b=0;bool ra=true,rb=true;
            assert(!ref.push(0,0,-1,0,a,ra)&&!fixed.push(0,0,-1,0,b,rb)&&!ra&&!rb);
            assert(!ref.push(0,0,0,0,a,ra)&&!fixed.push(0,0,0,0,b,rb));
        }
    }
    std::printf("PCM_FIXED_CLOCK_EXACT_PASS checks=%u\\n",fixed_checks);
    unsigned visits=0;
    for(unsigned fs:{2500000u,5000000u,10000000u,20000000u})
        for(Mode mode:{Mode::AM,Mode::FM}){
            Visit v;Demod ref;
            for(unsigned count=1;count<=2048;++count){
                assert(v.begin(mode,fs,count)&&ref.begin(mode,fs));
                assert(!v.data()&&!v.size());
                int16_t expected[20];unsigned n=0;
                for(unsigned j=0;j<count;++j){
                    const float i=float(12+j%51),q=float(8+j%19),p=i*i+q*q;
                    const auto env=uint32_t(std::sqrt(p)*256+0.5f);
                    int16_t x=0;bool ready=false;
                    assert(v.push(i,q,p,env)&&ref.push(i,q,p,env,x,ready));
                    if(ready)expected[n++]=x;
                }
                assert(!v.data()&&!v.size());
                assert(v.finish(true)&&v.data()&&v.size()==n&&n==uint64_t(count)*24000/fs);
                for(unsigned j=0;j<n;++j)assert(v.data()[j]==expected[j]);
                assert(!v.finish(true)&&!v.data());++visits;
            }
            assert(v.begin(mode,fs,2)&&v.push(32,0,1024,8192));
            assert(!v.finish(true)&&!v.data());
            assert(v.begin(mode,fs,1)&&v.push(32,0,1024,8192));
            assert(!v.finish(false)&&!v.data());
            assert(v.begin(mode,fs,1)&&v.push(32,0,1024,8192));
            assert(!v.push(32,0,1024,8192)&&!v.finish(true)&&!v.data());
            assert(v.begin(mode,fs,2)&&!v.push(32,0,-1,8192)&&!v.finish(true));
            assert(!v.begin(mode,fs,2049)&&!v.data());
            assert(!v.begin(mode,384000,2048)&&!v.data());
        }
    std::printf("PCM_VISIT_HOST_PASS cases=%u state=%zu\n",visits,sizeof(Visit));
    Demod d;assert(!d.begin(Mode::FM,4000000));assert(!d.begin(Mode::Off,5000000));
    std::printf("SIMPLE_DEMOD_HOST_PASS cases=%u worst_tone_correlation=%.8f state=%zu\n",cases,worst,sizeof(Demod));
}
