# SPDX-License-Identifier: GPL-2.0-only
"""Execute the complete CS35L56 driver with real firmware and bounded OS mocks."""

import subprocess
import sys
import json
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Tests/Fixtures"))
from driver_kernel_fixture import install
from host_build import sanitizer_flags
from production_source_fixture import cs35l56_sources

CPP = r"""
#include <cassert>
#include <map>
#include <vector>
#include <memory>
#include <string>
#include "IOKit/IOService.h"
#include "Core/AmplifierGroup.hpp"
#include "Devices/Amplifiers/CS35L56/CS35L56Driver.hpp"
#include "Devices/Amplifiers/CS35L56/Board/CS35L56BoardDiscovery.hpp"
#include "Devices/Amplifiers/CS35L56/DSPControl.hpp"
#include "Devices/Amplifiers/CS35L56/CS35L56DriverRegistration.hpp"
#include "Devices/Amplifiers/CS35L56/Resources/FirmwareData.hpp"
#include "Devices/Amplifiers/CS35L56/Resources/FirmwareResolver.hpp"
#include "Firmware/Calibration/EFICalibration.hpp"
#include "Firmware/WMFW/WMFWParser.hpp"
using namespace cirrus;
using namespace cirrus::devices::amplifiers::cs35l56;
using namespace cirrus::devices::amplifiers::cs35l56::registers;
struct IO : core::RegisterIO {
 std::map<uint32_t,uint32_t> regs;
 std::map<uint32_t,uint8_t> bytes;
 unsigned scalar=0,failAt=0,writes=0,sequences=0,uploads=0,pauses=0,failBulkWrites=0;
 uint32_t failedReadRegister=0xffffffff,corruptRegister=0xffffffff,resetVersion=0,programVersion=0;
 unsigned irqMask20Reads=0,irqMask20Writes=0;bool failMask20Configuration=false;
 int error=0;bool failed=false,stuckMailbox=false,stuckBoot=false,stuckPower=false,stuckTransducer=false,failUpload=false,stuckUnmuted=false;
 bool* dropRouteOnUnmute=nullptr;unsigned failMuteWrites=0;
 std::vector<uint8_t> tuning;
 IO() {
  regs[kRegDeviceId]=kValDeviceId;regs[kRegRevisionId]=0xb0;regs[kRegOtpId]=3;
  regs[kRegDspHaloState]=2;regs[kRegDspVirtualMailbox2]=1;regs[kRegDspPowerState]=1;
  regs[kRegProtectionStatus]=1;regs[kRegFirmwareVersion]=0x030404;
  regs[kRegUserMute]=1;regs[kRegAspEnables]=0;regs[kRegTransducerState]=0;
  program(cs35l56Firmware[0]);
 }
 void program(const FirmwareResource& resource) {
  auto image=std::make_unique<FirmwareImage>();auto mapped=std::make_unique<MappedImage>();
  assert(WMFWParser::parseWMFW(resource.wmfw,resource.wmfwSize,image.get()));
  assert(WMFWMemoryMapper::mapFirmwareImage(*image,*mapped));
  const auto& r=mapped->regions[1];assert(r.regionType==RegionType::XmPacked&&r.firmwareAddress==0);
  std::vector<uint8_t> packed;
  for(size_t i=0;i<r.size;i+=4)for(int b=3;b>=0;--b)packed.push_back(r.data.begin[i+b]);
  uint32_t address=kRegDspXMemory;
  for(size_t i=0;i+3<=packed.size();i+=3){bytes[address++]=0;bytes[address++]=packed[i+2];bytes[address++]=packed[i+1];bytes[address++]=packed[i];}
  programVersion=uint32_t(bytes[kRegFirmwareVersion+1])<<16|uint32_t(bytes[kRegFirmwareVersion+2])<<8|bytes[kRegFirmwareVersion+3];
 }
 bool operation(){error=0;if(++scalar==failAt){failed=true;error=-77;return false;}return true;}
 int32_t lastError()const override{return error;}
 bool read(uint32_t reg,uint32_t* out)override{
  if(!operation()){failedReadRegister=reg;return false;}
  if(reg==kRegIrqMask20)++irqMask20Reads;
  *out=reg==corruptRegister?0:regs[reg];
  if(reg==kRegDspHaloState&&stuckBoot)*out=0;
  if(reg==kRegDspPowerState&&stuckPower)*out=2;
  if(reg==kRegDspVirtualMailbox1&&stuckMailbox)*out=1;
  return true;
 }
 bool write(uint32_t reg,uint32_t value)override{
  if(!operation())return false;
  if(reg==kRegIrqMask20&&++irqMask20Writes==2&&failMask20Configuration){error=-77;return false;}
  if(reg==kRegUserMute&&value==1&&failMuteWrites){--failMuteWrites;error=-77;return false;}
  ++writes;
  if(reg==kRegUserMute&&value==1&&stuckUnmuted){regs[reg]=0;}
  else{regs[reg]=reg==kRegIrqMask20 ? value & CAPTURED_IRQ_MASK20_READBACK : value;}
  if(reg==kRegUserMute&&value==0&&dropRouteOnUnmute){*dropRouteOnUnmute=false;}
  if(reg==kRegDspVirtualMailbox1){
   if(value==kCommandShutdown)regs[kRegDspPowerState]=1;
   if(value==kCommandAudioPause){++pauses;regs[kRegTransducerState]=3;}
   if(value==kCommandAudioPlay)regs[kRegTransducerState]=stuckTransducer?3:0;
   regs[reg]=0;
  }
  return true;
 }
 bool updateBits(uint32_t reg,uint32_t mask,uint32_t value)override{
  uint32_t old=0;return read(reg,&old)&&write(reg,(old&~mask)|(value&mask));
 }
 bool writeSequence(const uint32_t* addresses,const uint32_t* values,size_t count,uint32_t delay)override{
  assert(count==2&&addresses[0]==kRegDspVirtualMailbox1&&addresses[1]==kRegDspRawMailbox1&&delay==4700);
  assert(values[0]==kCommandSystemReset&&values[1]==kCommandPing);++sequences;
  if(!operation())return false;regs[kRegDspHaloState]=2;regs[kRegDspVirtualMailbox2]=1;
  if(resetVersion)regs[kRegFirmwareVersion]=resetVersion;return true;
 }
 bool bulkRead(uint32_t reg,uint8_t* out,size_t n)override{
  error=0;assert(n&&n<=252&&!(reg&3)&&!(n&3));
  for(size_t i=0;i<n;++i)out[i]=bytes[reg+uint32_t(i)];return true;
 }
 bool bulkWrite(uint32_t reg,const uint8_t* data,size_t n)override{
  assert(n&&n<=252&&dspMemoryRegister(reg)&&dspMemoryRegister(reg+uint32_t(n)-4));
  if(failUpload||failBulkWrites){if(failBulkWrites)--failBulkWrites;error=-77;return false;}error=0;++uploads;
  for(size_t i=0;i<n;++i)bytes[reg+uint32_t(i)]=data[i];
  if(reg==0x02000000)regs[kRegFirmwareVersion]=programVersion;
  tuning.insert(tuning.end(),data,data+n);
  return true;
 }
 bool pollBit(uint32_t,uint32_t,uint32_t,uint32_t)override{assert(false);return false;}
};
struct Host : platform::AmplifierHost {
 diagnostics::DriverStage stage{};
 diagnostics::DiagnosticFailure failure{};uint32_t failureReg=0,expected=0,actual=0;IOReturn failureReturn=0;
 bool allow=true,ro=false,route=true;const char* phase=nullptr;
 std::map<std::string,std::string> text;
 bool authorized()const override{return allow;}bool supportsResources()const override{return true;}
 const char* name()const override{return "cs35l56-test";}
 bool bootArgEnabled(const char* key)const override{return ro&&!strcmp(key,"-cirrusro");}
 bool stopAfterDebugStage(const char* key)override{return phase&&!strcmp(phase,key);}
 void setDiagnosticStage(diagnostics::DriverStage value)override{stage=value;}
 void markDiagnosticSuccess(diagnostics::DriverStage)override{}
 void recordDiagnosticFailure(diagnostics::DiagnosticFailure f,uint32_t r,uint32_t e,uint32_t a,IOReturn ret,bool)override{
  failure=f;failureReg=r;expected=e;actual=a;failureReturn=ret;
 }
 void publish(const char* key,const char* value)override{text[key]=value;}
 bool hasRouteEvents()const override{return route;}
 bool routeUnchanged(uint32_t generation)const override{return route&&generation==7;}
 platform::hda::HDAStreamState streamObservation()const override{
  platform::hda::HDAStreamState s{};s.observed=s.streamActive=s.converterPrepared=route;s.lastStreamTag=1;s.lastFormat=format;return s;
 }
 uint16_t format{0x31};
};
struct Fixture {
 IO io;Host host;
 core::BusEndpoint endpoint{core::BusTransportType::SPI,"\\_SB.PC00.SPI0",0,false,0,4000000,0};
 platform::BoardIdentity identity{0x1043,0x1c63,"CSC3556"};
 platform::AmplifierBinding binding{endpoint,kValDeviceId,0,0,"speaker-protection","CSC3556"};
 platform::BoardConfiguration board{identity,&binding,1,true,true,true,true};
 firmware::FirmwareBundle assets{{kValDeviceId,0x1043,0x1c63,0,0,"speaker-protection"},firmware::FirmwareFormat::Deferred};
 platform::AmplifierDriverContext context{io,endpoint,board,identity,0,assets,"CSC3556",nullptr,nullptr,&host};
 CS35L56Driver driver{context};core::AmplifierLifecycle lifecycle{driver};
 IORegistryEntry options;OSData data;
 Fixture(bool calibration=true){
  if(calibration){
   data.bytes.resize(48);data.bytes[0]=48;data.bytes[4]=2;
   for(size_t i:{size_t(8),size_t(28)}){data.bytes[i+8]=1;data.bytes[i+16]=23;data.bytes[i+17]=1;data.bytes[i+18]=0x34;data.bytes[i+19]=0x12;}
   options.properties["CirrusSmartAmpCalibrationData"]=&data;fixtureOptions=&options;
  }else fixtureOptions=nullptr;
 }
 ~Fixture(){fixtureOptions=nullptr;assert(fixtureLiveAllocations==0);}
 core::PlaybackContext playback(uint16_t fmt=0x31){return {true,true,true,true,7,1,fmt,0};}
 void idle(){assert(io.regs[kRegAspEnables]==0&&io.regs[kRegUserMute]==1);}
};
struct Properties : platform::PlatformProperties {
 bool valid=true;uint32_t indices[2]{0,1},boost[2]{0,0};
 ~Properties() override = default;
 bool contains(const char* key)const override{return !strcmp(key,"spk-id-gpios");}
 bool array(const char* key,uint32_t* out,size_t count)const override{
  if(!valid||count!=2)return false;
  const uint32_t* source=!strcmp(key,"cirrus,dev-index")?indices:!strcmp(key,"cirrus,boost-type")?boost:nullptr;
  if(!source)return false;out[0]=source[0];out[1]=source[1];return true;
 }
};
struct GPIO : platform::BoardDiscoveryContext::GPIOAccess {
 uint32_t speaker[2]{0,0};bool valid=true;
 ~GPIO() override = default;
 bool read(const char* key,size_t index,uint32_t& out)override{assert(!strcmp(key,"spk-id-gpios")&&index<2);out=speaker[index];return valid;}
};
const uint8_t capturedCalibration[]{CAPTURED_CALIBRATION};
int main(){
 for(size_t i=0;i<2;++i){firmware::EFICalibration value;
  assert(firmware::EFICalibration::select(capturedCalibration,sizeof(capturedCalibration),0,i,value));
  assert(value.resistance==(i?CAPTURED_R0_RIGHT:CAPTURED_R0_LEFT)&&value.ambient==23&&value.status==1);
 }

 {Properties props;GPIO gpio;const char* reason=nullptr;
  core::BusEndpoint endpoints[2]{{core::BusTransportType::SPI,"\\\\_SB.SPI9",0,false,1,4000000,0},
                               {core::BusTransportType::SPI,"\\\\_SB.SPI9",0,false,0,4000000,0}};
  platform::BoardDiscoveryContext c{{0x1043,0x1c63,"CSC3556"},endpoints,2,props,&gpio};
  auto* board=resolveBoardConfiguration(c,reason);assert(board&&board->configuration.permits(c.identity));
  assert(board->configuration.amplifiers[0].channelIndex==1&&board->configuration.amplifiers[1].channelIndex==0);
  assert(board->configuration.amplifiers[0].endpoint.controllerPath!=endpoints[0].controllerPath);delete board;
  // The position in cirrus,dev-index selects the channel, not the chip select.
  std::swap(props.indices[0],props.indices[1]);
  board=resolveBoardConfiguration(c,reason);
  assert(board&&board->configuration.amplifiers[0].channelIndex==0&&board->configuration.amplifiers[1].channelIndex==1);delete board;
  std::swap(props.indices[0],props.indices[1]);
  gpio.speaker[1]=1;assert(!resolveBoardConfiguration(c,reason));gpio.speaker[0]=1;delete (board=resolveBoardConfiguration(c,reason));assert(board);
  gpio.speaker[0]=gpio.speaker[1]=0;props.boost[0]=1;assert(!resolveBoardConfiguration(c,reason));props.boost[0]=0;
  props.indices[1]=0;assert(!resolveBoardConfiguration(c,reason));props.indices[1]=1;
  endpoints[1].spiChipSelect=1;assert(!resolveBoardConfiguration(c,reason));endpoints[1].spiChipSelect=0;
  c.identity.subsystemDevice=0xffff;assert(!resolveBoardConfiguration(c,reason));
  // I2C boards are described by the addresses in cirrus,dev-index. A broadcast address is ignored.
  core::BusEndpoint i2c[3]{{core::BusTransportType::I2C,"\\_SB.I2C9",0x3a},{core::BusTransportType::I2C,"\\_SB.I2C9",0x30},
                          {core::BusTransportType::I2C,"\\_SB.I2C9",0x31}};
  props.indices[0]=0x31;props.indices[1]=0x30;
  platform::BoardDiscoveryContext described{{0x1043,0x1024,"CSC3556"},i2c,3,props,&gpio};
  board=resolveBoardConfiguration(described,reason);assert(board&&board->configuration.count==2);
  for(uint32_t i:{0U,1U}){const auto& amp=board->configuration.amplifiers[i];
   assert(amp.endpoint.i2cAddress==0x31-i&&amp.channelIndex==i&&amp.speakerId==0);}
  delete board;
  props.indices[1]=0x32;assert(!resolveBoardConfiguration(described,reason));
  props.indices[1]=0x31;assert(!resolveBoardConfiguration(described,reason));
  props.valid=false;assert(!resolveBoardConfiguration(described,reason));
  // Yoga Book 9i has no speaker ID. Its dev-index is wrong, so the table is used.
  described.identity={0x17aa,0x390b,"CSC3556"};
  board=resolveBoardConfiguration(described,reason);assert(board&&board->configuration.amplifiers[0].speakerId==UINT32_MAX);delete board;}
 {Fixture f;f.data.bytes.assign(capturedCalibration,capturedCalibration+sizeof(capturedCalibration));
  const auto result=f.lifecycle.bringUp();
  if(result)fprintf(stderr,"captured readback replay: stage=%u result=0x%08x reg0xe0dc=0x%08x\n",unsigned(f.lifecycle.status().stage),uint32_t(result),f.io.regs[kRegIrqMask20]);
  assert(result==0);assert(f.driver.report().initialized);f.idle();
  assert(f.io.irqMask20Writes==2&&f.io.irqMask20Reads==0);

 }
 {Fixture f;f.io.corruptRegister=kRegAspControl1;
  assert(f.lifecycle.bringUp()==kIOReturnNotReady);
  assert(f.host.failure==diagnostics::DIAG_ASP_CONFIG&&f.host.failureReg==kRegAspControl1);
  assert(f.host.expected==0x21&&f.host.actual==0&&f.host.stage==diagnostics::STAGE_ASP);
  f.idle();
 }
 {Fixture f;f.io.failMask20Configuration=true;
  assert(f.lifecycle.bringUp()==-77);
  assert(f.host.failure==diagnostics::DIAG_ASP_CONFIG&&f.host.failureReg==kRegIrqMask20&&f.host.failureReturn==-77);
  f.idle();
 }
 unsigned scalarCount=0;std::vector<uint8_t> left,right;
 for(unsigned channel:{0U,1U}){
  Fixture f;f.binding.channelIndex=channel;f.assets.target.channelIndex=channel;f.context.endpoint.spiChipSelect=f.endpoint.spiChipSelect=f.binding.endpoint.spiChipSelect=channel;
  assert(f.lifecycle.bringUp()==0);assert(f.driver.report().initialized&&!f.driver.report().faulted);
  assert(std::string(f.driver.report().readyVerdict)=="READY_DSP");f.idle();assert(f.io.sequences==2&&f.io.uploads>0);
  (channel?right:left)=f.io.tuning;
  if(!channel)scalarCount=f.io.scalar;
  auto context=f.playback();assert(f.driver.runtimeTick(context)==0&&f.driver.playbackPrepared());
  assert(f.lifecycle.startPlayback()==0&&f.io.regs[kRegAspEnables]==(kAspReceiveMask|(1U<<f.endpoint.spiChipSelect))&&f.io.regs[kRegUserMute]==0);
  f.host.route=false;assert(f.driver.runtimeTick(context)==0);f.idle();f.lifecycle.refreshPlaybackState();
  f.host.route=true;assert(f.lifecycle.suspend()==0);f.idle();assert(f.lifecycle.resume()==0);f.idle();
  assert(f.io.sequences==3);assert(f.driver.safeShutdown()==0);f.idle();
 }
 assert(left!=right);
 // Exercise every retained and newly resolvable bundle with its actual program.
 std::vector<const FirmwareResource*> resources;
 for(size_t i=0;i<cs35l56FirmwareCount;++i)resources.push_back(&cs35l56Firmware[i]);
 for(size_t i=0;i<cs35l56FirmwareCatalogCount;++i){
  const auto& resource=cs35l56FirmwareCatalog[i].resource;
  if(resolveFirmwareResource(resource.subsystemVendor,resource.subsystemDevice,
                             resource.genericSpeaker?UINT32_MAX:resource.spkid,0xb0)==&resource)resources.push_back(&resource);
 }
 for(const auto* selected:resources)for(unsigned channel:{0U,1U})for(bool preloaded:{false,true}){
  const auto& resource=*selected;Fixture f;
  f.identity.subsystemVendor=resource.subsystemVendor;f.identity.subsystemDevice=resource.subsystemDevice;
  f.board.identity=f.identity;f.context.actualBoard=f.identity;
  f.assets.target.subsystemVendor=resource.subsystemVendor;f.assets.target.subsystemDevice=resource.subsystemDevice;
  f.binding.speakerId=f.assets.target.speakerId=resource.genericSpeaker?UINT32_MAX:resource.spkid;
  f.binding.channelIndex=f.assets.target.channelIndex=channel;
  f.context.endpoint.spiChipSelect=f.endpoint.spiChipSelect=f.binding.endpoint.spiChipSelect=channel;
  f.io.program(resource);f.io.regs[kRegProtectionStatus]=preloaded?0:1;
  f.io.regs[kRegFirmwareVersion]=preloaded?f.io.programVersion:0x030404;
  assert(f.lifecycle.bringUp()==0&&f.driver.report().initialized&&!f.driver.report().faulted);
  assert(f.io.regs[kRegFirmwareVersion]==f.io.programVersion);f.idle();
  assert(f.lifecycle.suspend()==0&&f.lifecycle.resume()==0);
  assert(f.io.regs[kRegFirmwareVersion]==f.io.programVersion);f.idle();assert(f.driver.safeShutdown()==0);
 }
 for(unsigned failure=1;failure<=scalarCount;++failure){
  Fixture f;f.io.failAt=failure;const auto result=f.lifecycle.bringUp();assert(f.io.failed);
  if(result==0){assert(f.driver.report().initialized&&!f.driver.report().faulted);
   assert(f.io.failedReadRegister!=kRegOtpMemory53&&f.io.failedReadRegister!=kRegOtpMemory53+4);
   assert(f.io.failedReadRegister==kRegIrqStatus||f.io.failedReadRegister==kRegDspHaloState||
          f.io.failedReadRegister==kRegDspVirtualMailbox2||std::string(f.driver.report().readyVerdict)=="READY_DSP_OUTPUT_DISABLED_CALIBRATION");}
  else{assert(result==-77);assert(f.lifecycle.status().firstFailure==-77);assert(f.lifecycle.status().stage==core::AmplifierStage::Faulted);}
  f.idle();assert(f.driver.safeShutdown()==0);
 }
 for(unsigned allocation=1;allocation<=3;++allocation){
  Fixture f;fixtureAllocationFailAt=fixtureAllocations+allocation;
  assert(f.lifecycle.bringUp()==kIOReturnNoMemory);fixtureAllocationFailAt=0;f.idle();assert(f.driver.safeShutdown()==0);
 }
 {Fixture f(false);assert(f.lifecycle.bringUp()==0);f.idle();assert(!f.driver.validatePlayback(f.playback()));assert(f.lifecycle.startPlayback()!=0);f.idle();}
 for(unsigned invalid:{0U,1U,2U,3U}){
  Fixture f;
  if(invalid==0)f.host.ro=true;
  if(invalid==1)f.board.wiringVerified=false;
  if(invalid==2)f.io.regs[kRegRevisionId]=0xc0;
  if(invalid==3)f.io.regs[kRegDeviceId]=0x35a41;
  assert(f.lifecycle.bringUp()!=0&&f.io.writes==0&&f.io.uploads==0&&f.io.sequences==0);
 }
 for(bool secured:{false,true}){Fixture f;f.io.regs[secured?kRegRestricted:kRegFirmwareVersion]=secured?7:0x030902;f.io.regs[kRegProtectionStatus]=0;
  assert(f.lifecycle.bringUp()==kIOReturnUnsupported&&f.io.writes==0&&f.io.uploads==0);}
 // A newly imported exact bundle requires its own program version, before writes.
 for(uint32_t version:{kFirmwareVersion,kFirmwareVersionRev3_11_21}){
  Fixture f;f.identity.subsystemDevice=0x1024;f.board.identity=f.identity;f.context.actualBoard=f.identity;f.assets.target.subsystemDevice=0x1024;
  f.io.regs[kRegProtectionStatus]=0;f.io.regs[kRegFirmwareVersion]=version;
  if(version==kFirmwareVersion){assert(f.lifecycle.bringUp()==0);f.idle();assert(f.driver.safeShutdown()==0);}
  else assert(f.lifecycle.bringUp()==kIOReturnUnsupported&&f.io.writes==0&&f.io.uploads==0&&f.io.sequences==0);
 }
 // Reset can invalidate the identity accepted before the first hardware write.
 {Fixture f;f.identity.subsystemDevice=0x1024;f.board.identity=f.identity;f.context.actualBoard=f.identity;f.assets.target.subsystemDevice=0x1024;
  f.io.regs[kRegProtectionStatus]=0;f.io.regs[kRegFirmwareVersion]=kFirmwareVersion;
  f.io.resetVersion=kFirmwareVersionRev3_11_21;
  assert(f.lifecycle.bringUp()==kIOReturnUnsupported&&f.io.sequences==1&&f.io.uploads==0);f.idle();}
 // A matching version register cannot substitute for the live program table.
 for(unsigned word:{3U,4U}){Fixture f;
  f.identity.subsystemDevice=0x1024;f.board.identity=f.identity;f.context.actualBoard=f.identity;f.assets.target.subsystemDevice=0x1024;
  f.io.regs[kRegProtectionStatus]=0;f.io.regs[kRegFirmwareVersion]=kFirmwareVersion;
  const uint32_t value=word==3?kFirmwareId+1:kFirmwareVersionRev3_11_21;
  for(unsigned byte=0;byte<4;++byte)f.io.bytes[kRegDspXMemory+word*4+byte]=uint8_t(value>>(24-byte*8));
  assert(f.lifecycle.bringUp()!=0&&f.io.uploads==0);f.idle();}
 {Fixture f;f.identity.subsystemVendor=0x1028;f.identity.subsystemDevice=0x0d12;f.board.identity=f.identity;f.context.actualBoard=f.identity;
  f.assets.target.subsystemVendor=0x1028;f.assets.target.subsystemDevice=0x0d12;
  assert(f.lifecycle.bringUp()==kIOReturnNotFound&&f.io.writes==0&&f.io.uploads==0&&f.io.sequences==0);}
 {Fixture f;f.io.regs[kRegProtectionStatus]=0;f.io.regs[kRegFirmwareVersion]=kFirmwareVersion;
  assert(f.lifecycle.bringUp()==0&&f.io.sequences==1);f.idle();assert(f.driver.safeShutdown()==0);}
 for(const char* phase:{"probe","firmware","dsp"}){Fixture f;f.host.phase=phase;
  assert(f.lifecycle.bringUp()==kIOReturnNotReady&&f.lifecycle.status().stage==core::AmplifierStage::DebugHalted);f.idle();assert(f.driver.safeShutdown()==0);}
 for(unsigned timeout:{0U,1U,2U}){Fixture f;
  if(timeout==0)f.io.stuckBoot=true;if(timeout==1)f.io.stuckMailbox=true;if(timeout==2)f.io.stuckPower=true;
  assert(f.lifecycle.bringUp()!=0);f.io.stuckMailbox=false;f.io.stuckBoot=false;f.io.stuckPower=false;assert(f.driver.safeShutdown()==0);f.idle();}
 {Fixture f;f.io.failUpload=true;assert(f.lifecycle.bringUp()!=0);assert(f.io.sequences==1);f.idle();f.io.failUpload=false;assert(f.driver.safeShutdown()==0);}
 {Fixture f;f.io.failBulkWrites=2;assert(f.lifecycle.bringUp()==-77);
  assert(f.io.error==0&&f.lifecycle.status().firstFailure==-77);f.idle();assert(f.driver.safeShutdown()==0);}
 // Sweep playback and cleanup transfer failures independently of firmware retries.
 unsigned startTransfers=0,stopTransfers=0;
 {Fixture f;assert(f.lifecycle.bringUp()==0);auto c=f.playback();assert(f.driver.runtimeTick(c)==0);
  auto before=f.io.scalar;assert(f.driver.startPlayback()==0);startTransfers=f.io.scalar-before;
  before=f.io.scalar;assert(f.driver.stopPlayback()==0);stopTransfers=f.io.scalar-before;assert(f.driver.safeShutdown()==0);}
 for(uint16_t validFmt : {0x11U,0x21U,0x31U,0x13U,0x23U,0x33U}) {
  Fixture f;assert(f.lifecycle.bringUp()==0);f.host.format=validFmt;auto c=f.playback(validFmt);
  assert(f.driver.runtimeTick(c)==0);assert(f.driver.startPlayback()==0);assert(f.driver.stopPlayback()==0);assert(f.driver.safeShutdown()==0);
 }
 for(uint16_t badFmt : {0x30U,0x32U,0x34U,0x35U,0x37U}) {
  Fixture f;assert(f.lifecycle.bringUp()==0);f.host.format=badFmt;auto c=f.playback(badFmt);
  assert(f.driver.runtimeTick(c)==0);assert(f.driver.startPlayback()!=0);assert(f.driver.safeShutdown()==0);
 }
 {Fixture f;assert(f.lifecycle.bringUp()==0);f.host.format=0x33;auto c=f.playback(0x31);
  assert(f.driver.runtimeTick(c)==0);assert(f.driver.startPlayback()!=0);assert(f.driver.safeShutdown()==0);}
 for(unsigned failure=1;failure<=startTransfers;++failure){Fixture f;assert(f.lifecycle.bringUp()==0);
  assert(f.driver.runtimeTick(f.playback())==0);f.io.failAt=f.io.scalar+failure;
  const auto result=f.driver.startPlayback();
  if(failure==1)assert(result==0);
  else assert(result==-77);
  if(failure!=1)f.idle();assert(f.driver.safeShutdown()==0);}
 for(unsigned failure=1;failure<=stopTransfers;++failure){Fixture f;assert(f.lifecycle.bringUp()==0);
  assert(f.driver.runtimeTick(f.playback())==0);assert(f.driver.startPlayback()==0);f.io.failAt=f.io.scalar+failure;
  assert(f.driver.stopPlayback()==-77);assert(f.driver.safeShutdown()==0);f.idle();}
 for(uint32_t reg:{kRegIrqFault1,kRegIrqFault8}){Fixture f;assert(f.lifecycle.bringUp()==0);
  f.io.regs[reg]=0x80000000;assert(f.driver.runtimeTick(f.playback())==0);
  assert(f.driver.startPlayback()!=0);f.idle();assert(f.driver.safeShutdown()==0);}
 {Fixture f;assert(f.lifecycle.bringUp()==0);assert(f.driver.runtimeTick(f.playback())==0);
  assert(f.driver.startPlayback()==0);f.io.regs[kRegFirmwareVersion]=0;
  assert(f.driver.runtimeTick(f.playback())!=0);f.idle();assert(f.driver.safeShutdown()==0);}
 // Both channels continue beyond the captured stop with the supplied EFI bytes.
 {Fixture a,b;
  a.data.bytes.assign(capturedCalibration,capturedCalibration+sizeof(capturedCalibration));
  b.data.bytes=a.data.bytes;b.binding.channelIndex=b.assets.target.channelIndex=1;
  b.context.endpoint.spiChipSelect=b.endpoint.spiChipSelect=b.binding.endpoint.spiChipSelect=1;
  core::AmplifierLifecycle* members[]{&a.lifecycle,&b.lifecycle};core::AmplifierGroup group;
  assert(group.configure(members,2)&&group.bringUp()==0);
  assert(a.driver.report().initialized&&b.driver.report().initialized);
  assert(std::string(a.driver.report().readyVerdict)=="READY_DSP"&&std::string(b.driver.report().readyVerdict)=="READY_DSP");
  a.idle();b.idle();assert(group.suspend()==0&&group.resume()==0);a.idle();b.idle();
 }
 // Route change during startPlayback must cancel cleanly without latching Faulted.
 {Fixture f;assert(f.lifecycle.bringUp()==0);assert(f.driver.runtimeTick(f.playback())==0);
  const auto pausesBefore=f.io.pauses;
  f.host.route=false;
  assert(f.lifecycle.startPlayback()==kIOReturnNotReady);
  assert(f.driver.playbackStartCancelled()&&!f.driver.report().faulted);
  assert(f.lifecycle.status().stage==core::AmplifierStage::Ready);
  assert(f.io.pauses==pausesBefore);f.idle();
  f.host.route=true;assert(f.driver.runtimeTick(f.playback())==0);
  assert(f.lifecycle.startPlayback()==0&&!f.driver.playbackStartCancelled());
  assert(f.lifecycle.stopPlayback()==0);f.idle();assert(f.driver.safeShutdown()==0);}
 // Route change right after unmute must mute cleanly once when rollback succeeds.
 {Fixture f;assert(f.lifecycle.bringUp()==0);assert(f.driver.runtimeTick(f.playback())==0);
  const auto pausesBefore=f.io.pauses;
  f.io.dropRouteOnUnmute=&f.host.route;
  assert(f.lifecycle.startPlayback()==kIOReturnNotReady);
  assert(f.driver.playbackStartCancelled()&&!f.driver.report().faulted);
  assert(f.lifecycle.status().stage==core::AmplifierStage::Ready);
  assert(f.io.pauses==pausesBefore+1);f.idle();
  f.io.dropRouteOnUnmute=nullptr;f.host.route=true;assert(f.driver.runtimeTick(f.playback())==0);
  assert(f.lifecycle.startPlayback()==0&&!f.driver.playbackStartCancelled());
  assert(f.lifecycle.stopPlayback()==0);f.idle();assert(f.driver.safeShutdown()==0);}
 // Rollback transfer failure during route cancellation must fault lifecycle and invoke safeShutdown.
 {Fixture f;assert(f.lifecycle.bringUp()==0);assert(f.driver.runtimeTick(f.playback())==0);
  f.io.dropRouteOnUnmute=&f.host.route;f.io.failMuteWrites=100;
  assert(f.lifecycle.startPlayback()==-77);
  assert(!f.driver.playbackStartCancelled()&&f.driver.report().faulted);
  assert(f.lifecycle.status().stage==core::AmplifierStage::Faulted);
  assert(f.lifecycle.status().firstFailure==-77&&f.lifecycle.status().cleanupResult==-77);
  f.io.failMuteWrites=0;assert(f.driver.safeShutdown()==0);f.idle();}
 // Transient rollback failure still latches Faulted even when safeShutdown mutes on retry.
 {Fixture f;assert(f.lifecycle.bringUp()==0);assert(f.driver.runtimeTick(f.playback())==0);
  f.io.dropRouteOnUnmute=&f.host.route;f.io.failMuteWrites=1;
  assert(f.lifecycle.startPlayback()==-77);
  assert(!f.driver.playbackStartCancelled()&&f.driver.report().faulted);
  assert(f.lifecycle.status().stage==core::AmplifierStage::Faulted);
  assert(f.lifecycle.status().firstFailure==-77&&f.lifecycle.status().cleanupResult==0);
  f.idle();}
 // Rollback mute-readback mismatch (returning kIOReturnNotReady) must NOT be treated as healthy cancel.
 {Fixture f;assert(f.lifecycle.bringUp()==0);assert(f.driver.runtimeTick(f.playback())==0);
  f.io.dropRouteOnUnmute=&f.host.route;f.io.stuckUnmuted=true;
  assert(f.lifecycle.startPlayback()==kIOReturnNotReady);
  assert(!f.driver.playbackStartCancelled()&&f.driver.report().faulted);
  assert(f.lifecycle.status().stage==core::AmplifierStage::Faulted);
  assert(f.lifecycle.status().firstFailure==kIOReturnNotReady&&f.lifecycle.status().cleanupResult==kIOReturnNotReady);
  f.io.stuckUnmuted=false;assert(f.driver.safeShutdown()==0);f.idle();}
 // Stereo group: second member cleanly cancels after unmute -> first member rolled back, group stays Ready and recovers.
 {Fixture a,b;b.binding.channelIndex=b.assets.target.channelIndex=1;b.context.endpoint.spiChipSelect=b.endpoint.spiChipSelect=b.binding.endpoint.spiChipSelect=1;
  core::AmplifierLifecycle* members[]{&a.lifecycle,&b.lifecycle};core::AmplifierGroup group;
  assert(group.configure(members,2,false)&&group.bringUp()==0);
  assert(a.driver.runtimeTick(a.playback())==0&&b.driver.runtimeTick(b.playback())==0);
  b.io.dropRouteOnUnmute=&b.host.route;
  assert(group.startPlayback()==kIOReturnNotReady);
  assert(group.stage()==core::AmplifierStage::Ready);
  assert(a.lifecycle.status().stage==core::AmplifierStage::Ready&&b.lifecycle.status().stage==core::AmplifierStage::Ready);
  assert(!a.driver.report().faulted&&!b.driver.report().faulted&&b.driver.playbackStartCancelled());
  a.idle();b.idle();
  b.io.dropRouteOnUnmute=nullptr;b.host.route=true;
  assert(a.driver.runtimeTick(a.playback())==0&&b.driver.runtimeTick(b.playback())==0);
  assert(group.startPlayback()==0&&group.stage()==core::AmplifierStage::Playing);
  assert(group.stopPlayback()==0);a.idle();b.idle();assert(group.detach()==0);}
 // Group rollback when second member faults during cancellation cleanup shuts down first peer.
 {Fixture a,b;b.binding.channelIndex=b.assets.target.channelIndex=1;b.context.endpoint.spiChipSelect=b.endpoint.spiChipSelect=b.binding.endpoint.spiChipSelect=1;
  core::AmplifierLifecycle* members[]{&a.lifecycle,&b.lifecycle};core::AmplifierGroup group;
  assert(group.configure(members,2,false)&&group.bringUp()==0);
  assert(a.driver.runtimeTick(a.playback())==0&&b.driver.runtimeTick(b.playback())==0);
  b.io.dropRouteOnUnmute=&b.host.route;b.io.failMuteWrites=1;
  assert(group.startPlayback()==-77);
  assert(group.stage()==core::AmplifierStage::Faulted);
  assert(a.lifecycle.status().stage==core::AmplifierStage::Detached);
  assert(b.lifecycle.status().stage==core::AmplifierStage::Faulted&&b.driver.report().faulted);
  a.idle();b.idle();}
 // DebugHalt at probe (before hardwareTouched) resets cleanly on detach and retry.
 {Fixture f;f.host.phase="probe";
  assert(f.lifecycle.bringUp()==kIOReturnNotReady&&f.lifecycle.status().stage==core::AmplifierStage::DebugHalted);
  assert(f.lifecycle.detach()==0&&f.driver.disposition()==core::BringUpDisposition::Continue);
  f.host.phase=nullptr;
  assert(f.lifecycle.bringUp()==0&&f.lifecycle.status().stage==core::AmplifierStage::Ready);
  f.idle();assert(f.driver.safeShutdown()==0);}
 // powerLost() notifies CS35L56Driver so the same driver instance can cleanly re-bringUp after power removal (from Playing and Faulted).
 {Fixture f;assert(f.lifecycle.bringUp()==0);assert(f.driver.runtimeTick(f.playback())==0);
  assert(f.lifecycle.startPlayback()==0);
  f.lifecycle.powerLost();
  f.io.regs[kRegProtectionStatus]=1;f.io.regs[kRegFirmwareVersion]=0x030404;f.io.regs[kRegUserMute]=1;f.io.regs[kRegAspEnables]=0;
  assert(f.lifecycle.bringUp()==0&&f.lifecycle.status().stage==core::AmplifierStage::Ready&&!f.driver.report().faulted);
  // Also recover via powerLost() after a latched Faulted state while preserving lifecycle firstFailure evidence.
  assert(f.driver.runtimeTick(f.playback())==0);
  f.io.dropRouteOnUnmute=&f.host.route;f.io.failMuteWrites=1;
  assert(f.lifecycle.startPlayback()==-77&&f.lifecycle.status().stage==core::AmplifierStage::Faulted&&f.driver.report().faulted);
  f.io.dropRouteOnUnmute=nullptr;f.host.route=true;
  f.lifecycle.powerLost();
  f.io.regs[kRegProtectionStatus]=1;f.io.regs[kRegFirmwareVersion]=0x030404;f.io.regs[kRegUserMute]=1;f.io.regs[kRegAspEnables]=0;
  assert(f.lifecycle.status().firstFailure==-77);
  assert(f.lifecycle.bringUp()==0&&f.lifecycle.status().stage==core::AmplifierStage::Ready&&!f.driver.report().faulted);
  f.idle();assert(f.driver.safeShutdown()==0);}
 // A failure on the second member must mute the already-started first member.
 {Fixture a,b;b.binding.channelIndex=b.assets.target.channelIndex=1;b.context.endpoint.spiChipSelect=b.endpoint.spiChipSelect=b.binding.endpoint.spiChipSelect=1;
  core::AmplifierLifecycle* members[]{&a.lifecycle,&b.lifecycle};core::AmplifierGroup group;
  assert(group.configure(members,2,false)&&group.bringUp()==0);
  assert(a.driver.runtimeTick(a.playback())==0&&b.driver.runtimeTick(b.playback())==0);
  b.io.failAt=b.io.scalar+2;assert(group.startPlayback()==-77);a.idle();b.idle();
  assert(a.driver.safeShutdown()==0&&b.driver.safeShutdown()==0);}
 // Stuck non-PS0 transducer state must time out cleanly via wall-clock deadline.
 {Fixture f;assert(f.lifecycle.bringUp()==0);assert(f.driver.runtimeTick(f.playback())==0);
  f.io.stuckTransducer=true;assert(f.driver.startPlayback()==kIOReturnTimeout);
  f.io.stuckTransducer=false;f.idle();assert(f.driver.safeShutdown()==0);}
 // A cold reset while idle invalidates readiness before AUDIO_PLAY.
 {Fixture f;assert(f.lifecycle.bringUp()==0);assert(f.driver.runtimeTick(f.playback())==0);
  f.io.regs[kRegProtectionStatus]=1;assert(f.driver.startPlayback()!=0);f.idle();assert(f.driver.safeShutdown()==0);}
 {Fixture f;assert(f.lifecycle.bringUp()==0);const auto writes=f.io.writes;
  for(unsigned i=0;i<10;++i)assert(f.driver.cancelPlayback()==0);
  assert(f.io.writes==writes);assert(f.driver.safeShutdown()==0);}
 // OTP/PTE is the CS35L56 UID source, unlike CS35L41 DIE_STS.
 {Fixture f;const uint8_t pte[]{0x11,0x22,0,0,0x33,0x44,0x55,0x66,0,0,0,0x77};
  for(size_t i=0;i<sizeof(pte);++i)f.io.bytes[kRegOtpMemory53+uint32_t(i)]=pte[i];
  uint64_t uid=0;assert(DSPControl::readSiliconUid(f.io,uid)&&uid==0x0033445577226611ULL);
  const uint8_t target[]{0x11,0x66,0x22,0x77,0x55,0x44,0x33,0};
  for(size_t i=0;i<sizeof(target);++i)f.data.bytes[8+i]=target[i];
  assert(f.lifecycle.bringUp()==0&&std::string(f.driver.report().readyVerdict)=="READY_DSP");f.idle();assert(f.driver.safeShutdown()==0);}
 // Strict EFI bounds, occupied records, target UID and measured status.
 {Fixture f;firmware::EFICalibration cal{};auto bytes=f.data.bytes;
  assert(firmware::EFICalibration::select(bytes.data(),bytes.size(),0,0,cal)&&cal.resistance==0x1234&&cal.ambient==23);
  for(size_t n=0;n<48;++n)assert(!firmware::EFICalibration::select(bytes.data(),n,0,0,cal));
  bytes[8]=1;assert(!firmware::EFICalibration::select(bytes.data(),bytes.size(),2,0,cal));
  assert(firmware::EFICalibration::select(bytes.data(),bytes.size(),1,0,cal));
  bytes[25]=0;assert(!firmware::EFICalibration::select(bytes.data(),bytes.size(),1,0,cal));}
 assert(fixtureLiveAllocations==0);
}
"""
capture = json.loads((ROOT / "Tests/Fixtures/gu605mv-asp-readback.json").read_text())
assert capture["register"] == 0xE0DC and capture["written"] == 0xFFFFFFFF
assert capture["read_return"] == capture["write_return"] == 0
CPP = CPP.replace("CAPTURED_IRQ_MASK20_READBACK", hex(capture["readback"]) + "U")
CPP = CPP.replace(
    "CAPTURED_CALIBRATION",
    ",".join(hex(b) for b in bytes.fromhex(capture["calibration_hex"])),
)
CPP = CPP.replace("CAPTURED_R0_LEFT", str(capture["calibration_r0"][0])).replace(
    "CAPTURED_R0_RIGHT", str(capture["calibration_r0"][1])
)
with tempfile.TemporaryDirectory(prefix="cirrus-cs35l56-lifecycle-") as directory:
    tmp = Path(directory)
    install(tmp)
    (tmp / "test.cpp").write_text(CPP)
    for flags in sanitizer_flags():
        exe = tmp / "test"
        subprocess.run(
            [
                "g++",
                "-std=c++17",
                "-O1",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-Wno-misleading-indentation",
                *flags,
                "-I" + str(tmp),
                "-I" + str(ROOT / "CirrusAudioFixup"),
                str(tmp / "test.cpp"),
                *map(str, cs35l56_sources()),
                "-o",
                str(exe),
            ],
            check=True,
        )
        subprocess.run([str(exe)], check=True)
print(
    "PASS complete CS35L56: real firmware/tuning, calibration, idle, route/playback, PM, allocation/transfer faults and debug stops"
)
