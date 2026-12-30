# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
# VNC client for iPhone and iPad on iOS 6 (armv7 + armv7s), built on Linux.
#   make ipa    -> build/VNCview.ipa
#   make deb    -> debs/io.github.drwerke.vncview_<VERSION>_iphoneos-arm.deb (Cydia; needs dpkg-deb)
#   make debcheck -> contents of the .deb (control, files, owners, md5sums, binary, personal data)
#   make check  -> architectures, minos, symbols, signature, Info.plist, resources, personal data
#   make tools  -> build/lginstall (for tools/phone_install.sh)
#   make test   -> host tests (tests/run.sh)
#   make clean
# TC: folder with the Theos toolchain (linux/iphone) and iPhoneOS9.3.sdk (see tools/setup_toolchain.sh and README).
TC ?= ../legacygram/toolchain
B := $(TC)/linux/iphone/bin/
SDK ?= $(TC)/iPhoneOS9.3.sdk
# Static libavcodec + libavutil with the H.264 decoder only, one folder per architecture (tools/build_ffmpeg.sh).
FFMPEG ?= $(TC)/ffmpeg
FFLIBS = $(FFMPEG)-$(1)/lib/libavcodec.a $(FFMPEG)-$(1)/lib/libavutil.a
BUILD := build
ARCHS := armv7 armv7s
NAME := VNCview
VERSION := 0.4.0
BUNDLE := io.github.drwerke.vncview
FLAGS = -target $(1)-apple-ios6.0 -arch $(1) -isysroot $(SDK) -miphoneos-version-min=6.0
# Bug of clang 11 (the compiler of this toolchain) on armv7: its last instruction scheduler can swap a store and a load of
# the same address, so the program reads a stale value or crashes. These options turn off that pass and the alias analysis
# it relies on. Keep them for every file compiled with this clang.
SAFE := -mllvm -enable-aa-sched-mi=false -mllvm -post-RA-scheduler=false
WARN := -Wall -Wextra -Wno-unused-parameter -Werror=unguarded-availability -Werror=implicit-function-declaration
INC := -Isrc
FRAMEWORKS := -framework UIKit -framework Foundation -framework CoreGraphics -framework QuartzCore \
              -framework ImageIO -framework Security -framework AudioToolbox -framework CoreMedia -framework CoreVideo
CSRC := $(wildcard src/*.c)
MSRC := $(wildcard app/*.m)
HDR := $(wildcard src/*.h app/*.h)
OBJS = $(patsubst src/%.c,$(BUILD)/$(1)/%.o,$(CSRC)) $(patsubst app/%.m,$(BUILD)/$(1)/%.o,$(MSRC))
# res/artwork.png is for the README only, it does not go into the app
IMAGES := $(filter-out res/artwork.png,$(wildcard res/*.png))
LPROJ := $(wildcard res/*.lproj)
APP := $(BUILD)/Payload/$(NAME).app
PLIST := app/Info.plist
ENTITLEMENTS := app/entitlements.plist
DEB := debs/$(BUNDLE)_$(VERSION)_iphoneos-arm.deb

.PHONY: all ipa deb check debcheck tools test clean
all: ipa

define ARCH_RULES
$(BUILD)/$(1)/%.o: src/%.c $(HDR)
	@mkdir -p $$(@D)
	$(B)clang $(call FLAGS,$(1)) -std=gnu99 -O2 $(SAFE) $(WARN) $(INC) -DVV_HAVE_FFMPEG -isystem $(FFMPEG)-$(1)/include $$(EXTRA) -c $$< -o $$@
$(BUILD)/$(1)/%.o: app/%.m $(HDR)
	@mkdir -p $$(@D)
	$(B)clang $(call FLAGS,$(1)) -x objective-c -std=gnu99 -O2 -fobjc-arc $(SAFE) $(WARN) $(INC) $$(EXTRA) -c $$< -o $$@
# no -fobjc-arc when linking: it would look for libarclite
$(BUILD)/$(1)/$(NAME): $(call OBJS,$(1)) $(call FFLIBS,$(1))
	$(B)clang $(call FLAGS,$(1)) -Wl,-dead_strip -fuse-ld=$(abspath $(B)ld) -o $$@ $$(filter %.o %.a,$$^) -lm -lz $(FRAMEWORKS) 2>$$@.log; \
	  rc=$$$$?; grep -vE 'built for iOS Simulator|iOS 6.0.0 is deprecated' $$@.log >&2; exit $$$$rc
endef
$(foreach a,$(ARCHS),$(eval $(call ARCH_RULES,$(a))))

$(foreach a,$(ARCHS),$(call FFLIBS,$(a))):
	@echo "missing $@: build it with tools/build_ffmpeg.sh (see README)" >&2; exit 1

ipa: $(foreach a,$(ARCHS),$(BUILD)/$(a)/$(NAME))
	rm -rf $(BUILD)/Payload $(BUILD)/$(NAME).ipa
	mkdir -p $(APP)
	$(B)lipo -create -output $(APP)/$(NAME) $^
	$(B)strip -S -x $(APP)/$(NAME)
	sed -e 's/@NAME@/$(NAME)/g' -e 's/@VERSION@/$(VERSION)/g' -e 's/@BUNDLE@/$(BUNDLE)/g' $(PLIST) > $(APP)/Info.plist
	cp $(IMAGES) LICENSE THIRD_PARTY.md third_party/COPYING.LGPLv2.1 $(APP)/
	$(if $(LPROJ),cp -r $(LPROJ) $(APP)/)
	python3 -I tools/neutral_paths.py $(APP)/$(NAME)
	$(B)ldid -S$(ENTITLEMENTS) -I$(BUNDLE) $(APP)/$(NAME)
	cd $(BUILD) && zip -qryX $(NAME).ipa Payload
	@ls -l $(BUILD)/$(NAME).ipa

check: ipa
	sh tools/check.sh $(APP) $(B) $(NAME) $(BUNDLE)
	python3 -B tools/check_private.py $(APP)

# same signed binary as the .ipa; rounded icons from res/deb (tools/make_deb_icons.py)
deb: ipa
	sh tools/make_deb.sh $(APP) $(VERSION)

debcheck: deb
	sh tools/check_deb.sh $(DEB) $(APP) $(B) $(VERSION)

tools:
	@mkdir -p $(BUILD)
	$(B)clang $(call FLAGS,armv7) -O2 $(SAFE) -Wall -Wextra -Wl,-dead_strip -fuse-ld=$(abspath $(B)ld) -framework CoreFoundation -o $(BUILD)/lginstall tools/lginstall/lginstall.c
	$(B)ldid -Stools/lginstall/entitlements.plist $(BUILD)/lginstall

test:
	TC=$(abspath $(TC)) tests/run.sh

clean:
	rm -rf $(BUILD) debs
