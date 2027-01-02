# DirectVideo Makefile (MinGW-w64, x64 static build)
CC      ?= x86_64-w64-mingw32-gcc
WINDRES ?= x86_64-w64-mingw32-windres

TARGET   := directvideo.exe
SRC      := src/main.c src/player.c src/hooks.c
OBJ      := $(SRC:.c=.o)
RES_SRC  := res/app.rc
RES_OBJ  := res/app.o

CFLAGS_COMMON := -std=c11 -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -Wall -Wextra -Isrc
LDFLAGS       := -mwindows -municode -static -static-libgcc
LIBS          := -lmfplat -lmf -lmfuuid -lshlwapi -lshell32 -luser32 -lgdi32 -lole32 -loleaut32 -ladvapi32 -luuid

.PHONY: all release clean

all: CFLAGS := $(CFLAGS_COMMON) -g -O0
all: $(TARGET)

release: CFLAGS := $(CFLAGS_COMMON) -O2
release: LDFLAGS += -s
release: $(TARGET)

$(RES_OBJ): $(RES_SRC) res/app.manifest res/video.mp4
	$(WINDRES) -Ires -O coff $< -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(OBJ) $(RES_OBJ)
	$(CC) $(OBJ) $(RES_OBJ) -o $@ $(LDFLAGS) $(LIBS)

ifeq ($(OS),Windows_NT)
clean:
	powershell -NoProfile -Command "Remove-Item -Force -ErrorAction SilentlyContinue 'src/*.o','res/*.o','$(TARGET)'; exit 0"
else
clean:
	rm -f $(OBJ) $(RES_OBJ) $(TARGET)
endif
