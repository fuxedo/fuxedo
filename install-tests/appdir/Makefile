include ../mk/domain.mk

check: bin/appdirsrv client tuxconfig
	-rm -f ULOG.*
	-tmshutdown -y 2>/dev/null
	-tmipcrm -y 2>/dev/null
	tmboot -y
	sleep 3
	./client
	pid=`pgrep -x appdirsrv | head -1`; \
	test -n "$$pid"; \
	test "`readlink /proc/$$pid/cwd`" = "$(CURDIR)/work"; \
	kill -9 $$pid; \
	i=0; newpid=; \
	while [ $$i -lt 60 ]; do \
		newpid=`pgrep -x appdirsrv | grep -v "^$$pid$$" | head -1`; \
		test -n "$$newpid" && break; \
		i=$$((i+1)); sleep 1; \
	done; \
	test -n "$$newpid"; \
	test "`readlink /proc/$$newpid/cwd`" = "$(CURDIR)/work"
	./client
	tmshutdown -y
	-tmipcrm -y

tuxconfig: | work

work:
	mkdir -p work

bin/appdirsrv: server.c
	mkdir -p bin
	buildserver -o $@ -f $< -s PING -v -f "-Wl,--no-as-needed"

client: client.c
	buildclient -o $@ -f $< -v -f "-Wl,--no-as-needed"

clean:
	-tmshutdown -y 2>/dev/null
	-tmipcrm -y 2>/dev/null
	-rm -rf *.o ubbconfig tuxconfig bin client work ULOG.* stdout stderr access.* core
