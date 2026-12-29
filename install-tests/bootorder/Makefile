include ../mk/domain.mk

# Boot/shutdown ordering: SEQUENCE low to high first, then DEPENDSON
# before dependents, administrative servers first at boot and last at
# shutdown; -p parallel boot, -w no-wait boot, tmshutdown -w escalation.

check: server tuxconfig
	-rm -f ULOG.* done_sleep.txt
	-tmipcrm -y
	# external orphans from an interrupted run would boot as
	# "Duplicate server" and skew every ordering assertion below
	-for p in `pgrep -f '[S]VC[ABCD] -g 1'`; do kill -9 $$p 2>/dev/null; done
	# default boot: SVCC,SVCD (SEQUENCE) then SVCA,SVCB (DEPENDSON)
	$(TIMEOUT) 60 tmboot -y > boot.log 2>&1
	test "`sed -n 's/.*\(exec SVC[A-D]\).*/\1/p' boot.log | tr '\n' ' '`" = \
	    "exec SVCC exec SVCD exec SVCA exec SVCB "
	# default shutdown: reverse for plain servers, SEQUENCE high to low,
	# BBL last
	$(TIMEOUT) 60 tmshutdown -y > shut.log 2>&1
	test "`sed -n 's/.*\(Server Id = [0-9][0-9]*\).*/\1/p' shut.log | tr '\n' ' '`" = \
	    "Server Id = 1 Server Id = 2 Server Id = 4 Server Id = 3 Server Id = 0 "
	# -w boots without waiting for the 5s of init sleeps and warns
	# about the not-yet-active dependency
	-rm -f ULOG.*
	$(TIMEOUT) 4 tmboot -y -w > bootw.log 2>&1
	grep -q 'WARNING: GRP1.SVCB depends on GRP1.SVCA' bootw.log
	sleep 6
	$(TIMEOUT) 60 tmshutdown -y > /dev/null 2>&1
	# -p 2 boots in parallel but SVCB still waits for SVCA
	-rm -f ULOG.*
	$(TIMEOUT) 60 tmboot -y -p 2 > bootp.log 2>&1
	test "`sed -n 's/.*\(exec SVC[A-D]\).*/\1/p' bootp.log | tr '\n' ' '`" = \
	    "exec SVCC exec SVCD exec SVCA exec SVCB "
	# -h prints usage and does not touch IPC
	tmboot -h > help.log 2>&1
	grep -q '^exec ' help.log; test $$? -ne 0
	# tmshutdown -w 2 escalates wedged servers to SIGTERM/SIGKILL and
	# still exits 0 once the process is gone (pinned on 12.2.2)
	echo 8 > done_sleep.txt
	$(TIMEOUT) 60 tmboot -y > /dev/null 2>&1
	# the escalation exit code is nonzero (pinned on 12.2.2)
	$(TIMEOUT) 90 tmshutdown -y -w 2 > shutw.log 2>&1; test $$? -ne 0
	grep -q 'Server Id = 1 Group Id = 1:  timeout' shutw.log
	grep -q 'Server Id = 1 Group Id = 1:  SIGTERM ... SIGKILL' shutw.log
	rm -f done_sleep.txt
	# a failed server with dependents asks before booting them; EOF
	# answers no and the dependent is skipped
	-tmipcrm -y
	tmloadcf -y ubbconfig
	mv SVCA SVCA.bak
	$(TIMEOUT) 60 tmboot -y < /dev/null > bootfail.log 2>&1
	grep -q 'boot dependent servers anyway' bootfail.log
	grep -q 'exec SVCB' bootfail.log; test $$? -ne 0
	mv SVCA.bak SVCA
	-tmshutdown -y -k KILL
	-tmipcrm -y

server: server.c
	buildserver -o $@ -f $< -s ECHO -v -f "$(FUX_NOASNEEDED)"
	for n in SVCA SVCB SVCC SVCD; do cp server $$n; done

clean:
	-rm -f *.o ubbconfig tuxconfig server SVCA SVCB SVCC SVCD ULOG.* \
	    stdout stderr access.* boot*.log shut*.log help.log done_sleep.txt

