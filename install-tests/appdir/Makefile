include ../mk/domain.mk

check: bin/appdirsrv client tuxconfig
	-rm -f ULOG.*
	-tmshutdown -y 2>/dev/null
	-tmipcrm -y 2>/dev/null
	tmboot -y
	sleep 3
	$(TIMEOUT) 60 ./client
	pid=`pgrep -x appdirsrv | head -1`; \
	cwdof() { if [ "`uname -s`" = SunOS ]; then pfiles $$1 | sed -n 's/^ *\(\/.*\/stdout\)$$/\1/p' | sed 's,/stdout$$,,'; elif [ "`uname -s`" = AIX ]; then ls -l /proc/$$1/cwd 2>/dev/null | sed 's/.*-> //'; else readlink /proc/$$1/cwd; fi; }; \
	test -n "$$pid"; \
	test "`cwdof $$pid`" = "$(CURDIR)/work"; \
	kill -9 $$pid; \
	i=0; newpid=; \
	while [ $$i -lt 60 ]; do \
		newpid=`pgrep -x appdirsrv | grep -v "^$$pid$$" | head -1`; \
		test -n "$$newpid" && break; \
		i=`expr $$i + 1`; sleep 1; \
	done; \
	test -n "$$newpid"; \
	test "`cwdof $$newpid`" = "$(CURDIR)/work"; \
	grep -q appdirsrv work/ULOG.* 2>/dev/null
	$(TIMEOUT) 60 ./client
	tmshutdown -y
	-tmipcrm -y

tuxconfig: | work

work:
	mkdir -p work

bin/appdirsrv: server.c
	mkdir -p bin
	buildserver -o $@ -f $< -s PING -v -f "$(FUX_NOASNEEDED)"

client: client.c
	buildclient -o $@ -f $< -v -f "$(FUX_NOASNEEDED)"

clean:
	-tmshutdown -y 2>/dev/null
	-tmipcrm -y 2>/dev/null
	-rm -rf *.o ubbconfig tuxconfig bin client work ULOG.* stdout stderr access.* core

