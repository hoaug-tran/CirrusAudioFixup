# SPDX-License-Identifier: GPL-2.0-only
"""Run production firmware catalog lookup/parsing and verify every compiled byte."""

import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Tests/Fixtures"))
from driver_kernel_fixture import install
from host_build import sanitizer_flags

CPP = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareResolver.hpp"
#include "Devices/Amplifiers/CS35L56/Resources/FirmwareResolver.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/Tuning.hpp"
#include "Firmware/WMFW/WMFWParser.hpp"
bool gCirrusDebug = false;
namespace l41 = cirrus::devices::amplifiers::cs35l41;
namespace l56 = cirrus::devices::amplifiers::cs35l56;
using namespace cirrus::firmware;

void files(const char* family, const FirmwareFile* table, size_t count, FILE* index, FILE* payload) {
    auto image = std::make_unique<FirmwareImage>();
    unsigned parsed = 0;
    for (size_t i = 0; i < count; ++i) {
        const auto& file = table[i];
        assert(file.name && file.data && file.size);
        if (i) assert(strcmp(table[i-1].name, file.name) < 0);
        assert(findFirmwareFile(table,count,file.name) == &file);
        const auto* extension = strrchr(file.name,'.');
        assert(extension);
        bool valid;
        if (!strcmp(extension,".wmfw")) {
            valid = WMFWParser::parseWMFW(file.data,file.size,image.get());
        } else if (!strcmp(extension,".bin")) {
            valid = WMFWParser::parseBIN(file.data,file.size,image.get());
        } else {
            l41::tuning::Parameters tuning{};
            valid = l41::tuning::parse(file.data,file.size,tuning);
        }
        if (!valid) fprintf(stderr,"PARSER_UNAVAILABLE %s\n",file.name);
        assert(valid);
        ++parsed;
        const long offset = ftell(payload);
        assert(offset >= 0);
        assert(fwrite(file.data,1,file.size,payload)==file.size);
        fprintf(index,"%s\t%s\t%zu\t%ld\t%p\t%d\n",family,file.name,file.size,offset,static_cast<const void*>(file.data),valid);
    }
    assert(!findFirmwareFile(table,count,nullptr));
    assert(!findFirmwareFile(table,count,""));
    assert(!findFirmwareFile(table,count,"cirrus/unknown.bin"));
    printf("%s: %u parser-accepted names\n",family,parsed);
}

template<typename Resource, typename Entry, typename Resolver>
void bundles(const Resource* production, size_t productionCount, const Entry* entries, size_t count, uint32_t revision, Resolver resolve) {
    auto image = std::make_unique<FirmwareImage>();
    auto mapped = std::make_unique<MappedImage>();
    for (size_t i=0; i<count; ++i) {
        const auto& entry=entries[i];
        const auto& resource=entry.resource;
        const uint32_t speaker=resource.genericSpeaker?UINT32_MAX:resource.spkid;
        assert(selectSystemFirmware(entries,count,entry.systemName,speaker)==&entry);
        assert(WMFWParser::parseWMFW(resource.wmfw,resource.wmfwSize,image.get()));
        assert(WMFWMemoryMapper::mapFirmwareImage(*image,*mapped));
        std::vector<uint8_t> table;
        for (uint32_t r=0; r<image->regionCount; ++r) {
            const auto& region=image->regions[r];
            if (region.regionType!=RegionType::XmPacked || region.baseWordOffset) continue;
            assert(table.empty() && !(region.length%4));
            std::vector<uint8_t> packed;
            for(size_t offset=0; offset<region.length; offset+=4)
                for(int byte=3; byte>=0; --byte) packed.push_back(region.data[offset+byte]);
            for(size_t offset=0; offset+3<=packed.size(); offset+=3)
                table.insert(table.end(),{0,packed[offset+2],packed[offset+1],packed[offset]});
        }
        assert(WMFWParser::parseAlgorithmTable(table.data(),table.size(),*image));
        if (revision==0xb2 && entry.runtimeEligible) assert(image->algorithmTotal<=31);
        assert(WMFWParser::parseBIN(resource.bin,resource.binSize,image.get()));
        assert(WMFWMemoryMapper::mapCoefficients(*image,*mapped));
        assert(WMFWParser::parseBIN(resource.binRight,resource.binRightSize,image.get()));
        assert(WMFWMemoryMapper::mapCoefficients(*image,*mapped));
        if(resource.subsystemVendor && resource.subsystemDevice) {
            // A production resource replaces the upstream one for the same speaker.
            const auto* selected=resolve(resource.subsystemVendor,resource.subsystemDevice,speaker,revision);
            bool shadowed=false;
            for(size_t p=0; p<productionCount; ++p)
                if(production[p].subsystemVendor==resource.subsystemVendor && production[p].subsystemDevice==resource.subsystemDevice &&
                   (production[p].genericSpeaker || matchesSpeaker(production[p],speaker))) shadowed=true;
            if(selected) assert(selected->subsystemVendor==resource.subsystemVendor && selected->subsystemDevice==resource.subsystemDevice);
            if (!entry.runtimeEligible) assert(!selected);
            else if (!shadowed) assert(selected == &resource);
        }
    }
    assert(!selectSystemFirmware(entries,count,"unknown",0));
    assert(!selectSystemFirmware(entries,count,nullptr,0));
    Entry ambiguous[]{entries[0],entries[0]};
    const auto& first=entries[0].resource;
    assert(!selectSystemFirmware(ambiguous,2,entries[0].systemName,first.genericSpeaker?UINT32_MAX:first.spkid));
}

