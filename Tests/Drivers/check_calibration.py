# SPDX-License-Identifier: GPL-2.0-only
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Fixtures"))
from production_source_fixture import source as production_source, method
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = production_source()
apply_cal = method(SOURCE, "CirrusAudioFixup", "applyCalibration")
efi_source = (
    ROOT / "CirrusAudioFixup/Firmware/Calibration/EFICalibrationSource.hpp"
).read_text()
efi_source = (
    efi_source[efi_source.index("namespace cirrus::firmware {") :]
    + "\nnamespace firmware = cirrus::firmware;\n"
)
calibration = apply_cal
gate_start = re.search(r"if\s*\(!applyCalibration\(amp,\s*image\.get\(\)\)\)", SOURCE).start()
m_boot = re.search(r"bool\s+booted\s*=\s*bringUpDSP\(amp\);", SOURCE[gate_start:])
gate_end = gate_start + m_boot.end()
gate = SOURCE[gate_start:gate_end]
preamble = r"""
#include "Firmware/Calibration/EFICalibration.hpp"
#include "Firmware/WMFW/WMFWFormat.hpp"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#define CIRRUS_LOG(...) ((void)0)
#define CIRRUS_ERR(...) ((void)0)
#define OSDynamicCast(T, p) dynamic_cast<T*>(p)
#define OSSwapLittleToHostInt16(x) (x)
#define OSSwapLittleToHostInt32(x) (x)
constexpr unsigned CS35L41_I2C_ADDR_LEFT=0x40, CS35L41_I2C_ADDR_RIGHT=0x41;
constexpr uint32_t kCalibrationAlgorithmId=0xCD;
constexpr const char* kCalibrationControls[]={"CAL_AMBIENT","CAL_R","CAL_STATUS","CAL_CHECKSUM"};
constexpr size_t kCalibrationControlCount=4;
constexpr unsigned TRACE_FIRMWARE=3, DIAG_CALIBRATION=30;
unsigned borrowedReads=0,outstandingRefs=0;
struct OSObject {
    unsigned refs=1;
    virtual ~OSObject()=default;
    void retain() { ++refs; ++outstandingRefs; }
    void release() { assert(refs>1); --refs; --outstandingRefs; }
};
struct OSString : OSObject {
    std::string value;
    static OSString* withCString(const char* v) { auto p=new OSString; p->value=v; return p; }
    void release() { delete this; }
};
struct OSData : OSObject {
    std::vector<uint8_t> bytes;
    uint32_t getLength() { if(refs<2) ++borrowedReads; return bytes.size(); }
    const void* getBytesNoCopy() { if(refs<2) ++borrowedReads; return bytes.data(); }
};
struct IORegistryEntry {
    static OSObject* data;
    static bool legacyOnly, useProperties;
    static std::map<std::string,OSObject*> optionsProperties,chosenProperties;
    bool chosen=false;
    static IORegistryEntry* fromPath(const char* path) { static IORegistryEntry options,chosen; chosen.chosen=true; return strstr(path,"/chosen")?&chosen:&options; }
    OSObject* getProperty(const char* name) { if(useProperties){auto& properties=chosen?chosenProperties:optionsProperties;auto it=properties.find(name);return it==properties.end()?nullptr:it->second;} return legacyOnly && strchr(name,':') ? nullptr : data; }
    OSObject* copyProperty(const char* name) { auto p=getProperty(name); if(p) p->retain(); return p; }
    void release() {}
};
OSObject* IORegistryEntry::data=nullptr;
bool IORegistryEntry::legacyOnly=false,IORegistryEntry::useProperties=false;
std::map<std::string,OSObject*> IORegistryEntry::optionsProperties,IORegistryEntry::chosenProperties;
std::map<std::string,uint32_t> args;
bool PE_parse_boot_argn(const char* name,void* p,size_t n) {
    assert(name[0]!='-');  // XNU reads every argument with a leading dash as 1.
    auto it=args.find(name); if(it==args.end()) return false;
    assert(n==4); memcpy(p,&it->second,4); return true;
}
// Independent producer layout; the driver reads bytes through the shared parser.
struct cs35l41_amp_cal_data {
 uint32_t calTarget[2],calTime[2];int8_t calAmbient;uint8_t calStatus;uint16_t calR;
} __attribute__((packed));
struct cs35l41_amp_efi_data {uint32_t size,count;cs35l41_amp_cal_data data[];} __attribute__((packed));
static_assert(sizeof(cs35l41_amp_cal_data)==20 && sizeof(cs35l41_amp_efi_data)==8);
struct FirmwareImage {};
struct WMFWParser {
    static bool missing;
    static bool resolveWordControl(const FirmwareImage&,const char* n,uint32_t id,RegionType type,uint32_t& address) {
        assert(id==0xCD && type==RegionType::XmUnpacked);
        address=strcmp(n,"CAL_AMBIENT")==0?0:strcmp(n,"CAL_R")==0?4:strcmp(n,"CAL_STATUS")==0?8:12;
        return !missing;
    }
};
bool WMFWParser::missing=false;
namespace cirrus::core { enum class AudioChannel : uint8_t { Left = 0, Right = 1 }; }
struct CS35L41Amp {
    uint8_t address=0x40; const char* name="L";
    void* registerIO=nullptr; uint8_t endpointIndex=0;
    bool firmwareValidated=false,playbackFaulted=false;
    cirrus::core::AudioChannel channel=cirrus::core::AudioChannel::Left;
};
using AmplifierState = CS35L41Amp;
namespace cirrus::devices::amplifiers::cs35l41::registers {
constexpr uint32_t kRegDieStatus1 = 0x00017040, kRegDieStatus2 = 0x00017044;
}
unsigned freedImages=0;
void* IOMalloc(size_t n) { return malloc(n); }
void IOFree(void* p,size_t) { ++freedImages; free(p); }
#include "Support/ScopedAllocation.hpp"
using namespace cirrus::devices::amplifiers::cs35l41;
class CirrusAudioFixup {
public:
    bool skip=false,booted=false,stopped=false;
    unsigned writes=0,reads=0,failWrite=0,failRead=0,corruptRead=0,failures=0;
    std::map<uint32_t,uint32_t> memory;
    std::map<std::string,std::string> properties;
    std::map<std::string,uint64_t> numbers;
    bool bootArgEnabled(const char*) { return skip; }
    void setProperty(const char* n,OSString* s) { properties[n]=s->value; }
    void setProperty(const char* n,uint64_t v,unsigned) { numbers[n]=v; }
    void publish(const AmplifierState& a,const char* n,const char* v) { properties[std::string(n)+"_"+a.name]=v; }
    void publish(const AmplifierState& a,const char* n,uint64_t v) { numbers[std::string(n)+"_"+a.name]=v; }
    void unpublish(const AmplifierState& a,const char* n) { auto key=std::string(n)+"_"+a.name; numbers.erase(key); properties.erase(key); }
    bool writeRegister(AmplifierState&,uint32_t r,uint32_t v,unsigned) {
        if(++writes==failWrite) return false; memory[r]=v; return true;
    }
    bool readRegister(AmplifierState&,uint32_t r,uint32_t* v,unsigned) {
        if(++reads==failRead) return false; *v=memory[r]; if(reads==corruptRead) *v^=1; return true;
    }
    void recordDiagnosticFailure(AmplifierState&,unsigned) { ++failures; }
    bool stopDSP(AmplifierState&) { stopped=true; return true; }
    bool bringUpDSP(AmplifierState&) { booted=true; return true; }
    bool phaseHalted=false;
    bool stopAfterDebugStage(const char*) { return phaseHalted; }
    bool applyCalibration(AmplifierState&,const FirmwareImage*);
    void boot(AmplifierState& amp,FirmwareImage* image);
};
"""
checks = r"""
unsigned failures=0;
void check(bool condition,const char* name) { if(!condition) { ++failures; printf("FAIL %s\n",name); } }
OSData efi(unsigned count=2) {
    OSData d; d.bytes.resize(48);
    cs35l41_amp_efi_data* p=(cs35l41_amp_efi_data*)d.bytes.data();
    p->size=48; p->count=count;
    p->data[0].calTime[0]=1; p->data[1].calTime[0]=1;
    p->data[0].calAmbient=23; p->data[0].calStatus=1; p->data[0].calR=5846;
    p->data[1].calAmbient=25; p->data[1].calStatus=1; p->data[1].calR=5933;
    return d;
}
int main() {
    using Calibration=cirrus::firmware::EFICalibration;
    {
        auto duplicate=efi();auto* table=(cs35l41_amp_efi_data*)duplicate.bytes.data();
        table->data[0].calTarget[0]=table->data[1].calTarget[0]=7;
        auto selected=Calibration::selectRecord(duplicate.bytes.data(),duplicate.bytes.size(),7,1);
        check(selected.record&&selected.index==0&&selected.duplicateTarget,"shared selector reports duplicate UID without changing first match");
        Calibration result{9,9,9};
        check(!Calibration::select(duplicate.bytes.data(),duplicate.bytes.size(),7,1,result)&&!result.resistance,
              "CS35L56 still rejects duplicate UID and clears output");
        IORegistryEntry::data=&duplicate;CirrusAudioFixup legacy;CS35L41Amp channel;FirmwareImage firmware;
        legacy.memory[0x17040]=7;
        check(legacy.applyCalibration(channel,&firmware)&&legacy.memory[4]==5846,"CS35L41 keeps first duplicate UID compatibility");
        std::vector<uint8_t> large(8+129*20);large[4]=129;large[16]=1;large[25]=1;large[26]=1;
        selected=Calibration::selectRecord(large.data(),large.size(),0,0);
        check(selected.record&&selected.index==0,"shared parser accepts bounded legacy tables above CS35L56 limit");
        check(!Calibration::select(large.data(),large.size(),0,0,result),"CS35L56 keeps 128-record limit");
        uint32_t count=99;
        check(!Calibration::recordCount(nullptr,48,count)&&!count,"null data clears record count");
        for(size_t length=0;length<48;++length)
            check(!Calibration::selectRecord(duplicate.bytes.data(),length,7,0).record,"truncated records never selected");
        std::vector<uint8_t> unaligned(49);memcpy(unaligned.data()+1,duplicate.bytes.data(),48);
        selected=Calibration::selectRecord(unaligned.data()+1,48,7,0);
        check(selected.record&&Calibration::decode(selected.record).resistance==5846,"unaligned EFI bytes decode safely");
        IORegistryEntry::data=nullptr;
    }
    IORegistryEntry::useProperties=true;
    OSData vendorData; OSObject invalidVendorData;
    const char* keys[]{"53559579-8753-4f5c-9130-e82acfb8d893:SmartAmpCalibrationData","SmartAmpCalibrationData",
                      "02f9af02-7734-4233-b43d-93fe5aa35db3:CirrusSmartAmpCalibrationData","CirrusSmartAmpCalibrationData"};
    for(auto* properties:{&IORegistryEntry::optionsProperties,&IORegistryEntry::chosenProperties})
        for(auto* key:keys){(*properties)[key]=&vendorData;auto* copied=firmware::copyEFICalibrationProperty();
            check(copied==&vendorData&&vendorData.refs==2,"all vendor keys copied from either registry node");copied->release();properties->clear();}
    IORegistryEntry::optionsProperties[keys[2]]=&vendorData;
    IORegistryEntry::chosenProperties[keys[0]]=&invalidVendorData;
    auto* preferred=firmware::copyEFICalibrationProperty();
    check(preferred==&invalidVendorData,"HP priority retained across nodes; wrong type not concealed by fallback");preferred->release();
    IORegistryEntry::optionsProperties.clear();IORegistryEntry::chosenProperties.clear();
    check(!firmware::copyEFICalibrationProperty(),"absent EFI property stays absent");
    check(vendorData.refs==1&&invalidVendorData.refs==1,"vendor lookup copy ownership balanced");
    IORegistryEntry::useProperties=false;
    FirmwareImage image; CS35L41Amp amp;
    CirrusAudioFixup absent;
    check(absent.applyCalibration(amp,&image) && absent.writes==0,"missing EFI never invents calibration");
    auto data=efi(); IORegistryEntry::data=&data;
    for(unsigned side=0;side<2;++side) {
        CirrusAudioFixup d; amp.address=side?0x41:0x40;
        amp.channel=side?cirrus::core::AudioChannel::Right:cirrus::core::AudioChannel::Left;
        check(d.applyCalibration(amp,&image),"valid EFI accepted");
        check(d.memory[0]==(side?25U:23U) && d.memory[4]==(side?5933U:5846U) &&
              d.memory[8]==1 && d.memory[12]==d.memory[4]+1,"EFI channel/ambient/checksum match Linux");
    }
    {
        CirrusAudioFixup swappedLeft, swappedRight;
        amp.channel=cirrus::core::AudioChannel::Left; amp.address=0x41;
        check(swappedLeft.applyCalibration(amp,&image) && swappedLeft.memory[4]==5846U,
              "swapped I2C address preserves logical Left channel calibration");
        amp.channel=cirrus::core::AudioChannel::Right; amp.address=0x40;
        check(swappedRight.applyCalibration(amp,&image) && swappedRight.memory[4]==5933U,
              "swapped I2C address preserves logical Right channel calibration");
    }
    amp.channel=cirrus::core::AudioChannel::Left;
    amp.address=0x40;
    auto targeted=data;
    auto* targets=(cs35l41_amp_efi_data*)targeted.bytes.data();
    targets->data[0].calTarget[0]=0x55667788; targets->data[0].calTarget[1]=0x11223344;
    targets->data[1].calTarget[0]=0xDDEEFF00; targets->data[1].calTarget[1]=0x99AABBCC;
    IORegistryEntry::data=&targeted;
    CirrusAudioFixup reordered;
    reordered.memory[0x17044]=0x99AABBCC; reordered.memory[0x17040]=0xDDEEFF00;
    check(reordered.applyCalibration(amp,&image) && reordered.memory[4]==5933,
          "silicon UID takes precedence over channel index");
    check(reordered.properties["Cirrus_Calibration_Selection_L"].find("reason=EXACT_SILICON_UID records=2 index=1")!=std::string::npos,
          "selection evidence retains UID priority and selected record index");
    CirrusAudioFixup mismatched;
    mismatched.memory[0x17044]=0x12345678; mismatched.memory[0x17040]=1;
    check(mismatched.applyCalibration(amp,&image) && mismatched.writes==0,
          "unmatched nonzero target is never applied to another speaker");
    check(mismatched.properties["Cirrus_Calibration_Selection_L"].find("NO_MATCHING_EFI_RECORD")!=std::string::npos,
          "missing calibration is distinguished from a mismatched target");
    CirrusAudioFixup zeroUid;
    check(zeroUid.applyCalibration(amp,&image) && zeroUid.memory[4]==5846,
          "zero silicon UID permits Linux index fallback");
    targets->data[1].calTime[0]=0;
    CirrusAudioFixup emptyTarget;
    emptyTarget.memory[0x17044]=0x99AABBCC; emptyTarget.memory[0x17040]=0xDDEEFF00;
    check(emptyTarget.applyCalibration(amp,&image) && emptyTarget.writes==0,
          "UID match cannot revive an unused timestamp slot");
    targets->data[1].calTime[0]=1;
    for(unsigned n=1;n<=2;++n) {
        CirrusAudioFixup d; d.failRead=n;
        check(!d.applyCalibration(amp,&image) && d.writes==0,
              "UID read failure blocks calibration writes");
        check(d.properties["Cirrus_Calibration_Status_L"]=="UID_READ_FAILED",
              "UID transport failure is not reported as missing calibration");
    }
    targets->data[0].calTarget[0]=targets->data[0].calTarget[1]=0;
    CirrusAudioFixup wildcard;
    wildcard.memory[0x17044]=0x12345678; wildcard.memory[0x17040]=1;
    check(wildcard.applyCalibration(amp,&image) && wildcard.memory[4]==5846,
          "wildcard entry permits index fallback");
    auto singleton=targeted;
    auto* single=(cs35l41_amp_efi_data*)singleton.bytes.data();
    single->count=1; single->data[0]=targets->data[1];
    IORegistryEntry::data=&singleton;
    amp.channel=cirrus::core::AudioChannel::Right;
    amp.address=0x41;
    CirrusAudioFixup outsideIndex;
    outsideIndex.memory[0x17044]=0x99AABBCC; outsideIndex.memory[0x17040]=0xDDEEFF00;
    check(outsideIndex.applyCalibration(amp,&image) && outsideIndex.memory[4]==5933,
          "UID lookup works even when channel index exceeds entry count");
    amp.channel=cirrus::core::AudioChannel::Left;
    amp.address=0x40;
    auto emptySlot=data;
    ((cs35l41_amp_efi_data*)emptySlot.bytes.data())->data[0].calTime[0]=0;
    IORegistryEntry::data=&emptySlot;
    CirrusAudioFixup unused;
    check(unused.applyCalibration(amp,&image) && unused.writes==0,
          "unused EFI slot leaves firmware defaults untouched");
    check(unused.properties["Cirrus_Calibration_Status_L"]=="NOT_AVAILABLE",
          "unused EFI slot is not reported as applied calibration");
    for(unsigned n=0;n<48;++n) {
        auto shortData=data; shortData.bytes.resize(n); IORegistryEntry::data=&shortData;
        CirrusAudioFixup d;
        check(!d.applyCalibration(amp,&image) && d.writes==0,"truncated EFI rejected before writes");
    }
    auto badCount=efi(0xFFFFFFFF); IORegistryEntry::data=&badCount;
    CirrusAudioFixup invalid;
    check(!invalid.applyCalibration(amp,&image) && invalid.writes==0,"oversized EFI count rejected");
    IORegistryEntry::data=&data;
    for(unsigned mode=0;mode<3;++mode) for(unsigned n=1;n<=4;++n) {
        CirrusAudioFixup d;
        if(mode==0) d.failWrite=n; else if(mode==1) d.failRead=n; else d.corruptRead=n;
        amp.firmwareValidated=false; d.boot(amp,&image);
        check(!d.booted && !amp.firmwareValidated && d.stopped && d.failures,"calibration fault blocks DSP boot");
        if(mode==0) check(d.writes==n,"write fault stops subsequent calibration writes");
    }
    IORegistryEntry::data=nullptr;
    args={{"cirruscalr0l",5846}};
    CirrusAudioFixup missingAmbient;
    check(!missingAmbient.applyCalibration(amp,&image) && !missingAmbient.writes,"boot override requires measured ambient");
    args["cirruscalambient"]=23;
    CirrusAudioFixup explicitData;
    check(explicitData.applyCalibration(amp,&image) && explicitData.memory[4]==5846,"explicit calibration accepted");
    for(auto invalidR:{0U,65536U,0xFFFFFFFFU}) {
        args["cirruscalr0l"]=invalidR; CirrusAudioFixup d;
        check(!d.applyCalibration(amp,&image) && !d.writes,"invalid R0 rejected");
    }
    args["cirruscalr0l"]=5846; args["cirruscalambient"]=128;
    CirrusAudioFixup badAmbient;
    check(!badAmbient.applyCalibration(amp,&image) && !badAmbient.writes,"ambient must fit EFI signed byte");
    args.clear(); IORegistryEntry::data=&data;
    WMFWParser::missing=true; CirrusAudioFixup missingControl;
    missingControl.boot(amp,&image);
    check(!missingControl.booted && missingControl.failures,"missing control blocks boot");
    WMFWParser::missing=false;
    CirrusAudioFixup normal; normal.boot(amp,&image);
    check(normal.booted && amp.firmwareValidated,"valid calibration permits boot");
    unsigned beforePhase=freedImages;
    CirrusAudioFixup phase; phase.phaseHalted=true; phase.boot(amp,&image);
    check(amp.firmwareValidated && !phase.booted,"firmware phase validates but never boots DSP");
    check(freedImages==beforePhase+1,"firmware debug halt releases the parsed image");
    IORegistryEntry::legacyOnly=true;
    CirrusAudioFixup legacy;
    check(legacy.applyCalibration(amp,&image),"unqualified EFI property fallback accepted");
    IORegistryEntry::legacyOnly=false;
    OSObject wrongType;
    IORegistryEntry::data=&wrongType;
    CirrusAudioFixup wrong;
    check(!wrong.applyCalibration(amp,&image) && wrong.writes==0,"wrong EFI property type rejected");
    check(wrongType.refs==1,"wrong-type property released");
    const char* expectedStatuses[]={"NOT_AVAILABLE","SKIPPED_BY_BOOT_ARG","CONTROL_RESOLUTION_FAILED",
        "INVALID_EFI_DATA","INVALID_BOOT_ARG_DATA","VERIFY_FAILED","VERIFY_FAILED","VERIFY_FAILED"};
    for(unsigned mode=0;mode<9;++mode) {
        args.clear(); IORegistryEntry::data=&data; WMFWParser::missing=false;
        CirrusAudioFixup d;
        CS35L41Amp right; right.name="R"; right.address=0x41; right.channel=cirrus::core::AudioChannel::Right;
        check(d.applyCalibration(amp,&image) && d.applyCalibration(right,&image),"seed both channel properties");
        check(d.numbers.size()==8,"both channels publish four verified values");
        if(mode==0) IORegistryEntry::data=nullptr;
        if(mode==1) d.skip=true;
        if(mode==2) WMFWParser::missing=true;
        if(mode==3) IORegistryEntry::data=&wrongType;
        if(mode==4) { IORegistryEntry::data=nullptr; args={{"cirruscalr0l",5846}}; }
        if(mode==5) d.failWrite=d.writes+1;
        if(mode==6) d.failRead=d.reads+1;
        if(mode==7) d.corruptRead=d.reads+1;
        bool ok=d.applyCalibration(amp,mode==8?nullptr:&image);
        check(ok==(mode<2),"repeat invocation preserves success/failure contract");
        for(auto field:{"R0","Ambient","Valid","Checksum"}) {
            check(!d.numbers.count(std::string("Cirrus_Calibration_")+field+"_L"),"repeat invocation clears old channel evidence");
            check(d.numbers.count(std::string("Cirrus_Calibration_")+field+"_R")==1,"other channel evidence preserved");
        }
        if(mode<8) check(d.properties["Cirrus_Calibration_Status_L"]==expectedStatuses[mode],"repeat status describes current attempt");
        else check(!d.properties.count("Cirrus_Calibration_Status_L"),"null image cannot retain successful status");
        if(mode==8) check(!d.properties.count("Cirrus_Calibration_Selection_L"),"null image clears old UID selection evidence");
        d.skip=false; d.failWrite=d.failRead=d.corruptRead=0;
        args.clear(); IORegistryEntry::data=&data; WMFWParser::missing=false;
        check(d.applyCalibration(amp,&image) && d.numbers.size()==8,"successful retry republishes current evidence");
    }
    check(borrowedReads==0,"EFI data retained throughout parsing");
    // Negative ambient temperature on 24-bit Halo XM hardware must pass masked readback.
    {
        struct Halo24Fixup : CirrusAudioFixup {
            bool writeRegister(AmplifierState& a,uint32_t r,uint32_t v,unsigned s) {
                return CirrusAudioFixup::writeRegister(a,r,v&0x00FFFFFFU,s);
            }
        } halo24;
        OSData cold=efi(2);
        auto* coldHdr=(cs35l41_amp_efi_data*)cold.bytes.data();
        coldHdr->data[0].calAmbient=-15;
        IORegistryEntry::data=&cold;
        amp.channel=cirrus::core::AudioChannel::Left; amp.address=0x40;
        check(halo24.applyCalibration(amp,&image),"negative ambient passes 24-bit XM readback");
        check(halo24.memory[0]==(uint32_t(-15)&0x00FFFFFFU),"negative ambient masked to 24-bit XM word");
        IORegistryEntry::data=&data;
    }
    check(outstandingRefs==0 && data.refs==1 && wrongType.refs==1,"property references balanced across all paths");
    printf("%s calibration: EFI bounds, UID priority/wildcards/mismatch, UID read faults, ownership, L/R values, 12 I/O faults, boot gate, repeated state transitions\n",failures?"FAIL":"PASS");
    return failures?1:0;
}
"""
# Replay the supplied EFI bytes, including per-silicon UID selection and real L/R R0.
import json

