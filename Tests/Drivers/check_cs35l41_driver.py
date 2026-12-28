# SPDX-License-Identifier: GPL-2.0-only
"""Link the complete independent production driver and factory; audit ownership.

Only kernel resources and bus responses are fake. Real silicon, firmware lookup,
errata, OTP, idle checks, shutdown and lifecycle methods execute unchanged.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Fixtures"))
from production_source_fixture import driver_sources, cs35l56_sources
from host_build import sanitizer_flags
import subprocess, tempfile
from driver_kernel_fixture import install

ROOT = Path(__file__).resolve().parents[2]
CPP = r"""
#include "Devices/Amplifiers/CS35L41/CS35L41DriverFactory.hpp"
#include "Devices/Amplifiers/CS35L41/CS35L41Device.hpp"
#include "Devices/Amplifiers/CS35L41/CS35L41Driver.hpp"
#include "Devices/Amplifiers/CS35L41/DeviceConfiguration.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareResolver.hpp"
#include "Devices/Amplifiers/CS35L41/DSPControl.hpp"
#include "Devices/AmplifierDriverModules.hpp"
#include "Runtime/AmplifierManager.hpp"
#include <cassert>
#include <type_traits>
using namespace cirrus;
using namespace devices::amplifiers::cs35l41;
bool gCirrusDebug=false;
struct Port:core::RegisterIO {
    std::map<uint32_t,uint32_t> values;
    unsigned calls=0,failAt=0,failFrom=0,reads=0,writes=0,diagnosticReads=0;
    int error=0;
    bool alive=true;
    bool emulatePowerAck=false;
    uint64_t readCostMs=0;
    std::vector<diagnostics::TraceSource> sources;
    Port(){values[0]=registers::kValDeviceId;values[4]=0xb2;values[0x10]=3;values[0x1001c]=2;values[0x10098]=2;}
    bool step(){assert(alive);++calls;error=(calls==failAt||(failFrom&&calls>=failFrom))?-99:0;return error==0;}
    int32_t lastError()const override{return error;}
    bool read(uint32_t r,uint32_t* v)override{++reads;fixtureTimeMs+=readCostMs;if(!step())return false;*v=values[r];return true;}
    bool write(uint32_t r,uint32_t v)override{++writes;if(!step())return false;if(r==0x10010 || r==0x10018 || r==0x1001c)values[r]&=~v;else values[r]=v;if(r==0x20)values[0x1001c]=2;if(emulatePowerAck&&r==0x2014)values[0x10010]|=(v&1)?0x01000000U:0x00800000U;return true;}
    bool updateBits(uint32_t r,uint32_t m,uint32_t v)override{uint32_t old=0;return read(r,&old) && write(r,(old&~m)|(v&m));}
    bool bulkRead(uint32_t,uint8_t* p,size_t n)override{if(!step())return false;memset(p,0,n);return true;}
    bool bulkWrite(uint32_t,const uint8_t*,size_t)override{++writes;return step();}
    bool pollBit(uint32_t r,uint32_t m,uint32_t v,uint32_t)override{uint32_t old=0;return read(r,&old) && (old&m)==v;}
    bool readWithTrace(uint32_t r,uint32_t* p,diagnostics::TraceSource s)override{sources.push_back(s);if(s==diagnostics::TRACE_DUMP)++diagnosticReads;return read(r,p);}
    bool writeWithTrace(uint32_t r,uint32_t v,diagnostics::TraceSource s)override{sources.push_back(s);return write(r,v);}
    bool bulkReadWithTrace(uint32_t r,uint8_t* p,size_t n,diagnostics::TraceSource s)override{sources.push_back(s);return bulkRead(r,p,n);}
};
struct Host:platform::AmplifierHost {
    diagnostics::DiagnosticState diag{};
    bool alive=true,allow=true,bypass=true,capturing=false,readOnly=false;
    std::string phase;std::map<std::string,std::string> properties;
    std::map<std::string,uint32_t> arguments;
    unsigned captures=0,publications=0;
    bool authorized()const override{assert(alive);return allow;}
    const char* name()const override{return "owned-driver";}
    bool supportsResources()const override{return alive;}
    const diagnostics::DiagnosticState& diagnostics()const override{return diag;}
    bool bootArgEnabled(const char* s)const override{return (bypass && !strcmp(s,"-cirrusnodsp"))||(readOnly&&!strcmp(s,"-cirrusro"));}
    bool bootArgStrEquals(const char* s,const char* v)const override{return !strcmp(s,"cirrusphase") && phase==v;}
    bool parseBootArgument(const char* s,void* out,size_t size)const override{
        assert(s[0]!='-');  // XNU reads every argument with a leading dash as 1.
        auto it=arguments.find(s);if(it==arguments.end()||size!=sizeof(uint32_t))return false;
        memcpy(out,&it->second,size);return true;
    }
    bool stopAfterDebugStage(const char* s)override{return phase==s;}
    bool debugHalted()const override{return !phase.empty();}
    void setDiagnosticStage(cirrus::diagnostics::DriverStage s)override{assert(alive);diag.stage=s;}
    void markDiagnosticSuccess(cirrus::diagnostics::DriverStage s)override{diag.stage=diag.lastGoodStage=s;}
    void recordDiagnosticFailure(cirrus::diagnostics::DiagnosticFailure f,uint32_t r,uint32_t e,uint32_t a,IOReturn ret,bool)override{
        assert(alive);if(diag.firstFailure==cirrus::diagnostics::DIAG_OK)diag.firstFailure=f;
        diag.latestFailure=f;diag.failureCount++;diag.reg=r;diag.expected=e;diag.actual=a;diag.ioReturn=ret;
    }
    void publish(const char* key,const char* value)override{assert(alive);properties[key]=value;++publications;}
    void publish(const char* key,OSObject* value)override{assert(alive);if(auto* s=dynamic_cast<OSString*>(value))properties[key]=s->value;++publications;}
    void publishVerdict()override{assert(alive);}
    void beginDiagnosticCapture()override{assert(!capturing);capturing=true;++captures;}
    void endDiagnosticCapture()override{assert(capturing);capturing=false;}
};
struct Fixture {
    Port port;Host host;
    core::BusEndpoint endpoint{core::BusTransportType::I2C,"owned-controller",0x40};
    platform::AmplifierBinding binding{endpoint,0x35a40,0,1,"owned-driver","CLSA0100",2};
    platform::BoardConfiguration board{{0x17aa,0x382b,"CLSA0100"},&binding,1,true,true,true};
    firmware::FirmwareBundle assets{{0x35a40,0x17aa,0x382b,1,0,"owned-driver"},firmware::FirmwareFormat::Deferred};
    platform::AmplifierDriverContext context{port,endpoint,board,board.identity,0,assets,"CLSA0100",nullptr,nullptr,&host};
    platform::AmplifierDriverRegistry registry;
    platform::AmplifierManager runtime{false};
    Fixture(){assert(devices::registerDrivers(registry));}
    ~Fixture(){runtime.unbind();host.alive=port.alive=false;}
    void bind(){assert(runtime.bind(registry,&context,1)==0);}
};
int main(){
    assert(resolveFirmwareResource(0x1025,0x182c,UINT32_MAX,0xb2));
    assert(protectionResourceAvailable(0x1025,0x182c,UINT32_MAX));
    assert(!protectionResourceAvailable(0x1025,0xffff,UINT32_MAX));
    {
        Fixture f;
        const auto* registered = f.registry.find("CSC3551", 0x35a40, core::BusTransportType::SPI);
        assert(registered && registered->model == core::AmplifierModel::CS35L41);
        assert(!f.registry.find("CSC3551", 0, core::BusTransportType::SPI));
        const auto* probe = f.registry.findModel("CSC3556", core::AmplifierModel::CS35L56, core::BusTransportType::SPI);
        assert(probe && !probe->diagnosticOnly && probe->supportsDeferredFirmware && probe->firmwareReset);
        assert(probe->format(core::BusTransportType::I2C));
        assert(!probe->format(core::BusTransportType::SoundWire));
    }

    // Exercise the real resource-discovery path, not a copied selector.
    for(int speaker:{-1,0,1,2,256}){
        Fixture f;f.host.bypass=false;f.host.arguments["cirrusssid"]=0x17aa3847;
        f.binding.speakerId=UINT32_MAX;
        f.assets.target.speakerId=UINT32_MAX;
        if(speaker>=0)f.host.arguments["cirrusspkid"]=unsigned(speaker);
        f.bind();(void)f.runtime.bringUp();
        const auto& props=f.host.properties;
        if(speaker<0){assert(props.at("Cirrus_Speaker_ID_Source_owned-driver")=="UNKNOWN");
            assert(props.at("Cirrus_Phase5A_Status_owned-driver")=="SPEAKER_ID_REQUIRED");}
        if(speaker==2)assert(props.at("Cirrus_Phase5A_Status_owned-driver")=="UNSUPPORTED_SSID_OR_SPEAKER");
        if(speaker==0||speaker==1)assert(props.at("Cirrus_FW_Source_owned-driver")=="EmbeddedResource");
        if(speaker==256)assert(props.at("Cirrus_Phase5A_Status_owned-driver")=="INVALID_SPEAKER_ID_OVERRIDE");
    }
    {Fixture f;f.host.bypass=false;f.host.arguments["cirrusssid"]=0x17aa3847;
     // Existing verified reference binding supplies ID 1 without a boot-arg.
     f.bind();(void)f.runtime.bringUp();
     assert(f.host.properties.at("Cirrus_Speaker_ID_Source_owned-driver")=="BOARD_RESOURCE");
     assert(f.host.properties.at("Cirrus_FW_Source_owned-driver")=="EmbeddedResource");
    }
    {
        Fixture probe;probe.host.readOnly=true;probe.port.failFrom=3;
        CS35L41Driver driver(probe.context);driver.inspect();
        assert(probe.port.writes==0&&probe.port.diagnosticReads==3);
        assert(probe.host.properties["Cirrus_Dump_Status_owned-driver"]=="PARTIAL_BUS_FAILURE");
    }
    {
        Fixture probe;probe.host.readOnly=true;probe.port.readCostMs=130;
        CS35L41Driver driver(probe.context);driver.inspect();
        assert(probe.port.writes==0&&probe.port.diagnosticReads==2);
        assert(probe.host.properties["Cirrus_Dump_Status_owned-driver"]=="PARTIAL_TIME_BUDGET");
    }
    {
        Fixture probe;probe.host.readOnly=true;
        CS35L41Driver driver(probe.context);driver.inspect();
        assert(probe.port.writes==0&&probe.port.diagnosticReads>3);
        assert(probe.host.properties["Cirrus_Dump_Status_owned-driver"]=="COMPLETE");
    }
    static_assert(!std::is_base_of<IOService,CS35L41Driver>::value);
    for(uint32_t ssid:{0x17aa382bU,0x17aa3847U,0x17aa385cU,0x17aa3877U,0x17aa3d3bU,0x17aa38f9U}){
        IOService codec;OSNumber identity;identity.value=ssid;codec.properties["subsystem-id"]=&identity;
        fixtureCodecs={&codec};Fixture f;f.host.bypass=false;
        f.bind();(void)f.runtime.bringUp();
        assert(f.host.properties.at("Cirrus_FW_Source_owned-driver")=="EmbeddedResource");
        fixtureCodecs.clear();
    }
    // Verified CLSA0100 SSIDs and I2C channels retain external no-switch power,
    // initialize idle boost registers (0x7414/0x742C/0x7438), and quiesce GPIO1/boost on suspend.
    for(uint16_t ssid:{uint16_t(0x382b),uint16_t(0x3847)})for(uint32_t channel:{0U,1U}){
        Fixture f;f.port.emulatePowerAck=true;f.board.identity.subsystemDevice=ssid;f.context.actualBoard=f.board.identity;
        f.endpoint.i2cAddress=uint16_t(0x40+channel);f.binding.endpoint=f.context.endpoint=f.endpoint;
        f.binding.channelIndex=f.assets.target.channelIndex=channel;f.assets.target.subsystemDevice=ssid;
        DeviceConfiguration configuration;
        assert(decodeDeviceConfiguration(nullptr,0,nullptr,configuration));
        assert(configuration.power.topology==BoostTopology::ExternalWithoutSwitch);
        f.bind();assert(f.runtime.bringUp()==0&&f.runtime.report(0).initialized);
        assert(!f.port.values.count(0x3810)&&!f.port.values.count(0x3814)&&!f.port.values.count(0x3808));
        assert(f.port.values[0x7414]==0x08c82222&&f.port.values[0x742c]==9&&f.port.values[0x7438]==0x00585941&&f.port.values[0x40]==0x33);
        // Simulate active playback state (as left by Playback::advance) before synchronous suspend/stopPlayback.
        f.port.values[0x11008]=0x8001;f.port.values[0x742c]=0x79;f.port.values[0x7438]=0x00585941;f.port.values[0x2014]=1;
        assert(f.runtime.suspend()==0);
        assert(f.port.values[0x742c]==9&&f.port.values[0x7438]==0x00580941&&f.port.values[0x11008]==1&&f.port.values[0x40]==0x33);
        assert(f.runtime.resume()==0&&f.port.values[0x7414]==0x08c82222&&f.port.values[0x742c]==9);
        assert(f.runtime.unbind()==0);
    }
    for(uint32_t channel:{0U,1U}){
        const DeviceConfiguration config{{BoostTopology::ExternalWithSwitch,0,0,0},1,2};
        auto configure=[&](Fixture& f){
            f.board.identity={0x1043,0x1683,"CSC3551"};f.board.useBoardFirmwareIdentity=true;
            f.context.actualBoard=f.board.identity;f.context.actualDeviceHid="CSC3551";
            f.endpoint.i2cAddress=uint16_t(0x40+channel);f.binding.endpoint=f.context.endpoint=f.endpoint;
            f.binding.channelIndex=channel;f.binding.acpiHid="CSC3551";
            f.binding.driverConfiguration=&config;f.binding.driverConfigurationSize=sizeof(config);
            f.binding.driverConfigurationKind=kDeviceConfigurationKind;
            f.assets.target.subsystemVendor=0x1043;f.assets.target.subsystemDevice=0x1683;
            f.assets.target.channelIndex=channel;
        };
        Fixture zen;configure(zen);zen.bind();assert(zen.runtime.bringUp()==0);
        assert(!(zen.port.values[0x11008]&0x80000000U));
        assert((zen.port.values[0x242c]&0x30000)==0x10000);
        assert(zen.port.values[0x7414]==0x08c82222&&zen.port.values[0x742c]==9);
        assert(!zen.port.values.count(0x3810));
        unsigned transfers=zen.port.calls;
        assert(zen.runtime.suspend()==0&&zen.port.values[0x7414]==0x00c82222&&zen.port.values[0x742c]==0);
        assert(zen.runtime.resume()==0&&zen.port.values[0x7414]==0x08c82222);
        assert(zen.runtime.unbind()==0&&zen.port.values[0x11008]==1);
        for(unsigned at=1;at<=transfers;++at){
            Fixture broken;configure(broken);broken.port.failAt=at;broken.bind();
            if(broken.runtime.bringUp()){
                assert(broken.runtime.stage()==core::AmplifierStage::Faulted);
                assert(!broken.runtime.report(0).initialized&&broken.runtime.status(0)->firstFailure!=0);
            }
            broken.runtime.unbind();
        }
        {
            Fixture dirty;configure(dirty);dirty.bind();assert(dirty.runtime.bringUp()==0);
            assert(dirty.port.values[0x7414]==0x08c82222);
            dirty.port.values[0x2014]=1;
            dirty.port.values[0x10010]=0;
            assert(dirty.runtime.unbind()!=0);
            assert(dirty.port.values[0x7414]==0x00c82222&&dirty.port.values[0x742c]==0);
        }
    }
    // All 12 production-supported CS35L41 profiles: real driver lifecycle with fixture transport/time and explicit DSP bypass.
    struct Machine {uint16_t vendor,device;const char* hid;core::BusTransportType bus;BoostTopology boost;uint32_t peakMa;};
    const Machine machines[]{
        {0x17aa,0x382b,"CLSA0100",core::BusTransportType::I2C,BoostTopology::ExternalWithoutSwitch,0},
        {0x17aa,0x3847,"CLSA0100",core::BusTransportType::I2C,BoostTopology::ExternalWithoutSwitch,0},
        {0x17aa,0x386f,"CSC3551",core::BusTransportType::I2C,BoostTopology::ExternalWithSwitch,0},
        {0x17aa,0x3877,"CSC3551",core::BusTransportType::I2C,BoostTopology::ExternalWithSwitch,0},
        {0x17aa,0x38f9,"CSC3551",core::BusTransportType::I2C,BoostTopology::ExternalWithSwitch,0},
        {0x103c,0x89c6,"CSC3551",core::BusTransportType::SPI,BoostTopology::Internal,4500},
        {0x103c,0x8a31,"CSC3551",core::BusTransportType::I2C,BoostTopology::Internal,4100},
        {0x1043,0x1c9f,"CSC3551",core::BusTransportType::SPI,BoostTopology::Internal,4500},
        {0x1043,0x1683,"CSC3551",core::BusTransportType::I2C,BoostTopology::ExternalWithSwitch,0},
        {0x1043,0x1d1f,"CSC3551",core::BusTransportType::I2C,BoostTopology::Internal,4500},
        {0x1043,0x1533,"CSC3551",core::BusTransportType::I2C,BoostTopology::Internal,4500},
        {0x1028,0x0b28,"CSC3551",core::BusTransportType::SPI,BoostTopology::Internal,4500}};
    for(const auto& machine:machines)for(uint32_t channel:{0U,1U}){
        Fixture f;f.board.identity={machine.vendor,machine.device,machine.hid};f.board.useBoardFirmwareIdentity=true;
        f.context.actualBoard=f.board.identity;f.context.actualDeviceHid=machine.hid;
        f.endpoint.transport=machine.bus;f.endpoint.i2cAddress=uint16_t(0x40+channel);
        f.endpoint.spiChipSelect=channel;f.endpoint.spiClockHz=4000000;
        f.binding.endpoint=f.context.endpoint=f.endpoint;f.binding.channelIndex=channel;f.binding.acpiHid=machine.hid;
        DeviceConfiguration config;
        config.power={machine.boost,0,0,0};config.gpio1Function=machine.boost==BoostTopology::ExternalWithSwitch?1:0;
        if(machine.boost==BoostTopology::Internal)config.power={machine.boost,1000,machine.peakMa,24};
        f.binding.driverConfiguration=&config;f.binding.driverConfigurationSize=sizeof(config);f.binding.driverConfigurationKind=kDeviceConfigurationKind;
        f.assets.target.subsystemVendor=machine.vendor;f.assets.target.subsystemDevice=machine.device;f.assets.target.channelIndex=channel;
        f.bind();assert(f.runtime.bringUp()==0&&f.runtime.report(0).initialized);
        for(unsigned cycle=0;cycle<3;++cycle)assert(f.runtime.suspend()==0&&f.runtime.resume()==0);
        assert(f.runtime.unbind()==0&&!f.runtime.bound());
        f.bind();assert(f.runtime.bringUp()==0&&f.runtime.unbind()==0);
    }
    for(auto bus:{core::BusTransportType::I2C,core::BusTransportType::SPI}){
        Fixture f;f.endpoint.transport=bus;if(bus==core::BusTransportType::SPI)f.endpoint.spiClockHz=1000000;
        f.binding.endpoint=f.context.endpoint=f.endpoint;f.bind();assert(f.runtime.bringUp()==0 && f.runtime.report(0).initialized);
        assert(f.runtime.suspend()==0 && f.runtime.resume()==0);f.runtime.unbind();
    }
    {
        Fixture internal;
        const PowerConfiguration config{BoostTopology::Internal,1000,4500,24};
        internal.binding.driverConfiguration=&config;
        internal.binding.driverConfigurationSize=sizeof(config);
        internal.binding.driverConfigurationKind=kPowerConfigurationKind;
        internal.bind();assert(internal.runtime.bringUp()==0);
        assert((internal.port.values[0x3810]&0xffff)==0x4932);
        assert((internal.port.values[0x3814]&0xff03)==0x7500);
        assert((internal.port.values[0x3808]&0x7f)==0x4a);
        assert(!internal.port.values.count(0x7414));
        assert(internal.runtime.suspend()==0&&internal.runtime.resume()==0);
    }
    {
        Fixture configured;
        DeviceConfiguration config{{BoostTopology::Internal,1200,4100,47},0,0};
        configured.binding.driverConfiguration=&config;configured.binding.driverConfigurationSize=sizeof(config);
        configured.binding.driverConfigurationKind=kDeviceConfigurationKind;configured.binding.interruptGpio=0;
        configured.port.values[0x242c]=0x00030000;
        configured.bind();
        // The concrete driver owns a copy; later mutation of discovery storage
        // must not change electrical configuration across resume.
        config.power.peakMilliamp=5000;
        assert(configured.runtime.bringUp()==0);
        assert((configured.port.values[0x3814]&0xff03)==0x6b01);
        assert((configured.port.values[0x3808]&0x7f)==0x42);
        assert((configured.port.values[0x242c]&0x07000000)==0);
        assert((configured.port.values[0x242c]&0x00030000)==0);
        assert(configured.runtime.suspend()==0&&configured.runtime.resume()==0);
    }
    Fixture good;good.bind();assert(good.port.calls==0);assert(good.runtime.bringUp()==0);
    assert(good.runtime.report(0).initialized && !good.runtime.report(0).faulted);
    assert(!strcmp(good.runtime.report(0).readyVerdict,"READY_BYPASS_EXPLICIT"));
    const unsigned total=good.port.calls;assert(total>100);
    good.runtime.captureDiagnostics(0);assert(good.host.captures==1 && !good.host.capturing && good.port.diagnosticReads>0);
    assert(good.runtime.suspend()==0 && !good.runtime.report(0).initialized);
    assert(good.runtime.resume()==0 && good.runtime.report(0).initialized);
    assert(good.runtime.unbind()==0);const auto after=good.port.calls;assert(good.runtime.unbind()==0 && good.port.calls==after);
    good.bind();assert(good.runtime.report(0).managed && !good.runtime.report(0).initialized);assert(good.runtime.bringUp()==0);
    for(unsigned at=1;at<=total;++at){
        Fixture f;f.port.failAt=at;f.bind();auto result=f.runtime.bringUp();
        if(result){assert(f.runtime.stage()==core::AmplifierStage::Faulted);assert(!f.runtime.report(0).initialized);assert(f.runtime.status(0)->firstFailure!=0);}
        f.runtime.unbind();const auto ended=f.port.calls;f.runtime.unbind();assert(f.port.calls==ended);
    }
    Fixture identity;identity.port.failAt=1;identity.bind();assert(identity.runtime.bringUp()==-99);assert(identity.host.diag.ioReturn==-99);
    Fixture unknown;unknown.port.values[0]=0x35a41;unknown.bind();assert(unknown.runtime.bringUp()==kIOReturnNotFound && unknown.port.writes==0);
    for(uint32_t revision:{0U,0xb0U,0xb1U,0xb3U,0xffU}){
        Fixture unsupported;unsupported.port.values[4]=revision;unsupported.bind();
        assert(unsupported.runtime.bringUp()==kIOReturnUnsupported && unsupported.port.writes==0);
        assert(unsupported.runtime.status(0)->firstFailureStage==core::AmplifierStage::Identify);
    }
    Fixture revisionRead;revisionRead.port.failAt=2;revisionRead.bind();
    assert(revisionRead.runtime.bringUp()==-99 && revisionRead.port.writes==0);
    Fixture deny;deny.host.allow=false;deny.bind();assert(deny.runtime.bringUp()==kIOReturnNotPermitted && deny.port.writes==0);
    for(const char* phase:{"probe","otp","errata","clock","asp","gpio","platform","firmware","dsp"}){
        Fixture f;f.host.phase=phase;f.bind();assert(f.runtime.bringUp()==kIOReturnNotReady);assert(f.runtime.stage()==core::AmplifierStage::DebugHalted);assert(!f.runtime.report(0).initialized);
    }
    Fixture wait;wait.host.bypass=false;wait.bind();assert(wait.runtime.bringUp()==kIOReturnNotReady);assert(wait.runtime.stage()==core::AmplifierStage::Waiting);
    const auto before=wait.port.writes;const auto deadline=fixtureTimeMs+30001;
    assert(wait.runtime.retryBringUp(fixtureTimeMs)==kIOReturnNotReady && wait.port.writes==before);
    assert(wait.runtime.retryBringUp(deadline)==kIOReturnTimeout && wait.runtime.stage()==core::AmplifierStage::Faulted);
    assert(wait.host.properties["Cirrus_Phase5A_Status_owned-driver"]=="CODEC_IDENTITY_TIMEOUT");
    Fixture bad;bad.context.host=nullptr;assert(!createDriver(bad.context) && bad.port.calls==0);
    bad.context.host=&bad.host;
    const PowerConfiguration invalidPower{BoostTopology::Internal,1000,5000,24};
    bad.binding.driverConfiguration=&invalidPower;bad.binding.driverConfigurationSize=sizeof(invalidPower);
    bad.binding.driverConfigurationKind=kPowerConfigurationKind;
    assert(!createDriver(bad.context)&&bad.port.calls==0);
    bad.binding.driverConfiguration=nullptr;bad.binding.driverConfigurationSize=0;bad.binding.driverConfigurationKind=nullptr;
    bad.binding.channelIndex=2;assert(!createDriver(bad.context) && bad.port.calls==0);
    bad.binding.channelIndex=0;bad.binding.siliconId=0x35a41;assert(!createDriver(bad.context) && bad.port.calls==0);
    bad.binding.siliconId=0x35a40;bad.binding.endpoint.i2cAddress=0x41;assert(!createDriver(bad.context) && bad.port.calls==0);
    bad.binding.endpoint=bad.endpoint;bad.context.bindingIndex=1;assert(!createDriver(bad.context) && bad.port.calls==0);
    bad.context.bindingIndex=0;bad.board.wiringVerified=false;assert(!createDriver(bad.context) && bad.port.calls==0);
    bad.board.wiringVerified=true;bad.board.amplifiers=nullptr;assert(!createDriver(bad.context) && bad.port.calls==0);

    {
        Port port;
        RuntimeState state;
        port.values[registers::kRegDsp1CcmCoreControl] = registers::kValHaloCoreEnable;
        bool halted = DSPControl::halt(port, state, [](uint32_t){});
        assert(halted);
        assert(!state.dspAlive);
        assert((port.values[registers::kRegDsp1CcmCoreControl] & registers::kValHaloCoreEnable) == 0);
        assert((port.values[registers::kRegDsp1CoreSoftReset] & 1U) == 1U);
    }

    // OTP unpacking with MSB >= 0x80 must use unsigned shifts (no signed-int shift UB).
    {
        struct OtpPort : Port {
            bool bulkRead(uint32_t reg, uint8_t* out, size_t n) override {
                if (reg == registers::kRegOtpMemory) {
                    assert(n == 80 * 4);
                    for (size_t i = 0; i < n; ++i) out[i] = uint8_t(0x80U | (i & 0x7FU));
                    return true;
                }
                return Port::bulkRead(reg, out, n);
            }
        } otpPort;
        otpPort.values[registers::kRegOtpId] = 3;
        CS35L41Device dev("otp-msb", uint8_t(0x40));
        assert(dev.unpackOTP(otpPort));
    }

    // Core lifecycle invariant: a faulted hook cannot masquerade as a healthy playback cancellation,
    // and resume consumes mResumePlayback even if auto-resumed startPlayback cancels cleanly.
    {
        struct SyntheticHooks final : core::AmplifierLifecycleHooks {
            bool faultOnStart{false};
            bool cancelOnStart{false};
            bool faulted{false};
            unsigned startCalls{0};
            unsigned shutdownCalls{0};
            IOReturn identify() override { return kIOReturnSuccess; }
            IOReturn authorizeBoard() override { return kIOReturnSuccess; }
            IOReturn initialize() override { return kIOReturnSuccess; }
            IOReturn loadFirmware() override { return kIOReturnSuccess; }
            IOReturn verifyReady() override { return kIOReturnSuccess; }
            IOReturn startPlayback() override {
                ++startCalls;
                if (faultOnStart) {
                    faulted = true;
                    return kIOReturnNotReady;
                }
                if (cancelOnStart) {
                    return kIOReturnNotReady;
                }
                return kIOReturnSuccess;
            }
            IOReturn stopPlayback() override { return kIOReturnSuccess; }
            IOReturn safeShutdown() override {
                ++shutdownCalls;
                return kIOReturnSuccess;
            }
            bool playbackStartCancelled() const override { return cancelOnStart; }
            bool playbackFaulted() const override { return faulted; }
        };
        SyntheticHooks faultedCancel;
        faultedCancel.cancelOnStart = true;
        faultedCancel.faultOnStart = true;
        core::AmplifierLifecycle lc(faultedCancel);
        assert(lc.bringUp() == kIOReturnSuccess);
        assert(lc.startPlayback() == kIOReturnNotReady);
        assert(lc.status().stage == core::AmplifierStage::Faulted);
        assert(faultedCancel.shutdownCalls == 1);

        SyntheticHooks resumeCancel;
        core::AmplifierLifecycle rlc(resumeCancel);
        assert(rlc.bringUp() == kIOReturnSuccess && rlc.startPlayback() == kIOReturnSuccess);
        assert(rlc.suspend() == kIOReturnSuccess);
        resumeCancel.cancelOnStart = true;
        assert(rlc.resume() == kIOReturnNotReady);
        assert(rlc.status().stage == core::AmplifierStage::Ready);
        const unsigned startsAfterFirstResume = resumeCancel.startCalls;
        assert(rlc.suspend() == kIOReturnSuccess);
        resumeCancel.cancelOnStart = false;
        assert(rlc.resume() == kIOReturnSuccess);
        assert(rlc.status().stage == core::AmplifierStage::Ready);
        assert(resumeCancel.startCalls == startsAfterFirstResume);

        // Same invariant through AmplifierGroup::resume().
        SyntheticHooks g0, g1;
        core::AmplifierLifecycle gl0(g0), gl1(g1);
        core::AmplifierLifecycle* members[]{&gl0, &gl1};
        core::AmplifierGroup group;
        assert(group.configure(members, 2, true));
        assert(group.bringUp() == kIOReturnSuccess && group.startPlayback() == kIOReturnSuccess);
        assert(group.suspend() == kIOReturnSuccess);
        g1.cancelOnStart = true;
        assert(group.resume() == kIOReturnNotReady);
        assert(group.stage() == core::AmplifierStage::Ready);
        assert(gl0.status().stage == core::AmplifierStage::Ready && gl1.status().stage == core::AmplifierStage::Ready);
        const unsigned g0Starts = g0.startCalls;
        assert(group.suspend() == kIOReturnSuccess);
        g1.cancelOnStart = false;
        assert(group.resume() == kIOReturnSuccess);
        assert(group.stage() == core::AmplifierStage::Ready);
        assert(g0.startCalls == g0Starts);
    }

    // CS35L41 faulted amp must reject startPlayback even when stream/route is absent (never healthy cancel),
    // and unprepared (Idle) startPlayback must fault rather than masquerading as healthy cancellation.
    {
        Fixture f;
        f.bind();
        assert(f.runtime.bringUp() == kIOReturnSuccess);
        f.port.values[registers::kRegIrq1Status1] = 0x80;
        assert(f.runtime.handleInterrupt(0) == kIOReturnNotReady);
        assert(f.runtime.startPlayback() == kIOReturnNotPermitted);
        assert(f.runtime.stage() == core::AmplifierStage::Faulted);
        assert(f.runtime.report(0).faulted);
        // powerLost() resets driver runtime state so the same instance can cleanly re-bringUp after power removal.
        f.port.values[registers::kRegIrq1Status1] = 0;
        f.runtime.powerLost();
        assert(f.runtime.bringUp() == kIOReturnSuccess && f.runtime.stage() == core::AmplifierStage::Ready);
        assert(!f.runtime.report(0).faulted);
    }
    {
        Fixture unprepared;
        unprepared.bind();
        assert(unprepared.runtime.bringUp() == kIOReturnSuccess);
        // Phase is Idle (not Prepared): startPlayback must NOT treat as a healthy cancellation.
        assert(unprepared.runtime.startPlayback() == kIOReturnNotReady);
        assert(unprepared.runtime.stage() == core::AmplifierStage::Faulted);
    }
    // Production CS35L41Driver: fault + clean suspend/resume resets stale playbackFaulted and cleanupAttempts cleanly.
    {
        Fixture pm;
        pm.port.emulatePowerAck = true;
        pm.bind();
        assert(pm.runtime.bringUp() == kIOReturnSuccess);
        pm.port.values[registers::kRegIrq1Status1] = 0x80;
        assert(pm.runtime.handleInterrupt(0) == kIOReturnNotReady);
        assert(pm.runtime.playbackFaulted(0));
        assert(pm.runtime.suspend() == kIOReturnSuccess);
        // safeShutdown() during suspend must NOT erase faulted while still suspended (checked via report()).
        assert(pm.runtime.report(0).faulted);
        pm.port.values[registers::kRegIrq1Status1] = 0;
        assert(pm.runtime.resume() == kIOReturnSuccess && pm.runtime.stage() == core::AmplifierStage::Ready);
        // Clean wake reinitialization clears stale fault and allows fresh playback preparation.
        assert(!pm.runtime.playbackFaulted(0) && !pm.runtime.report(0).faulted);
        assert(pm.runtime.playbackNeedsPreparation(0));
    }

    printf("PASS complete owned CS35L41 driver: %u transfer fault positions, reset/OTP/errata/idle, native identity errors, wait timeout, debug phases, PM and teardown/rebind\n",total);
}
"""
with tempfile.TemporaryDirectory(prefix="cirrus-independent-driver-") as directory:
    p = Path(directory)
    install(p)
    (p / "driver.cpp").write_text(CPP)
    compiler = "g++" if sys.platform == "win32" else "clang++"
    for flags in sanitizer_flags():
        subprocess.run(
            [
                compiler,
                "-std=c++17",
                "-O0",
                "-g",
                *flags,
                "-I" + str(p),
                "-I" + str(ROOT / "CirrusAudioFixup"),
                str(p / "driver.cpp"),
                str(
                    ROOT
                    / "CirrusAudioFixup/Devices/Amplifiers/CS35L41/CS35L41DriverFactory.cpp"
                ),
                *[str(source) for source in driver_sources()],
                *map(str, cs35l56_sources()),
                "-o",
                str(p / "driver"),
            ],
            check=True,
        )
        subprocess.run([str(p / "driver")], check=True)
