# Firmware update

**Settings → Firmware…** lists every board of the machine and updates the
selected one. `App.updater` is `src/app/firmwareupdater.cpp`; the protocol
code is in `src/core/stm32rom.cpp` and `src/core/canupdater.cpp`.

## Which boards are listed

When the dialog opens (and on *Discover*, and whenever the controller
reconnects) the app asks the controller what is fitted:

| Board | Found through | Update | Image |
|-------|---------------|--------|-------|
| Main controller | the connection itself | STM32 ROM bootloader over the FT230X | `instaprobe_main.bin` |
| Gantry 1–4 (CAN node 1–4) | `sys.nodes` | CAN bootloader | `instaprobe_gantry.bin` |
| Reference board 1–2 (CAN node 9–10) | `sys.nodes` | CAN bootloader (shared with the gantries) | `instaprobe_reference.bin` |
| Probe head 1–4 (CAN node 5–8) | `sys.nodes` | CAN bootloader (shared with the gantries) | `instaprobe_probe.bin` |
| Board waiting in its bootloader | `BL_HELLO` frames, listened for 1.5 s | CAN bootloader, selected by UID | gantry or reference image, as fitted |

`sys.nodes` / `sys.node` also give each board's firmware version, and a
board that stopped answering is shown as not responding. Controller firmware
without `sys.nodes` is handled as before: gantries from `gantry.info`,
reference boards from `meas.info`, and probe heads listed without an update
(their firmware of that generation had no bootloader).

Images whose name clearly belongs to another board (`instaprobe_gantry…` for a
reference board, any `…_bl.bin` bootloader) are refused before anything is
sent. Renamed files such as `gantry-1.3.bin` are accepted.

**Main controller** (`instaprobe_main.bin`):
1. The app sends `sys.bootloader` over the normal link.
2. The firmware switches the gantry outputs off and restarts into the STM32 ROM
   bootloader.
3. A worker thread takes over the same FT230X port at 115200 8E1 (ST AN3155):
   identify (STM32F103C8 only), erase only the pages the image needs, write,
   read back, start.
4. The app reconnects.

The last flash page (`0x0800FC00`) holds the production data block
(serial number, hardware revision). It is never erased: there is no mass
erase, and images larger than 63 KB are refused before anything is sent.

For recovery, tick *already in the ROM bootloader* after bridging BOOT0 and
resetting the board.

**Gantries, probe heads and reference boards** are updated over CAN through the
controller's `can.send` / `can.recv`:
1. A running board, addressed by node id, restarts into its bootloader.
2. The app selects it by the UID hash from its `HELLO` frame.
3. It sends 1 KB blocks, each with a CRC. The gantry programs and reads back
   every block, and the app retries a block on a lost ACK or a busy CAN
   controller.
4. A final CRC check over the whole image comes before the gantry starts it.

`tests/tst_firmware.cpp` runs the CAN updater against the real gantry
bootloader code (`instaprobe_gantry/bootloader/bl.c`, with simulated flash)
and the STM32 protocol against a simulated ROM bootloader. Command-line
equivalents are `tools/main_update.py` and `tools/gantry_update.py` in the
firmware repository. `tst_firmware` needs those sources and is skipped without
them (see PACKAGING.md).

