include ../mk/domain.mk

check: racesrv client tuxconfig
	-rm -f ULOG.*
	-tmshutdown -y 2>/dev/null
	-tmipcrm -y 2>/dev/null
	-sleep 2
	# the BBL boots alone; the races then run against the live board
	tmboot -i 0 -y >/dev/null 2>&1
	# two boots aimed at different servers in the same domain both
	# succeed: arbitration only rejects a second instance of the same
	# entry, and the parallel boots must not collide
	tmboot -i 1 >/dev/null 2>&1 & b1=$$!; tmboot -i 2 >/dev/null 2>&1 & b2=$$!; wait $$b1; r1=$$?; wait $$b2; r2=$$?; test $$r1 -eq 0; test $$r2 -eq 0
	test `pgrep -x racesrv | wc -l` -eq 2
	# two boots racing the SAME entry leave exactly one instance; the
	# loser reports the duplicate the platform's way
	tmshutdown -i 1 -y >/dev/null 2>&1
	sleep 2
	tmboot -i 1 > dup1.out 2>&1 & d1=$$!; tmboot -i 1 > dup2.out 2>&1 & d2=$$!; wait $$d1; wait $$d2
	grep -h -c 'Duplicate server' dup1.out dup2.out | awk '{s+=$$1} END{exit s != 1}'
	test `pgrep -x racesrv | wc -l` -eq 2
	# advertise/unadvertise under load: the client sees only success
	# and TPENOENT while the service flips itself, and PING stays up
	./client
	# restart race: the RESTART=Y server dies while a boot of the same
	# entry runs; the BBL respawn and the boot must converge on one
	# instance, not zero or two
	victim=`pgrep -f '[r]acesrv -g 1 -i 3' | head -1`; kill -9 $$victim 2>/dev/null; tmboot -i 3 >/dev/null 2>&1 & t3=$$!; sleep 1; kill -9 $$victim 2>/dev/null; wait $$t3
	sleep 4
	test `pgrep -x racesrv | wc -l` -eq 3
	tmshutdown -y 2>/dev/null || true

racesrv: server.c
	buildserver -o $@ -f $< -s PING -s RACE -s TOGGLE -v -f "$(FUX_NOASNEEDED)"

client: client.c
	buildclient -o $@ -f $< -v -f "$(FUX_NOASNEEDED)"

clean:
	-rm -f racesrv client *.o ubbconfig tuxconfig ubb1 ubb1.in ULOG.* stdout stderr dup*.out
