include ../mk/domain.mk

check: restartme client tuxconfig
	-rm -f ULOG.* restartme.argv
	-tmshutdown -y 2>/dev/null
	-tmipcrm -y 2>/dev/null
	-sleep 2
	tmboot -y
	sleep 3
	./client
	kill -9 `pgrep -x restartme`
	sh waitup.sh
	# daemons never hold the booting terminal as stdin, respawns included
	# (AIX procfs exposes neither fd links nor a readlink command; the
	# pinned behavior is exercised on the Linux and Solaris CI legs.
	# Every live match is checked: pid 1 in a container may be a
	# non-reaping init, leaving killed servers as zombies that pgrep
	# keeps listing)
	@ok=0; \
	for p in `pgrep -x restartme`; do \
	  if [ "`uname -s`" = SunOS ]; then \
	    dev=`ls -lL /dev/null | awk '{print $$5$$6}'`; \
	    pfiles $$p 2>/dev/null | grep " 0: S_IFCHR.*rdev:$$dev" >/dev/null && ok=1; \
	  elif [ "`uname -s`" != AIX ]; then \
	    test "`readlink /proc/$$p/fd/0 2>/dev/null`" = /dev/null && ok=1; \
	  fi; \
	done; \
	if [ "`uname -s`" != AIX ]; then test $$ok = 1; fi
	./client
	kill -9 `pgrep -x restartme`
	sh waitup.sh
	# a respawn re-execs the server with its full CLOPT, the way tmboot
	# started it (pinned on the customer container: respawns used to
	# lose the application arguments)
	grep -q -- "marker-argument" restartme.argv
	./client
	# MAXGEN=2 spent within GRACE: the third death is final
	kill -9 `pgrep -x restartme`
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
	# stage matrix: an external SIGTERM (not tmshutdown's) initiates a
	# graceful shutdown, so the BBL must NOT restart (the platform
	# contract: a server terminated with SIGTERM is considered cleanly
	# shut down); dying DURING tmshutdown must not produce a restart
	# either. Fresh BB and log for this phase.
	tmshutdown -y 2>/dev/null || true
	-tmipcrm -y
	-sleep 2
	tmloadcf -y ubbconfig
	tmboot -y
	sleep 3
	rm -f ULOG.*
	kill -TERM `pgrep -x restartme`
	sleep 3
	pgrep -x restartme > /dev/null; test $$? -ne 0
	grep -q '[!:]BBL\..*: Restarting restartme' ULOG.*; test $$? -ne 0
	tmboot -y
	sh waitup.sh
	./client
	marks=`grep -c 'Restarting restartme' ULOG.*`; \
	tmshutdown -y 2>/dev/null & sd=$$!; sleep 1; kill -9 `pgrep -x restartme` 2>/dev/null; wait $$sd; \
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
	kill -9 `pgrep -x restartme`
	tmboot -y >/dev/null 2>&1 & sleep 3; wait
	@ok=0; n=0; \
	while [ $$n -lt 30 ]; do \
	  live=0; for p in `pgrep -x restartme`; do [ -d /proc/$$p/fd ] && live=$$((live+1)); done; \
	  if [ $$live -eq 1 ]; then ok=1; break; fi; \
	  sleep 1; n=$$((n+1)); \
	done; \
	if [ -d /proc/self/fd ]; then test $$ok = 1; \
	else sleep 5; test `pgrep -x restartme | wc -l` -eq 1; fi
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

