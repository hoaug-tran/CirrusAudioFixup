# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the production hook, route policy, and mailbox code with an IOKit fixture."""

import plistlib
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
policy = (ROOT / "CirrusAudioFixup/Platform/HDA/AudioRoutePolicy.hpp").read_text(
    encoding="utf-8"
)
header = (ROOT / "CirrusAudioFixup/Platform/HDA/AudioEventSource.hpp").read_text(
    encoding="utf-8"
)
source = (ROOT / "CirrusAudioFixup/Platform/HDA/AudioEventSource.cpp").read_text(
    encoding="utf-8"
)
sdk_path = ROOT / "MacKernelSDK/Headers/IOKit/audio/IOAudioTypes.h"
if sdk_path.is_file():
    sdk_types = sdk_path.read_text(encoding="utf-8")
    engine_enum = re.search(
        r"typedef\s+enum\s+(\w+)\s*\{[^}]*kIOAudioEngineRunning", sdk_types, re.S
    ).group(1)
    assert f"__ZN13IOAudioEngine8setStateE{len(engine_enum)}{engine_enum}" in source, (
        "Hook must use the SDK enum tag, not its typedef alias"
    )
else:
    assert "__ZN13IOAudioEngine8setStateE19_IOAudioEngineState" in source
strip_includes = lambda text: re.sub(
    r"^\s*#(?:include|pragma).*$", "", text, flags=re.M
)
metadata = plistlib.loads((ROOT / "CirrusAudioFixup/Info.plist").read_bytes())
bootstrap = metadata["IOKitPersonalities"]["CirrusAudioBootstrap"]
assert (
    bootstrap["IOProviderClass"] == "IOResources"
    and bootstrap["IOResourceMatch"] == "IOKit"
)
assert metadata["OSBundleRequired"] == "Root"
bootstrap_start = source[
    source.index("bool start(IOService* provider)") : source.index(
        "OSDefineMetaClassAndStructors(CirrusAudioBootstrap"
    )
]
assert "IOService::start(provider)" in bootstrap_start
assert 'checkKernelArgument("-cirrusoff")' in bootstrap_start
assert "IOCatalogue" not in source and "IOTimerEventSource" not in source
assert "CSC3551" not in bootstrap_start and "getMatchingServices" not in bootstrap_start

