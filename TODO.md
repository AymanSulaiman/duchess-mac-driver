# TODO

- [ ] Submit the SDL mapping in `driver/gamecontrollerdb.txt` to
      [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB)
      (Mac OS X section, next to the other Hyperkin entries). It has to come
      from a person: that project doesn't accept AI-generated pull requests.
- [ ] Ask Apple for the DriverKit distribution entitlements: USB transport for
      vendor `0x2E24` and HID device.
- [ ] Once approved: set `idVendor` to `11812` in `driver/project.yml`, sign
      with Developer ID, notarize, and publish a GitHub release.
- [ ] Find a way into Apple's GameController framework (App Store games,
      browser cloud gaming). macOS doesn't hand third-party HID pads to it.
- [ ] Test other Hyperkin GIP pads (`0423`, Duke `0652`) and match them if they work.
