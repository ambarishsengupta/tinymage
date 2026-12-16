CC = clang
CFLAGS = -Oz -Wall -Wextra -Werror -mmacosx-version-min=12.0
FRAMEWORKS = -framework Cocoa -framework ImageIO -framework UniformTypeIdentifiers -framework CoreGraphics
MACFLAGS = $(CFLAGS) -fobjc-arc $(FRAMEWORKS) -lz
RELEASE = -flto -Wl,-dead_strip,-objc_stubs_small
STAGE = /private/tmp/tinymage-stage-$(shell id -u)
APP = $(STAGE)/TinyMage.app/Contents
MACSRC = mac/Main.m mac/Canvas.m mac/Folder.m mac/Image.m core/tiny.c
HEADERS = mac/Canvas.h mac/Folder.h mac/Image.h core/tiny.h

.PHONY: mac test icons windows
mac: dist/TinyMage.app/Contents/MacOS/TinyMage
dist/TinyMage.app/Contents/MacOS/TinyMage: $(MACSRC) $(HEADERS) assets/TinyMage.icns mac/Info.plist Makefile
	mkdir -p $(APP)/MacOS $(APP)/Resources
	cp mac/Info.plist $(APP)/
	cp assets/TinyMage.icns $(APP)/Resources/
	$(CC) $(MACFLAGS) $(MACSRC) $(RELEASE) -o $(APP)/MacOS/TinyMage
	strip -x $(APP)/MacOS/TinyMage
	codesign --force --sign - --timestamp=none $(STAGE)/TinyMage.app
	mkdir -p dist
	ditto --noextattr $(STAGE)/TinyMage.app dist/TinyMage.app
	codesign --verify dist/TinyMage.app
	codesign --verify --strict $(STAGE)/TinyMage.app
	ditto -c -k --keepParent --norsrc --noextattr $(STAGE)/TinyMage.app dist/TinyMage-mac.zip

icons:
	mkdir -p build assets
	$(CC) $(MACFLAGS) mac/Icon.m -o build/icon
	build/icon

test:
	mkdir -p build
	$(CC) $(CFLAGS) tests/core.c core/tiny.c -o build/test-core
	build/test-core
	$(CC) $(MACFLAGS) tests/mac.m mac/Image.m core/tiny.c -o build/test-images
	build/test-images

windows:
	sh windows/build.sh

.PHONY: harness
harness: mac
	mkdir -p build
	ditto --noextattr dist/TinyMage.app/Contents $(STAGE)/Smoke.app/Contents
	plutil -replace CFBundleIdentifier -string app.tinymage.uitest $(STAGE)/Smoke.app/Contents/Info.plist
	$(CC) $(MACFLAGS) -DTM_TEST $(MACSRC) $(RELEASE) -o $(STAGE)/Smoke.app/Contents/MacOS/TinyMage
	codesign --force --sign - --timestamp=none $(STAGE)/Smoke.app
	ditto --noextattr $(STAGE)/Smoke.app build/Smoke.app
	$(CC) $(MACFLAGS) tests/launch.m -o build/test-launch


WEBP_PREFIX ?= $(shell brew --prefix webp)
.PHONY: test-webp
test-webp: test
	cwebp -quiet build/alpha.png -o build/sample.webp
	build/test-images
	$(CC) $(filter-out -mmacosx-version-min=%,$(CFLAGS)) -I"$(WEBP_PREFIX)/include" tests/webp.c windows/webp.c core/tiny.c -L"$(WEBP_PREFIX)/lib" -lwebpdemux -lwebpdecoder -o build/test-webp
	build/test-webp

.PHONY: ux-fixtures
ux-fixtures: harness test-webp
	mkdir -p "build/Browse/Fake.jpg"
	cp build/alpha.png "build/Browse/Frame 1.png"
	cp build/photo.jpg "build/Browse/Frame 2.JPG"
	printf broken > "build/Browse/Frame 3.jpg"
	cp build/sample.webp "build/Browse/Frame 10.webp"
	cp build/alpha.png "build/Browse/.hidden.png"
	cp build/alpha.png "build/Browse/Frame 4.txt"
