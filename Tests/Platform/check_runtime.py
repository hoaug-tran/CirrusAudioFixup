import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Fixtures"))
from production_source_fixture import method
from production_source_fixture import source as production_source, chip_state
import subprocess
import tempfile
from service_runtime_fixture import PRODUCTION_DRIVER, FIELDS, BIND, IOLIB

ROOT = Path(__file__).resolve().parents[2]
SOURCE = production_source()
HEADER = (ROOT / "CirrusAudioFixup/Service/CirrusAudioFixup.hpp").read_text(
    encoding="utf-8"
)


def function(name):
    return method(SOURCE, "CirrusAudioFixup", name)


names = [
    "checkProtectionStatus",
    "stopPlayback",
    "runBackgroundMonitor",
    "sendMailboxCommand",
    "unlockTestKey",
    "lockTestKey",
    "stopDSP",
    "bringUpDSP",
    "verifyDSPAlive",
    "handlePowerChange",
    "supportedHdaFormat",
    "publishDriverVerdict",
    "publishRuntimeStatus",
    "applyPLL",
    "applyASP",
    "applyRegisterSequence",
    "powerUpAmplifier",
    "verifyIdleConfiguration",
]
names.extend(
    [
        "configureCS35L41Interrupt",
        "monitorCS35L41",
        "validateCS35L41Playback",
        "commitCS35L41Playback",
        "snapshotDiagnostics",
        "stopRuntimePlayback",
        "configureAmplifierInterrupt",
        "amplifierInterruptReceived",
        "retryBringUpResources",
        "setupAudioEvents",
        "audioEventReceived",
    ]
)
functions = (
    "\n".join(function(name) for name in names)
    .replace(
        "CirrusAudioFixup::runBackgroundMonitor()", "CirrusAudioFixup::runMonitorStep()"
    )
    .replace(
        "void CirrusAudioFixup::runMonitorStep() {",
        "void CirrusAudioFixup::runMonitorStep() {\n if(!mAmplifierManager.bound() && bindAmplifierDrivers())mAmplifierManager.bringUp();",
    )
)

amp = chip_state()

LEGACY_CONSTANTS = r"""
#define CS35L41_SW_RESET 0x00000020
#define CS35L41_SW_RESET_VAL 0x5A000000
#define CS35L41_TEST_KEY_CTL 0x00000040
#define CS35L41_IRQ1_STATUS4 0x0001001C
#define CS35L41_OTP_BOOT_DONE 0x00000002
#define CS35L41_IRQ1_STATUS3 0x00010018
#define CS35L41_OTP_BOOT_ERR 0x80000000
#define CS35L41_IRQ1_RAW_STATUS3 0x00010098
#define CS35L41_BST_EN_MASK 0x00000030
#define CS35L41_PROTECTION_MASK 0x800281C0
#define CS35L41_IRQ1_MASK1 0x00010110
#define CS35L41_IRQ1_MASK2 0x00010114
#define CS35L41_IRQ1_MASK3 0x00010118
#define CS35L41_IRQ1_MASK4 0x0001011C
#define CS35L41_IRQ2_MASK1 0x00010910
#define CS35L41_IRQ2_MASK2 0x00010914
#define CS35L41_IRQ2_MASK3 0x00010918
#define CS35L41_IRQ2_MASK4 0x0001091C
#define CS35L41_PLL_CLK_CTRL 0x00002C04
#define CS35L41_DSP_CLK_CTRL 0x00002C08
#define CS35L41_GLOBAL_CLK_CTRL 0x00002C0C
#define CS35L41_SP_RATE_CTRL 0x00004804
#define CS35L41_SP_FORMAT 0x00004808
#define CS35L41_SP_FRAME_TX_SLOT 0x00004810
#define CS35L41_SP_FRAME_RX_SLOT 0x00004820
#define CS35L41_SP_TX_WL 0x00004830
#define CS35L41_SP_RX_WL 0x00004840
#define CS35L41_DAC_PCM1_SRC 0x00004C00
#define CS35L41_ASP_TX1_SRC 0x00004C20
#define CS35L41_ASP_TX2_SRC 0x00004C24
#define CS35L41_ASP_TX3_SRC 0x00004C28
#define CS35L41_ASP_TX4_SRC 0x00004C2C
#define CS35L41_DSP1_RX1_SRC 0x00004C40
#define CS35L41_DSP1_RX2_SRC 0x00004C44
#define CS35L41_DSP1_RX3_SRC 0x00004C48
#define CS35L41_DSP1_RX4_SRC 0x00004C4C
#define CS35L41_DSP1_RX5_SRC 0x00004C50
#define CS35L41_DSP1_RX6_SRC 0x00004C54
#define CS35L41_SP_HIZ_CTRL 0x0000480C
#define CS35L41_SP_ENABLES 0x00004800
#define CS35L41_AMP_DIG_VOL_CTRL 0x00006000
#define CS35L41_AMP_GAIN_CTRL 0x00006C04
#define CS35L41_GPIO1_CTRL1 0x00011008
#define CS35L41_GPIO2_CTRL1 0x0001100C
#define CS35L41_GPIO_PAD_CONTROL 0x0000242C
#define CS35L41_DSP1_RX1_RATE 0x02B80080
#define CS35L41_DSP1_RX2_RATE 0x02B80088
#define CS35L41_DSP1_RX3_RATE 0x02B80090
#define CS35L41_DSP1_RX4_RATE 0x02B80098
#define CS35L41_DSP1_RX5_RATE 0x02B800A0
#define CS35L41_DSP1_RX6_RATE 0x02B800A8
#define CS35L41_DSP1_RX7_RATE 0x02B800B0
#define CS35L41_DSP1_RX8_RATE 0x02B800B8
#define CS35L41_DSP1_TX1_RATE 0x02B80280
#define CS35L41_DSP1_TX2_RATE 0x02B80288
#define CS35L41_DSP1_TX3_RATE 0x02B80290
#define CS35L41_DSP1_TX4_RATE 0x02B80298
#define CS35L41_DSP1_TX5_RATE 0x02B802A0
#define CS35L41_DSP1_TX6_RATE 0x02B802A8
#define CS35L41_DSP1_TX7_RATE 0x02B802B0
#define CS35L41_DSP1_TX8_RATE 0x02B802B8
#define CS35L41_DSP1_CCM_CORE_CTRL 0x02BC1000
#define CS35L41_DSP1_CORE_SOFT_RESET 0x02B80010
#define CS35L41_DSP1_SYS_ID 0x025E0000
#define CS35L41_DSP1_SYS_VERSION 0x025E0004
#define CS35L41_DSP1_SYS_CORE_ID 0x025E0008
#define CS35L41_DSP_MBOX_1 0x00013000
#define CS35L41_DSP_MBOX_2 0x00013004
#define CS35L41_DSP_MBOX_2_REG 0x00013004
#define CS35L41_DSP_VIRT1_MBOX_1 0x00013020
#define CSPL_MBOX_CMD_RESUME 2
#define CSPL_MBOX_CMD_PAUSE 1
#define CSPL_MBOX_CMD_SPK_OUT_ENABLE 7
#define CSPL_MBOX_STS_RUNNING 0
#define CSPL_MBOX_STS_PAUSED 1
#define CSPL_MBOX_STS_RDY_FOR_REINIT 2
#define CS35L41_IRQ1_STATUS1 0x00010010
#define CS35L41_IRQ1_STATUS2 0x00010014
#define CS35L41_IRQ2_STATUS 0x00010804
#define HALO_CORE_EN 0x00000001
#define HALO_CORE_RESET 0x00000200
#define CS35L41_DSP1_MPU_LOCK_CONFIG 0x02BC3140
#define CS35L41_DSP1_MPU_XM_ACCESS0 0x02BC3000
#define CS35L41_DSP1_MPU_YM_ACCESS0 0x02BC3004
#define CS35L41_DSP1_MPU_WND_ACCESS0 0x02BC3008
#define CS35L41_DSP1_MPU_XREG_ACCESS0 0x02BC300C
#define CS35L41_DSP1_MPU_YREG_ACCESS0 0x02BC3010
#define CS35L41_PWR_CTRL1 0x00002014
#define CS35L41_PWR_CTRL1_REG 0x00002014
#define CS35L41_PWR_CTRL2 0x00002018
#define CS35L41_PWR_CTRL2_REG 0x00002018
#define CS35L41_PWR_CTRL3 0x0000201C
#define CS35L41_AMP_OUT_MUTE 0x00002024
#define CS35L41_DEVID_REG 0x00000000
#define CS35L41_REVID_REG 0x00000004
#define CS35L41_FABID_REG 0x00000008
#define CS35L41_OTPID_REG 0x00000010
#define CS35L41_PM_STS_REG 0x00002908
#define CS35L41_DEVICE_ID 0x35A40
"""

preamble = r"""
#include "Platform/Board/PlatformProfile.hpp"
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cassert>
#include <algorithm>
#include <map>
#include <vector>
#include <string>
#include "Diagnostics/DiagnosticTypes.hpp"
#include "Diagnostics/AttachmentState.hpp"
#include "Platform/HDA/HDAStreamWatcher.hpp"
#include "Runtime/AmplifierManager.hpp"
#include "Runtime/AmplifierHost.hpp"
#include "Devices/Amplifiers/CS35L41/RuntimeState.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/Tuning.hpp"
#include "Devices/Amplifiers/CS35L41/Playback.hpp"
#include "Devices/Amplifiers/CS35L41/CS35L41Device.hpp"
using UInt8=uint8_t;
using UInt16=uint16_t;
using UInt32=uint32_t;
using IOReturn=int;
struct RegisterSequence { UInt32 reg,mask,value,delayUs; bool updateBits; };
constexpr bool kOSBooleanTrue=true;
#define kVoodooI2CTransferKey "VoodooI2CTransfer"
#define kVoodooI2CTransfer10Bit 0x0001
static unsigned hostSleepCount = 0;
inline void IOSleep(unsigned) { ++hostSleepCount; }
static uint64_t hostNowNs = 0;
inline uint64_t mach_absolute_time() { return hostNowNs; }
static uint64_t playbackTimeMilliseconds() { return hostNowNs / 1000000; }
inline void absolutetime_to_nanoseconds(uint64_t n,uint64_t* p) { *p=n; }
struct OSString {
    std::string value;
    static OSString* withCString(const char* s) { return new OSString{s}; }
    void release() { delete this; }
};
struct Timer { unsigned scheduled=0,cancelled=0,lastDelay=0; void setTimeoutMS(unsigned delay) { ++scheduled; lastDelay=delay; } void cancelTimeout() { ++cancelled; } };
struct VoodooI2CTransferRequest { const UInt8* writeBuffer; UInt8* readBuffer; UInt16 writeLength; UInt16 readLength; UInt16 address; UInt16 flags; };
class IOService {
public:
    unsigned calls=0;
    int callPlatformFunction(const char*,bool,void*,void*,void*,void*) { ++calls; return 0; }
};
using Provider=IOService;
namespace cirrus::transport {
class VoodooI2CProvider {
    IOService* provider;
    UInt16 address;
    bool tenBit{false};
    IOReturn result{kIOReturnNotReady};
public:
    VoodooI2CProvider(IOService* p, UInt16 a, bool t = false) : provider(p), address(a), tenBit(t) {}
    bool transfer(const UInt8* writeBuffer, UInt16 writeLength, UInt8* readBuffer, UInt16 readLength) {
        if (!provider) { result=kIOReturnNotReady; return false; }
        VoodooI2CTransferRequest request{writeBuffer,readBuffer,writeLength,readLength,address,UInt16(tenBit ? kVoodooI2CTransfer10Bit : 0)};
        result=provider->callPlatformFunction(kVoodooI2CTransferKey,false,&request,nullptr,nullptr,nullptr);
        return result==0;
    }
    IOReturn lastReturn() const { return result; }
};
}
using namespace cirrus::diagnostics;
using namespace cirrus::devices::amplifiers::cs35l41;
bool gCirrusDebug = false;
"""

