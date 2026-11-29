include ../mk/domain.mk

export FLDTBLDIR32 := $(CURDIR)
export FIELDTBLS32 := fields

check: server client tuxconfig
	-rm -f ULOG.*
	-tmboot -y
	sleep 3 # 22.1 returns before the bulletin board is ready
	./client 1
	tmshutdown -g GROUP2 -i 20 -y
	sleep 1
	./client 2
	tmshutdown -g GROUP1 -i 10 -y
	sleep 1
	./client 3
	-tmshutdown -y
	-tmshutdown -y -k KILL

server: server.c
	buildserver -o $@ -f $< -s SVC -v -f "-Wl,--no-as-needed"

client: client.c
	buildclient -o $@ -f $< -v -f "-Wl,--no-as-needed"

clean:
	-rm -f *.o ubbconfig tuxconfig client server ULOG.* stdout stderr
