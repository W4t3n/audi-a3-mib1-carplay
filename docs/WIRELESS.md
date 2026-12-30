# Wireless CarPlay: help wanted

Status: **research only, nothing works yet.** `main` does CarPlay over the cable. This branch is for finding out whether the
MIB1 High MMI can do it wirelessly on its own, with no extra hardware.

## What we know

| Piece | Status |
|---|---|
| Video bandwidth | ✅ Measured in the car: 0.7-1.1 Mbps on average (800x480) |
| The MMI's own access point (`uap0`) | ✅ Exists and a laptop can join. Incoming ports are closed by `pf` |
| Wi-Fi band | ❓ The chip (Marvell 88W8688) is 802.11a/b/g. Unknown whether the MMI can use 5 GHz, or whether an iPhone accepts CarPlay on 2.4 GHz 802.11g |
| iAP2 over Bluetooth | ❓ **The deciding piece**, see below |
| Sound | ❓ Over the cable it goes through the car's Bluetooth. Untested over Wi-Fi |
| iAP2, AirPlay, video, knob | ✅ Done over USB. The wireless variant is missing (identification, messages 0x5702/0x5703, mDNS) |

## The deciding piece: Bluetooth

Wireless CarPlay starts with iAP2 over a Bluetooth RFCOMM channel with Apple's own service UUIDs:
`00000000-deca-fade-deca-deafdecacafe` on the iPhone and `00000000-deca-fade-deca-deafdecacaff` on the accessory.

On this MMI (QNX 6.5, MMX side):

- Bluetooth is run by a Parrot stack (`ParrotCK.exe`), with `/eso/bin/apps/bluetooth` on top.
- `/dev` has `ATCmd`, `ATBinCmd`, `SPP1` and `SPP2`.
- The Audi menu knows an SPP service type, but nothing named iAP was found.

## Where you can help

1. Does Parrot's stack allow an RFCOMM channel with a custom 128-bit UUID, or only the standard SPP one? Which AT commands?
2. Can the 88W8688 access point run on 5 GHz on this unit?
3. Has anyone seen an iPhone accept wireless CarPlay on a 2.4 GHz 802.11g access point?

Open an issue, or fork the repository and send a pull request against `feature/wireless`. Say which car, firmware and iOS
version you used, and whether you tested it in a car or only read code.

Please do not upload Audi, Harman or Parrot files, and do not ask for certificates or keys.

## Related work
- [nbt-android-auto](https://github.com/JayJay3071/nbt-android-auto): wireless CarPlay on BMW NBT through a small Linux board.
- [mhi2-wireless-carplay](https://github.com/joeyQuery/mhi2-wireless-carplay): research on the newer Audi/VW MHI2 units.
