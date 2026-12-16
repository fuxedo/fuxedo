include ../mk/domain.mk

check: server client tuxconfig
	-rm -f ULOG.*
	-tmboot -y
	sleep 3 # 22.1 returns before the bulletin board is ready
	./client
	tmshutdown -y
	-tmshutdown -y -k KILL
	grep -q ':TEST: SERVICE_TPSUCCESS called' ULOG.*
	grep -q ':TEST: SERVICE_TPFAIL called' ULOG.*

server: server.c
	buildserver -o $@ -f $< -s SERVICE_TPSUCCESS -s SERVICE_TPFAIL -s LENCHECK -s NULLSVC -s SWITCHSVC -v -f "$(FUX_NOASNEEDED)"

client: client.c
	buildclient -o $@ -f $< -v -f "$(FUX_NOASNEEDED)"

clean:
	-rm -f *.o ubbconfig tuxconfig client server ULOG.* stdout stderr access.*

