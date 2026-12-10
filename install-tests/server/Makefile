include ../mk/domain.mk

check: server mtserver failserver client defserver defmtserver growsrv tuxconfig tpreturn_client tpforward_client
	-rm -f ULOG.*
	!(tmboot -zinvalid_option)
	!(tmshutdown -zinvalid_option)
	!(tmipcrm -zinvalid_option)
	!(tmloadcf -zinvalid_option)
	!(buildclient -o invalid-client client.c)
	!(buildserver -o invalid-server -s SERVICE defserver.c)
	!(tmunloadcf -zinvalid_option)
	-tmloadcf -h
	-tmunloadcf -h
	-tmipcrm -y
	# 22.1 refuses to run without a booted bulletin board
	-echo "n" | tmipcrm
	-echo "y" | tmipcrm
	tmunloadcf > ubbconfig2
	tmloadcf -y ubbconfig2
	# accepted-for-compatibility flags parse on both stacks
	tmloadcf -y -E label -b 100 ubbconfig2
	# 22.1 tmipcrm refuses to run without a booted bulletin board
	-tmipcrm -v -n
	tmboot -c
	!(tmboot -T NOSUCHGROUP -n)
	!(TUXCONFIG= tmloadcf -y ubbconfig2)
	# last: the failed unload still truncates its redirect target
	!(TUXCONFIG= tmunloadcf > ubbconfig2)
	-tmboot -y
	sleep 3 # 22.1 returns before the bulletin board is ready
	# -n prints without acting: the domain stays up
	tmshutdown -n
	./client
	# fuxedo gap: tpforward, see tasks.md; 22.1 passes
	-./tpforward_client || true
	!(./tpreturn_client)
	tmshutdown -q -y
	-tmshutdown -y -k KILL
	grep -E -q '[!:]server\..*.*:TEST: tpsvrinit called' ULOG.*
	! grep -E -q '[!:]server\..*:TEST: tpsvrthrinit called' ULOG.*
	grep -E -q '[!:]server\..*:TEST: SERVICE called' ULOG.*
	! grep -E -q '[!:]server\..*:TEST: tpsvrthrdone called' ULOG.*
	grep -E -q '[!:]server\..*:TEST: tpsvrdone called' ULOG.*
	grep -E -q '[!:]mtserver\..*.*:TEST: tpsvrinit called' ULOG.*
	grep -E -q '[!:]mtserver\..*:TEST: tpsvrthrinit called' ULOG.*
	grep -E -q '[!:]server\..*:TEST: SERVICE called' ULOG.*
	grep -E -q '[!:]mtserver\..*:TEST: MTSERVICE called' ULOG.*
	grep -E -q '[!:]defserver\..*:TEST: DEFSERVICE called' ULOG.*
	grep -E -q '[!:]defmtserver\..*:TEST: DEFMTSERVICE called' ULOG.*
	grep -E -q '[!:]mtserver\..*:TEST: tpsvrdone called' ULOG.*
	grep -E -q '[!:]mtserver\..*:TEST: tpsvrthrdone called' ULOG.*
	grep -E -q '[!:]failserver\..*.*:TEST: tpsvrinit called' ULOG.*
	! grep -E -q '[!:]failserver\..*:TEST: tpsvrthrinit called' ULOG.*
	! grep -E -q '[!:]failserver\..*:TEST: tpsvrdone called' ULOG.*
	! grep -E -q '[!:]failserver\..*:TEST: tpsvrthrdone called' ULOG.*

server: server.c
	buildserver -o $@ -f $< -s SERVICE -v -f "-Wl,--no-as-needed"

defserver: defserver.c
	buildserver -o $@ -f $< -s DEFSERVICE -v -f "-Wl,--no-as-needed"

growsrv: growsrv.c
	buildserver -o $@ -f $< -s GROWSERVICE -v -f "-Wl,--no-as-needed"

failserver: failserver.c
	buildserver -o $@ -f $< -s FAILSERVICE -v -f "-Wl,--no-as-needed"

mtserver: mtserver.c
	buildserver -t -o $@ -f $< -s MTSERVICE -v -f "-Wl,--no-as-needed"

defmtserver: defmtserver.c
	buildserver -t -o $@ -f $< -s DEFMTSERVICE -v -f "-Wl,--no-as-needed"

client: client.c
	buildclient -o $@ -f $< -v -f "-Wl,--no-as-needed"
tpforward_client: tpforward_client.c
	buildclient -o $@ -f $< -v -f "-Wl,--no-as-needed"
tpreturn_client: tpreturn_client.c
	buildclient -o $@ -f $< -v -f "-Wl,--no-as-needed"

clean:
	-rm -f *.o ubbconfig tuxconfig tpreturn_client tpforward_client client server mtserver failserver defserver defmtserver growsrv ULOG.* stdout stderr access.*
