# Makefile to make z80 macro assembler.

# The sources are pre-ANSI C from the 1980s; the flags below let a
# modern clang or gcc compile them. Requires yacc or bison.
CC=cc
CFLAGS = -O2 -std=gnu89 -w -Wno-return-mismatch -Wno-error=int-conversion \
         -Wno-error=incompatible-pointer-types \
         -Wno-error=implicit-function-declaration -Wno-error=implicit-int

all:	zmac zdis

zmac:	y.tab.o mio.o
	$(CC) $(CFLAGS) -o zmac y.tab.o mio.o

y.tab.c: zmac.y
	yacc zmac.y

zdis:	zdis.o
	$(CC) $(CFLAGS) -o zdis zdis.o

install:
	install -s zmac /usr/local/bin
	install -s zdis /usr/local/bin

install_man:
	cp zmac.1 /usr/man/manl/zmac.l
	cp zdis.1 /usr/man/manl/zdis.l

clean:
	rm -f zdis zmac zdis.o zmac.o mio.o y.tab.c y.tab.o a.out core

shar: zmac.shar.1 zmac.shar.2

zmac.shar.1: Makefile zmac.y mio.c zmac.1 zdis.1
	shar -vc Makefile zmac.y mio.c zmac.1 zdis.1 > zmac.shar.1

zmac.shar.2: zdis.c serial.z serial.hex
	shar -vc zdis.c serial.z serial.hex > zmac.shar.2
