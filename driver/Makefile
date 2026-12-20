export DEVELOPER_DIR ?= /Applications/Xcode.app/Contents/Developer
TMP := $(shell mktemp -d)

# Build, signed with the team in project.yml (Xcode creates the profiles).
build: Duchess.xcodeproj
	xcodebuild -project Duchess.xcodeproj -scheme DuchessInstaller -configuration Debug \
		-derivedDataPath build -allowProvisioningUpdates -allowProvisioningDeviceRegistration build

Duchess.xcodeproj: project.yml
	xcodegen

# Driver extensions only activate from /Applications.
install: build
	rm -rf /Applications/DuchessInstaller.app
	cp -R build/Build/Products/Debug/DuchessInstaller.app /Applications/
	/Applications/DuchessInstaller.app/Contents/MacOS/DuchessInstaller

uninstall:
	/Applications/DuchessInstaller.app/Contents/MacOS/DuchessInstaller --uninstall

test:
	cc -Wall -Wextra -o $(TMP)/test_gip test_gip_report.c && $(TMP)/test_gip

.PHONY: build install uninstall test
