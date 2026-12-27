# SPDX-License-Identifier: GPL-2.0-only
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Fixtures"))
from production_source_fixture import service_source
from production_source_fixture import method
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = service_source()


def function(name):
    return method(SOURCE, "CirrusAudioFixup", name)


preamble = r"""
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <string>
#include <map>
#include <cstring>
#include "Platform/HDA/HDAStreamState.hpp"
#include "Platform/HDA/HDAStreamWatcher.hpp"
#include "Service/ServiceTiming.hpp"
using UInt32=uint32_t;
constexpr int kIOReturnSuccess=0,kIOReturnNotFound=-1;
constexpr int STAGE_HDA_DETECT=0,DIAG_HDA_CONTROLLER=1,DIAG_HDA_STREAM_FORMAT=2;
constexpr int kIOPCIConfigVendorID=0,kIOPCIConfigDeviceID=2;
#define CIRRUS_LOG(...) ((void)0)
#define CIRRUS_ERR(...) ((void)0)
#define OSDynamicCast(T,p) dynamic_cast<T*>(p)
#define OSSafeReleaseNULL(p) do { if(p) { p->release(); p=nullptr; } } while(0)
struct OSString {
    std::string value;
    static OSString* withCString(const char* s) { return new OSString{s}; }
    void release() { delete this; }
};
struct IOMemoryMap {
    alignas(8) uint8_t bytes[0x900]{};
    unsigned releases=0;
    size_t length=sizeof(bytes);
    bool nullAddress=false;
    uintptr_t getVirtualAddress() { return nullAddress?0:reinterpret_cast<uintptr_t>(bytes); }
    size_t getLength() { return length; }
    void release() { ++releases; }
};
struct IOService { virtual ~IOService()=default; unsigned releases=0; void release() { ++releases; } };
struct IOPCIDevice:IOService {
    IOMemoryMap bar;
    bool noMap=false;
    bool inactive=false;
    bool isInactive() { return inactive; }
    unsigned maps=0;
    IOMemoryMap* mapDeviceMemoryWithRegister(unsigned) { ++maps; return noMap?nullptr:&bar; }
    const char* getName() { return "fake-HDEF"; }
    uint16_t configRead16(unsigned r) { return r==0?0x1022:0x15e3; }
};
namespace cirrus::support { IOPCIDevice* pciDeviceCast(IOService* entry) { return dynamic_cast<IOPCIDevice*>(entry); } }
class CirrusAudioFixup {
public:
    cirrus::platform::hda::HDAStreamState mHdaState;
    bool& mHdaConverterPrepared = mHdaState.converterPrepared;
    bool& mHdaControllerObserved = mHdaState.observed;
    bool& mHdaStreamActive = mHdaState.streamActive;
    bool& mHdaTopologyLogged = mHdaState.topologyLogged;
    uint8_t& mHdaLastDescriptor = mHdaState.lastDescriptor;
    uint8_t& mHdaLastStreamTag = mHdaState.lastStreamTag;
    uint16_t& mHdaLastFormat = mHdaState.lastFormat;
    uint32_t& mHdaMissCount = mHdaState.missCount;

    bool mPowerAvailable=true,mStopping=false,missing=false;
    unsigned lookups=0,diagFailures=0;
    size_t mAmplifierCount{2};
    int mAmplifiers[2]{};
    IOPCIDevice pci;
    IOPCIDevice* mHdaPci=nullptr;
    IOMemoryMap* mHdaMap=nullptr;
    const char* mHdaStatus=nullptr;
    void clearHdaCache();
    unsigned eventTeardowns=0;
    void teardownAudioEvents() { ++eventTeardowns; }
    std::map<std::string,std::string> properties;
    void write16(unsigned offset,uint16_t v) { memcpy(pci.bar.bytes+offset,&v,2); }
    void write32(unsigned offset,uint32_t v) { memcpy(pci.bar.bytes+offset,&v,4); }
    void stream(unsigned index,unsigned tag,bool output=true,uint16_t format=0x31) {
        write32(0x80+index*0x20,(tag<<20)|(output?1U<<19:0)|2);
        write16(0x80+index*0x20+0x12,format);
    }
    CirrusAudioFixup() { write16(0,0x1000); write32(8,1); stream(0,1); }
    IOService* audioController() { ++lookups; return missing?nullptr:&pci; }
    void setProperty(const char* p,OSString* v) { properties[p]=v->value; }
    void setDiagnosticStage(int&,int) {}
    template<class... T> void recordDiagnosticFailure(int&,T...) {++diagFailures;}
    bool synchronizeHdaStream();
    static bool supportedHdaFormat(uint16_t);
};
unsigned failures=0;
void check(bool ok,const char* label) { if(!ok) { ++failures; fprintf(stderr,"FAIL %s\n",label); } }
"""

