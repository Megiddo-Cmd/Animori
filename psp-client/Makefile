TARGET = animori-browser
OBJS = src/main.o src/ui/render.o src/ui/screens.o src/input/input.o src/input/keyboard.o src/network/net.o src/storage/storage.o src/browser/browser.o
INCDIR = include
CFLAGS = -O2 -G0 -Wall -Wextra -std=gnu99
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)
LIBDIR =
LDFLAGS =
LIBS = -Wl,--start-group -ljpeg -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz -lpthreadglue -lpthread -lcglue -lc -lm -Wl,--end-group -lpsputility -lpsprtc -lpspnet_inet -lpspnet_resolver -lpsppower -lpspwlan -lpspuser
BUILD_PRX = 1
PSP_FW_VERSION = 660
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Animori Browser
PSPSDK := $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
