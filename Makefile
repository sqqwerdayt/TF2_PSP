TARGET = TF2_PSP
OBJS = main.o

CFLAGS = -O2 -G0 -Wall
LIBS = -lpspgum -lpspgu -lm

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Team Fortress 2 PSP

PSPSDK=$(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

main.o: stb_image.h

stb_image.h:
 curl -sL https://githubusercontent.com -o stb_image.h