checks = r"""
int main() {
    CirrusAudioFixup normal;
    check(normal.synchronizeHdaStream() && normal.mHdaLastDescriptor==0 && normal.mHdaLastStreamTag==1,"fixed output stream");
    normal.write32(0x80,0);
    check(!normal.synchronizeHdaStream() && normal.mHdaLastStreamTag==0,"RUN cleared invalidates stream");
    check(normal.lookups==1 && normal.pci.maps==1 && normal.pci.releases==0,"steady polls reuse controller and BAR");
    normal.clearHdaCache();
    check(normal.pci.releases==1 && normal.pci.bar.releases==1,"cache invalidation releases both references");
    normal.missing=true;
    check(!normal.synchronizeHdaStream() && normal.properties["Cirrus_HDA_Status"]=="MISSING",
          "controller disappearance replaces previous stream status immediately");
    CirrusAudioFixup missing; missing.missing=true;
    for(unsigned i=0;i<20;++i) check(!missing.synchronizeHdaStream(),"missing controller");
    check(missing.properties["Cirrus_HDA_Status"]=="MISSING_AFTER_20_POLLS","missing status");
    for(unsigned mode=0;mode<5;++mode) {
        CirrusAudioFixup d;
        if(mode==0) d.pci.noMap=true;
        if(mode==1) d.pci.bar.length=0x40;
        if(mode==2) d.pci.bar.nullAddress=true;
        if(mode==3) d.write16(0,0xFFFF);
        if(mode==4) d.pci.bar.length=0x90;
        check(!d.synchronizeHdaStream() && !d.mHdaControllerObserved,"invalid BAR/capability rejected");
        check(d.properties["Cirrus_HDA_Status"]!="OK" && !d.properties["Cirrus_HDA_Status"].empty(),"invalid BAR cannot report OK");
        check(d.pci.releases==1 && d.pci.bar.releases==(mode==0?0U:1U),"failure releases ownership");
    }
    CirrusAudioFixup reset;
    reset.write32(8,0);
    check(!reset.synchronizeHdaStream() && !reset.mHdaControllerObserved,"controller held in reset cannot be active");
    CirrusAudioFixup bidir;
    bidir.write16(0,0x1108);
    bidir.write32(0x80,0); bidir.stream(2,7);
    check(bidir.synchronizeHdaStream() && bidir.mHdaLastDescriptor==2 && bidir.mHdaLastStreamTag==7,"bidirectional output");
    bidir.stream(2,7,false);
    check(!bidir.synchronizeHdaStream(),"bidirectional input cannot trigger speakers");
    CirrusAudioFixup unsupported;
    unsupported.stream(0,1,true,0x4031);
    check(!unsupported.synchronizeHdaStream(),"44.1 kHz blocked by fixed 48 kHz ASP");
    for(unsigned tick=0;tick<100;++tick)check(!unsupported.synchronizeHdaStream(),"unsupported format remains blocked");
    check(unsupported.diagFailures==2,"unchanged unsupported format diagnosed once per amplifier");
    check(unsupported.properties["Cirrus_HDA_Last_Stream"].find("rate_hz=44100")!=std::string::npos,"dump explains rejected HDA rate");
    CirrusAudioFixup quad;
    quad.stream(0,1,true,0x33);
    check(quad.synchronizeHdaStream() && quad.mHdaLastFormat==0x33 && quad.mHdaConverterPrepared,
          "4-channel 48 kHz 24-bit output stream accepted");
    check(quad.properties["Cirrus_HDA_Last_Stream"].find("channels=4")!=std::string::npos &&
          quad.properties["Cirrus_HDA_Last_Stream"].find("compatible=1")!=std::string::npos,
          "dump records 4 channels and compatibility");
    quad.stream(0,1,true,0x31);
    check(quad.synchronizeHdaStream() && quad.mHdaLastFormat==0x31 && quad.mHdaConverterPrepared,
          "dynamic switch from 4-channel to stereo accepted");
    check(quad.properties["Cirrus_HDA_Last_Stream"].find("channels=2")!=std::string::npos,
          "dump reflects dynamic transition to 2 channels");
    quad.stream(0,1,true,0x33);
    check(quad.synchronizeHdaStream() && quad.mHdaLastFormat==0x33 && quad.mHdaConverterPrepared,
          "dynamic switch back to 4-channel accepted");
    for(uint16_t badFmt : {0x30U,0x32U,0x34U,0x35U,0x37U}) {
        CirrusAudioFixup unsupportedChannels;
        unsupportedChannels.stream(0,1,true,badFmt);
        check(!unsupportedChannels.synchronizeHdaStream(),"unsupported channel stream blocked");
        check(unsupportedChannels.diagFailures==2,"unsupported channel format diagnosed once per amplifier");
    }
    CirrusAudioFixup ambiguous;
    check(ambiguous.synchronizeHdaStream(),"initial unique stream before ambiguity");
    ambiguous.write16(0,0x2000); ambiguous.stream(1,2);
    check(!ambiguous.synchronizeHdaStream(),"multiple running outputs cannot identify speaker descriptor");
    check(ambiguous.properties["Cirrus_HDA_Status"]=="AMBIGUOUS_OUTPUT_STREAMS","ambiguous route has explicit status");
    check(!ambiguous.mHdaStreamActive&&!ambiguous.mHdaConverterPrepared&&!ambiguous.mHdaLastStreamTag,"ambiguity invalidates previous active stream state");
    CirrusAudioFixup unassigned;
    unassigned.write16(0,0x2000); unassigned.stream(1,0);
    check(unassigned.synchronizeHdaStream() && unassigned.mHdaLastDescriptor==0 &&
          unassigned.mHdaLastStreamTag==1,"unassigned later descriptor cannot erase the unique candidate");
    CirrusAudioFixup streamReset;
    streamReset.write32(0x80,(1U<<20)|3);
    check(!streamReset.synchronizeHdaStream(),"stream held in reset cannot trigger playback");
    CirrusAudioFixup asleep; asleep.mPowerAvailable=false;
    check(!asleep.synchronizeHdaStream() && asleep.lookups==0,"no PCI access while suspended");
    CirrusAudioFixup detached;
    detached.synchronizeHdaStream(); detached.pci.inactive=true; detached.missing=true;
    check(!detached.synchronizeHdaStream() && detached.pci.releases==1 && detached.pci.bar.releases==1,
          "termination invalidates cache before MMIO");
    check(detached.eventTeardowns>0, "controller termination detaches its audio event source");
    if(failures) return 1;
    puts("PASS HDA BAR bounds/ownership, controller reset, fixed/bidirectional streams, format, ambiguity and power guard");
}
"""