preamble += (
    '#include "Devices/Amplifiers/CS35L41/CS35L41DriverFactory.hpp"\n#include "Devices/Amplifiers/CS35L41/DSPControl.hpp"\n'
    + amp
    + "\nusing CS35L41Amp = AmplifierState;\n"
)

# Runtime fault positions exclude boot transactions. Preserve the existing
# simulated boot boundary, while running extracted production playback methods
# through a test-only hook adapter. Production orchestration is extracted in
# check_bringup; the complete owning driver is linked in check_cs35l41_driver.
RUNTIME_WRAPPER = r"""
class RuntimeFixtureHooks final : public cirrus::core::AmplifierLifecycleHooks {
    cirrus::core::AmplifierLifecycleHooks* chip;
    CirrusAudioFixup::FixtureHost& platform;
    IOReturn latch(IOReturn result) {
        if(result!=kIOReturnSuccess)platform.amp->playbackFaulted=true;
        return result;
    }
public:
    RuntimeFixtureHooks(cirrus::core::AmplifierLifecycleHooks* driver, CirrusAudioFixup::FixtureHost& p)
        : chip(driver), platform(p) {}
    ~RuntimeFixtureHooks() override { CirrusAudioFixup::destroyFixtureDriver(chip); }
    cirrus::core::AmplifierReport report() const override{return chip->report();}
    IOReturn prepareBringUpRetry(uint64_t now) override{return chip->prepareBringUpRetry(now);}
    IOReturn identify() override { return chip->identify(); }
    IOReturn authorizeBoard() override { return chip->authorizeBoard(); }
    IOReturn initialize() override { return latch(platform.owner->initializeCS35L41Hardware(*platform.amp)); }
    IOReturn loadFirmware() override { return latch(platform.owner->loadCS35L41Firmware(*platform.amp)); }
    IOReturn verifyReady() override { return latch(platform.owner->verifyCS35L41Ready(*platform.amp)); }
    IOReturn safeShutdown() override { return latch(platform.owner->shutdownCS35L41(*platform.amp)); }
    IOReturn startPlayback() override { return chip->startPlayback(); }
    IOReturn stopPlayback() override { return chip->stopPlayback(); }
    void captureDiagnostics() override { chip->captureDiagnostics(); }
    IOReturn configureInterrupt(bool enabled) override { return chip->configureInterrupt(enabled); }
    IOReturn handleInterrupt() override { return chip->handleInterrupt(); }
    bool managesPlaybackTransitions() const override { return chip->managesPlaybackTransitions(); }
    IOReturn runtimeTick(const cirrus::core::PlaybackContext& c) override { return chip->runtimeTick(c); }
    bool playbackNeedsPreparation() const override { return chip->playbackNeedsPreparation(); }
    bool playbackStartCancelled() const override { return chip->playbackStartCancelled(); }
    bool playbackPrepared() const override { return chip->playbackPrepared(); }
    bool playbackPending() const override { return chip->playbackPending(); }
    bool playbackFaulted() const override { return chip->playbackFaulted(); }
    bool validatePlayback(const cirrus::core::PlaybackContext& c) override { return chip->validatePlayback(c); }
    IOReturn cancelPlayback() override { return chip->cancelPlayback(); }
    cirrus::core::ObservedPlayback observedPlayback() const override { return chip->observedPlayback(); }
    cirrus::core::BringUpDisposition disposition() const override { return chip->disposition(); }
};
cirrus::core::AmplifierLifecycleHooks* createRuntimeFixture(const cirrus::platform::AmplifierDriverContext& c) {
    auto* driver=CirrusAudioFixup::createFixtureDriver(c);
    if(!driver)return nullptr;
    auto* p=static_cast<CirrusAudioFixup::FixtureHost*>(c.platformContext);
    return new RuntimeFixtureHooks(driver,*p);
}
"""
RUNTIME_BIND = BIND.replace(
    "createFixtureDriver,destroyFixtureDriver",
    "createRuntimeFixture,CirrusAudioFixup::destroyFixtureDriver",
)

mock = (
    r"""
#include "Platform/HDA/AudioRoutePolicy.hpp"
struct OSObject {};
namespace cirrus { namespace platform { namespace hda {
struct AudioEventSource {
    using Handler = void (*)(OSObject*, const AudioEventState&);
    static inline bool sHooksReady = true;
    static inline AudioEventSource* sCreated = nullptr;
    AudioEventState state;
    unsigned refreshes = 0;
    bool attached = false;
    bool allowAlternate = false;
    static bool hooksReady() { return sHooksReady; }
    static AudioEventSource* create(OSObject*, IOService*, Handler, bool allowAlternateHost = false) {
        if (!sCreated) return nullptr;
        sCreated->allowAlternate = allowAlternateHost;
        return sCreated;
    }
    bool attach() { attached = true; return true; }
    void refreshRoute() { ++refreshes; }
    void release() {}
    AudioEventState snapshot() { return state; }
    bool unchanged(uint32_t generation) { return generation == state.generation; }
};

}}}

struct WorkLoop {
    int addEventSource(void*) { return 0; }
    void removeEventSource(void*) {}
};
struct IOInterruptEventSource {
    bool enabled=true;
    void disable() { enabled=false; }
    void enable() { enabled=true; }
};
#define OSDynamicCast(type, object) reinterpret_cast<type*>(object)
class CirrusAudioFixup : public OSObject {
public:
"""
    + FIELDS
    + r"""
    void suspendCommunication() {}
    bool resumeCommunication() {return true;}
    struct NativeSPI { bool spiBound=false, spiAccessible=true; bool bound() const { return spiBound; } bool accessible() { return spiAccessible; } } mNativeSPI;
public:
    bool retryPlatformIdentity(){return false;}
    cirrus::diagnostics::RuntimeDiagnosticSnapshot mRuntimePublished[16]{};
    uint32_t mPublishedRuntimeStage=UINT32_MAX,mPublishedRuntimeCount=UINT32_MAX;
    void publishStatistics(){}
    bool mPlatformIdentityPending=false;
    bool mPlatformAuthorized=true;
    const cirrus::platform::PlatformProfile* mPlatformProfile=cirrus::platform::findPlatformProfile("CLSA0100");
    IOInterruptEventSource* mAmpInterrupt=nullptr;
    size_t mAmplifierCount{2};
    CS35L41Amp mAmplifiers[2]{};
    Timer* mProbeTimer=nullptr;
    Provider* mProvider=nullptr;
    bool mPowerAvailable=true,mStopping=false,mStartupFailed=false,mNeedsReinitialization=false,mResumePending=false,mWakeFailed=false,mStartupPending=false;
    bool mDebugPhaseHalted=false;
    void clearHdaCache() {}
    struct DummyPci { void release() {} };
    struct DummyMap { void release() {} };
    DummyPci* mAudioPciDev=nullptr;
    DummyMap* mAudioBarMap=nullptr;
    volatile uint8_t* mAudioBarBase=nullptr;
    bool mProbingAmplifiers=false;
    cirrus::platform::hda::HDAStreamState mHdaState;
    cirrus::platform::hda::AudioEventState mAudioState;
    cirrus::platform::hda::AudioEventSource* mAudioEvents=nullptr;
    IOService* mHdaPci=nullptr;
    WorkLoop mDefaultWorkLoop;
    WorkLoop* mWorkLoop=&mDefaultWorkLoop;
    uint32_t mAudioPrepareRetries=0;
    bool& mHdaConverterPrepared = mHdaState.converterPrepared;
    bool& mHdaControllerObserved = mHdaState.observed;
    bool& mHdaStreamActive = mHdaState.streamActive;
    bool& mHdaTopologyLogged = mHdaState.topologyLogged;
    uint8_t& mHdaLastDescriptor = mHdaState.lastDescriptor;
    uint8_t& mHdaLastStreamTag = mHdaState.lastStreamTag;
    uint16_t& mHdaLastFormat = mHdaState.lastFormat;
    uint32_t& mHdaMissCount = mHdaState.missCount;

    bool readonly=false;
    int mLastTransferReturn=0;
    bool bypass=false,pup=true,pdn=true,pll=true,mailbox=true,halo=true;
    unsigned ops=0,failAt=0,unmute=0,unmuteAfterFault=0,irqReads=0;
    unsigned mailboxReadsBeforeReply=0;
    uint32_t pendingMailboxStatus=0;
    unsigned syncCalls=0;
    unsigned restores=0;
    bool endStreamBeforeUnmute=false;
    bool streamEnded=false;
    unsigned startsAfterStreamEnd=0;
    unsigned failAllFrom=0;
    bool corruptRoute=false;
    bool stuckBoost=false;
    bool losePllAtPup=false;
    bool lockPllAtPup=false,changeRouteAtPup=false;
    uint32_t injectProtectionAtPup=0;
    bool failed=false;
    bool isolateEndpoints=false,suppressRightPup=false,failRightGain=false;
    uint64_t mailboxReadDelayNs=0;
    std::map<uint8_t,std::map<uint32_t,uint32_t>> endpointRegs;
    std::map<uint32_t,uint32_t> regs;
    std::map<std::string,std::string> properties;
    std::vector<std::pair<uint32_t,uint32_t>> writes;
    std::vector<uint32_t> reads;
    std::map<std::string,uint64_t> numericProperties;
    CirrusAudioFixup() {
        mAudioState = {true, true, true, true, 1};
        mHdaConverterPrepared=true; mHdaTopologyLogged=true;
        mHdaControllerObserved=true; mHdaStreamActive=true;
        mHdaLastStreamTag=1;
        auto& a=mAmplifiers[0]; a.name="host"; a.present=true; a.initialized=true;
        a.model=cirrus::core::AmplifierModel::CS35L41;
        a.monitorCount=1; a.firmwareValidated=true; a.dspAlive=true;
        a.haloStateRegister=0x02800398; a.haloHeartbeatRegister=0x0280039C;
        a.firmwareIdVersion=0x1500;
        regs[CS35L41_AMP_DIG_VOL_CTRL]=0xA678;
        regs[CS35L41_DSP_MBOX_2_REG]=CSPL_MBOX_STS_PAUSED;
        regs[CS35L41_DSP1_CCM_CORE_CTRL]=HALO_CORE_EN;
        regs[CS35L41_DSP1_SYS_ID]=1;
        regs[a.haloStateRegister]=2;
    }
    bool step() { ++ops; if(ops==failAt || (failAllFrom && ops>=failAllFrom)) { failed=true; return false; } return true; }
    bool readRegister(CS35L41Amp& a,uint32_t r,uint32_t* v,TraceSource=TRACE_OTHER) {
        auto& regs = isolateEndpoints ? endpointRegs[a.address] : this->regs;
        reads.push_back(r);
        if(!step()) return false;
        if(r==0x13004) hostNowNs+=mailboxReadDelayNs;
        if(r==0x10010) ++irqReads;
        if(r==0x13004 && mailboxReadsBeforeReply) {
            if(--mailboxReadsBeforeReply == 0)
                regs[r]=pendingMailboxStatus;
        }
        *v=r==0x10098 ? (pll?2:0) : r==0x02800398 ? (halo?2:0) :
            (corruptRoute && r==CS35L41_DAC_PCM1_SRC) ? 0 : regs[r];
        return true;
    }
    bool writeRegister(CS35L41Amp& a,uint32_t r,uint32_t v,TraceSource=TRACE_OTHER) {
        auto& regs = isolateEndpoints ? endpointRegs[a.address] : this->regs;
        writes.push_back({r,v});
        if(r==CS35L41_AMP_DIG_VOL_CTRL && (v==0x8000 || v==0x0000)) { ++unmute; if(failed) ++unmuteAfterFault; }
        if(!step()) return false;
        if(failRightGain && a.address==0x41 && r==0x6C04 && v!=0) { failed=true; return false; }
        if(r==0x10010) regs[r]&=~v;
        else if(r==0x2014) {
            bool was=regs[r]&1;
            if((v&1) && !was && streamEnded) ++startsAfterStreamEnd;
            regs[r]=v;
            if((v&1) && !was && pup && !(suppressRightPup && a.address==0x41)) regs[0x10010]|=0x1000000|injectProtectionAtPup;
            if((v&1) && !was && losePllAtPup) pll=false;
            if((v&1) && !was && lockPllAtPup) pll=true;
            if((v&1) && !was && changeRouteAtPup && mAudioEvents) {
                ++mAudioEvents->state.generation;
                mAudioEvents->state.speakers=false;
            }
            if(!(v&1) && was && pdn) regs[0x10010]|=0x800000;
        } else if(r==0x13020) {
            regs[r]=v;
            pendingMailboxStatus=v==CSPL_MBOX_CMD_PAUSE?CSPL_MBOX_STS_PAUSED:CSPL_MBOX_STS_RUNNING;
            if(mailbox && !mailboxReadsBeforeReply) regs[0x13004]=pendingMailboxStatus;
        } else if(r==CS35L41_PWR_CTRL2_REG && stuckBoost) regs[r]=v|0x20;
        else regs[r]=v;
        return true;
    }
    bool pollRegisterBit(CS35L41Amp& a,uint32_t r,uint32_t m,uint32_t exp,uint32_t,TraceSource=TRACE_OTHER) {
        if(!step()) return false;
        uint32_t val = 0;
        if(!readRegister(a, r, &val)) return false;
        return (val & m) == exp;
    }
    bool updateRegisterBits(CS35L41Amp& a,uint32_t r,uint32_t mask,uint32_t v,TraceSource s=TRACE_OTHER) {
        uint32_t old=0;
        return readRegister(a,r,&old,s) && writeRegister(a,r,(old&~mask)|(v&mask),s);
    }
    bool bulkRead(CS35L41Amp&,uint32_t,uint8_t* p,unsigned n,TraceSource=TRACE_OTHER) {
        if(!step()) return false; memset(p,0,n); return true;
    }
    bool synchronizeHdaStream() {
        if(endStreamBeforeUnmute && ++syncCalls>1) { streamEnded=true; mHdaStreamActive=false; }
        return mHdaStreamActive;
    }
    bool altHdaOptIn=false;
    bool bootArgEnabled(const char* name) {
        if(!strcmp(name,"-cirrushda")) return altHdaOptIn;
        return (strcmp(name,"-cirrusro")==0) ? readonly :
               (strcmp(name,"-cirrusnodsp")==0) ? bypass : false;
    }
    void setDiagnosticStage(CS35L41Amp&,DriverStage) {}
    template<class... T> void recordDiagnosticFailure(CS35L41Amp& a,DiagnosticFailure f,T...) {
        if(a.diagnostic.firstFailure==DIAG_OK) a.diagnostic.firstFailure=f;
        a.diagnostic.latestFailure=f;
    }
    void markDiagnosticSuccess(CS35L41Amp&,DriverStage) {}
    void setProperty(const char* p,const char* v) { properties[p]=v; }
    void setProperty(const char* p,OSString* v) { properties[p]=v->value; }
    void setProperty(const char* p,uint64_t v,unsigned) { numericProperties[p]=v; }
    void setProperty(const char*,bool) {}
    bool initializeCS35L41Device(CS35L41Amp&) { return false; }
    bool initializeHardwareErrata(CS35L41Amp&) { return false; }
    uint32_t calculateRegistersCRC32(CS35L41Amp&) { return 0; }
    void logPowerSnapshot(CS35L41Amp&) {}
    void logASPSnapshot(CS35L41Amp&) {}
    bool stopAfterDebugStage(const char*) {return false;}
    bool bootArgStrEquals(const char*,const char*) {return false;}
    bool applyGPIO(CS35L41Amp&) { return false; }
    bool configureHardware(CS35L41Amp&) { return false; }
    bool identityAvailable=false;
    unsigned identityInitializations=0;
    void discoverFirmware(CS35L41Amp& a) {
        a.firmwareIdentityPending=!identityAvailable;
    }
    void captureCS35L41FailureSnapshot(AmplifierState&,DiagnosticFailure){}
    IOReturn initializeCS35L41Hardware(CS35L41Amp& a){if(!a.firmwareIdentityPending)++identityInitializations;a.initialized=false;a.playbackActive=false;a.playbackFaulted=false;a.playbackStartCancelled=false;a.playbackStableCount=0;a.cleanupAttempts=0;a.pllRecoveryPending=false;a.pllRecoveryAttempts=0;a.pllRetryCooldown=0;a.clockWaitAfterCleanup=false;a.playbackTransition={};a.shutdownTransition={};a.bringUpDisposition=cirrus::core::BringUpDisposition::Continue;return 0;}
    IOReturn loadCS35L41Firmware(CS35L41Amp& a){a.bringUpDisposition=a.firmwareIdentityPending?cirrus::core::BringUpDisposition::Wait:cirrus::core::BringUpDisposition::Continue;return 0;}
    IOReturn verifyCS35L41Ready(CS35L41Amp& a){a.initialized=true;return 0;}
    IOReturn shutdownCS35L41(CS35L41Amp& a){bool stopped=stopPlayback(a);bool halted=stopDSP(a);a.initialized=false;a.firmwareValidated=false;return stopped&&halted?0:kIOReturnNotReady;}
    void bringUpAmplifiers(){if(mNeedsReinitialization)++restores;if(bindAmplifierDrivers())mAmplifierManager.bringUp();}
    void initializeFirmware(CS35L41Amp&) {}
    static const char* failureName(DiagnosticFailure) { return "failure"; }
    static const char* stageName(DriverStage) { return "stage"; }
    // Existing lifecycle tests drive the production callback until a pending
    // start completes. Dedicated step tests below inspect each callback.
    void runBackgroundMonitor() {
        if(!mAmplifierManager.bound() && bindAmplifierDrivers())mAmplifierManager.bringUp();
        runMonitorStep();
        for(unsigned tick=0; tick<150; ++tick) {
            bool pending=false;
            for(auto& a:mAmplifiers) pending |= a.present && (a.playbackTransition.pending() || a.shutdownTransition.pending());
            if(!pending) break;
            hostNowNs += 1000000;
            runMonitorStep();
        }
    }
"""
)

