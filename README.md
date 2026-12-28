# AULA F75 Max for OpenRGB 1.1

Linux x86_64 source port of the Windows v0.1.7 plugin targeting OpenRGB 1.1 (API 5, Qt 6). The device appears as **AULA F75 Max**, with a matrix of 80 physical keys. The plugin prefers USB when both USB and the receiver are attached.

- **USB-C:** Direct mode streams temporary per-key RGB frames to the keyboard. OpenRGB Effects can use this device. On firmware revision 0108, v0.1.7 uses six pages containing all 82 records and starts with 5 ms command, 2 ms data-page and 2 ms tail delays. It checks live header/apply acknowledgements and repeats an explicitly rejected command once. The gaps before commands increase by at most 1 ms per rejection, up to 6 ms, and decrease after every 80 clean acknowledgements. A cluster of unrecovered failures can temporarily trigger the eight-page format. After 180 consecutive clean frames it retries the compact format. The Settings tab displays transmitted FPS and the current format.
- **2.4 GHz:** In Devices, select the keyboard's **Wireless Static** mode, set the desired colors, and click **Save To Device**. The Settings → AULA F75 Max tab also has an Apply button. The receiver saves the pattern as a static lighting profile.

The receiver's 33-byte command channel cannot be treated as the F75 Pro's 20-byte protocol. Its known per-key command changes persistent lighting memory. The official wireless music protocol has a separate audio level packet and cannot represent arbitrary per-key RGB. A volatile wireless frame command is still an open research question.

## Build

### CachyOS / Arch Linux

Use the same OpenRGB 1.1 source headers as the original plugin (commit
`8e16de27858cf2be6af54a33ce003df74cb9fd3e`) and nlohmann/json v3.11.3.
Build with the installed Qt6, GCC and native hidapi-hidraw backend (HIDAPI >= 0.14).
Do not use a Windows DLL or run OpenRGB as root.

```fish
sudo pacman -Syu --needed base-devel qt6-base hidapi
pacman -Q openrgb
make test
make OPENRGB_SRC="/path/to/work/openrgb" JSON_INC="/path/to/work/json/single_include"
```

The SDK paths may be read-only and contain spaces. Build in a writable Linux
directory. If the installed OpenRGB no longer uses the 1.1/API 5 interface,
stop and check compatibility before proceeding.

The result is `AulaF75Max.so`. No binaries are included.
The [timing lab](lab/README.md) builds separately with `make -C lab test all`. Its transport is experimental. Close OpenRGB before running a wired benchmark.

### Test before installing

Quit every running OpenRGB instance, including the tray icon.
Then run:

```fish
python verify-linux.py
```

This uses a temporary OpenRGB config, disables ordinary detection and
autoconnection, and activates the plugin's built-in mock mode. It checks
registration and two per-key colors, without the plugin touching USB devices.
If it fails, do not install yet. Run `ldd ./AulaF75Max.so` to inspect dependencies.

After a successful mock test, back up the existing Linux OpenRGB config and
install the shared library via the OpenRGB plugin settings. Enable it if needed.
Connect over USB-C first and select Direct. The original device name, identifiers,
mode names and LED order are unchanged for profile compatibility. Actual
profile matching and effects playback must be tested with your installation.

If the plugin says Waiting despite the keyboard being attached, check the
keyboard's actual HID interfaces and their access permissions (hidraw/udev);
do not broaden device permissions or run OpenRGB with sudo. The original strict
VID/PID, interface, usage and report-descriptor checks remain. The receiver
static mode is not intended for continuous effects. Click Save To Device or
Apply only to deliberately write a persistent static profile.

### Linux startup and testing

For automatic Effects assignment, the keyboard plugin must register before
OpenRGB Effects loads. Check the startup log for the AULA registration line
before the Effects version line. On the tested Btrfs system, placing the
keyboard file in the plugin directory first fixed startup assignment.
A rescan can also refresh the list.

The tested v0.1.7 setup ran smoothly on direct USB. The monitor hub chain
sometimes produced HID errors and multi-second recovery pauses. The isolated
OpenRGB test also reported an active device thread on shutdown and exited
with a segmentation fault. Keep a rollback copy outside the plugin directory.

## Sources and license

The plugin is licensed GPL-2.0-or-later; see `LICENSE-GPL-2.0.txt`.

- [FallenG101 F75 Wireless](https://github.com/FallenG101/aula-f75-openrgb-wireless) provided the API 5 plugin pattern and worker approach.
- [OpenRGB](https://github.com/CalcProgrammer1/OpenRGB/tree/release_1.1) provides the plugin ABI.
- [VitalyArt Aula F75 Max Driver](https://github.com/VitalyArt/Aula-F75-Max-Driver) documents the wired live stream and receiver lighting table.
- [Ghost-CR F75 Initializer](https://github.com/Ghost-CR/F75_Initializer) documents the SONiX command/transport structure.
- [Aula Control](https://github.com/FaizAsta/Aula-Control) and [aula-driver](https://github.com/thibaultmiclo/aula-driver) provided independent protocol comparisons.
- [Official AULA F75 Max Windows driver](https://epomaker.com/blogs/software/epomaker-x-aula-f75-max-driver) provides the ANSI LED map; its actual wireless HID writes were captured in this project.
