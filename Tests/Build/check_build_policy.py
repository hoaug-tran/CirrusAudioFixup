# SPDX-License-Identifier: GPL-2.0-only
"""Check build identity, logging defaults and the declared deployment floor."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Fixtures"))
from production_source_fixture import service_source, method
import re
import subprocess
import tempfile
import plistlib

ROOT = Path(__file__).resolve().parents[2]
project = (ROOT / "CirrusAudioFixup.xcodeproj/project.pbxproj").read_text(
    encoding="utf-8"
)
version = plistlib.loads((ROOT / "CirrusAudioFixup/Info.plist").read_bytes())[
    "CFBundleVersion"
]
assert re.findall(r"MODULE_VERSION = ([0-9.]+);", project) == [version, version]
targets = re.findall(r"MACOSX_DEPLOYMENT_TARGET = ([0-9.]+);", project)
assert targets == ["11.0"] * 4, (
    "Project and target configurations must agree on Big Sur"
)
assert "GCC_OPTIMIZATION_LEVEL = 0;" in project
assert "GCC_OPTIMIZATION_LEVEL = s;" in project
assert project.count('DEBUG_INFORMATION_FORMAT = "dwarf-with-dsym";') == 2
assert project.count("STRIP_INSTALLED_PRODUCT = NO;") == 2
assert (
    project.count('KERNEL_FRAMEWORK_HEADERS = "$(PROJECT_DIR)/MacKernelSDK/Headers";')
    == 2
)
assert project.count('"$(PROJECT_DIR)/MacKernelSDK/Library/x86_64"') == 2

source = r"""
#include "Support/Logging.hpp"
#include <cassert>
bool gCirrusDebug = cirrus::support::kDefaultVerboseLogging;
int main() {
    IOLog("build=%s\n", cirrus::support::kBuildConfiguration);
    CIRRUS_LOG("default");
    CIRRUS_ERR("essential");
    gCirrusDebug = true;
    CIRRUS_LOG("requested");
    gCirrusDebug = false;
    int evaluations=0;
    CIRRUS_LOG("disabled %d", ++evaluations);
    assert(evaluations==0);
}
"""
with tempfile.TemporaryDirectory(prefix="cirrus-build-policy-") as directory:
    tmp = Path(directory)
    cpp = tmp / "logging.cpp"
    cpp.write_text(source, encoding="utf-8")
    for mode, flags in (
        ("Debug", ["-DDEBUG=1", "-O0"]),
        ("Release", ["-Os"]),
        ("Release", ["-DDEBUG=0", "-Os"]),
    ):
        exe = tmp / "logging.exe"
        subprocess.run(
            [
                "g++",
                "-std=c++17",
                *flags,
                "-I",
                str(ROOT / "CirrusAudioFixup"),
                str(cpp),
                "-o",
                str(exe),
            ],
            check=True,
        )
        output = subprocess.check_output([str(exe)], text=True)
        assert f"build={mode}" in output
        assert ("CirrusAudioFixup: default" in output) == (mode == "Debug")
        assert "ERROR: essential" in output and "CirrusAudioFixup: requested" in output
        assert "CirrusAudioFixup: disabled" not in output

driver = service_source()
assert driver.count('kDefaultVerboseLogging || bootArgEnabled("-cirrusdbg")') == 2
assert 'setProperty("Cirrus_Build_Configuration"' in driver
factory = (
    ROOT / "CirrusAudioFixup/Devices/Amplifiers/CS35L41/CS35L41DriverFactory.cpp"
).read_text()
assert "mAmplifierManager.bringUp()" in driver and "createDriver(" in factory
assert "switch (amp.model)" not in driver

from production_source_fixture import source as production_source

driver = production_source()
readme = (ROOT / "README.md").read_text(encoding="utf-8")
boot_reference = (ROOT / "docs/diagnostics/boot_arguments.md").read_text(
    encoding="utf-8"
)
source_flags = set(re.findall(r'"(-cirrus[a-z0-9]+)"', driver))
# XNU reads an argument with a leading dash as a switch and ignores its value.
source_values = set(
    re.findall(
        r'"(cirrus(?:cal[a-z0-9]+|ssid|spkid[lr]?|phase|delay))"', driver
    )
)
for call in re.findall(r"(?:PE_parse_boot_argn|parseBootArgument|bootArgStrEquals)\(([^,]+),", driver):
    assert '"-' not in call, f"Value argument with a leading dash: {call}"
documented_flags = set(
    re.findall(
        r"^- `(-cirrus[a-z0-9]+)`", boot_reference, re.M
    )
)
documented_values = set(re.findall(r"^- `(cirrus[a-z0-9]+)=[^`]+`", boot_reference, re.M))
assert source_flags == documented_flags, (
    f"Boot-argument reference differs: {source_flags ^ documented_flags}"
)
assert source_values == documented_values, (
    f"Boot-argument reference differs: {source_values ^ documented_values}"
)
assert '"-cirrusprobe"' not in driver and "CirrusBootArgParsed" not in driver
assert "os_log" not in readme and "100% Working" not in readme

for name in ("stopPlayback", "pollRegisterBit", "sendMailboxCommand"):
    function = method(driver, "CirrusAudioFixup", name)
    assert "IODelay(" not in function and "IOSleep(" in function, name

monitor = method(driver, "CirrusAudioFixup", "runBackgroundMonitor")
assert "IOSleep(" not in monitor and "IODelay(" not in monitor
assert (
    "mAmplifierManager.runtimeTick" in monitor
    and "mAmplifierManager.startPlayback" in monitor
)
assert "Playback::advance" not in monitor and "Playback::commit" not in monitor
assert "Playback::advance" in driver and "Playback::commit" in driver

print(
    "PASS build policy: deployment/SDK, logging, symbols, dispatch, sleeping polls, boot-arg docs"
)
