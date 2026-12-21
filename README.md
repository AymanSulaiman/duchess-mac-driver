# duchess-mac-driver

A macOS driver for the **Hyperkin DuchesS** wired controller (USB `2e24:0424`).
The DuchesS speaks Microsoft's Xbox One protocol (GIP), which macOS only supports
for Microsoft's own controllers. Plugged in, it is ignored. This driver wakes it
up and presents it to macOS as a standard HID game pad, so games, emulators and
anything else that reads game pads can see it.

## Status

Works on Apple Silicon (macOS 27): every button, both sticks, both triggers,
the Xbox button and the Share button. Tested in an SDL3 game (Dusklight 2.0.4).

- Games using SDL (most ports, emulators and Steam games) need the SDL mapping
  in [`driver/gamecontrollerdb.txt`](driver/gamecontrollerdb.txt) until it ships
  in [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB).
  Put it where the game loads `gamecontrollerdb.txt`, or set
  `SDL_GAMECONTROLLERCONFIG` to its contents.
- Apple's GameController framework (App Store games, browser cloud gaming) does
  not see the pad: macOS only hands third-party HID game pads to it through
  its own controller database.
- Downloads: no prebuilt release yet. Distributing a DriverKit driver needs
  Apple's approval for distribution entitlements, which this project doesn't
  have yet. Until then you have to build it yourself (below).

Only the DuchesS `2e24:0424` is matched. Other Hyperkin pads (`0423`, Duke `0652`)
use the same protocol and probably work if you add their product ID to
`driver/project.yml`; they are untested.

## How it works

`DuchessDriver.dext` is a DriverKit extension that:

1. matches the controller and selects its USB configuration (macOS leaves it unconfigured),
2. turns the headset audio interface off, as Linux does,
3. sends the GIP start-up packets: power on, LED on, auth done,
4. keeps one read queued on the input endpoint, and
5. translates each GIP input packet into a HID game-pad report
   (`driver/DuchessDriver/gip_report.h`).

`DuchessInstaller.app` asks macOS to activate the driver.

## Build and install from source

You need Xcode, [XcodeGen](https://github.com/yonaskolb/XcodeGen)
(`brew install xcodegen`) and a **paid Apple Developer account**. Development
DriverKit signing is granted automatically to paid accounts. Your Mac is
registered to your account on the first build.

1. Make the project yours. Bundle IDs are unique across Apple, so replace
   `com.aymansulaiman` with your own prefix and `U6CH84KH3U` with your team ID in:
   - `driver/project.yml`
   - `driver/DuchessInstaller/main.swift` (`driverID`)
2. Build and install:
   ```sh
   make -C driver install
   ```
   This copies `DuchessInstaller.app` to `/Applications` (macOS only activates
   drivers from there) and requests activation.
3. Approve it in **System Settings > General > Login Items & Extensions >
   Driver Extensions**, then unplug and replug the controller.

Uninstall with `make -C driver uninstall`, then delete
`/Applications/DuchessInstaller.app`.

The driver's own logs are redacted by macOS. To check it is running:

```sh
ioreg -l -r -n "Hyperkin DuchesS" | grep Duchess   # DuchessStatus = "running"
```

## Probe

`probe/gip_probe` talks to the controller over libusb, with no driver
installed. It's useful for checking the protocol or a new controller.

```sh
brew install libusb
make -C probe
probe/gip_probe          # decoded buttons
probe/gip_probe --raw    # every packet in hex
```

Quit it with Ctrl-C. Uninstall the driver first, or the probe can't claim the device.

## Tests

```sh
make -C driver test      # GIP -> HID translation and report descriptor size
probe/gip_probe --selftest
```

## Credits

The protocol details come from the Linux drivers
[xpad](https://github.com/torvalds/linux/blob/master/drivers/input/joystick/xpad.c)
and [xone](https://github.com/dlundqvist/xone). No code was copied from them.

## License

[MIT](LICENSE).

Hyperkin, DuchesS and Xbox are trademarks of their respective owners. This
project is not affiliated with or endorsed by them.
