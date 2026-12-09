include ../mk/domain.mk

check: cloptsrv client tuxconfig
	-rm -f ULOG.*
	-tmipcrm -y
	tmboot -y
	sleep 3
	./client
	printf 'psc\nq\n' | tmadmin -r > admin.out
	grep -q '^IMPLICIT     IMPLIED' admin.out
	tmshutdown -y
	-tmshutdown -y -k KILL

cloptsrv: server.c
	buildclient -o $@ -f $< -v -f "-Wl,--no-as-needed"

client: client.c
	buildclient -o $@ -f $< -v -f "-Wl,--no-as-needed"

clean:
	-tmshutdown -y 2>/dev/null
	-tmipcrm -y
	-rm -f *.o ubbconfig tuxconfig cloptsrv client ULOG.* stdout stderr access.* admin.out
