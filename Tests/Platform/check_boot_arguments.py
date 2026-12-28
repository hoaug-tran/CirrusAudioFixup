# SPDX-License-Identifier: GPL-2.0-only
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Tests/Fixtures"))
from production_source_fixture import method, service_source

service = service_source()
METHODS = "\n".join(
    method(service, "CirrusAudioFixup", name)
    for name in ("bootArgEnabled", "bootArgStrEquals", "readBootArgument", "parseBootArgument")
)

CPP = r"""
#include "Support/BootArguments.hpp"
#include "Support/ScopedAllocation.hpp"
#include <cassert>
#include <cstdio>
#include <string>

constexpr size_t BOOT_LINE_LENGTH = 1024;
#define CIRRUS_ERR(...) ((void)++errors)
static unsigned errors = 0, sysctls = 0;
static int sysctlResult = 0;
static std::string bootLine;

// Follows PE_parse_boot_argn_internal in XNU for arguments with a leading dash.
static bool PE_parse_boot_argn(const char* name, void* value, int size) {
    assert(name[0] == '-');
    for (size_t at = 0; at < bootLine.size();) {
        const size_t end = std::min(bootLine.find_first_of(" \t", at), bootLine.size());
        const std::string word = bootLine.substr(at, end - at);
        if (word.substr(0, word.find('=')) == name) {
            if (size > 0) {
                memset(value, 0, size_t(size));
                *static_cast<uint8_t*>(value) = 1;
            }
            return true;
        }
        at = end + 1;
    }
    return false;
}
static int sysctlbyname(const char* name, void* out, size_t* length, void* in, size_t inLength) {
    ++sysctls;
    assert(!strcmp(name, "kern.bootargs") && !in && !inLength && *length == BOOT_LINE_LENGTH);
    if (!sysctlResult) {
        *length = bootLine.size() + 1;
        memcpy(out, bootLine.c_str(), *length);
    }
    return sysctlResult;
}
struct CirrusAudioFixup {
    bool bootArgEnabled(const char*);
    bool bootArgStrEquals(const char*, const char*);
    bool readBootArgument(const char*, char*, size_t);
    bool parseBootArgument(const char*, void*, size_t);
};
""" + METHODS + r"""
int main() {
    CirrusAudioFixup driver;
    const auto number = [&](const char* text, uint32_t& value) {
        bootLine = std::string("-v -cirrusspkid=") + text + " debug=0x100";
        return driver.parseBootArgument("-cirrusspkid", &value, sizeof(value));
    };
    uint32_t value = 77;
    for (const char* bad : {"", "abc", "0x", "-", "1x", "12a", "4294967296", "0x100000000", "-2147483649", "99999999999999999999"}) {
        const unsigned before = errors;
        assert(!number(bad, value) && value == 77 && errors == before + 1);
    }
    assert(number("0", value) && value == 0);
    assert(number("5846", value) && value == 5846);
    assert(number("010", value) && value == 10);
    assert(number("0x103C89C6", value) && value == 0x103C89C6);
    assert(number("0xffffffff", value) && value == UINT32_MAX);
    assert(number("4294967295", value) && value == UINT32_MAX);
    int32_t ambient = 0;
    bootLine = "-cirruscalambient=-5";
    assert(driver.parseBootArgument("-cirruscalambient", &ambient, sizeof(ambient)) && ambient == -5);
    uint8_t byte = 0;
    assert(!driver.parseBootArgument("-cirruscalambient", &byte, sizeof(byte)));

    // Names must match completely, and the last value wins.
    bootLine = "\t-cirrusspkidl=1  -cirrusspkid=2\t-cirrusspkidr=3 cirrusspkid=9 -cirrusspkid=4";
    assert(driver.parseBootArgument("-cirrusspkid", &value, sizeof(value)) && value == 4);
    assert(driver.parseBootArgument("-cirrusspkidl", &value, sizeof(value)) && value == 1);
    assert(driver.parseBootArgument("-cirrusspkidr", &value, sizeof(value)) && value == 3);

    // A missing argument does not fetch the line.
    sysctls = errors = 0;
    assert(!driver.parseBootArgument("-cirruscalr0", &value, sizeof(value)) && !driver.bootArgStrEquals("-cirrusphase", "probe"));
    assert(!sysctls && !errors);

    bootLine = "-cirrusdbg -cirrusphase=probe";
    assert(driver.bootArgEnabled("-cirrusdbg") && !driver.bootArgEnabled("-cirrusro"));
    assert(driver.bootArgStrEquals("-cirrusphase", "probe") && !driver.bootArgStrEquals("-cirrusphase", "prob"));
    char text[6];
    assert(driver.readBootArgument("-cirrusphase", text, sizeof(text)) && !strcmp(text, "probe"));
    char tooSmall[5]{};
    assert(!driver.readBootArgument("-cirrusphase", tooSmall, sizeof(tooSmall)) && !tooSmall[0]);
    bootLine = "-cirrusphase";
    assert(!driver.bootArgStrEquals("-cirrusphase", "1"));

    bootLine = "-cirrusspkid=1";
    sysctlResult = 1;
    assert(!driver.parseBootArgument("-cirrusspkid", &value, sizeof(value)));
    sysctlResult = 0;
    // The longest line XNU accepts
    bootLine = std::string(BOOT_LINE_LENGTH - 1 - strlen(" -cirrusspkid=1"), 'x') + " -cirrusspkid=1";
    assert(driver.parseBootArgument("-cirrusspkid", &value, sizeof(value)) && value == 1);
    puts("PASS boot arguments: values after a leading dash, limits, exact names and unreadable values");
}
"""

with tempfile.TemporaryDirectory(prefix="cirrus-boot-arguments-") as td:
    folder = Path(td)
    (folder / "IOKit").mkdir()
    (folder / "IOKit/IOLib.h").write_text(
        "#pragma once\n#include <algorithm>\n#include <cstdlib>\n#include <cstring>\n"
        "inline void* IOMalloc(size_t size) { return malloc(size); }\n"
        "inline void IOFree(void* memory, size_t) { free(memory); }\n"
    )
    source, exe = folder / "test.cpp", folder / "test.exe"
    source.write_text(CPP)
    subprocess.run(
        ["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", f"-I{folder}", f"-I{ROOT / 'CirrusAudioFixup'}",
         str(source), "-o", str(exe)],
        check=True,
    )
    subprocess.run([str(exe)], check=True)
