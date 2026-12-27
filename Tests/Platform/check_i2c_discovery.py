# SPDX-License-Identifier: GPL-2.0-only
"""Replay captured nub identity and ACPI contracts through production discovery.

Descriptors are reconstructed from the supplied SSDT, not claimed as raw _CRS.
Other addresses/counts exercise portability; no physical I2C behavior is faked.
"""

import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Fixtures"))
from acpi_kernel_fixture import install
from host_build import sanitizer_flags
from production_source_fixture import service_source, method

ROOT = Path(__file__).resolve().parents[2]
capture = json.loads(
    (ROOT / "Tests/Fixtures/Captured/ZenbookUM3402YAR.json").read_text()
)
assert capture["speaker_ids"] == [1, 1] and capture["r0"] == [10344, 10628]
CPP = r"""
#define KERNEL 1
#include "Fixture.hpp"
inline const void* gIOServicePlane=IORegistryEntry::getPlane("IOService");
#include "Platform/ACPI/I2CPlatformResources.hpp"
#include "Diagnostics/PropertyPublishing.hpp"
#include "Devices/Amplifiers/CS35L41/Board/CS35L41BoardDiscovery.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareData.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareSelection.hpp"
using namespace cirrus;
using namespace devices::amplifiers::cs35l41;
namespace cirrus::transport {
ACPIPropertyEvaluator nativePropertyEvaluator{nullptr};
const char* nativePropertySetupState{"CALLBACK_NOT_REACHED"};
}
std::vector<uint8_t> crs(std::initializer_list<unsigned> addresses){
 std::vector<uint8_t> bytes;
 for(auto address:addresses){
  const char source[]="\\_SB.I2CD";std::vector<uint8_t> d(18+sizeof(source));
  d[0]=0x8e;d[1]=uint8_t(d.size()-3);d[3]=1;d[5]=1;d[6]=2;d[9]=1;d[10]=6;
  const uint32_t speed=CLOCK_HZ;
  for(unsigned i=0;i<4;++i)d[12+i]=uint8_t(speed>>(i*8));
  d[16]=uint8_t(address);d[17]=uint8_t(address>>8);memcpy(d.data()+18,source,sizeof(source));
  bytes.insert(bytes.end(),d.begin(),d.end());
 }
 bytes.push_back(0x79);bytes.push_back(0);return bytes;
}
bool assets(uint16_t v,uint16_t d,uint32_t id){return selectFirmwareResource(cs35l41Firmware,cs35l41FirmwareCount,v,d,id)!=nullptr;}
struct ResetService:IOService {
 bool mPlatformAuthorized=true;IOService* mProvider=nullptr;platform::DiscoveredBoard* mDiscoveredBoard=nullptr;
 struct Native {
  bool bound(){return false;}
  IOReturn prepareHardware(IOACPIPlatformDevice*){assert(false);return -1;}
  struct Failure {const char* reason="SPI";};Failure failure(){return {};}
 } mNativeSPI;
 bool bootArgEnabled(const char*){return false;}
 bool bootArgStrEquals(const char*,const char*){return false;}
 unsigned failures=0;
 void recordAttachmentFailure(const char*,const char*,IOReturn){++failures;}
 bool prepareDiscoveredI2CReset();
 bool performPlatformHardwareReset();
};
PREPARE_RESET_METHOD
RESET_METHOD
struct ResetWindow {
 uint32_t value=(1U<<28)|(1U<<29)|(1U<<20);
 std::vector<uint32_t> writes;unsigned reads=0,unavailableAt=0;bool rejectAssertion=false,rejectRelease=false;
 uint32_t read32(uint32_t offset){assert(offset==84*4);return ++reads==unavailableAt?UINT32_MAX:value;}
 void write32(uint32_t offset,uint32_t v){assert(offset==84*4);writes.push_back(v);
  if((writes.size()==1&&rejectAssertion)||(writes.size()==2&&rejectRelease))return;
  value=v;
 }
};
int main(){
 for(unsigned fault=0;fault<5;++fault){
  ResetWindow window;window.rejectAssertion=fault==1;window.rejectRelease=fault==2;window.unavailableAt=fault>=3?fault-1:0;
  unsigned delays=0;const char* why=nullptr;
  const bool ok=transport::amd::pulseGPIOReset(window,1024,84,true,[&](uint32_t ms){assert(ms==2);++delays;},why);
  assert(ok==(fault==0)&&delays==2&&window.writes.size()==2);
  assert(!(window.writes[0]&((1U<<28)|(1U<<29)|(1U<<22))));
  assert(window.writes[1]&(1U<<22)); // release is attempted after any assertion failure
 }
 {
  ResetWindow window; const char* why = nullptr;
  const bool ok = transport::amd::pulseGPIOReset(window, 1024, 84, false, [](uint32_t ms){ assert(ms == 2); }, why);
  assert(ok && window.writes.size() == 2);
  assert(window.writes[0] & (1U << 22)); // active-high asserted is high
  assert(!(window.writes[1] & (1U << 22))); // active-high released is low
 }
 for(auto pin:{63U,190U,191U,256U}){
  ResetWindow window;const char* why=nullptr;
  assert(!transport::amd::pulseGPIOReset(window,1024,uint16_t(pin),true,[](uint32_t){assert(false);},why));
  assert(window.writes.empty()&&!window.reads);
 }

 auto captured=crs({FIRST_ADDRESS,SECOND_ADDRESS});transport::ACPII2CResources parsed;
 assert(transport::parseACPII2CResources(captured.data(),captured.size(),parsed)&&parsed.count==2);
 for(size_t i=0;i<captured.size();++i){auto bad=parsed;assert(!transport::parseACPII2CResources(captured.data(),i,bad));assert(bad.count==2);}
 for(auto addresses:{std::initializer_list<unsigned>{0x22}, {0x31,0x42}, {0x11,0x25,0x37,0x49}}){
  auto bytes=crs(addresses);assert(transport::parseACPII2CResources(bytes.data(),bytes.size(),parsed)&&parsed.count==addresses.size());
  size_t i=0;for(auto address:addresses)assert(parsed.endpoints[i++].address==address);
 }
 for(auto addresses:{std::initializer_list<unsigned>{0x40,0x40}, {0x80}}){auto bytes=crs(addresses);assert(!transport::parseACPII2CResources(bytes.data(),bytes.size(),parsed));}
 for(unsigned offset:{3U,4U,5U,6U,7U,9U,10U,12U}){
  auto bad=captured;bad[offset]=0xff;assert(!transport::parseACPII2CResources(bad.data(),bad.size(),parsed)||offset==12);
 }
 auto* amp=make<IOACPIPlatformDevice>();auto* descriptor=make<OSData>(captured);amp->values["_CRS"]=descriptor;
 amp->dsdValidation=kIOReturnNotFound;
 IOService nub;nub.path="IOService:/AppleACPIPlatformExpert/I2CD/VoodooI2CACPIController/VoodooI2CControllerNub/VoodooI2CControllerDriver/SPKR";
 nub.objects["acpi-device"]=amp;nub.objects["i2cAddress"]=make<OSNumber>(FIRST_ADDRESS);nub.objects["addrWidth"]=make<OSNumber>(7);
 const char* reason=nullptr;
 {
  transport::I2CPlatformResources resources;assert(resources.load(&nub,reason)&&resources.count==2);
  transport::ACPIPlatformProperties properties(resources.properties);
  const platform::BoardDiscoveryContext context{{VENDOR,DEVICE,"CSC3551"},resources.endpoints,resources.count,properties};
  assert(!resolveBoardConfiguration(context,assets,reason)&&!strcmp(reason,"CS35L41_SPEAKER_ID_REQUIRED"));
  platform::DiscoveredBoard* board=nullptr;
 struct GPIO final:platform::BoardDiscoveryContext::GPIOAccess {
  unsigned calls=0;
  bool read(const char*,size_t,uint32_t&)override{return false;}
  bool readResource(uint32_t resource,uint32_t pin,bool low,uint32_t& value)override{
   assert(resource==1&&pin==0&&!low);++calls;value=SPEAKER_LEFT;return true;
  }
 } gpio;
 platform::BoardDiscoveryContext autoContext{context.identity,resources.endpoints,resources.count,properties,&gpio};
 board=resolveBoardConfiguration(autoContext,assets,reason);
 assert(board&&gpio.calls==2);
 for(size_t i=0;i<2;++i)assert(board->configuration.amplifiers[i].speakerId==SPEAKER_LEFT);
 delete board;

 }
 // Synthesized GPIO descriptors exercise the real ACPI/MMIO reader. Physical pin
 // and live register values were not captured; they are not presented as a dump.
 assert(transport::amd::supportsGPIO("AMD0030")&&transport::amd::supportsGPIO("AMDI0030")&&
        transport::amd::supportsGPIO("AMDI0031")&&
        transport::amd::supportsGPIO("AMDI0033")&&!transport::amd::supportsGPIO("AMDI0032"));
 auto gpioDescriptor=[](unsigned pin,unsigned restriction){
  const char source[]="\\_SB.GPIO";std::vector<uint8_t> d(25+sizeof(source));
  d[0]=0x8c;d[1]=uint8_t(d.size()-3);d[3]=1;d[4]=1;d[5]=1;d[7]=restriction;
  d[14]=23;d[17]=25;d[19]=uint8_t(d.size());d[23]=uint8_t(pin);d[24]=uint8_t(pin>>8);
  memcpy(d.data()+25,source,sizeof(source));return d;
 };
 amp->path="IOACPIPlane:/_SB/I2CD/SPKR";
 auto* controller=make<IOACPIPlatformDevice>();controller->path="IOACPIPlane:/_SB/GPIO";
 const char hid[]="AMDI0030";
 controller->objects["name"]=make<OSData>(std::vector<uint8_t>(hid,hid+sizeof(hid)));
 auto* memory=make<IOMemoryMap>();controller->map=memory;memory->bytes=1024;
 ::devices={amp,controller};
 auto full=captured;full.resize(full.size()-2);
 for(auto d:{gpioDescriptor(84,2),gpioDescriptor(SPEAKER_PIN,0x19)})full.insert(full.end(),d.begin(),d.end());
 full.insert(full.end(),{0x79,0});amp->values["_CRS"]=make<OSData>(full);
 {
  transport::I2CPlatformResources automatic;IOService owner;
  automatic.setDiagnosticOwner(&owner);assert(automatic.load(&nub,reason));
  transport::ACPIPlatformProperties native(automatic.properties);
  platform::BoardDiscoveryContext context{{VENDOR,DEVICE,"CSC3551"},automatic.endpoints,automatic.count,native,&automatic};
  memory->r[SPEAKER_PIN]=1U<<16;
  std::vector<uint32_t> before(memory->r,memory->r+sizeof(memory->r)/4);
  auto* board=resolveBoardConfiguration(context,assets,reason);if(!board)fprintf(stderr,"board=%s gpio=%s pin=%llu\n",reason,owner.strings["Cirrus_GPIO_Input_Reason"].c_str(),(unsigned long long)owner.numbers["Cirrus_GPIO_Input_Pin"]);assert(board);
  for(size_t i=0;i<2;++i)assert(board->configuration.amplifiers[i].speakerId==1);
  delete board;
  assert(owner.strings["Cirrus_GPIO_Input_Reason"]=="GPIO_INPUT_READ_WITHOUT_WRITES");
  uint32_t value=7;
  assert(automatic.readResource(1,0,true,value)&&value==0);
  memory->r[SPEAKER_PIN]=0;assert(!resolveBoardConfiguration(context,assets,reason));
  assert(!strcmp(reason,"CS35L41_SPEAKER_TUNING_UNAVAILABLE"));
  for(auto config:{UINT32_MAX,1U<<23}){
   memory->r[SPEAKER_PIN]=config;value=7;
   assert(!automatic.readResource(1,0,false,value)&&value==7);
  }
  memory->r[SPEAKER_PIN]=1U<<16;memory->bytes=16;
  assert(!automatic.readResource(1,0,false,value));memory->bytes=1024;
  assert(!owner.numbers.count("Cirrus_GPIO_Input_Value"));
  controller->values["_PSC"]=make<OSNumber>(3);
  assert(!automatic.readResource(1,0,false,value));controller->values.erase("_PSC");
  auto* identity=controller->objects["name"];controller->objects.erase("name");
  assert(!automatic.readResource(1,0,false,value));controller->objects["name"]=identity;
  assert(!automatic.readResource(2,0,false,value));
  assert(!automatic.readResource(1,1,false,value));
  assert(!memcmp(memory->r,before.data(),sizeof(memory->r)));
  assert(!controller->opens&&!controller->closes);
  // Reproduce the latest capture: identity transfers fail until firmware reset
  // is released. Reset pin84 is synthetic; the observed speaker pin is real.
  memory->r[84]=(1U<<28)|(1U<<29)|(1U<<20);
  unsigned pulses=0;
  fixtureSleep=[&](unsigned ms){
   assert(ms==2);
   assert((memory->r[84]&(1U<<23))&&!(memory->r[84]&((1U<<28)|(1U<<29))));
   assert(bool(memory->r[84]&(1U<<22))==bool(pulses++%2));
  };
  auto identityReturn=[&](){return (memory->r[84]&(1U<<22))?0U:CAPTURED_ERROR;};
  assert(identityReturn()==CAPTURED_ERROR);
  board=resolveBoardConfiguration(context,assets,reason);assert(board);
  ResetService service;service.mProvider=&nub;service.mDiscoveredBoard=board;
  assert(service.performPlatformHardwareReset());assert(pulses==2&&identityReturn()==0);
  assert(service.strings["Cirrus_Reset_Policy"]=="ACPI_GPIO_PREPARED");
  assert(service.mPlatformAuthorized);
  assert(service.strings["Cirrus_I2C_Reset_Reason"]=="RESET_PULSE_COMPLETE");
  assert(memory->r[84]==((1U<<20)|(1U<<23)|(1U<<22)));
  // ensureACPIDeviceD0 transitions _PS0, verifies _PSC==0, tolerates AppleACPIPlatform absent-method codes, and catches validation/power failures.
  {
   amp->values["_PS0"]=make<OSNumber>(0);amp->values["_PSC"]=make<OSNumber>(0);
   transport::ACPIPowerTransition readyState{};
   assert(transport::ensureACPIDeviceD0(amp,readyState)&&!strcmp(readyState.statusText(),"PS0_PSC_D0")&&readyState.deviceStatus==15);
   amp->values.erase("_PS0");amp->values.erase("_PSC");
   for(auto absentCode:{kIOReturnNotFound,kIOReturnUnsupported,kIOReturnError,kIOReturnLockedWrite}){
    amp->absentValidation=absentCode;
    transport::ACPIPowerTransition absentState{};
    assert(transport::ensureACPIDeviceD0(amp,absentState));
    assert(!strcmp(absentState.statusText(),"NO_PM_METHODS")&&absentState.ps0ValidationReturn==absentCode&&absentState.pscValidationReturn==absentCode);
   }
   amp->absentValidation=kIOReturnNoMemory;
   transport::ACPIPowerTransition badValState{};
   assert(!transport::ensureACPIDeviceD0(amp,badValState)&&!strcmp(badValState.statusText(),"ACPI_PS0_VALIDATION_FAILED")&&
          badValState.ps0ValidationReturn==kIOReturnNoMemory);
   amp->absentValidation=0;
   transport::ACPIPowerTransition ps0FailState{};
   assert(!transport::ensureACPIDeviceD0(amp,ps0FailState)&&!strcmp(ps0FailState.statusText(),"ACPI_PS0_FAILED"));
   amp->absentValidation=kIOReturnNotFound;
   amp->values["_PSC"]=make<OSNumber>(3);
   transport::ACPIPowerTransition d3State{};
   assert(!transport::ensureACPIDeviceD0(amp,d3State)&&!strcmp(d3State.statusText(),"ACPI_DEVICE_NOT_D0"));
   amp->values.erase("_PSC");
  }
  // GPIO reset controller busy returns false cleanly for best-effort I2C fallback without clearing authorization.
  controller->opened=true;
  assert(!service.performPlatformHardwareReset());
  assert(service.strings["Cirrus_Reset_Policy"]=="ACPI_GPIO_RESET_FAILED"&&service.mPlatformAuthorized);
  controller->opened=false;
  // A board without GPIO reset reports NO_GPIO_RESET_REQUIRED.
  platform::DiscoveredBoard noResetBoard;
  service.mDiscoveredBoard=&noResetBoard;
  assert(service.performPlatformHardwareReset());
  assert(service.strings["Cirrus_Reset_Policy"]=="NO_GPIO_RESET_REQUIRED"&&service.mPlatformAuthorized);
  // I2CPlatformResources releases mCRSData cleanly across repeated loads.
  {
   auto* crsObj=amp->values["_CRS"];
   unsigned baseRefs=crsObj->refs;
   {
    transport::I2CPlatformResources cached;
    assert(cached.load(&nub,reason)&&cached.crsData()==crsObj&&crsObj->refs==baseRefs+1);
    assert(cached.load(&nub,reason)&&cached.crsData()==crsObj&&crsObj->refs==baseRefs+1);
   }
   assert(crsObj->refs==baseRefs);
  }
  delete board;fixtureSleep={};
  const uint32_t resetHigh=memory->r[84];
  controller->opened=true;assert(!automatic.reset(nullptr,0));controller->opened=false;
  controller->values["_PSC"]=make<OSNumber>(3);assert(!automatic.reset(nullptr,0));controller->values.erase("_PSC");
  assert(memory->r[84]==resetHigh&&controller->opens==1&&controller->closes==1);
  assert(!automatic.reset(nullptr,1)); // speaker input cannot become reset output
  assert(memory->r[SPEAKER_PIN]==(1U<<16));
  before.assign(memory->r,memory->r+sizeof(memory->r)/4);

  // Native _DSD references take precedence over the board-table resource.
  auto* tuples=make<OSArray>(std::vector<OSObject*>{amp,make<OSNumber>(1),make<OSNumber>(0),make<OSNumber>(0),
                                                amp,make<OSNumber>(1),make<OSNumber>(0),make<OSNumber>(0)});
  auto* pair=make<OSArray>(std::vector<OSObject*>{make<OSString>("spk-id-gpios"),tuples});
  auto* entries=make<OSArray>(std::vector<OSObject*>{pair});
  amp->values["_DSD"]=make<OSArray>(std::vector<OSObject*>{make<OSData>(std::vector<uint8_t>{
   0x14,0xd8,0xff,0xda,0xba,0x6e,0x8c,0x4d,0x8a,0x91,0xbc,0x9b,0xbf,0x4a,0xa3,0x01}),entries});
  amp->dsdValidation=0;
  transport::I2CPlatformResources described;assert(described.load(&nub,reason));
  assert(described.read("spk-id-gpios",1,value)&&value==1);
  assert(!described.read("spk-id-gpios",2,value));
  auto* resetTuples=make<OSArray>(std::vector<OSObject*>{amp,make<OSNumber>(0),make<OSNumber>(0),make<OSNumber>(1),
                                                    amp,make<OSNumber>(0),make<OSNumber>(0),make<OSNumber>(1)});
  entries->v.push_back(make<OSArray>(std::vector<OSObject*>{make<OSString>("reset-gpios"),resetTuples}));
  transport::I2CPlatformResources declared;declared.setDiagnosticOwner(&owner);assert(declared.load(&nub,reason));
  assert(declared.reset("reset-gpios",-1));
  resetTuples->v[5]=make<OSNumber>(1);
  assert(!declared.reset("reset-gpios",-1)); // reject distinct reset lines before writes
  assert(memory->r[84]==resetHigh);

  tuples->v[3]=make<OSNumber>(2);assert(!described.read("spk-id-gpios",0,value));
  assert(!memcmp(memory->r,before.data(),sizeof(memory->r)));
  // ACPI IoRestrictionNoneAndPreserve (0x03/0x0b/0x1b) is legal for both reset outputs and inputs.
  for(unsigned validResetFlags:{0x00u,0x02u,0x03u,0x08u,0x0au,0x0bu,0x13u,0x1bu}){
   auto crsBytes=gpioDescriptor(84,validResetFlags);crsBytes.insert(crsBytes.end(),{0x79,0});
   transport::ACPIGPIOResource out{};
   assert(transport::parseACPIGPIOResource(crsBytes.data(),crsBytes.size(),0,0,out,transport::GPIOUse::Reset)&&out.pin==84);
  }
  for(unsigned invalidResetFlags:{0x01u,0x04u,0x09u,0x19u,0x20u}){
   auto crsBytes=gpioDescriptor(84,invalidResetFlags);crsBytes.insert(crsBytes.end(),{0x79,0});
   transport::ACPIGPIOResource out{};
   assert(!transport::parseACPIGPIOResource(crsBytes.data(),crsBytes.size(),0,0,out,transport::GPIOUse::Reset));
  }
  for(unsigned validInputFlags:{0x00u,0x01u,0x03u,0x08u,0x09u,0x0bu,0x19u,0x1bu}){
   auto crsBytes=gpioDescriptor(SPEAKER_PIN,validInputFlags);crsBytes.insert(crsBytes.end(),{0x79,0});
   transport::ACPIGPIOResource out{};
   assert(transport::parseACPIGPIOResource(crsBytes.data(),crsBytes.size(),0,0,out,transport::GPIOUse::Input)&&out.pin==SPEAKER_PIN);
  }
  for(unsigned invalidInputFlags:{0x02u,0x04u,0x0au,0x12u,0x1au,0x20u}){
   auto crsBytes=gpioDescriptor(SPEAKER_PIN,invalidInputFlags);crsBytes.insert(crsBytes.end(),{0x79,0});
   transport::ACPIGPIOResource out{};
   assert(!transport::parseACPIGPIOResource(crsBytes.data(),crsBytes.size(),0,0,out,transport::GPIOUse::Input));
  }
 }
 {
  // Intel GPIO Controller (INTC1085, Alder Lake / Raptor Lake)
  auto* intelCtrl = make<IOACPIPlatformDevice>();
  intelCtrl->path = "IOACPIPlane:/_SB/GPI0";
  intelCtrl->values["_HID"] = make<OSString>("INTC1085");
  auto* intelMap = make<IOMemoryMap>();
  // Community 2 (memoryIndex = 2 for pin 269)
  intelCtrl->maps[2] = intelMap;
  intelMap->bytes = sizeof(intelMap->r);
  intelMap->r[0] = 0x960000; // revision
  intelMap->r[3] = 0x700;    // padbar
  intelMap->r[0xac / 4] = 0; // host owned
  const uint32_t padReg = (0x700 + 22 * 16) / 4;
  intelMap->r[padReg] = (1U << 8) | (1U << 1); // input, physical value = 1

  auto intelGpioDesc = [](unsigned pin, unsigned restriction) {
   const char source[] = "\\_SB.GPI0";
   std::vector<uint8_t> d(25 + sizeof(source));
   d[0] = 0x8c; d[1] = uint8_t(d.size() - 3); d[3] = 1; d[4] = 1; d[5] = 1; d[7] = restriction;
   d[14] = 23; d[17] = 25; d[19] = uint8_t(d.size()); d[23] = uint8_t(pin); d[24] = uint8_t(pin >> 8);
   memcpy(d.data() + 25, source, sizeof(source));
   return d;
  };

  auto intelCRS = captured;
  intelCRS.resize(intelCRS.size() - 2);
  auto d = intelGpioDesc(269, 0x19); // pin 269, unrestricted input
  intelCRS.insert(intelCRS.end(), d.begin(), d.end());
  intelCRS.insert(intelCRS.end(), {0x79, 0});
  amp->values["_CRS"] = make<OSData>(intelCRS);
  amp->values.erase("_DSD");
  ::devices = {amp, intelCtrl};

  transport::I2CPlatformResources intelResources;
  IOService owner;
  intelResources.setDiagnosticOwner(&owner);
  assert(intelResources.load(&nub, reason));
  uint32_t val = 0;
  assert(intelResources.readResource(0, 0, false, val) && val == 1);
  assert(owner.strings["Cirrus_GPIO_Input_Reason"] == "INPUT_READ_WITHOUT_WRITES");
  assert(owner.numbers["Cirrus_GPIO_Input_Value"] == 1);

  // Test activeLow inverted logic
  assert(intelResources.readResource(0, 0, true, val) && val == 0);

  // Test when bit 1 is 0
  intelMap->r[padReg] = (1U << 8); // input, physical value = 0
  assert(intelResources.readResource(0, 0, false, val) && val == 0);
  assert(intelResources.readResource(0, 0, true, val) && val == 1);

  // Test not GPIO input (RxDisable set)
  intelMap->r[padReg] |= (1U << 9);
  assert(!intelResources.readResource(0, 0, false, val));
  assert(owner.strings["Cirrus_GPIO_Input_Reason"] == "PAD_NOT_GPIO_INPUT");

  // Test _CID fallback when _HID is proprietary
  intelMap->r[padReg] = (1U << 8) | (1U << 1);
  intelCtrl->values["_HID"] = make<OSString>("LEN0001");
  intelCtrl->values["_CID"] = make<OSString>("INTC1085");
  assert(intelResources.readResource(0, 0, false, val) && val == 1);
  assert(owner.strings["Cirrus_GPIO_Input_Reason"] == "INPUT_READ_WITHOUT_WRITES");

  // Test unpowered controller (_PSC = 3)
  intelCtrl->values["_PSC"] = make<OSNumber>(3);
  assert(!intelResources.readResource(0, 0, false, val));
  assert(owner.strings["Cirrus_GPIO_Input_Reason"] == "GPIO_CONTROLLER_NOT_POWERED");
  intelCtrl->values.erase("_PSC");
  intelCtrl->values.erase("_CID");
  intelCtrl->values["_HID"] = make<OSString>("INTC1085");

  // Test Intel GPIO output reset pulse (success, release failure, and assertion failure with best-effort release)
  auto intelResetCRS = captured;
  intelResetCRS.resize(intelResetCRS.size() - 2);
  auto dIn = intelGpioDesc(269, 0x19);
  auto dOut = intelGpioDesc(269, 0x02);
  intelResetCRS.insert(intelResetCRS.end(), dIn.begin(), dIn.end());
  intelResetCRS.insert(intelResetCRS.end(), dOut.begin(), dOut.end());
  intelResetCRS.insert(intelResetCRS.end(), {0x79, 0});
  amp->values["_CRS"] = make<OSData>(intelResetCRS);
  assert(intelResources.load(&nub, reason));

  const uint32_t lockTxReg = (0x114 + 1 * 8) / 4;
  const uint32_t lockTxBit = 1U << (269 - 256);
  intelMap->r[lockTxReg] = 0;
  intelMap->r[padReg] = 0;
  unsigned intelPulses = 0;
  fixtureSleep = [&](unsigned ms) {
   assert(ms == 2);
   // Active-low assertion writes bit 0 == 0; release writes bit 0 == 1.
   assert((intelMap->r[padReg] & 1U) == (intelPulses++ % 2));
  };
  assert(intelResources.reset(nullptr, 1));
  assert(intelPulses == 2 && (intelMap->r[padReg] & 1U) == 1U);
  assert(owner.strings["Cirrus_I2C_Reset_Reason"] == "RESET_PULSE_COMPLETE");

  // Release failure after successful assertion must fail rather than reporting RESET_PULSE_COMPLETE.
  intelMap->r[padReg] = 0;
  intelPulses = 0;
  fixtureSleep = [&](unsigned ms) {
   assert(ms == 2);
   ++intelPulses;
   intelMap->r[lockTxReg] = lockTxBit;
  };
  assert(!intelResources.reset(nullptr, 1));
  assert(intelPulses == 1 && (intelMap->r[padReg] & 1U) == 0U);
  assert(owner.strings["Cirrus_I2C_Reset_Reason"] == "PAD_TX_LOCKED");

  // Pre-bind locked pad must reject before any assertion write or sleep.
  intelPulses = 0;
  fixtureSleep = [&](unsigned) { assert(false); };
  assert(!intelResources.reset(nullptr, 1));
  assert(intelPulses == 0);
  assert(owner.strings["Cirrus_I2C_Reset_Reason"] == "PAD_TX_LOCKED");

  // Direct fault-injection against intel::pulseGPIOReset: assert/release readback and register-loss paths.
  struct IntelResetWindow final : transport::intel::IntelGPIOWindow {
   uint32_t r[0x1000 / 4]{};
   std::vector<uint32_t> writes;
   bool rejectAssertion = false, rejectRelease = false, dropBeforeWrite = false;
   unsigned padReads = 0;
   uint32_t padOffset = 0x700 + 22 * 16;
   IntelResetWindow() {
    r[0] = 0x960000;
    r[3] = 0x700;
   }
   uint32_t read32(uint32_t offset) override {
    if (offset == padOffset) {
     ++padReads;
     // Read 1: bind()->validate(), Read 2: setActive(true)->validate(), Read 3: setActive(true) before-write.
     if (dropBeforeWrite && padReads == 3) {
      return 0xffffffffU;
     }
    }
    return r[offset / 4];
   }
   void write32(uint32_t offset, uint32_t value) override {
    assert(offset == padOffset);
    writes.push_back(value);
    if ((writes.size() == 1 && rejectAssertion) || (writes.size() == 2 && rejectRelease)) {
     return;
    }
    r[offset / 4] = value;
   }
  };
  transport::intel::IntelGPIOPad resetPad{};
  assert(transport::intel::lookupIntelGPIOPad("INTC1085", 269, resetPad));
  {
   // Assertion readback failure must still execute best-effort release and preserve assertion failure reason.
   IntelResetWindow w;
   w.rejectAssertion = true;
   w.r[w.padOffset / 4] = 1U;
   unsigned sleeps = 0;
   const char* why = nullptr;
   assert(!transport::intel::pulseGPIOReset(w, sizeof(w.r), resetPad, true, [&](unsigned) { ++sleeps; }, why));
   assert(sleeps == 0 && w.writes.size() == 2);
   assert((w.writes[0] & 1U) == 0U && (w.writes[1] & 1U) == 1U);
   assert((w.r[w.padOffset / 4] & 1U) == 1U);
   assert(!strcmp(why, "PAD_WRITE_READBACK_FAILED"));
  }
  {
   // Release readback failure must fail rather than reporting RESET_PULSE_COMPLETE.
   IntelResetWindow w;
   w.rejectRelease = true;
   w.r[w.padOffset / 4] = 1U;
   unsigned sleeps = 0;
   const char* why = nullptr;
   assert(!transport::intel::pulseGPIOReset(w, sizeof(w.r), resetPad, true, [&](unsigned ms) { assert(ms == 2); ++sleeps; }, why));
   assert(sleeps == 1 && w.writes.size() == 2);
   assert((w.writes[0] & 1U) == 0U && (w.writes[1] & 1U) == 1U);
   assert(!strcmp(why, "PAD_WRITE_READBACK_FAILED"));
  }
  {
   // Register vanishing between validate() and read-before-write must report REGISTER_UNAVAILABLE (not READY).
   IntelResetWindow w;
   w.dropBeforeWrite = true;
   w.r[w.padOffset / 4] = 1U;
   unsigned sleeps = 0;
   const char* why = nullptr;
   assert(!transport::intel::pulseGPIOReset(w, sizeof(w.r), resetPad, true, [&](unsigned) { ++sleeps; }, why));
   assert(sleeps == 0 && w.writes.size() == 1 && (w.writes[0] & 1U) == 1U);
   assert(!strcmp(why, "REGISTER_UNAVAILABLE"));
  }
  {
   // Active-high reset asserts high then releases low.
   IntelResetWindow w;
   unsigned sleeps = 0;
   const char* why = nullptr;
   assert(transport::intel::pulseGPIOReset(w, sizeof(w.r), resetPad, false, [&](unsigned ms) { assert(ms == 2); ++sleeps; }, why));
   assert(sleeps == 2 && w.writes.size() == 2);
   assert((w.writes[0] & 1U) == 1U && (w.writes[1] & 1U) == 0U);
   assert(!strcmp(why, "RESET_PULSE_COMPLETE"));
  }

  // Empty OSData _HID must safely fall back to _CID without null memcpy UB.
  intelMap->r[lockTxReg] = 0;
  intelMap->r[padReg] = (1U << 8) | (1U << 1);
  intelCtrl->values["_HID"] = make<OSData>(std::vector<uint8_t>{});
  intelCtrl->values["_CID"] = make<OSString>("INTC1085");
  assert(intelResources.readResource(0, 0, false, val) && val == 1);
  intelCtrl->values.erase("_CID");
  intelCtrl->values["_HID"] = make<OSString>("INTC1085");

  fixtureSleep = {};
  assert(intelCtrl->opens == intelCtrl->closes);

  // Restore amp & devices
  ::devices = {amp, controller};
 }
 assert(memory->refs==1&&controller->refs==1&&amp->refs==1);
 nub.objects["i2cAddress"]=make<OSNumber>(0x23);
 {transport::I2CPlatformResources bad;assert(!bad.load(&nub,reason)&&!strcmp(reason,"I2C_PROVIDER_ENDPOINT_UNMATCHED"));}
 nub.objects.erase("acpi-device");
 {transport::I2CPlatformResources bad;assert(!bad.load(&nub,reason)&&!strcmp(reason,"I2C_ACPI_DEVICE_UNAVAILABLE"));}
 assert(descriptor->refs==1&&amp->refs==1);
}
"""
# Execute the production reset policy through the I2C path; legacy quirk
# implementation is outside this fixture and retains its separate coverage.
prepare_reset = method(
    service_source(), "CirrusAudioFixup", "prepareDiscoveredI2CReset"
).replace("CirrusAudioFixup::", "ResetService::")
reset = method(service_source(), "CirrusAudioFixup", "performPlatformHardwareReset")
reset = (
    reset[: reset.index("    const cirrus::platform::ResetControllerQuirk*")]
    + "    return true;\n}"
)
CPP = (
    CPP.replace("PREPARE_RESET_METHOD", prepare_reset)
    .replace("RESET_METHOD", reset.replace("CirrusAudioFixup::", "ResetService::"))
)
for name, value in {
    "CAPTURED_ERROR": capture["followup"]["probe_returns"][0],
    "SPEAKER_PIN": capture["followup"]["speaker_gpio_pin"],
    "CLOCK_HZ": capture["provider"]["clock_hz"],
    "FIRST_ADDRESS": capture["endpoints"][0],
    "SECOND_ADDRESS": capture["endpoints"][1],
    "SPEAKER_LEFT": capture["speaker_ids"][0],
    "SPEAKER_RIGHT": capture["speaker_ids"][1],
    "VENDOR": capture["identity"]["vendor"],
    "DEVICE": capture["identity"]["device"],
}.items():
    CPP = re.sub(r"\b" + name + r"\b", str(value), CPP)
with tempfile.TemporaryDirectory(prefix="cirrus-i2c-discovery-") as directory:
    tmp = Path(directory)
    install(tmp)
    (tmp / "test.cpp").write_text(CPP)
    for flags in sanitizer_flags():
        exe = tmp / "test"
        subprocess.run(
            [
                "g++",
                "-std=c++17",
                "-Wall",
                "-Wextra",
                "-Werror",
                *flags,
                "-I" + str(tmp),
                "-I" + str(ROOT / "CirrusAudioFixup"),
                str(tmp / "test.cpp"),
                str(
                    ROOT
                    / "CirrusAudioFixup/Devices/Amplifiers/CS35L41/Resources/FirmwareData.cpp"
                ),
                "-o",
                str(exe),
            ],
            check=True,
        )
        subprocess.run([str(exe)], check=True)
print(
    "PASS captured Zenbook I2C discovery, measured speaker identities, variable endpoints, malformed resources and provider consistency"
)
