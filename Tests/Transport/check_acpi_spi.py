# SPDX-License-Identifier: GPL-2.0-only
"""Exercise bounded production _CRS SPI decoding and malformed firmware data."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Fixtures"))
from host_build import sanitizer_flags
import tempfile, subprocess

ROOT = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="cirrus-acpi-spi-") as directory:
    p = Path(directory)
    (p / "IOKit").mkdir()
    (p / "IOKit/IOLib.h").write_text(
        "#pragma once\nusing IOReturn=int; constexpr int kIOReturnBadArgument=-1,kIOReturnSuccess=0,kIOReturnUnsupported=-2;\n"
    )
    (p / "test.cpp").write_text(r"""
#include <cassert>
#include <vector>
#include <cstring>
#include "Platform/ACPI/ACPISPIResources.hpp"
using namespace cirrus::transport;
std::vector<uint8_t> resource(unsigned cs=1,unsigned mode=0) {
    std::vector<uint8_t> d={0x8e,0,0,1,0,2,2,0,0,1,9,0,0x40,0x42,0x0f,0,8,
                           uint8_t(mode&1),uint8_t(mode>>1),uint8_t(cs),0};
    const char path[]="\\_SB.PC00.SPI1";
    d.insert(d.end(),path,path+sizeof(path));
    d[1]=uint8_t(d.size()-3); return d;
}
void end(std::vector<uint8_t>& d) { d.push_back(0x79); d.push_back(0); }
int main() {
    // Captured HP resource bytes are a regression fixture, not board policy.
    const std::vector<uint8_t> hpResource={0x8e,0x21,0x00,0x01,0x00,0x02,0x02,0x00,0x00,0x01,0x09,0x00,0x00,0x09,0x3d,0x00,0x08,0x00,0x00,0x00,0x00,0x5c,0x5f,0x53,0x42,0x2e,0x50,0x43,0x30,0x30,0x2e,0x53,0x50,0x49,0x30,0x00,0x8e,0x21,0x00,0x01,0x00,0x02,0x02,0x00,0x00,0x01,0x09,0x00,0x00,0x09,0x3d,0x00,0x08,0x00,0x00,0x01,0x00,0x5c,0x5f,0x53,0x42,0x2e,0x50,0x43,0x30,0x30,0x2e,0x53,0x50,0x49,0x30,0x00,0x8c,0x20,0x00,0x01,0x01,0x01,0x00,0x02,0x00,0x01,0x00,0x00,0x00,0x00,0x17,0x00,0x00,0x19,0x00,0x23,0x00,0x00,0x00,0x13,0x00,0x5c,0x5f,0x53,0x42,0x2e,0x47,0x50,0x49,0x30,0x00,0x8c,0x20,0x00,0x01,0x01,0x01,0x00,0x02,0x00,0x02,0x00,0x00,0x00,0x00,0x17,0x00,0x00,0x19,0x00,0x23,0x00,0x00,0x00,0x08,0x00,0x5c,0x5f,0x53,0x42,0x2e,0x47,0x50,0x49,0x30,0x00,0x8c,0x20,0x00,0x01,0x01,0x01,0x00,0x09,0x00,0x01,0x00,0x00,0x64,0x00,0x17,0x00,0x00,0x19,0x00,0x23,0x00,0x00,0x00,0x15,0x00,0x5c,0x5f,0x53,0x42,0x2e,0x47,0x50,0x49,0x30,0x00,0x8c,0x20,0x00,0x01,0x00,0x01,0x00,0x0d,0x00,0x01,0x00,0x00,0x64,0x00,0x17,0x00,0x00,0x19,0x00,0x23,0x00,0x00,0x00,0x15,0x00,0x5c,0x5f,0x53,0x42,0x2e,0x47,0x50,0x49,0x30,0x00,0x79,0x00};
    ACPISPIResources hpDecoded{};
    assert(parseACPISPIResources(hpResource.data(),hpResource.size(),hpDecoded)==ACPISPIResult::Success);
    assert(hpDecoded.count==2);
    for(unsigned i=0;i<2;++i){
        assert(hpDecoded.endpoints[i].endpoint.chipSelect==i);
        assert(hpDecoded.endpoints[i].endpoint.clockHz==4000000);
        assert(hpDecoded.endpoints[i].endpoint.mode==0);
        assert(!strcmp(hpDecoded.endpoints[i].source,"\\_SB.PC00.SPI0"));
    }

    ACPISPIResources out{};
    for(unsigned mode=0;mode<4;++mode) {
        auto d=resource(2,mode); end(d);
        assert(parseACPISPIResources(d.data(),d.size(),out)==ACPISPIResult::Success);
        assert(out.count==1 && out.endpoints[0].endpoint.chipSelect==2);
        assert(out.endpoints[0].endpoint.clockHz==1000000 && out.endpoints[0].endpoint.mode==mode);
        assert(!strcmp(out.endpoints[0].source,"\\_SB.PC00.SPI1"));
        for(size_t i=0;i<d.size();++i)
            assert(parseACPISPIResources(d.data(),i,out)==ACPISPIResult::Malformed);
    }
    auto d=resource(); auto second=resource(0); d.insert(d.end(),second.begin(),second.end()); end(d);
    assert(parseACPISPIResources(d.data(),d.size(),out)==ACPISPIResult::Success && out.count==2);
    auto previous=out;
    for(auto index : {3,6,7,9,16}) {
        auto bad=resource(); bad[index]=0xff; end(bad);
        assert(parseACPISPIResources(bad.data(),bad.size(),out)==ACPISPIResult::Unsupported);
        assert(!memcmp(&previous,&out,sizeof(out)));
    }
    for(auto index : {10,17,18,12,13,14,15}) {
        auto bad=resource();
        if(index>=12 && index<=15) for(int j=12;j<=15;++j) bad[j]=0;
        else bad[index]=0xff;
        end(bad);
        assert(parseACPISPIResources(bad.data(),bad.size(),out)==ACPISPIResult::Malformed);
    }
    auto v2=resource(); v2[3]=2; v2[6]=6; end(v2);
    assert(parseACPISPIResources(v2.data(),v2.size(),out)==ACPISPIResult::Success && out.endpoints[0].shared);
    auto bad=resource(); bad.back()='X'; end(bad);
    assert(parseACPISPIResources(bad.data(),bad.size(),out)==ACPISPIResult::Malformed);
    bad=resource(); bad[22]=0; end(bad);
    assert(parseACPISPIResources(bad.data(),bad.size(),out)==ACPISPIResult::Malformed);
    bad=resource(); end(bad); bad.push_back(0);
    assert(parseACPISPIResources(bad.data(),bad.size(),out)==ACPISPIResult::Malformed);
    std::vector<uint8_t> empty={0x79,0};
    assert(parseACPISPIResources(empty.data(),empty.size(),out)==ACPISPIResult::NoSPI && out.count==0);
    bad.clear(); for(size_t i=0;i<=ACPISPIResources::kMaxEndpoints;++i) { auto r=resource(i); bad.insert(bad.end(),r.begin(),r.end()); } end(bad);
    assert(parseACPISPIResources(bad.data(),bad.size(),out)==ACPISPIResult::TooManyEndpoints);
    bad.clear();for(size_t i=0;i<ACPISPIResources::kMaxEndpoints;++i){auto r=resource(i);bad.insert(bad.end(),r.begin(),r.end());}end(bad);
    assert(parseACPISPIResources(bad.data(),bad.size(),out)==ACPISPIResult::Success && out.count==ACPISPIResources::kMaxEndpoints);
    d=resource(); end(d); uint8_t sum=0; for(auto b:d) sum=uint8_t(sum+b); d.back()=uint8_t(0-sum);
    assert(parseACPISPIResources(d.data(),d.size(),out)==ACPISPIResult::Success);
    d.back()^=0x80;
    assert(parseACPISPIResources(d.data(),d.size(),out)==ACPISPIResult::Malformed);

    // Bus classification is committed only after the complete template validates.
    bool hasI2C=true;d=resource();end(d);
    assert(parseACPISPIResources(d.data(),d.size(),out,&hasI2C)==ACPISPIResult::Success && !hasI2C);
    std::vector<uint8_t> i2c(22,0);i2c[0]=0x8e;i2c[1]=19;i2c[3]=1;i2c[5]=1;i2c[6]=2;i2c[9]=1;i2c[10]=6;i2c[16]=0x40;i2c[18]='I';i2c[19]='2';i2c[20]='C';end(i2c);
    assert(parseACPISPIResources(i2c.data(),i2c.size(),out,&hasI2C)==ACPISPIResult::NoSPI && hasI2C && out.count==0);
    auto mixed=resource();mixed.insert(mixed.end(),i2c.begin(),i2c.end());
    assert(parseACPISPIResources(mixed.data(),mixed.size(),out,&hasI2C)==ACPISPIResult::Success && hasI2C && out.count==1);
    hasI2C=false;i2c[10]=255;
    assert(parseACPISPIResources(i2c.data(),i2c.size(),out,&hasI2C)==ACPISPIResult::Malformed && !hasI2C && out.count==1);
    // Sweep arbitrary buffers for bounds/undefined behavior under sanitizers.
    uint32_t rng=1;
    for(size_t n=1;n<512;++n) { std::vector<uint8_t> random(n);
        for(auto& b:random) { rng=rng*1664525+1013904223; b=uint8_t(rng>>24); }
        parseACPISPIResources(random.data(),random.size(),out);
    }
}
""")
    for flags in sanitizer_flags():
        subprocess.run(
            [
                "g++",
                "-std=c++17",
                "-Wall",
                "-Wextra",
                "-Werror",
                *flags,
                "-I" + str(p),
                "-I" + str(ROOT / "CirrusAudioFixup"),
                str(p / "test.cpp"),
                "-o",
                str(p / "test"),
            ],
            check=True,
        )
        subprocess.run([str(p / "test")], check=True)
print("PASS ACPI SPI resource decoding and bounded failures")