fixture = r"""
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include <mutex>
using UInt32 = uint32_t;
using IOReturn = int;
using kern_return_t = int;
using mach_vm_address_t = uintptr_t;
struct kmod_info_t {};
constexpr int kIOReturnSuccess=0, KERN_SUCCESS=0, KERN_FAILURE=1;
constexpr int gIOServicePlane=0, kIORegistryIterateRecursively=1;
struct OSObject {
    int refs=1;
    virtual ~OSObject()=default;
    virtual void free() {}
    void retain() { ++refs; }
    void release() { --refs; assert(refs>=0); }
};
struct OSNumber : OSObject {
    uint32_t value;
    explicit OSNumber(uint32_t n):value(n) {}
    uint32_t unsigned32BitValue() { return value; }
};
struct OSString : OSObject {
    std::string value;
    explicit OSString(const char* s):value(s?s:"") {}
    const char* getCStringNoCopy() { return value.c_str(); }
};
struct IORegistryEntry : OSObject {
    IORegistryEntry* parent=nullptr;
    std::vector<IORegistryEntry*> children;
    std::map<std::string,OSObject*> properties;
    const char* kind="IOService";
    const char* baseKind=nullptr;
    OSObject* getProperty(const char* key) { return properties[key]; }
    OSObject* copyProperty(const char* key) { auto* value=getProperty(key); if(value) value->retain(); return value; }
    IORegistryEntry* copyParentEntry(int) { if(parent) parent->retain(); return parent; }
    void* metaCast(const char* type) {
        if (strcmp(type,kind)==0) return this;
        if (baseKind && strcmp(type,baseKind)==0) return this;
        return nullptr;
    }
};
struct IOService : IORegistryEntry {
    bool inactive=false;
    bool isInactive() const { return inactive; }
    virtual bool start(IOService*) { return true; }
};
struct IOLock { std::mutex mutex; };
IOLock* IOLockAlloc() { return new IOLock; }
void IOLockFree(IOLock* lock) { delete lock; }
void IOLockLock(IOLock* lock) { lock->mutex.lock(); }
void IOLockUnlock(IOLock* lock) { lock->mutex.unlock(); }
struct IOEventSource : OSObject {
    OSObject* owner=nullptr;
    unsigned signals=0;
    bool init(OSObject* target) { owner=target; return true; }
    virtual bool checkForWork() { return false; }
    void signalWorkAvailable() { ++signals; }
};
struct IORegistryIterator : OSObject {
    std::vector<IORegistryEntry*> entries;
    size_t index=0;
    static void collect(IORegistryEntry* root,std::vector<IORegistryEntry*>& out) {
        for(auto* child:root->children) { out.push_back(child); collect(child,out); }
    }
    static IORegistryIterator* iterateOver(IORegistryEntry* root,int,int) {
        auto* it=new IORegistryIterator; collect(root,it->entries); return it;
    }
    OSObject* getNextObject() { return index<entries.size()?entries[index++]:nullptr; }
};
#define OSDynamicCast(T, p) dynamic_cast<T*>(p)
#define OSDeclareDefaultStructors(T)
#define OSDefineMetaClassAndStructors(T,B)
#define OSSafeReleaseNULL(p) do { if(p) (p)->release(); (p)=nullptr; } while(0)
#define ADDPR(a) CirrusAudioFixup_##a
bool gCirrusDebug=true;
unsigned verboseLines=0;
#define CIRRUS_LOG(...) do { if(gCirrusDebug) ++verboseLines; } while(0)
#define CIRRUS_ERR(...) ((void)0)
namespace cirrus::support { constexpr bool kDefaultVerboseLogging=false; }
bool debugArgument=false;
bool checkKernelArgument(const char* name) { return debugArgument && !strcmp(name,"-cirrusdbg"); }
int updateResult=0;
IOReturn baseUpdate(IOService* sender,OSObject* value) {
    if(!updateResult) sender->properties["IOAudioControlValue"]=value;
    return updateResult;
}
uint32_t baseState(IOService* sender,uint32_t state) {
    auto* old=dynamic_cast<OSNumber*>(sender->getProperty("IOAudioEngineState"));
    uint32_t previous=old?old->value:0;
    sender->properties["IOAudioEngineState"]=new OSNumber(state);
    return previous;
}
struct KernelPatcher {
    struct KextInfo { const char* id; const char** paths; size_t count; bool sys[6]; bool user[2]; size_t loadIndex; };
    struct RouteRequest {
        const char* symbol; mach_vm_address_t* original;
        template<class T> RouteRequest(const char* s,T,mach_vm_address_t& o):symbol(s),original(&o) {}
    };
    bool routeMultiple(size_t,RouteRequest* r,size_t,mach_vm_address_t,size_t) {
        *r->original=strstr(r->symbol,"updateValue")?reinterpret_cast<uintptr_t>(baseUpdate):reinterpret_cast<uintptr_t>(baseState);
        return true;
    }
    void clearError() {}
};
struct LiluAPI {
    enum class Error { NoError };
    Error requestAccess() { return Error::NoError; }
    void releaseAccess() {}
    Error onKextLoad(KernelPatcher::KextInfo* info,size_t,
                    void (*callback)(void*,KernelPatcher&,size_t,mach_vm_address_t,size_t)) {
        KernelPatcher patcher; info[0].loadIndex=3; callback(nullptr,patcher,3,0,0); return Error::NoError;
    }
} lilu;
"""

