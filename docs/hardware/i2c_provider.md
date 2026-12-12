# Custom I2C Provider Interface

Cirrus smart amplifiers on I2C buses (such as Lenovo Legion, Lenovo ThinkBook 16p G6, ASUS Zenbook 14, ASUS ROG Zephyrus G14 GA403UV, and HP ENVY x360 15-ey0xxx laptops) require a `VoodooI2C.kext` build with `VoodooI2CTransfer` support. This interface has been submitted upstream in [VoodooI2C/VoodooI2C#601](https://github.com/VoodooI2C/VoodooI2C/pull/601); until an official VoodooI2C release includes it, use a build from [hoaug-tran/VoodooI2C](https://github.com/hoaug-tran/VoodooI2C).

The provider exposes the `VoodooI2CTransfer` platform function, which allows CirrusAudioFixup to communicate with multiple amplifier addresses through a single device nub.

> [!IMPORTANT]
> Make sure your `VoodooI2C.kext` build includes the `VoodooI2CTransfer` platform function on `VoodooI2CDeviceNub`.

---

## Request Memory Layout

[`VoodooI2CProvider.hpp`](../../CirrusAudioFixup/Transport/I2C/VoodooI2CProvider.hpp) defines a 24-byte, 8-byte-aligned structure on `x86_64` with zero padding:

| Offset | Size    | Field         | Description                                          |
| :----- | :------ | :------------ | :--------------------------------------------------- |
| `0x00` | 8 bytes | `writeBuffer` | Pointer to constant write data buffer                |
| `0x08` | 8 bytes | `readBuffer`  | Pointer to read output buffer                        |
| `0x10` | 2 bytes | `writeLength` | Number of bytes to write                             |
| `0x12` | 2 bytes | `readLength`  | Number of bytes to read                              |
| `0x14` | 2 bytes | `address`     | Target 7-bit or 10-bit I2C device address            |
| `0x16` | 2 bytes | `flags`       | Transfer flags (`0x0001` for 10-bit addressing)      |

Buffers must remain valid until the synchronous call completes. Combined read/write operations submit the register address prefix and receive readback data in a single repeated-START transaction.

---

## Verifying Provider Status

To check if the custom provider is active in macOS:

```bash
# Check loaded VoodooI2C extensions
kmutil showloaded | grep -i voodooi2c

# Verify I2C provider attachment in IORegistry
ioreg -lw0 -p IOService -r -c VoodooI2CDeviceNub
```

If transfers fail, check `Cirrus_Communication_Status` in IORegistry. Ensure that:

- `VoodooI2CServices.kext`, `VoodooGPIO.kext`, and `VoodooInput.kext` are enabled and ordered **before** `VoodooI2C.kext` in OpenCore's `Kernel → Add`.
- `VoodooI2C.kext` and the required platform I2C controller plugin (for your Intel/AMD I2C controller) are loaded. On Intel PCHs whose I2C PCI ID is not listed in your `VoodooI2C/Info.plist` (for example `8086:7ACE` on older builds predating upstream Alder/Raptor Lake support), add a compatible Intel LPSS I2C `device-id` property (e.g., `<e8340000>`) on the I2C PCI controller under `DeviceProperties`.
- `CirrusAudioFixup.kext` is loaded **after** `VoodooI2C.kext` in OpenCore's `Kernel → Add`.

[Back to main guide](../../README.md#requirements)
