include ../mk/domain.mk

export QMCONFIG := $(CURDIR)/QUE

# a corrupt message file (torn write, disk damage) must not be
# delivered as an empty message nor wedge the queue head: the reader
# quarantines it dot-prefixed and moves on. fuxedo-only: the on-disk
# queue layout is ours.
check: server client tuxconfig
	-rm -f ULOG.*
	-rm -rf QUE
	-tmshutdown -y 2>/dev/null
	-tmipcrm -y 2>/dev/null
	mkdir -p QUE
	printf 'crdl QUE 0 500\nqspacecreate QSPACE 47698 100 6 4 9 10 errque n 16\nqopen QSPACE\nqcreate DQ fifo none 2 30 80%% 0%% -\n' | qmadmin > /dev/null
	tmboot -y
	sleep 3
	./client e
	printf 'GARBAGE not a fuxedo message' > QUE/QSPACE/DQ/050.0000000000000002
	printf 'FUXQ1\ncorrid:\npriority:abc\n\nx' > QUE/QSPACE/DQ/050.0000000000000003
	printf 'FUXQ1\ncorrid:aa' > QUE/QSPACE/DQ/050.0000000000000004
	: > QUE/QSPACE/DQ/050.0000000000000005
	./client e
	./client g
	./client g
	./client x
	test `ls -a QUE/QSPACE/DQ/ | grep -c '^\.bad-'` -eq 4
	grep -c 'quarantined' ULOG.* | grep -q '^4$$'
	tmshutdown -y
	-tmshutdown -y -k KILL

server: server.c
	buildserver -o $@ -f $< -s PING -v -f "$(FUX_NOASNEEDED)"

client: client.c
	buildclient -o $@ -f $< -v -f "$(FUX_NOASNEEDED)"

clean:
	-tmshutdown -y 2>/dev/null
	-tmipcrm -y 2>/dev/null
	-rm -rf *.o ubbconfig tuxconfig client server ULOG.* stdout stderr QUE