declarations = "\n".join(
    function(name).split("{", 1)[0].replace("CirrusAudioFixup::", "") + ";"
    for name in names
).replace("runBackgroundMonitor()", "runMonitorStep()")

declarations = declarations.replace(
    "void amplifierInterruptReceived(", "static void amplifierInterruptReceived("
).replace(
    "void audioEventReceived(", "static void audioEventReceived("
)

adapter = r"""
class ServiceRegisterIO : public cirrus::core::RegisterIO {
    CirrusAudioFixup* mService;
    CS35L41Amp& mAmplifier;
public:
    ServiceRegisterIO(CirrusAudioFixup* f, CS35L41Amp& a,TraceSource=TRACE_OTHER) : mService(f), mAmplifier(a) {}
    bool read(uint32_t reg,uint32_t* val) override {if(reg==0){*val=0x35a40;return true;}return mService->readRegister(mAmplifier,reg,val);}
    bool write(uint32_t reg, uint32_t val) override { return mService->writeRegister(mAmplifier, reg, val); }
    bool updateBits(uint32_t reg, uint32_t mask, uint32_t val) override { return mService->updateRegisterBits(mAmplifier, reg, mask, val); }
    bool pollBit(uint32_t r, uint32_t m, uint32_t e, uint32_t t) override { return mService->pollRegisterBit(mAmplifier, r, m, e, t); }
    bool bulkRead(uint32_t reg, uint8_t* buf, size_t len) override { return mService->bulkRead(mAmplifier, reg, buf, len); }
    bool bulkWrite(uint32_t, const uint8_t*, size_t) override { return true; }
};
"""