with tempfile.TemporaryDirectory(prefix="cirrus-hda-check-") as directory:
    tmp = Path(directory)
    source = tmp / "hda.cpp"
    source.write_text(
        preamble
        + function("clearHdaCache")
        + function("synchronizeHdaStream")
        + "\n"
        + function("supportedHdaFormat")
        + checks,
        encoding="utf-8",
    )
    subprocess.run(
        [
            "g++",
            "-std=c++17",
            "-O0",
            "-I",
            str(ROOT / "CirrusAudioFixup"),
            str(source),
            "-o",
            str(tmp / "hda.exe"),
        ],
        check=True,
    )
    subprocess.run([str(tmp / "hda.exe")], check=True)

# Matching iterators own borrowed candidates until release, including termination.
controller = function("audioController")
scoring = SOURCE[
    SOURCE.index("    constexpr uint16_t kVendorNvidia") : SOURCE.index("IOService* CirrusAudioFixup::audioController()")
]
fallback = controller[
    controller.index(
        '    OSDictionary* matching = serviceMatching("IOPCIDevice");'
    ) : controller.rfind("}")
]
lifetime = (
    r"""
#include <cassert>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include "Platform/HDA/HDAStreamWatcher.hpp"
struct OSObject { virtual ~OSObject()=default; };
struct OSData:OSObject { size_t getLength(){return 0;} void* getBytesNoCopy(){return nullptr;} };
struct IOService:OSObject {
 unsigned refs=1;bool selected=true;
 void retain(){assert(refs);++refs;}void release(){assert(refs);--refs;}
 OSObject* getProperty(const char*){return nullptr;}
 const char* getName(){return selected?"HDEF":"HDAU";}
};
struct IOPCIDevice:IOService { uint16_t configRead16(int){return selected?0x8086:0x10de;} };
static IOPCIDevice device;
struct OSDictionary {void release(){}};
struct OSIterator {bool read=false;OSObject* getNextObject(){if(read)return nullptr;read=true;return &device;}
 void release(){device.release();}};
static OSDictionary dict;static OSIterator iterator;
OSDictionary* serviceMatching(const char*){return &dict;}
OSIterator* getMatchingServices(OSDictionary*){return &iterator;}
constexpr int kIOPCIConfigVendorID=0;
#define OSDynamicCast(T,p) dynamic_cast<T*>(p)
namespace cirrus::support { IOPCIDevice* pciDeviceCast(IOService* entry) { return dynamic_cast<IOPCIDevice*>(entry); } }
namespace {
"""
    + scoring
    + "IOService* fallback(){\n"
    + fallback
    + r"""
}
int main(){
 auto* result=fallback();assert(result==&device&&device.refs==1);result->release();assert(!device.refs);
 device.refs=1;device.selected=false;iterator.read=false;
 assert(!fallback()&&!device.refs);
 puts("PASS HDA fallback retains selected controller before iterator release; rejected candidates released");
}
"""
)
with tempfile.TemporaryDirectory(prefix="cirrus-hda-lifetime-") as directory:
    tmp = Path(directory)
    (tmp / "lifetime.cpp").write_text(lifetime, encoding="utf-8")
    subprocess.run(
        [
            "g++",
            "-std=c++17",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-unused-function",
            "-Wno-unused-const-variable",
            "-I" + str(ROOT / "CirrusAudioFixup"),
            str(tmp / "lifetime.cpp"),
            "-o",
            str(tmp / "lifetime.exe"),
        ],
        check=True,
    )
    subprocess.run([str(tmp / "lifetime.exe")], check=True)
