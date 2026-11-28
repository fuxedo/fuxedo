include ../mk/domain.mk

check: client callinfo_srv callinfo_srv2 tuxconfig
	-rm -f ULOG.*
	-tmboot -y
	sleep 3 # 22.1 returns before the bulletin board is ready
	./client
	tmshutdown -y
	-tmshutdown -y -k KILL
	# the tagged dispatch inherits into every call it makes
	grep -q 'TEST: SVC_A(in) msgtag=cli-tag-1' ULOG.*
	grep -q 'TEST: SVC_B msgtag=cli-tag-1' ULOG.*
	grep -q 'TEST: SVC_C msgtag=cli-tag-1' ULOG.*
	# the untagged dispatch inherits nothing
	grep -q 'TEST: SVC_A(in) no callinfo' ULOG.*
	grep -q 'TEST: SVC_B no callinfo' ULOG.*
	grep -q 'TEST: SVC_C no callinfo' ULOG.*
	# tpforward carries the tag to the final server
	grep -q 'TEST: SVC_FWD msgtag=fwd-tag' ULOG.*
	grep -q 'TEST: SVC_B msgtag=fwd-tag' ULOG.*

client: client.c
	buildclient -o $@ -f $< -v -f "-Wl,--no-as-needed"

callinfo_srv: server.c
	buildserver -o $@ -f $< -s SVC_A -s SVC_FWD -v -f "-Wl,--no-as-needed"

callinfo_srv2: server2.c
	buildserver -o $@ -f $< -s SVC_B -s SVC_C -v -f "-Wl,--no-as-needed"

clean:
	-rm -f *.o ubbconfig tuxconfig client callinfo_srv callinfo_srv2 ULOG.* stdout stderr access.*
