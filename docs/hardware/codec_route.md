# Codec route

CirrusAudioFixup starts the amplifiers, but the audio reaches them through the Realtek codec. If the AppleALC layout does not send audio to the right codec pin, the speakers stay silent even though the driver reports `READY_DSP`.

This guide covers AppleHDA with AppleALC, including SimpleHDA. Other HDA drivers choose the route themselves and need [`-cirrushda`](../diagnostics/boot_arguments.md#everyday-use).

## Known routes

| Laptop                        | Codec  | Layout | Extra verbs                                |
| ----------------------------- | ------ | ------ | ------------------------------------------ |
| ASUS ROG Flow X13 GV302       | ALC294 | 13     | None                                       |
| ASUS ROG Strix G17 G713P      | ALC294 | 13     | None                                       |
| ASUS ROG Zephyrus G14 GA403UV | ALC285 | 33     | None                                       |
| ASUS ROG Zephyrus G16 GU605MV | ALC285 | 88     | [Pin `0x17`](#turn-on-pin-0x17), with EAPD |
| HP ENVY x360 15-ey0xxx        | ALC245 | 13     | None                                       |
| Lenovo Legion Slim 7 Gen 7    | ALC287 | 21     | [Pin `0x17`](#turn-on-pin-0x17)            |
| Lenovo ThinkBook 16P G5 IRX   | ALC287 | 11     | None                                       |
| Lenovo ThinkBook 16p G6 IAX   | ALC287 | 21     | [Pin `0x17`](#turn-on-pin-0x17)            |

Notes on individual laptops:

- **Alienware x17 R2** (ALC289): no confirmed route. The amplifiers start, but the tester in [#12](https://github.com/hoaug-tran/CirrusAudioFixup/issues/12) had no bass with layouts 11, 13, 33, 87 and 99, or with layout 87 and the verbs below. Layout 93 sends audio to pins `0x14` and `0x17` and has not been reported on yet.
- **Legion 7 16IAX7** (ALC287): confirmed with `NMXAudio` and `-cirrushda` on macOS 26, using the output `Realtek (0x0287) (Internal Analog)`. Layout 11 routes pin `0x17` but has not been tested on this laptop.
- **ThinkBook 16P G5 IRX**: layout 13 gives no speaker output. Layout 11 has no microphone input on this laptop, so the internal microphone needs a separate driver.

## Check the current layout

```bash
ioreg -lw0 -p IODeviceTree | grep -E 'layout-id|"alc-layout-id"'
```

The value is little-endian hexadecimal: `<15 00 00 00>` is `0x15`, or layout 21. To try another layout, add `alcid=<id>` to `boot-args` and restart. The AppleALC wiki lists the [layouts for each codec](https://github.com/acidanthera/AppleALC/wiki/Supported-codecs).

Two laptops with the same codec can wire their speakers to different pins, so a layout that suits one may be silent on the other.

## Sound without bass

Many laptops have two pairs of speakers. The codec drives the tweeters itself, usually from pin `0x14`, and sends a digital stream to the Cirrus amplifiers for the woofers, usually from pin `0x17`. A layout that only sets up `0x14` plays without bass.

Use a layout that routes both pins if there is one. Otherwise turn on the second pin yourself.

### Turn on pin 0x17

`alc-verb` comes with AppleALC and sends commands to the codec. It works only with `alcverbs=1` in `boot-args`. Play something quietly and run the commands one at a time, so that you can hear which one makes a difference:

```bash
alc-verb 0x17 0x701 0x00   # Take audio from the first DAC in the pin's connection list
alc-verb 0x17 0x705 0x00   # Power on the pin
alc-verb 0x17 0x3b0 0x00   # Unmute both channels
alc-verb 0x17 0x70c 0x02   # Turn on EAPD, only if the pin has it
alc-verb 0x17 0x707 0x40   # Enable output
```

The first DAC is `0x02` on the laptops in the table. Check the pin's `Connection:` list in the [codec dump](#read-a-codec-dump) before using these commands on another laptop. The dump also shows `EAPD` in the `Pincap` line of a pin that has it.

The commands last until the codec loses power. To keep them after a restart or sleep, do one of the following:

- Add both pins to the same path in a custom AppleALC layout, and add the commands to its `ConfigData` and `WakeConfigData`. In that format the five commands are `01770100 01770500 0173b000 01770c02 01770740`.
- Run them at startup and after wake with ALCPlugFix-Swift or a launchd script.

## Read a codec dump

If no layout works, find the route that Linux uses and compare it with AppleALC. Boot a Linux live USB on which the speakers work and save the dump:

```bash
mkdir -p ~/codec-dump
for codec in /proc/asound/card*/codec\#*; do
    [ -f "$codec" ] || continue
    card=$(basename "$(dirname "$codec")")
    sudo cat "$codec" > ~/codec-dump/"${card}-$(basename "$codec").txt"
done
```

Save it while the speakers are playing, because the codec powers down unused pins.

1. Find the pins marked `[Fixed] Speaker` in `Pin Default`. Those are the internal speakers.
2. In each pin's `Connection:` list, the entry marked `*` is the source in use. Follow it through any `[Audio Selector]` or `[Audio Mixer]` to an `[Audio Output]` node, which is the DAC.
3. Open the directory of your codec in [AppleALC Resources](https://github.com/acidanthera/AppleALC/tree/master/Resources). `Platforms<id>.xml` holds the paths of each layout as a list of `NodeID` values, and `layout<id>.xml` selects a path for each output.
4. Look for a layout whose paths contain the same pins and DACs.

Node numbers are hexadecimal in the dump and decimal in AppleALC: pin `0x17` is `23`.
