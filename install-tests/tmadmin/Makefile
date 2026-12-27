include ../mk/domain.mk

# black-box tmadmin(1): read-only table commands over a booted
# domain, scripted through stdin. psr/psc output is diffed against
# pinned golden snapshots at each lifecycle state (booted,
# unadvertised, shut down, rebooted); the layout matches Oracle
# 12.2.2 byte for byte, so the same goldens serve both platforms
# and the suite runs in ORACLE_DIRS. the sweep pins that every
# read-only command is recognized.

check: server tuxconfig
	-rm -f ULOG.* tmadmin.out sweep.out adv.out boot.out ro.out .cur.*
	# boot mode: the freshly loaded config has no bulletin board, the
	# session says so and refuses board-reading commands; booting from
	# inside the session attaches to the live board (same banner and
	# transition on both platforms)
	printf 'psr\nquit\n' | tmadmin > boot.out 2>&1
	grep -q 'No bulletin board exists. Entering boot mode.' boot.out
	! grep -q 'Prog Name' boot.out
	printf 'boot -y\npsr\nquit\n' | tmadmin >> boot.out 2>&1
	grep -q 'Attaching to active bulletin board.' boot.out
	grep -q 'Prog Name' boot.out
	tmshutdown -y
	sleep 2
	-tmboot -y
	sleep 3 # 22.1 returns before the bulletin board is ready
	printf 'psr\nquit\n' | tmadmin 2>/dev/null | grep -v '^>' | grep -v '^$$' > .cur.psr
	printf 'psc\nquit\n' | tmadmin 2>/dev/null | grep -v '^>' | grep -v '^$$' > .cur.psc
	diff -u golden.psr.boot .cur.psr
	diff -u golden.psc.boot .cur.psc
	# read-only mode: the cannot-become-administrator notice (wording
	# differs per platform), mutations refused without a trace, the
	# server table still answers, the domain stays up
	printf 'boot\nquit\n' | tmadmin -r > ro.out 2>&1
	grep -qi 'cannot become administrator' ro.out
	printf 'psr\nquit\n' | tmadmin -r 2>/dev/null | grep -q 'Prog Name'
	pgrep -x BBL > /dev/null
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
	# the mutation sweep: unadvertise removes the service from psc,
# advertise restores it (psc prints nothing at all when empty on
# Oracle, so the pins here are the service name's presence/absence)
	printf 'unadv -g GROUP1 -i 1 ECHO\nquit\n' | tmadmin > /dev/null 2>&1
	sleep 2
	printf 'psc\nquit\n' | tmadmin > adv.out 2>&1
	! grep -q '^ECHO' adv.out
	printf 'adv -g GROUP1 -i 1 ECHO\nquit\n' | tmadmin > /dev/null 2>&1
	sleep 2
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
	-rm -f *.o ubbconfig tuxconfig server ULOG.* tmadmin.out sweep.out adv.out boot.out ro.out .cur.* stdout stderr access.*
