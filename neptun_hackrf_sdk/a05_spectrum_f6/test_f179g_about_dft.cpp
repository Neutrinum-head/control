// Independent host oracle for ordinary finite-array numerical correctness.
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "config_wire.hpp"
#include "target_dsp.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <random>
#include <vector>
using C=std::complex<double>;
using F=std::complex<float>;
const double pi=std::acos(-1.0);
static neptun_target::Workspace ws;
static uint8_t out[2048];
static std::vector<C> direct(std::vector<F> const& x,unsigned w){
 unsigned n=x.size();std::vector<C> y(n),weighted(n);
 double sum=0;
 for(unsigned i=0;i<n;++i){double a=2*pi*i/n; double c=w==0?1:w==1?0.5*(1-std::cos(a)):0.21557895-0.41663158*std::cos(a)+0.277263158*std::cos(2*a)-0.083578947*std::cos(3*a)+0.006947368*std::cos(4*a);sum+=c;weighted[i]=C(x[i])*c;}
 for(unsigned k=0;k<n;++k){C r=std::polar(1.0,-2*pi*k/n), ph(1,0),acc(0,0);for(auto v:weighted){acc+=v*ph;ph*=r;}y[(k+n/2)%n]=acc/sum;}return y;
}
static uint8_t level(double p){if(!(p>1e-8))return 0;if(p>=1)return 80;return uint8_t(std::max(0.0,std::round(80+10*std::log10(p))));}
static void legacy_ref(neptun_dsp::Block& x){
 neptun_dsp::Block y{};for(unsigned k=0;k<256;++k)y[k]=x[neptun_dsp::reverse8(k)];
 assert(neptun_measure_core::fft(y.data(),256));x=y;
}
int main(){
 unsigned cases=0,bins=0,minor=0,bad=0;int maxlevel=0;double maxerror=0,maxmirror=0;
 std::mt19937 rng(888);
 for(unsigned n=256,s=0;n<=2048;n*=2,++s)for(unsigned w=0;w<3;++w)for(unsigned p=0;p<8;++p){
  std::vector<F> x(n);
  for(unsigned i=0;i<n;++i){C z{};auto tone=[&](double f,double a){return std::polar(a,2*pi*f*i/n);};
   if(p==1)z=C(0.125,-0.25);if(p==2)z=tone(19,0.25);if(p==3)z=tone(-19,0.25);if(p==4)z=tone(19.37,0.25);if(p==5)z=tone(-19.37,0.18)+tone(55.25,0.09);if(p==6)z=C(int(rng()%256)-128,int(rng()%256)-128)/128.;if(p==7)z=tone(-double(n)/2+0.23,0.45);
   x[i]=F(z);
  }
  auto ref=direct(x,w);
  neptun_config_wire::Request r{uint8_t(w),uint8_t(s),1,0};
  assert(neptun_target::acquire(ws,out,r,[&](unsigned k){return x[k-(2048-n)];},legacy_ref,[]{return false;}));
  for(unsigned k=0;k<n;++k){
    int diff=std::abs(int(out[k])-int(level(std::norm(ref[k]))));maxlevel=std::max(maxlevel,diff);minor+=diff==1;bad+=diff>1;++bins;
  }
  if(!(n==256&&w<2)){
   for(unsigned k=0;k<n;++k){auto v=ws.storage.general.work[(k+n/2)&(n-1)];maxerror=std::max(maxerror,std::abs(C(v.re*ws.scale,v.im*ws.scale)-ref[k]));}
  }
  if((p==2||p==3)&&w==0){unsigned m=n/2+(p==2?-19:19);maxmirror=std::max(maxmirror,double(out[m]));assert(out[m]==0);}
  ++cases;
 }
 printf("Independent DFT cases=%u bins=%u max_level_delta=%d one_level_delta=%u larger_deltas=%u general_max_complex_error=%.9g rect_mirror_display_level=%.0f\n",cases,bins,maxlevel,minor,bad,maxerror,maxmirror);
 assert(!bad&&maxerror<2e-6);
}
