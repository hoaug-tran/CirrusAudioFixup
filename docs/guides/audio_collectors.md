# Collecting data in Windows and Linux

Support for a new laptop needs data from both Windows and Linux. Windows has the manufacturer's driver, tuning and calibration. Linux shows the codec route, ACPI tables, and bus and reset wiring.

Download the repository and run the collectors from its folder. They only read data and do not change the system. The archives can contain serial numbers, device names, paths and event logs, so review them before you share them.

## Windows

Install the manufacturer's audio driver first. Then run this in PowerShell as Administrator:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Tools\Collectors\Collect-AudioAMP-Windows.ps1 -IncludeDriverFiles
```

The result is `AUDIO_AMP_WINDOWS_*.zip` in Documents.

- `-IncludeDriverFiles` also copies the matching driver files, which contain the firmware and tuning.
- `-OutputRoot <folder>` changes the destination.
- `-EventDays <1-30>` sets how many days of event logs to read. The default is 3.
- `-MaxMB <8-128>` limits the size of the collected data. The default is 24 MiB.
- `-NoZip` leaves the result as a folder.

If a maintainer asks for the complete driver packages, run `Tools\Collectors\Collect-AudioDriverPackages.cmd`. It copies up to 512 MiB. To see the list without copying anything, run `Collect-AudioDriverPackages.ps1 -PlanOnly`.

## Linux

Use a live USB on which the speakers work, if there is one:

```bash
sudo bash Tools/Collectors/collect_audio_amp_linux.sh --include-firmware
```

The result is `AUDIO_AMP_LINUX_*.tar.gz` in your home directory.

- `--include-firmware` also copies the matching files from `/lib/firmware/cirrus`.
- `--output <folder>` changes the destination.
- `--no-acpi` leaves out the ACPI tables.
- `--max-mb <8-128>` limits the size of the collected data. The default is 24 MiB.
- `--trace-seconds <0-15>` records register, I2C, SPI and audio events while audio is playing. It covers all devices, not only the amplifiers, so review the file before you share it. It is off by default.

Both collectors list anything missing or skipped in `status.json`.
