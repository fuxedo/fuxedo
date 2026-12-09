include ../mk/domain.mk

check: server client tuxconfig
	-rm -f ULOG.*
	-tmboot -y
	sleep 3 # 22.1 returns before the bulletin board is ready
	printf 'psr\npsc\nq\n' | tmadmin -r > admin.out
	grep -q '^SERVICE ' admin.out
	grep -q '^SECOND       SERVICE' admin.out
	grep -q '^ALIASED      SERVICE' admin.out
	grep -q '#S.00001.00001' admin.out
	./client
	tmshutdown -y
	-tmshutdown -y -k KILL
	grep -q ':TEST: SERVICE called' ULOG.*

server: server.c
	buildserver -o $@ -f $< -s :SERVICE -s :SERVICE2 -v -f "-Wl,--no-as-needed"

client: client.c
	buildclient -o $@ -f $< -v -f "-Wl,--no-as-needed"

clean:
	-tmipcrm -y
	-rm -f *.o ubbconfig tuxconfig client server ULOG.* stdout stderr access.* admin.out
