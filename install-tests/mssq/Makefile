include ../mk/domain.mk

check: srv client tuxconfig
	-rm -f ULOG.*
	-tmboot -y
	sleep 3 # 22.1 returns before the bulletin board is ready
	timeout 120 ./client
	tmshutdown -y
	-tmshutdown -y -k KILL
	grep -q ':TEST: PING called' ULOG.*
	grep -q ':TEST: tpsvrinit srvid=2' ULOG.*

srv: server.c
	buildserver -o $@ -f $< -s PING:PING -v -f "-Wl,--no-as-needed"

client: client.c
	buildclient -o $@ -f $< -v -f "-Wl,--no-as-needed"

clean:
	-tmipcrm -y
	-rm -f *.o ubbconfig tuxconfig srv srvA srvB client ULOG.* stdout stderr access.*
