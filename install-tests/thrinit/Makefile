include ../mk/domain.mk

# a multi-threaded server whose tpsvrthrinit fails in every dispatch
# thread: boot reports Started without a readiness stall, the process
# stays alive, the main thread takes over dispatch so requests are
# still served, and tmshutdown -y succeeds (pinned on 12.2.2; the
# platform also respawns the failed threads every few seconds, which
# changes nothing observable while the failure is deterministic)
check: server client tuxconfig
	-rm -f ULOG.* stdout stderr
	-tmboot -y
	sleep 3 # 22.1 returns before the bulletin board is ready
	test -n "$$(pgrep -f 'server -g 1 -i 10')"
	./client
	$(TIMEOUT) 60 tmshutdown -y
	-tmshutdown -y -k KILL
	grep -q 'tpsvrthrinit returning -1' ULOG.*

server: server.c
	buildserver -o $@ -t -f $< -s SVC -v -f "$(FUX_NOASNEEDED)"

client: client.c
	buildclient -o $@ -f $< -v -f "$(FUX_NOASNEEDED)"

clean:
	-rm -f *.o ubbconfig tuxconfig client server ULOG.* stdout stderr

