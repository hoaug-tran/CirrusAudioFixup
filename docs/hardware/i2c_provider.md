# VoodooI2C

On I2C laptops the amplifiers share one ACPI device but answer at different addresses. CirrusAudioFixup reaches them through the `VoodooI2CTransfer` function of `VoodooI2CDeviceNub`, which takes the address as a parameter.

CirrusAudioFixup 1.2.2 and later need this function. It is merged into VoodooI2C in [VoodooI2C/VoodooI2C#601](https://github.com/VoodooI2C/VoodooI2C/pull/601), but VoodooI2C 2.9.1 and older do not have it. The next VoodooI2C release will include it. Until then, use one of these builds:

- the [VoodooI2C build from GitHub Actions](https://github.com/VoodooI2C/VoodooI2C/actions/runs/49455138626); sign in to GitHub to download it
- a build from [hoaug-tran/VoodooI2C](https://github.com/hoaug-tran/VoodooI2C/actions)

Without the function the driver reports `I2C_ADDRESSED_FUNCTION_UNSUPPORTED`.

## Setup

In `Kernel -> Add`, the order is:

1. `VoodooI2CServices.kext`, `VoodooGPIO.kext` and `VoodooInput.kext`
2. `VoodooI2C.kext`
3. `CirrusAudioFixup.kext`

Check that they are loaded and that the amplifier's I2C device exists:

```bash
kmutil showloaded | grep -i voodoo
ioreg -lw0 -p IOService -r -c VoodooI2CDeviceNub
```

If VoodooI2C is loaded but does not attach to the Intel controller, your build may not know its PCI ID. An example is `8086:7ACE` in the Legion 7 16IAX7, which older builds lack. Update VoodooI2C, or set the `device-id` of that controller to a compatible one under `DeviceProperties`. On the Legion this is `<e8340000>` for `PciRoot(0x0)/Pci(0x15,0x2)`.

## Interface

[`VoodooI2CProvider.hpp`](../../CirrusAudioFixup/Transport/I2C/VoodooI2CProvider.hpp) defines the request. It is 24 bytes on x86_64, aligned to 8 bytes and without padding:

| Offset | Size | Field | Content |
| --- | --- | --- | --- |
| `0x00` | 8 | `writeBuffer` | Data to write |
| `0x08` | 8 | `readBuffer` | Buffer for the data read |
| `0x10` | 2 | `writeLength` | Bytes to write |
| `0x12` | 2 | `readLength` | Bytes to read |
| `0x14` | 2 | `address` | 7-bit or 10-bit device address |
| `0x16` | 2 | `flags` | `0x0001` for a 10-bit address |

The call is synchronous, and the buffers must stay valid until it returns. A request with both lengths set is one transaction with a repeated START. VoodooI2C uses the same layout, so a change here has to be made in both projects.
