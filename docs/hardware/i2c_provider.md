# Custom I2C Provider Interface

Cirrus smart amplifiers on I2C buses (such as Lenovo Legion, Lenovo ThinkBook 16p G6, ASUS Zenbook 14, ASUS ROG Zephyrus G14 GA403UV, and HP ENVY x360 15-ey0xxx laptops) require the custom [VoodooI2C `main` branch](https://github.com/hoaug-tran/VoodooI2C/tree/main).

The custom provider exposes the `VoodooI2CTransferToAddress` platform function, which allows CirrusAudioFixup to communicate with multiple amplifier addresses through a single controller nub.

> [!IMPORTANT]
> The upstream VoodooI2C `master` branch does not include this addressed-transfer interface. You must use the build from the `main` branch.

---

## Request Memory Layout

[`VoodooI2CProvider.hpp`](../../CirrusAudioFixup/Transport/I2C/VoodooI2CProvider.hpp) defines a 40-byte, 8-byte-aligned structure on `x86_64`:

| Offset | Size    | Field         | Description                     |
| :----- | :------ | :------------ | :------------------------------ |
| `0x00` | 1 byte  | `address`     | 7-bit target I2C device address |
| `0x08` | 8 bytes | `writeBuffer` | Pointer to write data buffer    |
| `0x10` | 2 bytes | `writeLength` | Number of bytes to write        |
| `0x18` | 8 bytes | `readBuffer`  | Pointer to read output buffer   |
| `0x20` | 2 bytes | `readLength`  | Number of bytes to read         |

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
- `VoodooI2C.kext` and the required platform I2C controller plugin (for your Intel/AMD I2C controller) are loaded. On newer Intel PCHs whose I2C PCI ID is not listed in `VoodooI2C/Info.plist` (such as Alder Lake-S/HX `8086:7ACE`), add a compatible Intel LPSS I2C `device-id` property (e.g., `<e8340000>`) on the I2C PCI controller under `DeviceProperties`.
- `CirrusAudioFixup.kext` is loaded **after** `VoodooI2C.kext` in OpenCore's `Kernel → Add`.

[Back to main guide](../../README.md#requirements)
