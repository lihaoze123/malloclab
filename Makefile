#
# Students' Makefile for the Malloc Lab
#
TEAM = bovik
VERSION = 1
HANDINDIR = /afs/cs.cmu.edu/academic/class/15213-f01/malloclab/handin

CC = gcc
CFLAGS = -Wall -O2 -m64
LOG_DIR = third_party/log.c
LOG_LEVEL ?= LOG_DEBUG
DEBUG_CFLAGS = -Wall -O0 -g3 -m64 -DENABLE_LOGGING \
	-DLOG_LEVEL=$(LOG_LEVEL) -I$(LOG_DIR)

OBJS = mdriver.o mm.o memlib.o fsecs.o fcyc.o clock.o ftimer.o
DEBUG_OBJS = $(OBJS:.o=.debug.o) $(LOG_DIR)/log.debug.o

mdriver: $(OBJS)
	$(CC) $(CFLAGS) -o mdriver $(OBJS)

debug: mdriver-debug

mdriver-debug: $(DEBUG_OBJS)
	$(CC) $(DEBUG_CFLAGS) -o $@ $(DEBUG_OBJS)

%.debug.o: %.c FORCE
	$(CC) $(DEBUG_CFLAGS) -c -o $@ $<

mdriver.o: mdriver.c fsecs.h fcyc.h clock.h memlib.h config.h mm.h
memlib.o: memlib.c memlib.h
mm.o: mm.c mm.h memlib.h
mm.debug.o: mm.c mm.h memlib.h $(LOG_DIR)/log.h
$(LOG_DIR)/log.debug.o: $(LOG_DIR)/log.c $(LOG_DIR)/log.h
fsecs.o: fsecs.c fsecs.h config.h
fcyc.o: fcyc.c fcyc.h
ftimer.o: ftimer.c ftimer.h config.h
clock.o: clock.c clock.h

handin:
	cp mm.c $(HANDINDIR)/$(TEAM)-$(VERSION)-mm.c

clean:
	rm -f *~ *.o $(LOG_DIR)/*.o mdriver mdriver-debug

.PHONY: clean debug FORCE