captured = json.loads(
    (ROOT / "Tests/Fixtures/Captured/ZenbookUM3402YAR.json").read_text()
)
raw = bytes.fromhex(captured["calibration_hex"])
replay = (
    r"""
    OSData captured;captured.bytes={CAPTURED_BYTES};
    IORegistryEntry::data=&captured;
    const auto* records=(const cs35l41_amp_efi_data*)captured.bytes.data();
    for(unsigned side=0;side<2;++side){
        CirrusAudioFixup d; amp.address=side?0x41:0x40;
        amp.channel=side?cirrus::core::AudioChannel::Right:cirrus::core::AudioChannel::Left;
        d.memory[0x17040]=records->data[side].calTarget[0];
        d.memory[0x17044]=records->data[side].calTarget[1];
        check(d.applyCalibration(amp,&image),"captured Zenbook EFI accepted");
        check(d.memory[4]==(side?CAPTURED_R:CAPTURED_L),"captured R0 matches Linux by silicon UID");
        check(d.properties["Cirrus_Calibration_Selection_L"].find("EXACT_SILICON_UID")!=std::string::npos,"captured UID used without machine-specific constants");
    }
    amp.channel=cirrus::core::AudioChannel::Left;
    IORegistryEntry::data=&data;
""".replace("CAPTURED_BYTES", ",".join(map(str, raw)))
    .replace("CAPTURED_L", str(captured["r0"][0]))
    .replace("CAPTURED_R", str(captured["r0"][1]))
)
checks = checks.replace(
    "    amp.channel=cirrus::core::AudioChannel::Left;\n    amp.address=0x40;\n    auto targeted=data;",
    replay + "    amp.channel=cirrus::core::AudioChannel::Left;\n    amp.address=0x40;\n    auto targeted=data;",
)
with tempfile.TemporaryDirectory(prefix="cirrus-calibration-") as directory:
    tmp = Path(directory)
    source = tmp / "check.cpp"
    (tmp / "IOKit").mkdir()
    (tmp / "IOKit/IOLib.h").write_text("#pragma once\n")
    source.write_text(
        preamble
        + efi_source
        + calibration
        + "\nvoid CirrusAudioFixup::boot(CS35L41Amp& amp,FirmwareImage*) {\n"
        + "cirrus::support::ScopedAllocation<FirmwareImage> image;\n"
        + gate
        + "\n}\n"
        + checks,
        encoding="utf-8",
    )
    exe = tmp / "check.exe"
    subprocess.run(
        [
            "g++",
            "-std=c++17",
            "-O0",
            "-I" + str(tmp),
            "-I" + str(ROOT / "CirrusAudioFixup"),
            str(source),
            "-o",
            str(exe),
        ],
        check=True,
    )
    subprocess.run([str(exe)], check=True)
