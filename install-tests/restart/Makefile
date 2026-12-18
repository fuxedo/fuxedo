include ../mk/domain.mk

check: restartme client tuxconfig
	-rm -f ULOG.*
	-tmshutdown -y 2>/dev/null
	-tmipcrm -y 2>/dev/null
	-sleep 2
	tmboot -y
	sleep 3
	./client
	kill -9 `pgrep -x restartme | head -1`
	sh waitup.sh
	# daemons never hold the booting terminal as stdin, respawns included
	# (AIX procfs exposes neither fd links nor a readlink command; the
	# pinned behavior is exercised on the Linux and Solaris CI legs)
	@p=`pgrep -x restartme | head -1`; \
	if [ "`uname -s`" = SunOS ]; then \
	  dev=`ls -lL /dev/null | awk '{print $$5$$6}'`; \
	  pfiles $$p | grep " 0: S_IFCHR.*rdev:$$dev" >/dev/null; \
	elif [ "`uname -s`" != AIX ]; then \
	  test "`readlink /proc/$$p/fd/0`" = /dev/null; \
	fi
	./client
	kill -9 `pgrep -x restartme | head -1`
	sh waitup.sh
	./client
	# MAXGEN=2 spent within GRACE: the third death is final
	kill -9 `pgrep -x restartme | head -1`
	sleep 5
	./client 2>/dev/null; test $$? -ne 0
	# fuxedo ULOG assertions (own wording; Oracle wording differs)
	grep -q '[!:]BBL\..*: Restarting restartme -g 1 -i 1, generation 2' ULOG.*
	grep -q '[!:]BBL\..*: Restarting restartme -g 1 -i 1, generation 3' ULOG.*
	grep -q '[!:]BBL\..*: Not restarting restartme -g 1 -i 1' ULOG.*
	tmshutdown -y
	-tmshutdown -y -k KILL
	# a clean shutdown must not trigger a restart
	grep -q '[!:]BBL\..*: Restarting restartme -g 1 -i 1, generation 4' ULOG.*; test $$? -ne 0
	# stage matrix (pinned live): an external SIGTERM (not
	# tmshutdown's) is a death the BBL must restart; dying DURING
	# tmshutdown must not produce a restart either. Fresh BB for this
	# phase: the MAXGEN sliding window from the kill -9 matrix above is
	# still armed within GRACE seconds.
	tmshutdown -y 2>/dev/null || true
	-tmipcrm -y
	-sleep 2
	tmloadcf -y ubbconfig
	tmboot -y
	sleep 3
	kill -TERM `pgrep -x restartme | head -1`
	sh waitup.sh
	./client
	grep -q '[!:]BBL\..*: Restarting restartme -g 1 -i 1, generation 2' ULOG.*
	marks=`grep -c 'Restarting restartme' ULOG.*`; \
	tmshutdown -y 2>/dev/null & sd=$$!; sleep 1; kill -9 `pgrep -x restartme | head -1` 2>/dev/null; wait $$sd; \
	pgrep -x restartme > /dev/null; \
	test `grep -c 'Restarting restartme' ULOG.*` -eq $$marks
	tmshutdown -y 2>/dev/null || true
	# double-start arbitration (fresh BB): a manual start next to the
	# booted instance is refused, and a tmboot racing the BBL respawn
	# leaves exactly one instance serving
	-tmipcrm -y
	-sleep 2
	tmloadcf -y ubbconfig
	tmboot -y
	sleep 3
	./restartme -g 1 -i 1 -A 2>/dev/null; test $$? -ne 0
	kill -9 `pgrep -x restartme | head -1`
	tmboot -y >/dev/null 2>&1 & sleep 3; wait
	test `pgrep -x restartme | wc -l` -eq 1
	./client
	tmshutdown -y

restartme: server.c
	buildserver -o $@ -f $< -s PING -v -f "$(FUX_NOASNEEDED)"

client: client.c
	buildclient -o $@ -f $< -v -f "$(FUX_NOASNEEDED)"

clean:
	-tmshutdown -y 2>/dev/null
	-tmipcrm -y 2>/dev/null
	-sleep 1
	-rm -rf ubbconfig tuxconfig restartme client ULOG.* stdout stderr access.* core || true

