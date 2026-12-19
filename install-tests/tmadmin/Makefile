include ../mk/domain.mk

# black-box tmadmin(1): read-only table commands over a booted
# domain, scripted through stdin. output column layouts differ
# between the platforms, so the pins are the exit status and that
# the known server and service names appear; the suite also runs
# against Oracle (ORACLE_DIRS) to catch missing commands

check: server tuxconfig
	-rm -f ULOG.* tmadmin.out sweep.out
	-tmboot -y
	sleep 3 # 22.1 returns before the bulletin board is ready
	printf 'psr\npsc\npq\nquit\n' | tmadmin > tmadmin.out 2>&1
	grep -q 'ECHO' tmadmin.out
	grep -q 'server' tmadmin.out
	# the read-only command sweep: every command must be recognized
	# (a recognized command with no data still errors in its own
	# words, never with ": invalid command")
	printf '%s\n' \
	  help echo verbose pg \
	  psr 'psc' printserver printservice printqueue printgroup \
	  printclient printtrans printevents printroute printrm \
	  printinterface printnet pq pclt bbparms bbstats \
	  lidl livtoc dumptlog \
	  quit | tmadmin > sweep.out 2>&1
	! grep -q ': invalid command' sweep.out
	# the mutation sweep: unadvertise/advertise round trips through
	# psc, suspend/resume keeps the server, and shutdown/boot cycles
	# the domain through tmadmin itself
	printf 'unadv -g GROUP1 -i 1 ECHO\nquit\n' | tmadmin > /dev/null 2>&1
	printf 'psc\nquit\n' | tmadmin > adv.out 2>&1
	! grep -q '^ECHO' adv.out
	printf 'adv -g GROUP1 -i 1 ECHO\nquit\n' | tmadmin > /dev/null 2>&1
	printf 'psc\nquit\n' | tmadmin > adv.out 2>&1
	grep -q '^ECHO' adv.out
	printf 'suspend -g GROUP1 -i 1\nresume -g GROUP1 -i 1\nquit\n' | tmadmin > /dev/null 2>&1
	printf 'shutdown -y\nquit\n' | tmadmin > /dev/null 2>&1
	sleep 2
	printf 'boot -y\nquit\n' | tmadmin > /dev/null 2>&1
	sleep 3
	printf 'psc\nquit\n' | tmadmin > adv.out 2>&1
	grep -q '^ECHO' adv.out
	tmshutdown -y
	-tmshutdown -y -k KILL

server: server.c
	buildserver -o $@ -f $< -s ECHO -v -f "$(FUX_NOASNEEDED)"

clean:
	-rm -f *.o ubbconfig tuxconfig server ULOG.* tmadmin.out sweep.out adv.out stdout stderr access.*