checks = r"""
int main() {

    // Stream changes require cleanup before preparing the replacement.
    for(unsigned changed=0;changed<2;++changed) {
        CirrusAudioFixup d;d.runBackgroundMonitor();assert(d.mAmplifiers[0].playbackActive);
        auto unmutes=d.unmute;
        if(changed==0)++d.mHdaLastStreamTag;else d.mHdaLastFormat=0x31;
        d.runBackgroundMonitor();
        assert(!d.mAmplifiers[0].playbackActive && !d.mAmplifiers[0].playbackFaulted && d.unmute==unmutes);
        d.runBackgroundMonitor();
        assert(d.mAmplifiers[0].playbackActive && d.unmute==unmutes+1);
    }
    // Recheck format changes after fast preparation retries expire.
    { CirrusAudioFixup d;Timer timer;d.mProbeTimer=&timer;
      d.mHdaStreamActive=false;d.mHdaLastFormat=0x4031;d.mAudioPrepareRetries=0;
      d.runBackgroundMonitor();assert(timer.scheduled && timer.lastDelay==250 && d.unmute==0);
      d.mHdaStreamActive=true;d.mHdaLastFormat=0x31;d.runBackgroundMonitor();
      assert(d.mAmplifiers[0].playbackActive && !d.mAmplifiers[0].playbackFaulted); }
    { CirrusAudioFixup d;Timer timer;d.mProbeTimer=&timer;
      d.mHdaStreamActive=false;d.mHdaLastFormat=0x4031;d.mAudioPrepareRetries=0;
      d.runBackgroundMonitor();assert(timer.scheduled && timer.lastDelay==250 && d.unmute==0);
      d.mHdaStreamActive=true;d.mHdaLastFormat=0x33;d.runBackgroundMonitor();
      assert(d.mAmplifiers[0].playbackActive && !d.mAmplifiers[0].playbackFaulted); }

    { CirrusAudioFixup d;d.runBackgroundMonitor();
      for(unsigned i=0;i<100;++i) {
        d.mAudioState.engineRunning=false;++d.mAudioState.generation;d.runBackgroundMonitor();
        assert(!d.mAmplifiers[0].playbackActive&&!d.mAmplifiers[0].playbackFaulted);
        assert(d.mAmplifierManager.stage()==cirrus::core::AmplifierStage::Ready);
        d.mAudioState.engineRunning=true;++d.mAudioState.generation;d.runBackgroundMonitor();
        assert(d.mAmplifiers[0].playbackActive&&!d.mAmplifiers[0].playbackFaulted);
      }
      assert(d.mAmplifierManager.stage()==cirrus::core::AmplifierStage::Playing); }

    { CirrusAudioFixup d;d.mAudioState={true,true,false,false,1};
      d.runBackgroundMonitor();assert(d.unmute==0 && !d.mAmplifiers[0].playbackActive);
      assert(d.properties["Cirrus_Playback_Route_Policy"]=="UNKNOWN_OUTPUT_ENGINE"); }
    // A running DMA stream alone cannot identify the selected output route.
    { CirrusAudioFixup unknownRoute;unknownRoute.mAudioState={};
      unknownRoute.runBackgroundMonitor();assert(unknownRoute.unmute==0);
      assert(unknownRoute.properties["Cirrus_Playback_Route_Policy"]=="UNKNOWN_OUTPUT_ROUTE"); }
    // Alternate host HDA drivers (NMXAudio, VoodooHDA, HDAUniversal) fail closed unless -cirrushda is set.
    { CirrusAudioFixup alt;Timer timer;alt.mProbeTimer=&timer;
      alt.mAudioState={true,true,true,true,1,cirrus::platform::hda::AudioHostDriver::NMXAudio,false,false};
      alt.runBackgroundMonitor();
      assert(alt.unmute==0 && !alt.mAmplifiers[0].playbackActive);
      assert(alt.properties["Cirrus_Audio_Driver"]=="NMX_AUDIO");
      assert(alt.properties["Cirrus_Playback_Route_Policy"]=="ALT_AUDIO_DRIVER_OPT_IN_REQUIRED");
      alt.altHdaOptIn=true;
      alt.runBackgroundMonitor();
      assert(alt.mAmplifiers[0].playbackActive && !alt.mAmplifiers[0].playbackFaulted);
      assert(alt.properties["Cirrus_Playback_Route_Policy"]=="SPEAKER_OUTPUT_SELECTED"); }
    // Registry-polled alternate hosts (VoodooHDA BL / aliased IOAudioFamily) re-arm idle polling at 100 ms.
    { CirrusAudioFixup polled;Timer timer;polled.mProbeTimer=&timer;polled.altHdaOptIn=true;
      polled.mAudioState={true,true,true,false,1,cirrus::platform::hda::AudioHostDriver::VoodooHDA,false,true};
      polled.runBackgroundMonitor();
      assert(polled.unmute==0 && timer.scheduled && timer.lastDelay==100);
      assert(polled.properties["Cirrus_Audio_Driver"]=="VOODOO_HDA");
      assert(polled.properties["Cirrus_Playback_Route_Policy"]=="OUTPUT_ENGINE_STOPPED"); }
    // Ambiguous speaker engines remain fail-closed even with -cirrushda.
    { CirrusAudioFixup amb;amb.altHdaOptIn=true;
      amb.mAudioState={false,false,false,false,1,cirrus::platform::hda::AudioHostDriver::VoodooHDA,true,false};
      amb.runBackgroundMonitor();
      assert(amb.unmute==0 && amb.properties["Cirrus_Playback_Route_Policy"]=="AMBIGUOUS_SPEAKER_ENGINE"); }
    {
        using namespace cirrus::devices::amplifiers::cs35l41;
        CirrusAudioFixup stereo;
        stereo.isolateEndpoints=true;
        stereo.suppressRightPup=true;
        stereo.mAmplifiers[0].address=0x40;
        stereo.mAmplifiers[1]=stereo.mAmplifiers[0];
        stereo.mAmplifiers[1].name="right";
        stereo.mAmplifiers[1].address=0x41;
        stereo.endpointRegs[0x40]=stereo.regs;
        stereo.endpointRegs[0x41]=stereo.regs;
        hostSleepCount=0;
        for(unsigned i=0;i<6;++i) { stereo.runMonitorStep(); hostNowNs+=1000000; }
        assert(stereo.mAmplifiers[0].playbackTransition.phase==PlaybackPhase::Prepared);
        assert(stereo.mAmplifiers[1].playbackTransition.phase==PlaybackPhase::Pup);
        assert(stereo.unmute==0 && hostSleepCount==0);
        stereo.endpointRegs[0x41][0x10010]|=0x01000000;
        for(unsigned i=0;i<2;++i) { stereo.runMonitorStep(); hostNowNs+=1000000; }
        assert(stereo.mAmplifiers[0].playbackActive && stereo.mAmplifiers[1].playbackActive);
        assert(stereo.unmute==2 && hostSleepCount==0);

        for(uint32_t corrupted : {0x4804U,0x4808U,0x4830U,0x4840U,0x4C40U,
                                  0x4C44U,0x4C48U,0x4C4CU,0x4C50U,0x4C54U}) {
            CirrusAudioFixup changed;
            changed.isolateEndpoints=true; changed.suppressRightPup=true;
            changed.mAmplifiers[0].address=0x40;
            changed.mAmplifiers[1]=changed.mAmplifiers[0];
            changed.mAmplifiers[1].name="right"; changed.mAmplifiers[1].address=0x41;
            changed.endpointRegs[0x40]=changed.regs;
            changed.endpointRegs[0x41]=changed.regs;
            for(unsigned i=0;i<6;++i) { changed.runMonitorStep(); hostNowNs+=1000000; }
            assert(changed.mAmplifiers[0].playbackTransition.phase==PlaybackPhase::Prepared);
            changed.endpointRegs[0x40][corrupted]^=1;
            changed.endpointRegs[0x41][0x10010]|=0x01000000;
            changed.runBackgroundMonitor();
            assert(changed.unmute==0);
            assert(!changed.mAmplifiers[0].playbackActive && !changed.mAmplifiers[1].playbackActive);
        }

        CirrusAudioFixup failedPair;
        failedPair.isolateEndpoints=true;
        failedPair.failRightGain=true;
        failedPair.mAmplifiers[0].address=0x40;
        failedPair.mAmplifiers[1]=failedPair.mAmplifiers[0];
        failedPair.mAmplifiers[1].name="right";
        failedPair.mAmplifiers[1].address=0x41;
        failedPair.endpointRegs[0x40]=failedPair.regs;
        failedPair.endpointRegs[0x41]=failedPair.regs;
        failedPair.runBackgroundMonitor();
        assert(!failedPair.mAmplifiers[0].playbackActive && !failedPair.mAmplifiers[1].playbackActive);
        assert(failedPair.mAmplifiers[1].playbackFaulted);
        assert(failedPair.endpointRegs[0x40][0x6000]==0xA678 && failedPair.endpointRegs[0x41][0x6000]==0xA678);

        CirrusAudioFixup deadline;
        deadline.pup=false;
        for(unsigned i=0;i<3;++i) { deadline.runMonitorStep(); hostNowNs+=1000000; }
        assert(deadline.mAmplifiers[0].playbackTransition.phase==PlaybackPhase::Pup);
        hostNowNs+=100000000;
        deadline.runMonitorStep();
        assert(deadline.mAmplifiers[0].playbackFaulted && deadline.unmute==0);
        assert(deadline.mAmplifiers[0].diagnostic.firstFailure==DIAG_POWER_UP_TIMEOUT);
        deadline.runBackgroundMonitor();
        assert(!deadline.mAmplifiers[0].shutdownTransition.pending());

        for(auto phase : {PlaybackPhase::Resume, PlaybackPhase::Power, PlaybackPhase::Pup,
                          PlaybackPhase::Output, PlaybackPhase::Pll, PlaybackPhase::Prepared}) {
            CirrusAudioFixup cancelled;
            cirrus::platform::hda::AudioEventSource events;
            events.state={true,true,true,true,1};
            cancelled.mAudioEvents=&events;
            cancelled.mAmplifiers[0].firmwareIdVersion=0x1D00;
            if(phase==PlaybackPhase::Prepared) {
                cancelled.isolateEndpoints=true;
                cancelled.suppressRightPup=true;
                cancelled.mAmplifiers[0].address=0x40;
                cancelled.mAmplifiers[1]=cancelled.mAmplifiers[0];
                cancelled.mAmplifiers[1].name="right";
                cancelled.mAmplifiers[1].address=0x41;
                cancelled.endpointRegs[0x40]=cancelled.regs;
                cancelled.endpointRegs[0x41]=cancelled.regs;
            }
            bool reached=false;
            for(unsigned i=0;i<10 && !reached;++i) {
                cancelled.runMonitorStep();
                hostNowNs+=1000000;
                reached=cancelled.mAmplifiers[0].playbackTransition.phase==phase;
            }
            assert(reached);
            events.state.speakers=false;
            ++events.state.generation;
            hostSleepCount=0;
            cancelled.runBackgroundMonitor();
            assert(cancelled.unmute==0 && hostSleepCount==0);
            assert(!cancelled.mAmplifiers[0].playbackActive && !cancelled.mAmplifiers[0].shutdownTransition.pending());
        }

        CirrusAudioFixup shutdown;
        shutdown.mAudioState={true,true,true,true,1};
        shutdown.runBackgroundMonitor();
        shutdown.pdn=false;
        shutdown.mAudioState.speakers=false;
        ++shutdown.mAudioState.generation;
        hostSleepCount=0;
        shutdown.runMonitorStep();
        assert(shutdown.regs[0x6000]==0xA678 && shutdown.mAmplifiers[0].shutdownTransition.pending());
        assert(hostSleepCount==0);
        hostNowNs+=100000000;
        shutdown.runBackgroundMonitor();
        assert(shutdown.mAmplifiers[0].playbackFaulted && hostSleepCount==0);
        assert(shutdown.mAmplifiers[0].diagnostic.firstFailure==DIAG_POWER_DOWN_TIMEOUT);

        CirrusAudioFixup unsupported;
        unsupported.mAmplifiers[0].model=cirrus::core::AmplifierModel::CS35L56;
        unsupported.runMonitorStep();
        assert(unsupported.ops==0 && unsupported.unmute==0 && unsupported.mAmplifiers[0].playbackFaulted);
        // Linux-style final observations: time elapsed does not erase an
        // acknowledgement, but an unsatisfied condition still times out.
        for (auto phase : {PlaybackPhase::Resume, PlaybackPhase::Output, PlaybackPhase::Pup, PlaybackPhase::Pll}) {
            for (bool ready : {false,true}) {
                CirrusAudioFixup polled;
                polled.regs[0x2014]=1;
                polled.regs[0x2018]=0x3001;
                polled.regs[0x4C00]=0x32;
                polled.regs[0x4800]=0x10001;
                polled.regs[0x13004]=ready?0:1;
                polled.regs[0x10010]=ready?0x01000000:0;
                polled.pll=ready;
                ServiceRegisterIO io(&polled,polled.mAmplifiers[0]);
                PlaybackTransition transition;
                transition.phase=phase;
                transition.deadlineMs=1;
                auto result=Playback::advance(io,transition,200,true,0x1500);
                assert((result==PlaybackProgress::Failed)==!ready);
            }
        }
        for (auto phase : {ShutdownPhase::Pdn, ShutdownPhase::Pause}) {
            for (bool ready : {false,true}) {
                CirrusAudioFixup polled;
                polled.regs[0x10010]=ready?0x00800000:0;
                unsigned expected=phase==ShutdownPhase::Pause?1:0;
                polled.regs[0x13004]=ready?expected:2;
                ServiceRegisterIO io(&polled,polled.mAmplifiers[0]);
                ShutdownTransition transition;
                transition.phase=phase;
                transition.deadlineMs=1;
                Playback::shutdown(io,transition,200,true,0x1500);
                assert(transition.ok==ready);
                assert(!transition.pending() || transition.phase!=phase);
            }
        }
        CirrusAudioFixup slowBus;
        slowBus.runMonitorStep();
        slowBus.mailboxReadDelayNs=6000000;
        slowBus.runMonitorStep();
        assert(slowBus.unmute==0 && !slowBus.mAmplifiers[0].playbackFaulted);
        assert(slowBus.mAmplifiers[0].playbackTransition.phase==PlaybackPhase::Power);
        // A late callback must accept an already completed DSP command.
        CirrusAudioFixup lateMailbox;
        lateMailbox.runMonitorStep();
        hostNowNs+=30000000;
        lateMailbox.runMonitorStep();
        assert(!lateMailbox.mAmplifiers[0].playbackFaulted);
        assert(lateMailbox.mAmplifiers[0].playbackTransition.phase==PlaybackPhase::Power);
        CirrusAudioFixup expiredMailbox;
        expiredMailbox.mailbox=false;
        expiredMailbox.runMonitorStep();
        hostNowNs+=30000000;
        expiredMailbox.runMonitorStep();
        assert(expiredMailbox.unmute==0 && expiredMailbox.mAmplifiers[0].playbackFaulted);
        assert(expiredMailbox.mAmplifiers[0].diagnostic.firstFailure==DIAG_DSP_MAILBOX);
        for(unsigned version : {0x1500U, 0x1D00U}) {
        CirrusAudioFixup cleanupBaseline;
        cleanupBaseline.mAmplifiers[0].firmwareIdVersion=version;
        cleanupBaseline.mAudioState={true,true,true,true,1};
        cleanupBaseline.runBackgroundMonitor();
        cleanupBaseline.ops=0;
        cleanupBaseline.mAudioState.speakers=false;
        ++cleanupBaseline.mAudioState.generation;
        cleanupBaseline.runBackgroundMonitor();
        unsigned cleanupOperations=cleanupBaseline.ops;
        for(unsigned fault=1;fault<=cleanupOperations;++fault) {
            CirrusAudioFixup d;
            d.mAmplifiers[0].firmwareIdVersion=version;
            d.mAudioState={true,true,true,true,1};
            d.runBackgroundMonitor();
            d.ops=0;
            d.failAt=fault;
            d.mAudioState.speakers=false;
            ++d.mAudioState.generation;
            hostSleepCount=0;
            d.runBackgroundMonitor();
            assert(d.failed && d.mAmplifiers[0].playbackFaulted && d.unmute==1);
            assert(hostSleepCount==0 && !d.mAmplifiers[0].shutdownTransition.pending());
        }
        printf("PASS runtime shutdown version=0x%X single-I/O fault sweep (%u positions), no sleeping callbacks\n", version, cleanupOperations);
        }
        CirrusAudioFixup suspendedPreparation;
        for(unsigned i=0;i<3;++i) { suspendedPreparation.runMonitorStep(); hostNowNs+=1000000; }
        assert(suspendedPreparation.mAmplifiers[0].playbackTransition.phase==PlaybackPhase::Pup);
        suspendedPreparation.handlePowerChange(false);
        auto suspendedOps=suspendedPreparation.ops;
        suspendedPreparation.runMonitorStep();
        assert(suspendedPreparation.unmute==0 && suspendedPreparation.ops==suspendedOps);
        assert(!suspendedPreparation.mAmplifiers[0].initialized && !suspendedPreparation.mAmplifiers[0].playbackTransition.pending());
        puts("PASS asynchronous steps, delayed-peer stereo barrier, pair rollback and elapsed PUP deadline");
    }
    {
        CirrusAudioFixup immediate;
        AmplifierState endpoint {};
        endpoint.name = "mailbox";
        hostSleepCount = 0;
        assert(immediate.sendMailboxCommand(endpoint, CSPL_MBOX_CMD_PAUSE, CSPL_MBOX_STS_PAUSED));
        assert(hostSleepCount == 0);
        immediate.mailbox = false;
        hostSleepCount = 0;
        assert(!immediate.sendMailboxCommand(endpoint, CSPL_MBOX_CMD_RESUME, CSPL_MBOX_STS_RUNNING));
        assert(hostSleepCount == 5);
        immediate.mailbox = true;
        immediate.mailboxReadsBeforeReply = 6;
        hostSleepCount = 0;
        assert(immediate.sendMailboxCommand(endpoint, CSPL_MBOX_CMD_RESUME, CSPL_MBOX_STS_RUNNING));
        assert(hostSleepCount == 5);
    }
    {
        // A virtual-bank reply must not conceal a missing Linux CSPL reply.
        CirrusAudioFixup d;
        AmplifierState endpoint {};
        endpoint.name = "mailbox-bank";
        d.mailbox = false;
        d.regs[0x13004] = CSPL_MBOX_STS_PAUSED;
        d.regs[0x13024] = CSPL_MBOX_STS_RUNNING;
        hostSleepCount = 0;
        assert(!d.sendMailboxCommand(endpoint, CSPL_MBOX_CMD_RESUME, CSPL_MBOX_STS_RUNNING));
        assert(hostSleepCount == 5);
        for(unsigned sentinel : {0xFFFFFFFFU, 0x00FFFFFFU}) {
            d.regs[0x13004] = sentinel;
            hostSleepCount = 0;
            assert(!d.sendMailboxCommand(endpoint, CSPL_MBOX_CMD_RESUME, CSPL_MBOX_STS_RUNNING));
            assert(hostSleepCount == 0);
        }
        CirrusAudioFixup unreadable;
        AmplifierState failedEndpoint {};
        failedEndpoint.name = "mailbox-read";
        // Operation one delivers the command; operation two cannot read ACK.
        unreadable.failAt = 2;
        hostSleepCount = 0;
        assert(!unreadable.sendMailboxCommand(failedEndpoint, CSPL_MBOX_CMD_PAUSE, CSPL_MBOX_STS_PAUSED));
        assert(failedEndpoint.diagnostic.firstFailure == DIAG_DSP_MAILBOX);
        assert(failedEndpoint.diagnostic.latestFailure == DIAG_DSP_MAILBOX);
        assert(unreadable.ops == 2 && hostSleepCount == 0);
    }
    for(unsigned fmt : {0x11U,0x21U,0x31U,0x13U,0x23U,0x33U,0x931U,0x933U}) assert(CirrusAudioFixup().supportedHdaFormat(fmt));
    for(unsigned fmt : {0U,0x30U,0x32U,0x34U,0x35U,0x37U,0x4031U,0x831U,0x8031U,0x41U,0xB1U,0x2031U}) assert(!CirrusAudioFixup().supportedHdaFormat(fmt));
    for(unsigned version : {0x1500U,0x1D00U}) {
        CirrusAudioFixup baseline;
        baseline.mAmplifiers[0].firmwareIdVersion=version;
        baseline.runBackgroundMonitor();
        assert(baseline.mAmplifiers[0].playbackActive && baseline.unmute==1);
        unsigned count=baseline.ops;
        for(unsigned i=1;i<=count;i++) {
            CirrusAudioFixup d;
            d.mAmplifiers[0].firmwareIdVersion=version;
            d.failAt=i;
            d.runBackgroundMonitor();
            if(d.unmuteAfterFault) fprintf(stderr,"unmute after fault index=%u version=%X\n",i,version);
            assert(d.unmuteAfterFault==0);
            if(d.mAmplifiers[0].playbackFaulted) assert(!d.mAmplifiers[0].playbackActive);
        }
        printf("PASS playback version=0x%X single-I/O fault sweep (%u positions)\n",version,count);
    }
    for(unsigned mode=0;mode<4;mode++) {
        CirrusAudioFixup d;
        if(mode==0) d.pup=false;
        if(mode==1) d.pll=false;
        if(mode==2) d.mailbox=false;
        if(mode==3) { d.mAmplifiers[0].monitorCount=0; d.mAmplifiers[0].dspAlive=false; }
        d.runBackgroundMonitor();
        assert(!d.mAmplifiers[0].playbackActive && d.mAmplifiers[0].playbackFaulted && d.unmute==0);
    }
    CirrusAudioFixup shortStream;
    shortStream.endStreamBeforeUnmute=true;
    shortStream.runBackgroundMonitor();
    assert(shortStream.unmute==0 && !shortStream.mAmplifiers[0].playbackActive && !shortStream.mAmplifiers[0].playbackFaulted);
    shortStream.endStreamBeforeUnmute=false;
    shortStream.mHdaStreamActive=true; shortStream.streamEnded=false;
    shortStream.runBackgroundMonitor();
    assert(shortStream.mAmplifiers[0].playbackActive && shortStream.unmute==1);
    CirrusAudioFixup badRoute;
    badRoute.corruptRoute=true;
    badRoute.runBackgroundMonitor();
    assert(badRoute.unmute==0 && badRoute.mAmplifiers[0].playbackFaulted);
    CirrusAudioFixup noHda;
    noHda.mHdaControllerObserved=false;
    noHda.runBackgroundMonitor();
    assert(noHda.unmute==0);
    CirrusAudioFixup bypass;
    bypass.bypass=true;
    bypass.mAmplifiers[0].monitorCount=0;
    bypass.mAmplifiers[0].dspAlive=false;
    bypass.runBackgroundMonitor();
    assert(bypass.mAmplifiers[0].playbackActive && (bypass.regs[CS35L41_AMP_DIG_VOL_CTRL]==0x8000 || bypass.regs[CS35L41_AMP_DIG_VOL_CTRL]==0x0000));
    assert(bypass.regs[CS35L41_AMP_GAIN_CTRL]==0x84);
    unsigned bypassOps=bypass.ops;
    for(unsigned i=1;i<=bypassOps;i++) {
        CirrusAudioFixup d;
        d.bypass=true; d.mAmplifiers[0].monitorCount=0; d.mAmplifiers[0].dspAlive=false;
        d.failAt=i; d.runBackgroundMonitor();
        assert(d.unmuteAfterFault==0);
    }
    CirrusAudioFixup persistent;
    persistent.runBackgroundMonitor();
    persistent.failAllFrom=persistent.ops+1;
    for(unsigned i=0;i<8;i++) persistent.runBackgroundMonitor();
    assert(persistent.mAmplifiers[0].cleanupAttempts==3 && persistent.mAmplifiers[0].playbackFaulted);
    unsigned stoppedOps=persistent.ops;
    persistent.runBackgroundMonitor();
    assert(persistent.ops==stoppedOps);
    puts("PASS bypass fault sweep, short-stream recovery, bad route, missing HDA, bounded persistent cleanup");
    CirrusAudioFixup baseline;
    baseline.runBackgroundMonitor();
    baseline.ops=0;
    assert(baseline.stopPlayback(baseline.mAmplifiers[0]));
    unsigned count=baseline.ops;
    for(unsigned i=1;i<=count;i++) {
        CirrusAudioFixup d; d.runBackgroundMonitor(); d.ops=0; d.failAt=i;
        assert(!d.stopPlayback(d.mAmplifiers[0]));
        assert(d.mAmplifiers[0].playbackFaulted);
        assert(d.properties["Cirrus_Playback_Verdict_host"]!="SAFE_IDLE_VERIFIED");
    }
    for(unsigned mode=0;mode<2;mode++) {
        CirrusAudioFixup d; d.runBackgroundMonitor();
        if(mode==0) d.pdn=false; else d.mailbox=false;
        assert(!d.stopPlayback(d.mAmplifiers[0]));
        assert(d.mAmplifiers[0].playbackFaulted);
    }
    CirrusAudioFixup boot;
    assert(boot.bringUpDSP(boot.mAmplifiers[0]));
    assert(boot.verifyDSPAlive(boot.mAmplifiers[0]));
    for(unsigned i=1;i<=boot.ops;i++) {
        CirrusAudioFixup d; d.failAt=i;
        bool started=d.bringUpDSP(d.mAmplifiers[0]);
        bool healthy=started && d.verifyDSPAlive(d.mAmplifiers[0]);
        assert(!healthy);
        assert(d.unmute==0);
    }
    CirrusAudioFixup badBoot; badBoot.halo=false;
    assert(!badBoot.bringUpDSP(badBoot.mAmplifiers[0]));
    assert(!(badBoot.regs[CS35L41_DSP1_CCM_CORE_CTRL]&HALO_CORE_EN));
    Timer timer;
    CirrusAudioFixup power;
    power.mProbeTimer=&timer;
    power.runBackgroundMonitor();
    power.handlePowerChange(false);
    assert(!power.mPowerAvailable && !power.mAmplifiers[0].playbackActive);
    assert(!power.mAmplifiers[0].initialized && !power.mAmplifiers[0].firmwareValidated && !power.mAmplifiers[0].dspAlive);
    unsigned offOps=power.ops;
    power.runBackgroundMonitor(); power.handlePowerChange(false);
    assert(power.ops==offOps && timer.cancelled==1);
    power.handlePowerChange(true);
    assert(power.mPowerAvailable && !power.mNeedsReinitialization && power.restores==0 && power.mAmplifierManager.stage()==cirrus::core::AmplifierStage::Ready);
    assert(power.ops==offOps);
    power.mStopping=true; power.handlePowerChange(false); power.runBackgroundMonitor();
    assert(power.ops==offOps);
    CirrusAudioFixup ro; ro.readonly=true;
    ro.handlePowerChange(false); ro.runBackgroundMonitor(); ro.handlePowerChange(true);
    assert(ro.ops==0 && !ro.mNeedsReinitialization);
    CirrusAudioFixup dirty; dirty.runBackgroundMonitor(); dirty.pdn=false;
    dirty.handlePowerChange(false); dirty.handlePowerChange(true);
    assert(dirty.mAmplifiers[0].playbackFaulted && !dirty.mAmplifiers[0].initialized && dirty.restores==1);

    assert(power.properties["Cirrus_Driver_Verdict"]!="READY_DSP");
    assert(dirty.properties["Cirrus_Driver_Verdict"]=="FAULT_LATCHED");
    CirrusAudioFixup verdict;
    verdict.mAmplifiers[1]=verdict.mAmplifiers[0];
    verdict.mAmplifiers[1].address=0x41;verdict.mAmplifiers[1].channel=cirrus::core::AudioChannel::Right;
    assert(verdict.bindAmplifierDrivers());verdict.mAmplifierManager.bringUp();
    verdict.mAmplifiers[0].dspAlive=false;verdict.mAmplifiers[1].dspAlive=false;
    verdict.publishDriverVerdict();
    assert(verdict.properties["Cirrus_Driver_Verdict"]=="OUTPUT_DISABLED_DSP_UNVERIFIED");
    verdict.bypass=true; verdict.publishDriverVerdict();
    assert(verdict.properties["Cirrus_Driver_Verdict"]=="READY_BYPASS_EXPLICIT");
    puts("PASS HDA PCM format validation, PM quiesce/synchronous restore, repeated sleep, readonly PM and latched cleanup fault");
    puts("PASS cleanup fault sweep, PUP/PLL/mailbox/PDN timeouts, firmware gate, boot/stop checks");
    unsigned newFailures=0;
    auto checkNew=[&](bool ok,const char* name) { if(!ok) { fprintf(stderr,"FAIL %s\n",name); ++newFailures; } };
    CirrusAudioFixup stereoShort;
    stereoShort.mAmplifiers[1]=stereoShort.mAmplifiers[0]; stereoShort.mAmplifiers[1].name="right";stereoShort.mAmplifiers[1].address=0x41;stereoShort.mAmplifiers[1].channel=cirrus::core::AudioChannel::Right;
    stereoShort.endStreamBeforeUnmute=true;
    stereoShort.runBackgroundMonitor();
    checkNew(stereoShort.startsAfterStreamEnd==0 && stereoShort.unmute==0 &&
             !stereoShort.mAmplifiers[1].playbackFaulted,"second amp cannot start from HDA state invalidated by first amp");
    CirrusAudioFixup clock;
    clock.failAt=4;
    checkNew(!clock.applyPLL(clock.mAmplifiers[0]),"PLL configuration rejects status read failure");
    CirrusAudioFixup noClock;
    noClock.pll=false;
    checkNew(noClock.applyPLL(noClock.mAmplifiers[0]),"PLL configuration allows idle BCLK absence");
    for(unsigned slot=0;slot<2;++slot) {
        CirrusAudioFixup d;
        d.mAmplifiers[0].name=slot?"right":"left";
        d.mAmplifiers[0].channel=slot?cirrus::core::AudioChannel::Right:cirrus::core::AudioChannel::Left;
        d.regs[CS35L41_SP_FRAME_RX_SLOT]=0xABCDEF00;
        checkNew(d.applyASP(d.mAmplifiers[0]),"ASP channel setup");
        checkNew(d.regs[CS35L41_SP_FRAME_RX_SLOT]==(0xABCDEF00U|slot),"ASP slot selection preserves other fields");
    }
    CirrusAudioFixup external;
    external.regs[CS35L41_PWR_CTRL2_REG]=0x30;
    checkNew(external.powerUpAmplifier(external.mAmplifiers[0]) && !(external.regs[CS35L41_PWR_CTRL2_REG]&0x30),"external boost init disables internal boost");
    external.regs[CS35L41_SP_FORMAT]=0x20200200;
    external.regs[CS35L41_PWR_CTRL2_REG]|=0x20;
    checkNew(!external.verifyIdleConfiguration(external.mAmplifiers[0]),"idle verification rejects internal boost enabled");
    for(uint32_t bit : {0x80000000U,0x100U,0x8000U,0x20000U,0x40U,0x80U}) {
        CirrusAudioFixup initFault;
        initFault.regs[0x10010]=bit;
        checkNew(!initFault.powerUpAmplifier(initFault.mAmplifiers[0]),"idle init rejects protection fault");
        bool released=false;
        for(auto w:initFault.writes) if(w.first==0x2034) released=true;
        checkNew(!released,"idle init cannot release a protection fault to become ready");
        CirrusAudioFixup startFault;
        startFault.regs[0x10010]=bit;
        startFault.runBackgroundMonitor();
        checkNew(startFault.unmute==0 && startFault.mAmplifiers[0].playbackFaulted,"latched protection fault blocks start");
        CirrusAudioFixup activeFault;
        activeFault.runBackgroundMonitor(); activeFault.regs[0x10010]|=bit;
        activeFault.runBackgroundMonitor();
        checkNew(activeFault.mAmplifiers[0].playbackFaulted && !activeFault.mAmplifiers[0].playbackActive,"protection fault stops active playback");
        CirrusAudioFixup prepareFault;
        prepareFault.injectProtectionAtPup=bit; prepareFault.runBackgroundMonitor();
        checkNew(prepareFault.unmute==0 && prepareFault.mAmplifiers[0].playbackFaulted,"fault arriving during prepare blocks unmute");
    }
    for(unsigned fault=0;fault<6;++fault) {
        CirrusAudioFixup d; d.runBackgroundMonitor();
        if(fault==0) d.pll=false;
        if(fault==1) d.regs[0x13004]=0xFFFFFF;
        if(fault==2) d.halo=false;
        if(fault==3) d.regs[CS35L41_DSP1_CCM_CORE_CTRL]=0;
        if(fault==4) d.regs[CS35L41_PWR_CTRL1_REG]=0;
        if(fault==5) d.regs[CS35L41_PWR_CTRL2_REG]|=0x20;
        d.runBackgroundMonitor();
        checkNew(d.mAmplifiers[0].playbackFaulted && !d.mAmplifiers[0].playbackActive,"lost active hardware/DSP state stops playback");
    }
    CirrusAudioFixup ending;
    CirrusAudioFixup clockLostDuringPrepare;
    clockLostDuringPrepare.losePllAtPup=true;
    clockLostDuringPrepare.runBackgroundMonitor();
    checkNew(clockLostDuringPrepare.unmute==0 && clockLostDuringPrepare.mAmplifiers[0].playbackFaulted,
             "PLL loss during prepare blocks unmute");
    ending.runBackgroundMonitor(); ending.pll=false; ending.mHdaStreamActive=false;
    ending.runBackgroundMonitor(); ending.runBackgroundMonitor();
    checkNew(!ending.mAmplifiers[0].playbackFaulted && !ending.mAmplifiers[0].playbackActive,"normal HDA close with clocks stopped stays recoverable");
    CirrusAudioFixup stable;
    stable.runBackgroundMonitor(); stable.ops=0; stable.runBackgroundMonitor();
    unsigned activeOps=stable.ops;
    checkNew(stable.mAmplifiers[0].playbackActive && !stable.mAmplifiers[0].playbackFaulted && stable.unmute==1,"healthy active monitor does not repeat start");
    for(unsigned i=1;i<=activeOps;++i) {
        CirrusAudioFixup d; d.runBackgroundMonitor(); d.ops=0; d.failAt=i;
        d.runBackgroundMonitor();
        checkNew(d.mAmplifiers[0].playbackFaulted && !d.mAmplifiers[0].playbackActive,"active monitor I/O fault causes cleanup");
    }
    CirrusAudioFixup stuck;
    stuck.stuckBoost=true; stuck.runBackgroundMonitor();
    checkNew(stuck.unmute==0 && stuck.mAmplifiers[0].playbackFaulted &&
             stuck.properties["Cirrus_Playback_Verdict_host"]=="CLEANUP_UNVERIFIED","uncleared boost bit blocks unmute and safe-idle verdict");
    CirrusAudioFixup headphoneCycle;
    Timer headphoneTimer;
    headphoneCycle.mProbeTimer = &headphoneTimer;
    headphoneCycle.runBackgroundMonitor();
    assert(headphoneCycle.mAmplifiers[0].playbackActive);
    headphoneCycle.pll = false;
    headphoneCycle.pup = false;
    headphoneCycle.runBackgroundMonitor();
    checkNew(headphoneCycle.mAmplifiers[0].playbackFaulted && !headphoneCycle.mAmplifiers[0].playbackActive, "headphone plug stops playback");
    for(int tick = 0; tick < 250; ++tick) headphoneCycle.runBackgroundMonitor();
    checkNew(headphoneCycle.unmute == 1 && !headphoneCycle.mAmplifiers[0].playbackActive &&
             headphoneCycle.mAmplifiers[0].pllRecoveryPending && headphoneCycle.mAmplifiers[0].pllRecoveryAttempts == 0,
             "headphone clock absence stays muted without exhausting recovery");
    headphoneCycle.pup = true;
    headphoneCycle.pll = true;
    headphoneCycle.mAmplifiers[0].pllRetryCooldown = 20;
    for(int tick = 0; tick < 25; ++tick) headphoneCycle.runBackgroundMonitor();
    checkNew(!headphoneCycle.mAmplifiers[0].playbackFaulted && headphoneCycle.mAmplifiers[0].playbackActive, "headphone unplug restores speaker playback");
    for(int cycle = 0; cycle < 8; ++cycle) {
        headphoneCycle.pll = false;
        headphoneCycle.runBackgroundMonitor();
        headphoneCycle.pll = true;
        for(int tick = 0; tick < 25; ++tick) headphoneCycle.runBackgroundMonitor();
        checkNew(headphoneCycle.mAmplifiers[0].playbackActive, "fallback survives repeated clock returns");
    }
    CirrusAudioFixup coldStartNoClock;
    coldStartNoClock.pll = false;
    coldStartNoClock.pup = false;
    for(int tick = 0; tick < 150; ++tick) coldStartNoClock.runBackgroundMonitor();
    checkNew(coldStartNoClock.unmute == 0 && !coldStartNoClock.mAmplifiers[0].playbackActive &&
             coldStartNoClock.mAmplifiers[0].pllRecoveryPending && coldStartNoClock.mAmplifiers[0].pllRecoveryAttempts == 0,
             "cold start clock absence stays muted without exhausting recovery");
    coldStartNoClock.pup = true;
    coldStartNoClock.pll = true;
    for(int tick = 0; tick < 30; ++tick) coldStartNoClock.runBackgroundMonitor();
    checkNew(!coldStartNoClock.mAmplifiers[0].playbackFaulted && coldStartNoClock.mAmplifiers[0].playbackActive,
             "clock arrival after cold start recovers and starts playback");
    CirrusAudioFixup recoveryPowerFault;
    // Run the actual monitor body with completed output/engine observations.
    // Headphone selection must quiesce immediately even if its HDA stream and
    // the old speaker clock remain active throughout the route transition.
    CirrusAudioFixup eventDriver;
    const auto silentSnapshotOps = eventDriver.ops;
    eventDriver.snapshotDiagnostics(eventDriver.mAmplifiers[0], "QUIET RELEASE");
    checkNew(eventDriver.ops == silentSnapshotOps, "quiet snapshots perform no diagnostic I2C sweep");
    gCirrusDebug=true;
    eventDriver.snapshotDiagnostics(eventDriver.mAmplifiers[0], "REQUESTED DEBUG");
    checkNew(eventDriver.ops > silentSnapshotOps, "requested snapshots retain diagnostic I2C reads");
    gCirrusDebug=false;
    CirrusAudioFixup quietHealth;
    quietHealth.runBackgroundMonitor();
    quietHealth.ops=0;
    quietHealth.reads.clear();
    quietHealth.runBackgroundMonitor();
    const unsigned quietHealthOps=quietHealth.ops;
    checkNew(std::find(quietHealth.reads.begin(),quietHealth.reads.end(),0x025C0800)==quietHealth.reads.end(),
             "quiet health skips log-only timestamp read");
    checkNew(std::find(quietHealth.reads.begin(),quietHealth.reads.end(),0x10010)!=quietHealth.reads.end(),
             "quiet health retains protection status observation");
    checkNew(quietHealth.numericProperties.count("Cirrus_Playback_PrepareMs_host")==1,
             "successful commit publishes prepare duration");
    gCirrusDebug=true;
    quietHealth.ops=0;
    quietHealth.runBackgroundMonitor();
    checkNew(quietHealth.ops>quietHealthOps,"debug health retains extra diagnostic transfers");
    gCirrusDebug=false;
    CirrusAudioFixup delayedIdentity;
    Timer identityTimer;
    delayedIdentity.mProbeTimer=&identityTimer;
    auto& delayedAmp=delayedIdentity.mAmplifiers[0];
    delayedAmp.initialized=false;
    delayedAmp.firmwareIdentityPending=true;
    delayedAmp.firmwareIdentityDeadlineMs=playbackTimeMilliseconds()+30000;
    delayedIdentity.runMonitorStep();
    checkNew(!delayedAmp.playbackFaulted && delayedIdentity.unmute==0 && identityTimer.lastDelay==100,
             "absent codec identity waits without amp writes or permanent fault");
    delayedIdentity.identityAvailable=true;
    delayedIdentity.retryBringUpResources();
    checkNew(delayedIdentity.identityInitializations==1 && !delayedAmp.firmwareIdentityPending,
             "late codec identity resumes complete initialization once");
    delayedIdentity.retryBringUpResources();
    checkNew(delayedIdentity.identityInitializations==1,"ready identity does not repeat initialization");
    CirrusAudioFixup missingIdentity;
    auto& missingAmp=missingIdentity.mAmplifiers[0];
    missingAmp.firmwareIdentityPending=true;
    missingAmp.firmwareIdentityDeadlineMs=playbackTimeMilliseconds();
    assert(missingIdentity.bindAmplifierDrivers());missingIdentity.mAmplifierManager.bringUp();
    missingIdentity.retryBringUpResources();
    checkNew(missingAmp.playbackFaulted && !missingAmp.firmwareIdentityPending &&
             missingIdentity.mAmplifierManager.stage()==cirrus::core::AmplifierStage::Faulted,
             "identity wait expires with explicit failure instead of retrying forever");
    CirrusAudioFixup irqDriver;
    IOInterruptEventSource irqSource;
    irqDriver.mAmpInterrupt=&irqSource;
    assert(irqDriver.bindAmplifierDrivers() && irqDriver.mAmplifierManager.bringUp()==0);
    checkNew(irqDriver.configureAmplifierInterrupt(),"healthy reference amps configure protection IRQ");
    checkNew(irqDriver.regs[0x10110]==0x7FFD7E3F && irqDriver.regs[0x242C]==0x02000000,
             "IRQ setup matches Linux mask and GPIO2 open drain");
    checkNew(irqDriver.regs[0x11008]==0,"IRQ setup leaves GPIO1 supply untouched");
    irqDriver.regs[0x10010]=0x80;
    CirrusAudioFixup::amplifierInterruptReceived(reinterpret_cast<OSObject*>(&irqDriver),&irqSource,1);
    checkNew(!irqSource.enabled && irqDriver.mAmplifiers[0].playbackFaulted,
             "protection IRQ latches fault and disables level delivery");
    checkNew(irqDriver.properties["Cirrus_Amp_IRQ_Mode"]=="FAULT_LATCHED_IRQ_DISABLED","IRQ fault evidence survives polling fallback");
    checkNew(irqDriver.numericProperties.count("Cirrus_Runtime_0_IRQ_Return")==1 && irqDriver.numericProperties["Cirrus_Runtime_0_IRQ_Return"]<=UINT32_MAX,"IRQ native failure is published as raw 32 bits");
    checkNew(irqDriver.properties["Cirrus_Driver_Verdict"]=="FAULT_LATCHED","IRQ fault immediately updates aggregate verdict");
    CirrusAudioFixup irqActiveShutdown;
    IOInterruptEventSource irqActiveSource;
    Timer irqActiveTimer;
    irqActiveShutdown.mAmpInterrupt=&irqActiveSource;
    irqActiveShutdown.mProbeTimer=&irqActiveTimer;
    irqActiveShutdown.runBackgroundMonitor();
    checkNew(irqActiveShutdown.mAmplifiers[0].playbackActive,"active IRQ test reaches playback before protection fault");
    irqActiveTimer.lastDelay=100;
    irqActiveShutdown.regs[0x10010]=0x80;
    CirrusAudioFixup::amplifierInterruptReceived(reinterpret_cast<OSObject*>(&irqActiveShutdown),&irqActiveSource,1);
    checkNew(!irqActiveSource.enabled && irqActiveShutdown.mAmplifiers[0].playbackFaulted &&
                 irqActiveShutdown.mAmplifiers[0].shutdownTransition.pending() && irqActiveTimer.lastDelay==1,
             "protection IRQ during active playback re-arms 1 ms probe timer to finish pending async shutdown");
    for(unsigned step=0; step<8 && irqActiveShutdown.mAmplifiers[0].shutdownTransition.pending(); ++step) {
        irqActiveShutdown.runMonitorStep();
    }
    checkNew(!irqActiveShutdown.mAmplifiers[0].playbackActive && !irqActiveShutdown.mAmplifiers[0].shutdownTransition.pending() &&
                 irqActiveShutdown.mAmplifiers[0].cleanupAttempts==0 && irqActiveShutdown.mAmplifiers[0].playbackFaulted,
             "protection IRQ async shutdown completes to safe muted state and resets cleanupAttempts while keeping fault latched");
    // Reproducer A (Must Fix #1): 3 cycles of PLL loss + clean shutdown + headphone-event recovery must NOT leak cleanupAttempts to 3.
    {
        CirrusAudioFixup pllLeak;
        IOInterruptEventSource pllIrqSource;
        Timer pllTimer;
        pllLeak.mAmpInterrupt=&pllIrqSource;
        pllLeak.mProbeTimer=&pllTimer;
        pllLeak.mAudioState={true,true,true,true,1};
        for(unsigned cycle=0; cycle<3; ++cycle) {
            pllLeak.pll=true;
            pllLeak.mAudioState={true,true,true,true,cycle*2+1};
            pllLeak.runBackgroundMonitor();
            checkNew(pllLeak.mAmplifiers[0].playbackActive,"PLL leak test reaches active playback");
            pllLeak.pll=false;
            pllLeak.runBackgroundMonitor();
            checkNew(!pllLeak.mAmplifiers[0].playbackActive && pllLeak.mAmplifiers[0].playbackFaulted &&
                         pllLeak.mAmplifiers[0].pllRecoveryPending && pllLeak.mAmplifiers[0].cleanupAttempts==0,
                     "verified safe shutdown after PLL fault resets cleanupAttempts");
            pllLeak.mAudioState={true,false,true,false,cycle*2+2};
            pllLeak.runBackgroundMonitor();
            checkNew(!pllLeak.mAmplifiers[0].playbackFaulted && pllLeak.mAmplifiers[0].cleanupAttempts==0,
                     "headphone-event PLL recovery resets fault and cleanupAttempts");
        }
        pllLeak.pll=true;
        pllLeak.mAudioState={true,true,true,true,9};
        pllLeak.runBackgroundMonitor();
        checkNew(pllLeak.mAmplifiers[0].playbackActive && pllLeak.mAmplifiers[0].cleanupAttempts==0,
                 "4th playback cycle starts with cleanupAttempts==0");
        pllLeak.regs[0x10010]=0x80;
        CirrusAudioFixup::amplifierInterruptReceived(reinterpret_cast<OSObject*>(&pllLeak),&pllIrqSource,1);
        checkNew(pllLeak.mAmplifiers[0].shutdownTransition.pending() && pllTimer.lastDelay==1,
                 "protection IRQ after 3 headphone PLL recovery cycles still initiates mute shutdown");
        for(unsigned step=0; step<8 && pllLeak.mAmplifiers[0].shutdownTransition.pending(); ++step) {
            pllLeak.runMonitorStep();
        }
        checkNew(!pllLeak.mAmplifiers[0].playbackActive && pllLeak.mAmplifiers[0].playbackFaulted,
                 "protection IRQ after 3 headphone PLL recovery cycles completes hardware mute");
    }
    // Reproducer B (Must Fix #1): fault + suspend/resume must NOT leave stale cleanupAttempts across wake.
    {
        CirrusAudioFixup pmLeak;
        IOInterruptEventSource pmIrqSource;
        Timer pmTimer;
        pmLeak.mAmpInterrupt=&pmIrqSource;
        pmLeak.mProbeTimer=&pmTimer;
        pmLeak.runBackgroundMonitor();
        checkNew(pmLeak.mAmplifiers[0].playbackActive,"PM leak test reaches playback");
        pmLeak.regs[0x10010]=0x80;
        CirrusAudioFixup::amplifierInterruptReceived(reinterpret_cast<OSObject*>(&pmLeak),&pmIrqSource,1);
        checkNew(pmLeak.mAmplifiers[0].shutdownTransition.pending(),"fault starts pending shutdown before sleep");
        pmLeak.handlePowerChange(false);
        pmLeak.regs[0x10010]=0;
        pmLeak.handlePowerChange(true);
        checkNew(pmLeak.mAmplifiers[0].cleanupAttempts==0 && !pmLeak.mAmplifiers[0].playbackFaulted,
                 "wake reinitialization resets cleanupAttempts and stale fault");
        // Restore mock DSP/HDA readiness after wake (mock loadCS35L41Firmware does not reload DSP).
        pmLeak.mAmplifiers[0].firmwareValidated=true;
        pmLeak.mAmplifiers[0].dspAlive=true;
        pmLeak.mAmplifiers[0].monitorCount=1;
        pmLeak.regs[CS35L41_DSP1_CCM_CORE_CTRL]=HALO_CORE_EN;
        pmLeak.regs[pmLeak.mAmplifiers[0].haloStateRegister]=2;
        pmLeak.mHdaControllerObserved=pmLeak.mHdaStreamActive=pmLeak.mHdaConverterPrepared=true;
        pmLeak.mHdaLastStreamTag=1;
        pmLeak.mHdaLastFormat=0x0031;
        pmLeak.runBackgroundMonitor();
        checkNew(pmLeak.mAmplifiers[0].playbackActive,"post-wake playback activates cleanly");
        pmLeak.regs[0x10010]=0x80;
        CirrusAudioFixup::amplifierInterruptReceived(reinterpret_cast<OSObject*>(&pmLeak),&pmIrqSource,1);
        checkNew(pmLeak.mAmplifiers[0].shutdownTransition.pending() && pmTimer.lastDelay==1,
                 "post-wake protection IRQ still initiates mute shutdown");
        for(unsigned step=0; step<8 && pmLeak.mAmplifiers[0].shutdownTransition.pending(); ++step) {
            pmLeak.runMonitorStep();
        }
        checkNew(!pmLeak.mAmplifiers[0].playbackActive && pmLeak.mAmplifiers[0].playbackFaulted,
                 "post-wake protection IRQ completes hardware mute");
    }
    CirrusAudioFixup irqSetupFault;
    assert(irqSetupFault.bindAmplifierDrivers() && irqSetupFault.mAmplifierManager.bringUp()==0);
    irqSetupFault.failAt=2;
    checkNew(!irqSetupFault.configureAmplifierInterrupt() && irqSetupFault.regs[0x10110]==0xFFFFFFFF,
             "partial IRQ setup restores polling masks");
    CirrusAudioFixup spuriousIrq;
    irqSource.enabled=true;
    CirrusAudioFixup::amplifierInterruptReceived(reinterpret_cast<OSObject*>(&spuriousIrq),&irqSource,1);
    checkNew(!irqSource.enabled && !spuriousIrq.mAmplifiers[0].playbackFaulted,
             "unexplained shared level IRQ falls back without an interrupt storm");
    CirrusAudioFixup gatedPll;
    gatedPll.mAudioState = {true, true, true, true, 1};
    gatedPll.pll=false;
    gatedPll.lockPllAtPup=true;
    gatedPll.runBackgroundMonitor();
    checkNew(gatedPll.mAmplifiers[0].playbackActive,
             "speaker preparation supports PLL that locks only after GLOBAL_EN");
    checkNew(gatedPll.regs[CS35L41_AMP_DIG_VOL_CTRL] == 0x8000,
             "unmute retains Linux HDA high-pass at zero dB digital volume");
    CirrusAudioFixup tuned;
    tuned.mAmplifiers[0].tuningPcmGain=14;
    tuned.runBackgroundMonitor();
    checkNew(tuned.mAmplifiers[0].playbackActive && tuned.regs[CS35L41_AMP_GAIN_CTRL]==((14U<<5)|19U),
             "playback applies selected embedded tuning PCM gain and verifies it");
    CirrusAudioFixup partialStereo;
    Timer stereoTimer;
    partialStereo.mProbeTimer=&stereoTimer;
    partialStereo.mAudioState={true,true,true,true,1};
    partialStereo.mAudioPrepareRetries=40;
    partialStereo.mAmplifiers[1]=partialStereo.mAmplifiers[0];
    partialStereo.mAmplifiers[1].name="right";partialStereo.mAmplifiers[1].address=0x41;
    partialStereo.mAmplifiers[1].channel=cirrus::core::AudioChannel::Right;
    partialStereo.runBackgroundMonitor();
    partialStereo.mAmplifiers[1].playbackActive=false;
    partialStereo.mAmplifiers[1].playbackFaulted=true;
    partialStereo.mAmplifiers[1].pllRecoveryPending=true;
    partialStereo.mAmplifiers[1].diagnostic.latestFailure=DIAG_PLL_UNLOCKED;
    partialStereo.mAmplifiers[1].pllRecoveryAttempts=0;
    partialStereo.mHdaStreamActive=false;
    partialStereo.runBackgroundMonitor();
    checkNew(stereoTimer.lastDelay==5 && partialStereo.mAudioPrepareRetries==39,
             "active left channel does not delay pending right preparation");
    CirrusAudioFixup staleRoute;
    cirrus::platform::hda::AudioEventSource staleMailbox;
    staleMailbox.state = {true, true, true, true, 1};
    staleRoute.mAudioEvents=&staleMailbox;
    staleRoute.changeRouteAtPup=true;
    staleRoute.pup=false;
    staleRoute.runBackgroundMonitor();
    checkNew(staleRoute.unmute==0 && !staleRoute.mAmplifiers[0].playbackActive,
             "headphone event during power preparation prevents obsolete unmute");
    checkNew(staleRoute.irqReads<15 && !staleRoute.mAmplifiers[0].playbackFaulted &&
             staleRoute.mAmplifiers[0].diagnostic.latestFailure!=DIAG_POWER_UP_TIMEOUT,
             "cancelled preparation stops waiting without fabricating timeout faults");
    Timer eventTimer;
    eventDriver.mProbeTimer = &eventTimer;
    eventDriver.mAudioState = {true, true, true, true, 1};
    eventDriver.runBackgroundMonitor();
    checkNew(eventDriver.mAmplifiers[0].playbackActive, "speaker event starts output");
    eventDriver.mAudioState = {true, false, true, true, 2};
    auto timerCalls = eventTimer.scheduled;
    eventDriver.runBackgroundMonitor();
    checkNew(!eventDriver.mAmplifiers[0].playbackActive && !eventDriver.mAmplifiers[0].shutdownTransition.pending() &&
             eventTimer.scheduled - timerCalls <= 5,
             "headphone event completes bounded asynchronous cleanup");
    timerCalls = eventTimer.scheduled;
    const auto eventIdleOps = eventDriver.ops;
    for(int tick = 0; tick < 250; ++tick) eventDriver.runBackgroundMonitor();
    checkNew(eventDriver.ops == eventIdleOps && eventTimer.scheduled == timerCalls,
             "headphone state requires no amplifier I/O or timer rearming");
    eventDriver.pll = false;
    eventDriver.mHdaStreamActive = false;
    eventDriver.mAudioState = {true, true, true, true, 3};
    eventDriver.mAudioPrepareRetries = 40;
    const auto eventIdleWrites = eventDriver.writes.size();
    eventDriver.runBackgroundMonitor();
    checkNew(eventDriver.writes.size() == eventIdleWrites && eventTimer.lastDelay == 5,
             "speaker event waits for its HDA stream without power writes");
    for(int tick = 0; tick < 39; ++tick) eventDriver.runBackgroundMonitor();
    timerCalls = eventTimer.scheduled;
    eventDriver.runBackgroundMonitor();
    checkNew(eventTimer.scheduled == timerCalls+1 && eventTimer.lastDelay==250 && eventDriver.writes.size()==eventIdleWrites, "fast retries end in slow HDA-only watch without amplifier writes");
    eventDriver.pll = true;
    eventDriver.mHdaStreamActive = true;
    eventDriver.mAudioState.generation = 4;
    eventDriver.mAudioPrepareRetries = 40;
    eventDriver.runBackgroundMonitor();
    checkNew(eventDriver.mAmplifiers[0].playbackActive, "new ready speaker event restarts immediately");
    eventDriver.mAudioState = {true, true, true, false, 5};
    timerCalls = eventTimer.scheduled;
    eventDriver.runBackgroundMonitor();
    checkNew(!eventDriver.mAmplifiers[0].playbackActive && !eventDriver.mAmplifiers[0].shutdownTransition.pending() &&
             eventTimer.scheduled - timerCalls <= 5,
             "engine stop quiesces without persistent timer");
    timerCalls = eventTimer.scheduled;
    const auto stoppedEngineOps = eventDriver.ops;
    for(int tick = 0; tick < 250; ++tick) eventDriver.runBackgroundMonitor();
    checkNew(eventDriver.ops == stoppedEngineOps && eventTimer.scheduled == timerCalls,
             "stopped speaker engine requires no amplifier I/O or timer rearming");
    recoveryPowerFault.runBackgroundMonitor();
    recoveryPowerFault.pll = false;
    recoveryPowerFault.runBackgroundMonitor();
    recoveryPowerFault.pll = true;
    recoveryPowerFault.pup = false;
    for(int tick = 0; tick < 30; ++tick) recoveryPowerFault.runBackgroundMonitor();
    checkNew(recoveryPowerFault.mAmplifiers[0].playbackFaulted &&
             recoveryPowerFault.mAmplifiers[0].diagnostic.latestFailure == DIAG_POWER_UP_TIMEOUT &&
             recoveryPowerFault.unmute == 1, "power timeout with clock present remains latched");
    CirrusAudioFixup recoveryProtectionFault;
    recoveryProtectionFault.runBackgroundMonitor();
    recoveryProtectionFault.pll = false;
    recoveryProtectionFault.pup = false;
    recoveryProtectionFault.runBackgroundMonitor();
    for(int tick = 0; tick < 10; ++tick) recoveryProtectionFault.runBackgroundMonitor();
    recoveryProtectionFault.regs[0x10010] |= 0x80000000;
    for(int tick = 0; tick < 30; ++tick) recoveryProtectionFault.runBackgroundMonitor();
    recoveryProtectionFault.pll = true;
    recoveryProtectionFault.pup = true;
    for(int tick = 0; tick < 30; ++tick) recoveryProtectionFault.runBackgroundMonitor();
    checkNew(recoveryProtectionFault.mAmplifiers[0].playbackFaulted && recoveryProtectionFault.unmute == 1,
             "protection fault during clock wait prevents recovery");
    if(newFailures) return 1;
    CirrusAudioFixup latchedIo;
    latchedIo.runBackgroundMonitor(); latchedIo.failAt=latchedIo.ops+1; latchedIo.runBackgroundMonitor();
    latchedIo.failAt=0;
    unsigned afterFault=latchedIo.ops;
    for(unsigned i=0;i<20;++i) latchedIo.runBackgroundMonitor();
    assert(latchedIo.mAmplifiers[0].playbackFaulted && latchedIo.ops==afterFault && latchedIo.unmute==1);
    CirrusAudioFixup boundedPll;
    boundedPll.runBackgroundMonitor(); boundedPll.pll=false; boundedPll.runBackgroundMonitor();
    for(unsigned i=0;i<30;++i) boundedPll.runBackgroundMonitor();
    assert(boundedPll.mAmplifiers[0].playbackFaulted && boundedPll.mAmplifiers[0].pllRecoveryAttempts==3);
    CirrusAudioFixup halted; halted.mDebugPhaseHalted=true; halted.runBackgroundMonitor();
    assert(halted.ops==0 && halted.unmute==0);

    // Verify real setupAudioEvents() and audioEventReceived() compiled from CirrusAudioFixupRuntime.cpp.
    {
        CirrusAudioFixup setupTest;
        Timer setupTimer;
        IOService hdaPci;
        cirrus::platform::hda::AudioEventSource src;
        src.state = {true, true, true, false, 7, cirrus::platform::hda::AudioHostDriver::VoodooHDA, false, true};
        cirrus::platform::hda::AudioEventSource::sCreated = &src;
        cirrus::platform::hda::AudioEventSource::sHooksReady = false;
        setupTest.mHdaPci = &hdaPci;
        setupTest.mProbeTimer = &setupTimer;
        // Without -cirrushda and without hooks, setupAudioEvents returns false.
        assert(!setupTest.setupAudioEvents());
        // With -cirrushda, setupAudioEvents attaches and publishes IOAUDIO_REGISTRY_SYNC.
        setupTest.altHdaOptIn = true;
        assert(setupTest.setupAudioEvents() && src.attached && src.allowAlternate);
        assert(setupTest.properties["Cirrus_Audio_Driver"] == "VOODOO_HDA");
        assert(setupTest.properties["Cirrus_Audio_Event_Mode"] == "IOAUDIO_REGISTRY_SYNC");
        // audioEventReceived updates state, driver, event mode, and cancels timer before monitoring.
        cirrus::platform::hda::AudioEventState liveState = src.state;
        liveState.engineRunning = true;
        liveState.requiresRegistryPoll = false;
        liveState.generation = 8;
        src.state = liveState;
        CirrusAudioFixup::audioEventReceived(reinterpret_cast<OSObject*>(&setupTest), liveState);
        assert(setupTest.properties["Cirrus_Audio_Event_Mode"] == "IOAUDIO_FAMILY_EVENTS");
        assert(setupTimer.cancelled == 1);
        cirrus::platform::hda::AudioEventSource::sCreated = nullptr;
        cirrus::platform::hda::AudioEventSource::sHooksReady = true;
    }
    puts("PASS configuration, external boost invariants, protection and active-state loss checks");
}
"""

with tempfile.TemporaryDirectory(prefix="cirrus-runtime-check-") as directory:
    tmp = Path(directory)
    (tmp / "IOKit").mkdir()
    (tmp / "IOKit/IOLib.h").write_text(
        IOLIB.replace(
            "inline void IOSleep(unsigned){}", "inline void IOSleep(unsigned);"
        )
    )
    source = tmp / "runtime.cpp"
    source.write_text(
        preamble
        + LEGACY_CONSTANTS
        + mock
        + "\n"
        + declarations
        + "\n};\n"
        + adapter
        + PRODUCTION_DRIVER
        + RUNTIME_WRAPPER
        + RUNTIME_BIND
        + functions
        + checks,
        encoding="utf-8",
    )
    subprocess.run(
        [
            "g++",
            "-std=c++17",
            "-O0",
            "-I" + str(tmp),
            "-I" + str(ROOT / "CirrusAudioFixup"),
            str(source),
            "-o",
            str(tmp / "runtime.exe"),
        ],
        check=True,
    )
    subprocess.run([str(tmp / "runtime.exe")], check=True)