int main(int argc,char** argv) {
    assert(argc==3);
    FILE* index=fopen(argv[1],"wb"); FILE* payload=fopen(argv[2],"wb");
    assert(index&&payload);
    files("cs35l41",cs35l41FirmwareFiles,cs35l41FirmwareFileCount,index,payload);
    files("cs35l56",l56::cs35l56FirmwareFiles,l56::cs35l56FirmwareFileCount,index,payload);
    assert(!fclose(index) && !fclose(payload));
    bundles(cs35l41Firmware,cs35l41FirmwareCount,cs35l41FirmwareCatalog,cs35l41FirmwareCatalogCount,0xb2,l41::resolveFirmwareResource);
    bundles(l56::cs35l56Firmware,l56::cs35l56FirmwareCount,l56::cs35l56FirmwareCatalog,l56::cs35l56FirmwareCatalogCount,0xb0,l56::resolveFirmwareResource);
    // Null-table and null-name guards must fail closed without dereferencing null.
    assert((!resolveCatalogFirmwareResource<FirmwareResource,l41::FirmwareCatalogEntry>(nullptr,1,cs35l41FirmwareCatalog,cs35l41FirmwareCatalogCount,0x1025,0x182c,UINT32_MAX)));
    assert((!resolveCatalogFirmwareResource<FirmwareResource,l41::FirmwareCatalogEntry>(cs35l41Firmware,cs35l41FirmwareCount,nullptr,1,0x1025,0x182c,UINT32_MAX)));
    const FirmwareFile nullNameFile[]{ {nullptr, cs35l41FirmwareFiles[0].data, cs35l41FirmwareFiles[0].size} };
    assert(!findFirmwareFile(nullNameFile,1,"cirrus/any.bin"));
    const l41::FirmwareCatalogEntry nullSystemEntry[]{ {nullptr, cs35l41FirmwareCatalog[0].resource, true} };
    assert(!selectSystemFirmware(nullSystemEntry,1,"vlv1776",UINT32_MAX));
    for (size_t i=0; i<l56::cs35l56FirmwareCatalogCount; ++i) {
        const auto& entry=l56::cs35l56FirmwareCatalog[i];
        assert(l56::requiredFirmwareVersion(&entry.resource)==entry.firmwareVersion);
        if (entry.runtimeEligible) assert(l56::registers::isSupportedFirmwareVersion(entry.firmwareVersion));
    }
    assert(!l56::requiredFirmwareVersion(nullptr));
    for(size_t i=0;i<cs35l41FirmwareCount;++i) {
        const auto& r=cs35l41Firmware[i];
        const auto speaker=r.genericSpeaker?UINT32_MAX:r.spkid;
        assert(l41::resolveFirmwareResource(r.subsystemVendor,r.subsystemDevice,speaker,0xb2)==
               l41::selectFirmwareResource(cs35l41Firmware,cs35l41FirmwareCount,r.subsystemVendor,r.subsystemDevice,speaker));
    }
    for(size_t i=0;i<l56::cs35l56FirmwareCount;++i) {
        const auto& r=l56::cs35l56Firmware[i];
        assert(l56::resolveFirmwareResource(r.subsystemVendor,r.subsystemDevice,r.spkid,0xb0)==&r);
    }
    assert(!l41::resolveFirmwareResource(0x17aa,0x3847,1,0xb1));
    assert(!l56::resolveFirmwareResource(0x1043,0x1c63,0,0xb2));
    assert(!l41::resolveFirmwareResource(0,0,0,0xb2));
    assert(!l56::resolveFirmwareResource(0xffff,0xffff,0,0xb0));
    // The other speaker of a laptop with a confirmed one comes from the catalog.
    const auto* otherSpeaker=l56::resolveFirmwareResource(0x1043,0x1c63,1,0xb0);
    assert(otherSpeaker&&otherSpeaker!=l56::selectFirmwareResource(l56::cs35l56Firmware,l56::cs35l56FirmwareCount,0x1043,0x1c63,1));
    assert(otherSpeaker->spkid==1&&l56::requiredFirmwareVersion(otherSpeaker));
    assert(!l56::resolveFirmwareResource(0x1028,0x0d12,0,0xb0));
    assert(!l41::resolveFirmwareResource(0x1025,0x182c,1,0xb2));
    auto* added=l41::resolveFirmwareResource(0x1025,0x182c,UINT32_MAX,0xb2);
    assert(added && strstr(added->fwName,"1025182c") && strstr(added->binName,"1025182c-l0"));
    // Multi-amplifier topology cannot be represented as an L0/R0 pair.
    assert(!l41::resolveFirmwareResource(0x1028,0x0c4d,0,0xb2));
    assert(selectSystemFirmware(cs35l41FirmwareCatalog,cs35l41FirmwareCatalogCount,"vlv1776",UINT32_MAX));
    uint8_t corrupt[40]{};
    auto image=std::make_unique<FirmwareImage>();
    assert(!WMFWParser::parseWMFW(corrupt,sizeof(corrupt),image.get()));
    assert(!WMFWParser::parseBIN(corrupt,15,image.get()));
}
'''

manifest = json.loads((ROOT / "docs/firmware/linux_firmware.json").read_text())
with tempfile.TemporaryDirectory(prefix="cirrus-firmware-catalog-") as directory:
    tmp = Path(directory)
    install(tmp)
    (tmp / "test.cpp").write_text(CPP)
    for flags in sanitizer_flags():
        subprocess.run(["g++", "-std=c++17", "-O0", "-g", "-Wall", "-Wextra", "-Werror", "-fno-exceptions", "-fno-rtti", *flags,
                        "-I" + str(tmp), "-I" + str(ROOT / "CirrusAudioFixup"), str(tmp / "test.cpp"),
                        *(str(ROOT / f"CirrusAudioFixup/Devices/Amplifiers/{f}/Resources/FirmwareData.cpp") for f in ("CS35L41", "CS35L56")),
                        "-o", str(tmp / "test")], check=True)
        subprocess.run([str(tmp / "test"), str(tmp / "index"), str(tmp / "payload")], check=True)
        payload = (tmp / "payload").read_bytes()
        actual = {family: {} for family in manifest["families"]}
        pointers = {}
        for line in (tmp / "index").read_text().splitlines():
            family, name, size, offset, pointer, valid = line.split("\t")
            size, offset = int(size), int(offset)
            digest = hashlib.sha256(payload[offset:offset + size]).hexdigest()
            actual[family][name] = (size, digest)
            key = (family, digest)
            assert key not in pointers or pointers[key] == pointer, ("duplicate embedded content", name)
            pointers[key] = pointer
        for family, data in manifest["families"].items():
            assert actual[family] == {r["name"]: (r["size"], r["sha256"]) for r in data["files"]}
print("PASS compiled firmware names/bytes/SHA-256, alias pointer deduplication, production precedence, revision/speaker/topology rejection, nonhex identities and production parser regression")
