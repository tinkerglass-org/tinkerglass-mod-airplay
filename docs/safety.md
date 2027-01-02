# Safety and hardware verification

What this mod changes on the goggles, what happens when it fails, and what has been tried on hardware. The platform's rules are in
[tinkerglass docs/safety.md](https://github.com/tinkerglass-org/tinkerglass/blob/main/docs/safety.md); this mod adds none of them: it writes
nothing to `/system` or `/vendor`, and its files are only in tinkerglass's own folders under `/data/tinkerglass`.

## What it touches

| What | How | If it goes wrong |
|---|---|---|
| The Select Aircraft list | The preload (`airplay.so`, inside `dji_glasses`) exports wrappers of four functions of DJI's UI (`...ItemMenuDataSource_Size`, `_At`, `...DataSource_OnGetToSetUavType`, `_OnSetToSetUavType`) and calls DJI's own for everything else. It writes nothing into DJI's memory: no vtable or GOT patch. It is only active on build 38460 (firmware 01.00.1600); on any other it adds no row. | A wrong layout would show as a missing or broken row. A press on another aircraft reaches DJI's own setter. `tg stop` or a restart of the goggles unloads the preload. |
| The video plane and the UI | While a client mirrors, the receiver holds core.display's GUI lease (the UI is hidden) and shows the picture on the VIDEO0 plane with the VC8000D decoder, as PC Display and the Jellyfin mod do (`src/vid` is their code). | The lease goes with the process: if the receiver dies or is stopped, the UI is back. **Back** ends the session. |
| The decoder | One decoder process for each stream size and codec: DJI's decoder cannot be closed and opened again on this firmware, so a new size ends the process and starts another. The decoder process ends when its input ends. | A stuck decoder process is killed after a second; a stream the decoder refuses ends the session. |
| The instruction card | core.display's overlay card (`display/overlay`, `display/overlay.lock`). It takes no button and goes under a menu, a popup or a hidden UI. | The lock goes with the process. Another mod holding the overlay (analog's HUD) keeps it: no card, a line in the log. |
| The network | Opens a TCP port and UDP ports chosen by the system on every interface while the receiver runs; holds the Network mod's mDNS responder on and registers two services as files in `run/network/mdns.d`. The responder stops when no holders or user switch keep it on. | A service file or hold of a dead process is ignored and removed by the responder. |
| Files | `ed25519.key` (the pairing key: a 32 byte seed, mode 0600, never replaced once it exists) and `device_id` in `/data/tinkerglass/data/airplay`; the status file and the log in `run/airplay` (the log stops at 64 KiB). | `ed25519.key` is plain text to any process on the goggles. Deleting it makes Apple devices ask to pair again. |

The firmware's `libcrypto.so` (Android 9's BoringSSL) is loaded with `dlopen` and only called; nothing is written to it.

## Network exposure

There is no PIN or password: any device on the same network can send its screen to the goggles, and a new client takes the screen from the one that has it.
Use it on a network you trust or on the goggles' own hotspot with its password changed. The AirPlay protocol code is UxPlay's
(see `THIRD-PARTY-NOTICES`) and parses what comes from the network: the plist parser in `src/plist` is host-tested against truncated and altered input
(`test/plist_test.c`); the rest of the protocol code is UxPlay's, not audited here.

**Not for flight.** Wi-Fi shares 2.4 GHz with the drone's link, and the receiver keeps the UI hidden while it mirrors.

## Validated on hardware

Goggles 3, firmware 01.00.1600, one unit, checked by the author:

| Item | Status |
|---|---|
| The AirPlay row in Select Aircraft with its picture, and selecting it | **validated** (screenshots in `docs/screenshots`) |
| Choosing another aircraft while the receiver runs (it stops the receiver) | **not yet validated** |
| The instruction card while the receiver waits | **validated** |
| Mirroring from an Apple device, H.264 and H.265, on the hardware decoder | **validated** |
| Announcing `_airplay._tcp` and `_raop._tcp` through the Network mod's responder; pairing and the FairPlay handshake | **validated** (an iPhone found the receiver and mirrored) |
| Process-scoped mDNS hold and release | **not yet validated** on hardware |
| The firmware's `libcrypto.so` has every function the receiver needs (`airplay probe`) | **validated** |
| Back ends a session and the card comes back; repeated sessions; a client that leaves without ending its session | **not yet validated** |
| Streams of a size other than the panel's (an iPhone held upright) | **not yet validated** |
| Use together with the `analog` and `aircraft_list` mods | **not yet validated** |
| Use while a drone is linked, and the Goggles N3 | not tried; not supported (the mod needs firmware 01.00.1600) |
| Sound | none: audio packets are accepted and dropped |