checks = r"""
using namespace cirrus::platform::hda;
AudioEventState delivered;
unsigned deliveries=0;
void receive(OSObject*,const AudioEventState& state) { delivered=state; ++deliveries; }
void child(IOService& object,IOService& parent,const char* kind,const char* baseKind=nullptr) {
    object.parent=&parent; object.kind=kind; object.baseKind=baseKind; parent.children.push_back(&object);
}
void selector(IOService& control,uint32_t subtype,uint32_t value) {
    control.properties["IOAudioControlType"]=new OSNumber(0x736C6374);
    control.properties["IOAudioControlSubType"]=new OSNumber(subtype);
    control.properties["IOAudioControlUsage"]=new OSNumber(subtype);
    control.properties["IOAudioControlValue"]=new OSNumber(value);
}
void stream(IOService& s,IOService& engine,uint32_t direction) {
    child(s,engine,"IOAudioStream");
    s.properties["IOAudioStreamDirection"]=new OSNumber(direction);
}
int main() {
    // A Release build logs the module start only with -cirrusdbg.
    assert(CirrusAudioFixup_start(nullptr,nullptr)==KERN_SUCCESS);
    assert(!gCirrusDebug && !verboseLines);
    debugArgument=true;
    assert(CirrusAudioFixup_start(nullptr,nullptr)==KERN_SUCCESS);
    assert(gCirrusDebug && verboseLines);
    assert(AudioEventSource::hooksReady());

    // 1. Existing AppleHDA / SimpleHDA baseline (must remain unchanged without opt-in).
    {
        IOService lateRoot,lateEngine,lateControl;
        auto* late=AudioEventSource::create(&lateRoot,&lateRoot,receive);
        assert(late && late->attach() && !late->snapshot().routeKnown);
        child(lateEngine,lateRoot,"IOAudioEngine"); child(lateControl,lateEngine,"IOAudioSelectorControl");
        selector(lateControl,0x6F757470,0x6973706B);
        late->refreshRoute(); assert(late->snapshot().routeKnown && late->snapshot().speakers && !late->snapshot().requiresRegistryPoll);
        late->detach(); late->free(); delete late;
        assert(lateRoot.refs==1 && lateEngine.refs==1 && lateControl.refs==1);
    }
    {
        IOService root,hdaCtrl,engine,control,input,otherEngine,otherControl,externalRoot,externalEngine,externalControl;
        child(hdaCtrl,root,"AppleHDAController");
        child(engine,hdaCtrl,"AppleHDAEngineOutput","IOAudioEngine"); child(control,engine,"IOAudioSelectorControl");
        child(input,engine,"IOAudioSelectorControl");
        child(otherEngine,hdaCtrl,"AppleHDAEngineOutput","IOAudioEngine"); child(otherControl,otherEngine,"IOAudioSelectorControl");
        child(externalEngine,externalRoot,"IOAudioEngine"); child(externalControl,externalEngine,"IOAudioSelectorControl");
        selector(control,0x6F757470,0x6973706B);
        selector(input,0x696E7074,0x6973706B);
        selector(otherControl,0x6F757470,0x6864706E);
        selector(externalControl,0x6F757470,0x6864706E);
        baseState(&engine,1);
        deliveries=0;
        auto* source=AudioEventSource::create(&root,&root,receive);
        assert(source && source->attach()); source->checkForWork();
        assert(source->attach());
        assert(deliveries==1 && delivered.speakers && delivered.engineRunning && delivered.driver==AudioHostDriver::AppleHDA);
        assert(!delivered.requiresRegistryPoll);
        OSNumber headphones(0x6864706E),speakers(0x6973706B),extSpeaker(0x6573706B);
        updateValue(&input,&headphones); updateValue(&externalControl,&headphones);
        updateValue(&otherControl,&headphones); setState(&otherEngine,0);
        source->checkForWork(); assert(deliveries==1);
        // AppleHDA must NOT treat 'espk' as internal speaker.
        updateValue(&control,&extSpeaker); source->checkForWork();
        assert(deliveries==2 && !delivered.speakers);
        updateValue(&control,&speakers); source->checkForWork();
        assert(deliveries==3 && delivered.speakers);
        updateResult=-1; updateValue(&control,&headphones); updateResult=0;
        source->checkForWork(); assert(deliveries==3);
        updateValue(&control,&headphones); updateValue(&control,&speakers); updateValue(&control,&headphones);
        assert(!source->unchanged(delivered.generation));
        source->checkForWork(); assert(deliveries==4 && !delivered.speakers);
        const auto generation=delivered.generation;
        source->observe(nullptr,true,0x6973706B,false);
        source->observe(&control,true,0x6973706B,true);
        source->checkForWork();
        assert(deliveries==4 && !source->snapshot().speakers && source->unchanged(generation));
        updateValue(&control,&headphones); source->checkForWork();
        assert(deliveries==4 && source->unchanged(generation));
        assert(setState(&engine,0)==1); source->checkForWork();
        assert(deliveries==5 && !delivered.engineRunning);
        setState(&engine,1); updateValue(&control,&speakers); source->checkForWork();
        assert(deliveries==6 && delivered.engineRunning && delivered.speakers);
        updateValue(&control,&headphones); source->detach(); source->checkForWork();
        assert(deliveries==6);
        updateValue(&control,&speakers); source->checkForWork(); assert(deliveries==6);
        source->free(); delete source;
        assert(root.refs==1 && engine.refs==1 && control.refs==1);
    }

    // 2. NMXAudio (exact IORegistry hierarchy from macOS 26.7.3 dump): opt-in gate + dedicated Internal Analog :out engine.
    {
        IOService pci,nmx,devInt,engIntOut,strIntOut,engIntIn,strIntIn,devJack,engJackOut,strJackOut;
        child(nmx,pci,"NMXAudio");
        nmx.properties["CFBundleIdentifier"]=new OSString("com.nullmoth.NMXAudio");
        child(devInt,nmx,"NMXAudioDevice");
        child(engIntOut,devInt,"NMXAudioEngine","IOAudioEngine");
        engIntOut.properties["IOAudioEngineDescription"]=new OSString("Realtek (0x0287) (Internal Analog)");
        engIntOut.properties["IOAudioEngineGlobalUniqueID"]=new OSString("NMXAudio:00:1f.3/0.0.0:out");
        baseState(&engIntOut,0);
        stream(strIntOut,engIntOut,0);
        child(engIntIn,devInt,"NMXAudioEngine","IOAudioEngine");
        engIntIn.properties["IOAudioEngineDescription"]=new OSString("Realtek (0x0287) (Internal Analog)");
        engIntIn.properties["IOAudioEngineGlobalUniqueID"]=new OSString("NMXAudio:00:1f.3/0.0.0:in");
        baseState(&engIntIn,0);
        stream(strIntIn,engIntIn,1);
        child(devJack,nmx,"NMXAudioDevice");
        child(engJackOut,devJack,"NMXAudioEngine","IOAudioEngine");
        engJackOut.properties["IOAudioEngineDescription"]=new OSString("Realtek (0x0287) (Right Analog)");
        engJackOut.properties["IOAudioEngineGlobalUniqueID"]=new OSString("NMXAudio:00:1f.3/0.0.1:out");
        baseState(&engJackOut,0);
        stream(strJackOut,engJackOut,0);

        // Without opt-in (-cirrushda absent): detects NMXAudio but refuses to bind or permit playback.
        auto* blocked=AudioEventSource::create(&pci,&pci,receive,false);
        assert(blocked && blocked->attach());
        auto snap=blocked->snapshot();
        assert(snap.driver==AudioHostDriver::NMXAudio && !snap.routeKnown);
        auto decision=evaluateAudioRoutePolicy(snap,false);
        assert(!decision.permitsPlayback && !strcmp(decision.policy,"ALT_AUDIO_DRIVER_OPT_IN_REQUIRED"));
        blocked->free(); delete blocked;

        // With opt-in (-cirrushda): binds ONLY Internal Analog :out, ignores Right Analog & :in.
        deliveries=0;
        auto* allowed=AudioEventSource::create(&pci,&pci,receive,true);
        assert(allowed && allowed->attach()); allowed->checkForWork();
        assert(deliveries==1 && delivered.driver==AudioHostDriver::NMXAudio && delivered.routeKnown && delivered.speakers &&
               delivered.engineKnown && !delivered.engineRunning && delivered.requiresRegistryPoll);
        // Playing to 3.5mm jack or recording mic must NOT trigger speakers.
        setState(&engJackOut,1); setState(&engIntIn,1); allowed->checkForWork();
        assert(deliveries==1 && !allowed->snapshot().engineRunning);
        // Playing to Internal Analog :out triggers speakers and proves live hook (disables registry poll).
        setState(&engIntOut,1); allowed->checkForWork();
        assert(deliveries==2 && delivered.engineRunning && delivered.speakers && !delivered.requiresRegistryPoll);
        decision=evaluateAudioRoutePolicy(delivered,true);
        assert(decision.permitsPlayback && !strcmp(decision.policy,"SPEAKER_OUTPUT_SELECTED"));
        setState(&engIntOut,0); allowed->checkForWork();
        assert(deliveries==3 && !delivered.engineRunning);
        allowed->free(); delete allowed;
        assert(pci.refs==1 && engIntOut.refs==1 && engJackOut.refs==1);
    }

    // 3. VoodooHDA LE (multi-engine: headphones listed before 'espk' speakers) + ambiguity check.
    {
        IOService pci,vhda,hpEng,hpSel,spkEng,spkSel,hdmiEng,hdmiSel;
        child(vhda,pci,"VoodooHDADevice");
        vhda.properties["CFBundleIdentifier"]=new OSString("org.voodoo.driver.VoodooHDA");
        child(hpEng,vhda,"VoodooHDAEngine","IOAudioEngine"); child(hpSel,hpEng,"IOAudioSelectorControl");
        selector(hpSel,0x6F757470,0x6864706E);
        child(spkEng,vhda,"VoodooHDAEngine","IOAudioEngine"); child(spkSel,spkEng,"IOAudioSelectorControl");
        selector(spkSel,0x6F757470,0x6573706B); // 'espk'
        child(hdmiEng,vhda,"VoodooHDAEngine","IOAudioEngine"); child(hdmiSel,hdmiEng,"IOAudioSelectorControl");
        selector(hdmiSel,0x6F757470,0x68646D69); // 'hdmi'
        baseState(&spkEng,0); baseState(&hpEng,1);

        // Without opt-in: blocked.
        auto* blocked=AudioEventSource::create(&pci,&pci,receive,false);
        assert(blocked && blocked->attach() && blocked->snapshot().driver==AudioHostDriver::VoodooHDA && !blocked->snapshot().routeKnown);
        blocked->free(); delete blocked;

        // With opt-in: prefers the unique 'espk' speaker engine over the earlier headphone engine.
        deliveries=0;
        auto* allowed=AudioEventSource::create(&pci,&pci,receive,true);
        assert(allowed && allowed->attach()); allowed->checkForWork();
        assert(deliveries==1 && delivered.driver==AudioHostDriver::VoodooHDA && delivered.speakers && !delivered.engineRunning);
        setState(&spkEng,1); allowed->checkForWork();
        assert(deliveries==2 && delivered.speakers && delivered.engineRunning && !delivered.requiresRegistryPoll);
        OSNumber hp(0x6864706E),espk(0x6573706B);
        updateValue(&spkSel,&hp); allowed->checkForWork();
        assert(deliveries==3 && !delivered.speakers);
        updateValue(&spkSel,&espk); allowed->checkForWork();
        assert(deliveries==4 && delivered.speakers);
        allowed->free(); delete allowed;

        // Late hook install: attach before IOAudioFamily hooks are ready with opt-in,
        // then hooks become ready and deliver live events without re-attaching.
        controlHook=false; engineHook=false;
        deliveries=0;
        auto* earlyAttach=AudioEventSource::create(&pci,&pci,receive,true);
        assert(earlyAttach && earlyAttach->attach()); earlyAttach->checkForWork();
        assert(deliveries==1 && delivered.speakers && delivered.requiresRegistryPoll);
        controlHook=true; engineHook=true;
        setState(&spkEng,1); earlyAttach->checkForWork();
        assert(deliveries==2 && delivered.engineRunning && !delivered.requiresRegistryPoll);
        earlyAttach->free(); delete earlyAttach;

        // Partial hook install on non-dedicated engine must retain registry polling until BOTH hooks are active.
        controlHook=false; engineHook=true;
        deliveries=0;
        auto* partialHook=AudioEventSource::create(&pci,&pci,receive,true);
        assert(partialHook && partialHook->attach()); partialHook->checkForWork();
        assert(deliveries==1 && delivered.speakers && delivered.engineRunning && delivered.requiresRegistryPoll);
        setState(&spkEng,0); partialHook->checkForWork();
        assert(deliveries==2 && !delivered.engineRunning && delivered.requiresRegistryPoll);
        controlHook=true;
        setState(&spkEng,1); partialHook->checkForWork();
        assert(deliveries==3 && delivered.engineRunning && !delivered.requiresRegistryPoll);
        partialHook->free(); delete partialHook;

        // Split-engine boot ordering: headphone engine bound first, speaker engine arrives later.
        IOService pciOrder,vhdaOrder,hpOnly,hpOnlySel,lateSpk,lateSpkSel;
        child(vhdaOrder,pciOrder,"VoodooHDADevice");
        vhdaOrder.properties["CFBundleIdentifier"]=new OSString("org.voodoo.driver.VoodooHDA");
        child(hpOnly,vhdaOrder,"VoodooHDAEngine","IOAudioEngine"); child(hpOnlySel,hpOnly,"IOAudioSelectorControl");
        selector(hpOnlySel,0x6F757470,0x6864706E);
        deliveries=0;
        auto* promoted=AudioEventSource::create(&pciOrder,&pciOrder,receive,true);
        assert(promoted && promoted->attach()); promoted->checkForWork();
        assert(deliveries==1 && !delivered.speakers);
        child(lateSpk,vhdaOrder,"VoodooHDAEngine","IOAudioEngine"); child(lateSpkSel,lateSpk,"IOAudioSelectorControl");
        selector(lateSpkSel,0x6F757470,0x6573706B);
        baseState(&lateSpk,1);
        updateValue(&lateSpkSel,&espk); promoted->checkForWork();
        assert(deliveries==2 && delivered.speakers && delivered.engineRunning);
        promoted->free(); delete promoted;
        assert(pciOrder.refs==1 && hpOnly.refs==1 && hpOnlySel.refs==1 && lateSpk.refs==1 && lateSpkSel.refs==1);

        // Ambiguous: two distinct 'espk' speaker engines must fail closed.
        IOService spkEng2,spkSel2;
        child(spkEng2,vhda,"VoodooHDAEngine","IOAudioEngine"); child(spkSel2,spkEng2,"IOAudioSelectorControl");
        selector(spkSel2,0x6F757470,0x6573706B);
        auto* amb=AudioEventSource::create(&pci,&pci,receive,true);
        assert(amb && amb->attach());
        auto ambSnap=amb->snapshot();
        assert(ambSnap.ambiguous && !ambSnap.routeKnown);
        auto ambDecision=evaluateAudioRoutePolicy(ambSnap,true);
        assert(!ambDecision.permitsPlayback && !strcmp(ambDecision.policy,"AMBIGUOUS_SPEAKER_ENGINE"));
        // Live hook must not bind or clear ambiguity once multiple speaker engines were detected.
        deliveries=0;
        updateValue(&spkSel,&espk); amb->checkForWork();
        assert(deliveries==0 && amb->snapshot().ambiguous && !amb->snapshot().routeKnown);
        amb->free(); delete amb;
        assert(pci.refs==1 && spkEng.refs==1 && spkSel.refs==1 && hpEng.refs==1);
    }

    // 4. VoodooHDA BL & SIP-injected HDAUniversal (embedded/aliased IOAudioFamily, system hooks unavailable).
    {
        controlHook=false; engineHook=false;
        assert(!AudioEventSource::hooksReady());
        IOService pci,hdau,eng,sel;
        child(hdau,pci,"HDAUniversalDevice");
        hdau.properties["CFBundleIdentifier"]=new OSString("org.olarila.driver.HDAUniversal");
        child(eng,hdau,"HDAUniversalEngine","IOAudioEngine"); child(sel,eng,"IOAudioSelectorControl");
        selector(sel,0x6F757470,0x6973706B);
        baseState(&eng,0);

        // Without opt-in and without system hooks, attach fails closed.
        auto* noOptIn=AudioEventSource::create(&pci,&pci,receive,false);
        assert(noOptIn && !noOptIn->attach());
        noOptIn->free(); delete noOptIn;

        // With opt-in, registry sync tracks engine start/stop and jack switch without system hooks.
        deliveries=0;
        auto* regSync=AudioEventSource::create(&pci,&pci,receive,true);
        assert(regSync && regSync->attach()); regSync->checkForWork();
        assert(deliveries==1 && delivered.driver==AudioHostDriver::HDAUniversal && delivered.speakers && !delivered.engineRunning &&
               delivered.requiresRegistryPoll);
        baseState(&eng,1);
        regSync->refreshRoute(); regSync->checkForWork();
        assert(deliveries==2 && delivered.speakers && delivered.engineRunning && delivered.requiresRegistryPoll);
        sel.properties["IOAudioControlValue"]=new OSNumber(0x6864706E);
        regSync->refreshRoute(); regSync->checkForWork();
        assert(deliveries==3 && !delivered.speakers && delivered.engineRunning);
        // Properties that disappear make the state unknown until they return.
        selector(sel,0x6F757470,0x6973706B);
        regSync->refreshRoute(); regSync->checkForWork();
        assert(deliveries==4 && delivered.speakers && delivered.engineRunning);
        sel.properties.erase("IOAudioControlValue");
        regSync->refreshRoute(); regSync->checkForWork();
        assert(deliveries==5 && !delivered.routeKnown && !delivered.speakers && delivered.engineRunning);
        selector(sel,0x6F757470,0x6973706B); eng.properties.erase("IOAudioEngineState");
        regSync->refreshRoute(); regSync->checkForWork();
        assert(deliveries==6 && delivered.routeKnown && delivered.speakers && !delivered.engineKnown && !delivered.engineRunning);
        baseState(&eng,1);
        regSync->refreshRoute(); regSync->checkForWork();
        assert(deliveries==7 && delivered.speakers && delivered.engineRunning);
        // Inactive bound engine must unbind and fail closed, then rebind to a replacement engine.
        eng.inactive=true;
        regSync->refreshRoute(); regSync->checkForWork();
        assert(deliveries==8 && !delivered.routeKnown && !delivered.engineRunning);
        hdau.children.clear();
        IOService eng2,sel2;
        child(eng2,hdau,"HDAUniversalEngine","IOAudioEngine"); child(sel2,eng2,"IOAudioSelectorControl");
        selector(sel2,0x6F757470,0x6973706B);
        baseState(&eng2,1);
        regSync->refreshRoute(); regSync->checkForWork();
        assert(deliveries==9 && delivered.routeKnown && delivered.speakers && delivered.engineRunning);
        regSync->free(); delete regSync;
        assert(pci.refs==1 && eng.refs==1 && sel.refs==1 && eng2.refs==1 && sel2.refs==1);

        // Aliased IOAudioFamily (engine does not inherit IOAudioEngine metaclass) +
        // registry-polled late speaker promotion from headphone-first boot order.
        IOService pciAlias,hdauAlias,hpAlias,hpAliasSel,spkAlias,spkAliasSel;
        child(hdauAlias,pciAlias,"HDAUniversalDevice");
        hdauAlias.properties["CFBundleIdentifier"]=new OSString("org.olarila.driver.HDAUniversal");
        child(hpAlias,hdauAlias,"HDAUniversalEngine"); child(hpAliasSel,hpAlias,"IOAudioSelectorControl");
        selector(hpAliasSel,0x6F757470,0x6864706E);
        deliveries=0;
        auto* regPromote=AudioEventSource::create(&pciAlias,&pciAlias,receive,true);
        assert(regPromote && regPromote->attach()); regPromote->checkForWork();
        assert(deliveries==1 && delivered.driver==AudioHostDriver::HDAUniversal && !delivered.speakers && delivered.requiresRegistryPoll);
        child(spkAlias,hdauAlias,"HDAUniversalEngine"); child(spkAliasSel,spkAlias,"IOAudioSelectorControl");
        selector(spkAliasSel,0x6F757470,0x6973706B);
        baseState(&spkAlias,1);
        regPromote->refreshRoute(); regPromote->checkForWork();
        assert(deliveries==2 && delivered.speakers && delivered.engineRunning && delivered.requiresRegistryPoll);
        regPromote->free(); delete regPromote;
        assert(pciAlias.refs==1 && hpAlias.refs==1 && hpAliasSel.refs==1 && spkAlias.refs==1 && spkAliasSel.refs==1);

        // Late second speaker engine published after binding a registry-polled speaker must fail closed as ambiguous.
        IOService pciLateAmb,hdauLateAmb,lateSpk1,lateSel1,lateSpk2,lateSel2;
        child(hdauLateAmb,pciLateAmb,"HDAUniversalDevice");
        hdauLateAmb.properties["CFBundleIdentifier"]=new OSString("org.olarila.driver.HDAUniversal");
        child(lateSpk1,hdauLateAmb,"HDAUniversalEngine","IOAudioEngine"); child(lateSel1,lateSpk1,"IOAudioSelectorControl");
        selector(lateSel1,0x6F757470,0x6973706B);
        baseState(&lateSpk1,1);
        deliveries=0;
        auto* regLateAmb=AudioEventSource::create(&pciLateAmb,&pciLateAmb,receive,true);
        assert(regLateAmb && regLateAmb->attach()); regLateAmb->checkForWork();
        assert(deliveries==1 && delivered.speakers && delivered.engineRunning && delivered.requiresRegistryPoll && !delivered.ambiguous);
        // Advance past the initial tick, then publish a second speaker engine and verify ambiguity fails closed.
        regLateAmb->refreshRoute(); regLateAmb->checkForWork();
        assert(deliveries==1 && !regLateAmb->snapshot().ambiguous);
        child(lateSpk2,hdauLateAmb,"HDAUniversalEngine","IOAudioEngine"); child(lateSel2,lateSpk2,"IOAudioSelectorControl");
        selector(lateSel2,0x6F757470,0x6973706B);
        baseState(&lateSpk2,1);
        for (int tick = 0; tick < 10 && !regLateAmb->snapshot().ambiguous; ++tick) {
            regLateAmb->refreshRoute();
            regLateAmb->checkForWork();
        }
        auto lateAmbSnap=regLateAmb->snapshot();
        assert(deliveries==2 && lateAmbSnap.ambiguous && !lateAmbSnap.routeKnown && !lateAmbSnap.speakers && !lateAmbSnap.engineRunning);
        auto lateAmbDecision=evaluateAudioRoutePolicy(lateAmbSnap,true);
        assert(!lateAmbDecision.permitsPlayback && !strcmp(lateAmbDecision.policy,"AMBIGUOUS_SPEAKER_ENGINE"));
        regLateAmb->free(); delete regLateAmb;
        assert(pciLateAmb.refs==1 && lateSpk1.refs==1 && lateSel1.refs==1 && lateSpk2.refs==1 && lateSel2.refs==1);
        controlHook=true; engineHook=true;
    }

    // 5. Generic third-party kext (late live hook must obey opt-in gate, non-audio third-party child must not misclassify).
    {
        IOService pci,nonAudioHelper,thirdParty,eng,sel;
        child(nonAudioHelper,pci,"ThirdPartyHelper");
        nonAudioHelper.properties["CFBundleIdentifier"]=new OSString("com.example.NonAudioHelper");
        auto* noOptIn=AudioEventSource::create(&pci,&pci,receive,false);
        assert(noOptIn && noOptIn->attach());
        assert(noOptIn->snapshot().driver==AudioHostDriver::Unknown);
        child(thirdParty,pci,"FutureAudioDevice","IOAudioDevice");
        thirdParty.properties["CFBundleIdentifier"]=new OSString("com.example.FutureAudio");
        child(eng,thirdParty,"FutureAudioEngine","IOAudioEngine"); child(sel,eng,"IOAudioSelectorControl");
        selector(sel,0x6F757470,0x6973706B);
        OSNumber ispk(0x6973706B);
        updateValue(&sel,&ispk);
        auto snap=noOptIn->snapshot();
        assert(snap.driver==AudioHostDriver::GenericIOAudio && !snap.routeKnown);
        noOptIn->free(); delete noOptIn;

        deliveries=0;
        auto* optIn=AudioEventSource::create(&pci,&pci,receive,true);
        assert(optIn && optIn->attach()); optIn->checkForWork();
        assert(deliveries==1 && delivered.driver==AudioHostDriver::GenericIOAudio && delivered.routeKnown && delivered.speakers);
        // Live-hooked inactive engine must unbind and fail closed on refreshRoute().
        setState(&eng,1); optIn->checkForWork();
        assert(deliveries==2 && delivered.engineRunning && !delivered.requiresRegistryPoll);
        eng.inactive=true;
        optIn->refreshRoute(); optIn->checkForWork();
        assert(deliveries==3 && !delivered.routeKnown && !delivered.engineRunning);
        optIn->free(); delete optIn;

        // Live-hook second simultaneous speaker engine on an alternate host must fail closed as ambiguous.
        IOService pci2,voodoo2,spkA,selA,spkB,selB;
        child(voodoo2,pci2,"VoodooHDADevice");
        voodoo2.properties["CFBundleIdentifier"]=new OSString("org.voodoo.driver.VoodooHDA");
        child(spkA,voodoo2,"VoodooHDAEngine","IOAudioEngine"); child(selA,spkA,"IOAudioSelectorControl");
        selector(selA,0x6F757470,0x6573706B);
        child(spkB,voodoo2,"VoodooHDAEngine","IOAudioEngine"); child(selB,spkB,"IOAudioSelectorControl");
        selector(selB,0x6F757470,0x6573706B);
        deliveries=0;
        auto* liveAmb=AudioEventSource::create(&pci2,&pci2,receive,true);
        // Attach before children exist, then deliver two distinct speaker engines via live hooks.
        pci2.children.clear();
        assert(liveAmb && liveAmb->attach());
        pci2.children.push_back(&voodoo2);
        OSNumber espk(0x6573706B);
        updateValue(&selA,&espk); liveAmb->checkForWork();
        assert(deliveries==1 && delivered.speakers && !delivered.ambiguous);
        updateValue(&selB,&espk); liveAmb->checkForWork();
        assert(deliveries==2 && delivered.ambiguous && !delivered.routeKnown && !delivered.speakers);
        liveAmb->free(); delete liveAmb;

        // Renamed IOAudioEngine class (aliased IOAudioFamily) identified via IOAudioEngineState.
        IOService pci3,customDev,customEng,customSel;
        child(customDev,pci3,"CustomAudioDevice","IOAudioDevice");
        customDev.properties["CFBundleIdentifier"]=new OSString("com.example.AliasedAudio");
        child(customEng,customDev,"RenamedCustomEngine");
        baseState(&customEng,1);
        child(customSel,customEng,"IOAudioSelectorControl");
        selector(customSel,0x6F757470,0x6973706B);
        deliveries=0;
        auto* renamed=AudioEventSource::create(&pci3,&pci3,receive,true);
        assert(renamed && renamed->attach()); renamed->checkForWork();
        assert(deliveries==1 && delivered.driver==AudioHostDriver::GenericIOAudio && delivered.speakers && delivered.engineRunning);
        renamed->free(); delete renamed;

        assert(pci.refs==1 && eng.refs==1 && sel.refs==1 && pci2.refs==1 && spkA.refs==1 && selA.refs==1 && spkB.refs==1 && selB.refs==1 &&
               pci3.refs==1 && customEng.refs==1 && customSel.refs==1);
    }

    assert(CirrusAudioFixup_stop(nullptr,nullptr)==KERN_FAILURE);
    puts("PASS production audio hooks: AppleHDA/SimpleHDA, NMXAudio, VoodooHDA LE/BL, HDAUniversal, GenericIOAudio, opt-in gate, ambiguity and refcount");
}
"""

with tempfile.TemporaryDirectory(prefix="cirrus-audio-events-") as directory:
    tmp = Path(directory)
    cpp = tmp / "events.cpp"
    cpp.write_text(
        fixture + strip_includes(policy) + strip_includes(header) + strip_includes(source) + checks,
        encoding="utf-8",
    )
    exe = tmp / "events.exe"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O0", str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
