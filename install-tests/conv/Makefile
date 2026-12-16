# extra @PLACEHOLDERS@ expanded by ../mk/domain.mk
UBB_EXTRA_SED = | sed 's|@THREADLINE@|$(THREADLINE)|'

include ../mk/domain.mk

# a conversational service blocks in tprecv; fuxedo serves it from a
# dispatch thread pool, which must be configured. Oracle runs
# conversational services on their own thread and wants a
# single-context server here.
ifneq ($(wildcard $(TUXDIR)/bin/fux),)
THREADLINE = MINDISPATCHTHREADS=2 MAXDISPATCHTHREADS=2
BOOTWAIT = 3
else
THREADLINE =
# 22.1 returns from tmboot well before the bulletin board is ready;
# the first client call needs the wait
BOOTWAIT = 10
endif

check: server client tuxconfig
	-rm -f ULOG.*
	-tmipcrm -y
	-tmboot -y
	sleep $(BOOTWAIT)
	$(TIMEOUT) 120 ./client basic
	$(TIMEOUT) 120 ./client fail
	$(TIMEOUT) 120 ./client cdiscon
	$(TIMEOUT) 120 ./client srvfirst
	$(TIMEOUT) 120 ./client negative
	$(TIMEOUT) 120 ./client large
	tmshutdown -y
	-tmshutdown -y -k KILL
	grep -q ':TEST: BASIC OK' ULOG.*
	grep -q ':TEST: FAIL OK' ULOG.*
	grep -q ':TEST: CDISCON OK' ULOG.*
	grep -q ':TEST: SRVFIRST OK' ULOG.*
	grep -q ':TEST: NEGATIVE OK' ULOG.*
	grep -q ':TEST: LARGE OK' ULOG.*
	grep -q ':TEST: ECHO recv len=7 revent=0x20 data=hello2' ULOG.*
	egrep ':TEST: SLEEP (second recv rc=-1 revent=0x1|disconnect in first recv rc=-1 revent=0x1)' ULOG.* >/dev/null

server: server.c
	buildserver -o $@ -f $< -s ECHO -s FAILSVC -s SLEEP -s SENDFIRST -s ECHOBIG -v -f "$(FUX_NOASNEEDED)"

client: client.c
	buildclient -o $@ -f $< -v -f "$(FUX_NOASNEEDED)"

clean:
	-rm -f *.o ubbconfig tuxconfig client server ULOG.* stdout stderr access.*

