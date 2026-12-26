include ../mk/domain.mk

# the FML32 filter in the selftest resolves TA_OPERATION by name
export FLDTBLDIR32:=$(TUXDIR)/udataobj
export FIELDTBLS32:=tpadm

ifneq ($(wildcard $(TUXDIR)/bin/fux),)
FUXEDO = yes
else
FUXEDO =
endif

check: client victim recorder tuxconfig
	-rm -f ULOG.* hold.out bcast.*
	-tmipcrm -y
	-tmboot -y
	sleep 3
	./client self
	./client flags
	( ./client blisten - bcast.D & ld=$$!; ./client blisten - bcast.E & le=$$!; sleep 2; ./client btrigger all; wait $$ld; wait $$le )
	grep -q '^GOT toall$$' bcast.D
	grep -q '^GOT toall$$' bcast.E
ifdef FUXEDO
	( ./client esub > esub.out & es=$$!; sleep 2; echo printevents | tmadmin -r > pe.out; wait $$es )
	grep -q 'TEST_EVENT' pe.out
	( ./client blisten listenerA bcast.A & la=$$!; ./client blisten listenerC bcast.C & lc=$$!; sleep 2; ./client btrigger targeted; wait $$la; wait $$lc )
	grep -q '^GOT targeted$$' bcast.A
	grep -q '^NONE$$' bcast.C
	# the BBL posts the .SysServer* catalog on server death/restart:
	# a wildcard subscriber with unsolicited delivery sees the restart
	# event, and a monitoring-style service subscription (the mibsrv
	# pattern: evctl.name1, class implicit) receives the buffer
	( ./client svcsub > svcsub.out & ss=$$!; sleep 2; ./client syslisten sys.out & sl=$$!; sleep 2; kill -9 `pgrep -x victim`; wait $$ss; wait $$sl )
	grep -q '.SysServerRestarting' sys.out
	grep -q '.SysServerRestarting' evrec.out
	grep -q 'state changed to RESTARTING' evrec.out
	grep -q 'srv=\[victim\]' evrec.out
	grep -q ':TEST: SVCSUB DONE' ULOG.*
endif
	tmshutdown -y
	-tmshutdown -y -k KILL
	tmboot -y
	sleep 3
	./client self
	tmshutdown -y
	-tmshutdown -y -k KILL
	grep -q ':TEST: SELFTEST OK' ULOG.*
	test `grep -c ':TEST: SELFTEST OK' ULOG.*` -eq 2
	grep -q 'TA_SUBSCRIPTION_HANDLE' tmusrevt.dat
	# flag-validation pins (values pinned against Oracle 12.2.2):
	# posting/notify/broadcast ignore the flag word; subscribe rejects
	# unknown bits and bare TPEVPERSIST, accepts both classes
	grep -q ':TEST: tppost_flags rc=0' ULOG.*
	grep -q ':TEST: tpnotify_flags rc=0' ULOG.*
	grep -q ':TEST: tpbroadcast_flags rc=0' ULOG.*
	grep -q ':TEST: subscribe_badbit rc=-1 tperrno=4' ULOG.*
	grep -q ':TEST: subscribe_both rc=1000000' ULOG.*
	grep -q ':TEST: subscribe_persist rc=-1 tperrno=4' ULOG.*
	grep -q ':TEST: tpbegin_ok rc=1 tperrno=0' ULOG.*
	grep -q ':TEST: tpbegin_flags rc=-1 tperrno=4' ULOG.*
	grep -q ':TEST: tpcommit_flags rc=-1 tperrno=4' ULOG.*
	grep -q ':TEST: tpabort_flags rc=-1 tperrno=4' ULOG.*

client: client.c
	buildclient -o $@ -f $< -v -f "-g $(FUX_NOASNEEDED)"

# one source, two personalities: the recorder hosts EVTREC, the victim
# is the restartable server whose death drives the .SysServer* checks
victim: evtserver.c
	buildserver -o $@ -f $< -v -f "$(FUX_NOASNEEDED)"

recorder: evtserver.c
	buildserver -o $@ -f $< -s EVTREC -v -f "-DRECORDER $(FUX_NOASNEEDED)"

clean:
	-rm -f ubbconfig tuxconfig client victim recorder ULOG.* stdout stderr hold.out hold.pid bcast.* esub.out pe.out tmusrevt.dat sys.out svcsub.out evrec.out

