gip_probe: gip_probe.c
	cc -Wall -O2 -o $@ $< $$(pkg-config --cflags --libs libusb-1.0)
hid_watch: hid_watch.c
	cc -Wall -O2 -o $@ $< -framework IOKit -framework CoreFoundation
