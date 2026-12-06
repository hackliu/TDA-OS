CC ?= gcc
KVER ?= $(shell uname -r)
VERSION ?= 1.3.1
DEV ?= 0
BUILD_DATE ?= $(shell date +%Y-%m-%d)

BUILD := build
OBJDIR := $(BUILD)/obj
APP := $(BUILD)/app/tda-ui
INST := $(BUILD)/app/tda-install
INIT := $(BUILD)/init/init

CFLAGS := -O2 -g -Wall -Wextra -Wno-unused-parameter -std=gnu11 -MMD -MP \
          -Isrc -Ithird_party -I$(BUILD)/gen \
          -DTDA_VERSION='"$(VERSION)"' -DTDA_BUILD_DATE='"$(BUILD_DATE)"' \
          -DTDA_DEV=$(DEV) \
          $(shell pkg-config --cflags freetype2)
LDFLAGS := -static
LIBS := $(shell pkg-config --libs freetype2) -lpng16 -lz -lbz2 -lbrotlidec -lbrotlicommon -lm

APP_SRCS := util.c sha256.c config.c storage.c usb.c gfx.c font.c image.c \
            input.c ime.c ui.c main.c
APP_OBJS := $(addprefix $(OBJDIR)/,$(APP_SRCS:.c=.o))
INST_SRCS := util.c gfx.c font.c input.c install.c
INST_OBJS := $(addprefix $(OBJDIR)/,$(INST_SRCS:.c=.o))
INIT_OBJ := $(OBJDIR)/init.o

.PHONY: all app install init modules assets iso clean

all: app install init modules

$(OBJDIR):
	mkdir -p $(OBJDIR)
$(BUILD)/app $(BUILD)/init $(BUILD)/gen $(BUILD)/modules:
	mkdir -p $@

$(BUILD)/gen/defaults.h:
	mkdir -p $(BUILD)/gen
	python3 -I scripts/gen_defaults.py --out $@

$(BUILD)/gen/modules.h: | $(BUILD)/gen
	KVER=$(KVER) scripts/gen_modules.sh "$(KVER)" "$(BUILD)/modules" "$@"

$(OBJDIR)/%.o: src/%.c | $(OBJDIR) $(BUILD)/gen/defaults.h
	$(CC) $(CFLAGS) -c $< -o $@

app: $(APP)
$(APP): $(APP_OBJS) | $(BUILD)/app
	$(CC) $(LDFLAGS) -o $@ $(APP_OBJS) $(LIBS)

install: $(INST)
$(INST): $(INST_OBJS) | $(BUILD)/app
	$(CC) $(LDFLAGS) -o $@ $(INST_OBJS) $(LIBS)

init: $(INIT)
$(INIT): $(INIT_OBJ) | $(BUILD)/init $(BUILD)/gen/modules.h
	$(CC) $(LDFLAGS) -o $@ $(INIT_OBJ) $(LIBS) -lm
$(OBJDIR)/init.o: src/init.c | $(OBJDIR) $(BUILD)/gen/modules.h
	$(CC) $(CFLAGS) -c $< -o $@

modules: $(BUILD)/gen/modules.h

assets:
	@if [ ! -f assets/TdaSans.otf ] || [ ! -f assets/pinyin.bin ] || \
	    [ ! -f assets/logo.png ] || [ ! -f assets/Logo.png ] || \
	    [ ! -f assets/GB.png ] || [ ! -f assets/Login.png ]; then \
		echo "assets missing; run scripts/prepare_assets.sh" ; exit 1; \
	fi

iso: all assets
	KVER=$(KVER) VERSION=$(VERSION) scripts/build_iso.sh

-include $(APP_OBJS:.o=.d) $(INST_OBJS:.o=.d) $(INIT_OBJ:.o=.d)

clean:
	rm -rf $(OBJDIR) $(BUILD)/app $(BUILD)/init $(BUILD)/grub \
	       $(BUILD)/iso $(BUILD)/initramfs $(BUILD)/initrd.img \
	       $(BUILD)/efi.img $(BUILD)/modules $(BUILD)/gen/modules.h
