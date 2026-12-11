TARGET = animori
OBJS = src/main.o src/ui/render.o src/ui/screens.o src/anime/catalog.o src/storage/storage.o src/input/input.o src/input/keyboard.o src/network/net.o src/player/player.o src/qrcodegen.o src/test/selftest.o
INCDIR = include
CFLAGS = -O2 -G0 -Wall -Wextra -std=gnu99
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)
LIBDIR =
LDFLAGS =
LIBS = -Wl,--start-group -lcjson -ljpeg -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz -lpthreadglue -lpthread -lcglue -lc -lm -Wl,--end-group -lpsputility -lpsprtc -lpspnet_inet -lpspnet_resolver -lpspaudio -lpsppower -lpspwlan -lpspuser
BUILD_PRX = 1
PSP_FW_VERSION = 660
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Animori PSP
PSPSDK := $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
