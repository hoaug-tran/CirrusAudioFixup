# SPDX-License-Identifier: GPL-2.0-only
"""Run maintained regressions; generated fixtures stay in temporary directories."""

from pathlib import Path
import argparse
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument(
    "--audit",
    action="store_true",
    help="also test the optional Windows package audit tool",
)
args = parser.parse_args()
suites = (
    "Platform/check_machine_matrix",
    "Platform/check_all_machines_e2e",
    "Drivers/reproduce_host",
    "Drivers/check_registers",
    "Drivers/check_cs35l56_driver",
    "Drivers/check_cs35l56_firmware",
    "Drivers/check_cs35l56_lifecycle",
    "Transport/check_transport",
    "Platform/check_diagnostics",
    "Platform/check_boot_evidence",
    "Platform/check_attachment",
    "Platform/check_boot_arguments",
    "Platform/check_acpi_evaluation",
    "Platform/check_acpi_boot_setup",
    "Platform/check_cs35l56_boot_replay",
    "Platform/check_board_metadata",
    "Platform/check_cs35l56_board_metadata",
    "Architecture/check_extensible_core",
    "Drivers/check_cs35l41_driver",
    "Drivers/check_cs35l41_power",
    "Platform/check_platform_configuration",
    "Platform/check_hardware_catalog",
    "Platform/check_platform_discovery",
    "Platform/check_i2c_discovery",
    "Platform/check_acpi_probe_filtering",
    "Transport/check_native_spi",
    "Transport/check_spi_chip_select",
    "Transport/check_spi_gpio",
    "Transport/check_spi_gpio_binding",
    "Transport/check_amd_spi",
    "Transport/check_amd_spi_lifecycle",
    "Transport/check_acpi_spi",
    "Transport/check_acpi_cast",
    "Transport/check_pci_publication",
    "Transport/check_spi_transport",
    "Transport/check_intel_spi",
    "Transport/check_intel_spi_lifecycle",
    "Transport/check_spi_power_client",
    "Platform/check_hda",
    "Drivers/check_calibration",
    "Drivers/check_tuning",
    "Platform/check_bringup",
    "Platform/check_runtime",
    "Platform/check_audio_events",
    "Drivers/check_firmware_identity",
    "Build/check_linux_firmware_import",
    "Drivers/check_firmware_catalog",
    "Architecture/check_architecture",
    "Build/check_release",
    "Build/check_build_policy",
    "Build/check_tools",
    "Build/check_collector_log_sources",
    "Build/check_vtable_policy",
    "Build/check_acpi_state_linkage",
    "Transport/check_intel_acpi_pending",
    "Build/check_xcode_project",
    "Architecture/check_source_layout",
    "Build/check_windows_collector",
)
for suite in suites + (("Build/check_windows_payloads",) if args.audit else ()):
    print(f"Running {suite}", flush=True)
    subprocess.run(
        [sys.executable, str(ROOT / "Tests" / f"{suite}.py")], cwd=ROOT, check=True
    )
print(
    "PASS maintained host regressions (hardware behavior requires on-device validation)"
)
