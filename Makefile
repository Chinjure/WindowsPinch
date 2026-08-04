CC = x86_64-w64-mingw32-gcc
WR = windres
CFLAGS = -nostdlib -Os -m64 -march=x86-64 -mtune=generic \
         -lmsvcrt -lkernel32 -luser32 -lgdi32 -lcomctl32 -lshell32 -ladvapi32 \
         -fgcse-sm -fgcse-las -fno-plt \
         -Wl,-dynamicbase,-nxcompat,--no-seh,--relax \
         -D__USE_MINGW_ANSI_STDIO=0 -fshort-enums \
         -Wall -Wno-unused-function \
         -fno-exceptions -fno-dwarf2-cfi-asm -fno-asynchronous-unwind-tables \
         -mwindows -eEntryPoint

WindowPinch.exe: windowpinch.c windowpinchr.o entry.o
	$(CC) -o $@ windowpinch.c windowpinchr.o entry.o $(CFLAGS)

windowpinchr.o: windowpinch.rc WindowPinch.ico
	$(WR) windowpinch.rc windowpinchr.o

entry.o: entry.s
	$(CC) -c -o $@ entry.s

clean:
	rm -f WindowPinch.exe windowpinchr.o entry.o
