// SPDX-License-Identifier: GPL-2.0-or-later
// Stage04 Q31 guarded exact spectral cells. No RF qualification implied.
// Binary32 RN-even, ordinary non-reassociated FP operations.
#pragma once
#include <cstdint>
#include <cstring>
namespace neptun_indicator::simple_spectral_q31 {
inline constexpr float log2_nodes[33]={
    0x0.0p+0f,0x1.6bad38p-5f,0x1.663f70p-4f,0x1.08c588p-3f,
    0x1.5c01a4p-3f,0x1.acf5e2p-3f,0x1.fbc16cp-3f,0x1.24407ap-2f,
    0x1.49a784p-2f,0x1.6e221cp-2f,0x1.91bba8p-2f,0x1.b47ec0p-2f,
    0x1.d6753ep-2f,0x1.f7a856p-2f,0x1.0c1050p-1f,0x1.1bf312p-1f,
    0x1.2b8034p-1f,0x1.3abb40p-1f,0x1.49a784p-1f,0x1.584822p-1f,
    0x1.66a008p-1f,0x1.74b1fep-1f,0x1.82809ep-1f,0x1.900e62p-1f,
    0x1.9d5da0p-1f,0x1.aa7090p-1f,0x1.b74948p-1f,0x1.c3e9cap-1f,
    0x1.d053f6p-1f,0x1.dc899ap-1f,0x1.e88c6cp-1f,0x1.f45e08p-1f,1.0f};
inline constexpr uint32_t fraction_q31[100]={
    0x817b6f80u,0x847f89dcu,0x8795a045u,0x8abe1dfbu,0x8df970bau,0x914808ceu,0x94aa5922u,0x9820d74bu,
    0x9babfb9du,0x9f4c413au,0xa3022622u,0xa6ce2b43u,0xaab0d48du,0xaeaaa904u,0xb2bc32cdu,0xb6e5ff4au,
    0xbb289f24u,0xbf84a665u,0xc3faac87u,0xc88b4c8fu,0xcd37251cu,0xd1fed87fu,0xd6e30cd1u,0xdbe46c0au,
    0xe103a417u,0xe64166f3u,0xeb9e6abcu,0xf11b69d2u,0xf6b922e8u,0xfc785924u,0x812cea1cu,0x842f303fu,
    0x87436788u,0x8a69faf4u,0x8da357feu,0x90efeeadu,0x945031a6u,0x97c49638u,0x9b4d946du,0x9eeba71du,
    0xa29f4bfbu,0xa66903a8u,0xaa4951c2u,0xae40bcfcu,0xb24fcf29u,0xb6771552u,0xbab71fcbu,0xbf108242u,
    0xc383d3d8u,0xc811af31u,0xccbab28du,0xd17f7fdbu,0xd660bcd0u,0xdb5f12fbu,0xe07b2fe1u,0xe5b5c50fu,
    0xeb0f8838u,0xf0893348u,0xf623847fu,0xfbdf3e8eu,0x80de9456u,0x83df075du,0x86f160a7u,0x8a160af3u,
    0x8d4d7377u,0x909809f9u,0x93f640d6u,0x97688d17u,0x9aef667du,0x9e8b4795u,0xa23cadc7u,0xa6041964u,
    0xa9e20dbdu,0xadd71131u,0xb1e3ad3fu,0xb6086e9du,0xba45e546u,0xbe9ca48eu,0xc30d433bu,0xc7985b93u,
    0xcc3e8b77u,0xd1007472u,0xd5debbd5u,0xdada0acau,0xdff30e6au,0xe52a77d9u,0xea80fc5au,0xeff75568u,
    0xf58e40d2u,0xfb4680d0u,0x80906e12u,0x838f0f16u,0x869f8b85u,0x89c24dd8u,0x8cf7c307u,0x90405a92u,
    0x939c8691u,0x970cbbc6u,0x9a9171aau,0x9e2b227fu};
inline constexpr uint32_t decade_q31[21]={
    0xbce50864u,0xec1e4a7du,0x9392ee8eu,0xb877aa32u,0xe69594beu,0x901d7cf7u,0xb424dc35u,
    0xe12e1342u,0x8cbccc09u,0xafebff0bu,0xdbe6feceu,0x89705f41u,0xabcc7711u,0xd6bf94d5u,
    0x8637bd05u,0xa7c5ac47u,0xd1b71758u,0x83126e97u,0xa3d70a3du,0xccccccccu,0x80000000u};
inline constexpr int8_t decade_exponent[21]={-67,-64,-60,-57,-54,-50,-47,-44,-40,-37,-34,-30,-27,-24,-20,-17,-14,-10,-7,-4,0};
inline constexpr uint16_t edge_fix[12]={326,399,426,499,526,599,726,1130,1210,1556,1688,1771};
static_assert(sizeof(fraction_q31)+sizeof(decade_q31)+sizeof(decade_exponent)+sizeof(edge_fix)==529,"edge extent");
inline uint32_t edge(unsigned i){
    const unsigned d=i/100u,r=i-d*100u;
    const uint64_t p=uint64_t(fraction_q31[r])*decade_q31[d];
    const bool upper=(p>>63)!=0;
    const unsigned e=unsigned(int(r/30u)+int(decade_exponent[d])+127+int(upper));
    const uint32_t hi=uint32_t(p>>32),lo=uint32_t(p),tail=hi&(upper?255u:127u);
    uint32_t v=(e<<23)+(upper?hi>>8:hi>>7)+unsigned(tail||lo)-(1u<<23);
    if((tail==0&&!lo)||tail>=(upper?254u:126u)){
        for(unsigned j=0;j<sizeof(edge_fix)/sizeof(*edge_fix);++j)
            if(edge_fix[j]==i){++v;break;}
    }
    return v;
}
#if defined(__GNUC__) && !defined(__clang__)
// Match the independently tested noncontracted estimate on the target.
__attribute__((optimize("fp-contract=off")))
#endif
inline bool convert(float p,int16_t& out){
    uint32_t u;std::memcpy(&u,&p,4);
    if(u<0x1e3ce509u||u>0x41200000u)return false;
    const uint32_t normalized=0x80000000u|((u&0x7fffffu)<<8);
    const uint32_t k=(normalized>>26)&31u;
    const float f=float(normalized&0x03ffffffu)*0x1p-26f;
    const float log2m=log2_nodes[k]+f*(log2_nodes[k+1]-log2_nodes[k]);
    const float qf=(3.010299956639812f*(float(int((u>>23)&255u)-127)+log2m))*10.0f;
    int q=int(qf+(qf>=0.0f?0.5f:-0.5f))+2000;
    if(q<0)q=0;else if(q>2100)q=2100;
    // Conservative guard tested over the full positive admitted domain.
    const float diff=qf-float(q-2000);
    if(diff>-0.49f&&diff<0.49f){out=int16_t(q-2000);return true;}
    while(q>0&&u<edge(unsigned(q-1)))--q;
    while(q<2100&&u>=edge(unsigned(q)))++q;
    out=int16_t(q-2000);return true;
}
}
