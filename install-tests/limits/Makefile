include ../mk/domain.mk

check: server client tuxconfig
	-rm -f ULOG.*
	-tmboot -y
	sleep 3 # 22.1 returns before the bulletin board is ready
	# every advertised name succeeds (rc=1) except the leading-dot
	# one (rc=-1), pinned on Oracle 12.2.2 on a booted domain
	grep -q ':TEST: ADV rc=1 len=5 name=\[OKSVC\]' ULOG.*
	grep -q ':TEST: ADV rc=1 len=3 name=\[A,B\]' ULOG.*
	grep -q ':TEST: ADV rc=1 len=3 name=\[A@B\]' ULOG.*
	grep -q ':TEST: ADV rc=1 len=3 name=\[A/B\]' ULOG.*
	grep -q ':TEST: ADV rc=-1 len=4 name=\[.DOT\]' ULOG.*
	grep -q ':TEST: ADV rc=1 len=3 name=\[A B\]' ULOG.*
	grep -q ':TEST: ADV rc=1 len=3 name=\[A-B\]' ULOG.*
	grep -q ':TEST: ADV rc=1 len=3 name=\[A_B\]' ULOG.*
	grep -q ':TEST: ADV rc=1 len=3 name=\[AB.\]' ULOG.*
	grep -q ':TEST: ADV rc=1 len=31' ULOG.*
	grep -q ':TEST: ADV rc=1 len=32' ULOG.*
	grep -q ':TEST: ADV rc=1 len=33' ULOG.*
	grep -q ':TEST: ADV rc=1 len=128' ULOG.*
	grep -q ':TEST: ADV rc=1 len=255' ULOG.*
	# 256 exceeds the fuxedo service table and is refused; the
	# platform accepts even longer names (300 verified), so this
	# bound is fuxedo-only
	if test -f $(TUXDIR)/lib/libfuxedo.so; then \
	  grep -q ':TEST: ADV rc=-1 len=256' ULOG.*; \
	fi
	./client
	grep -q ':TEST: CALLED name_len=127' ULOG.*
	tmshutdown -y
	-tmshutdown -y -k KILL

server: adv.c
	buildserver -o $@ -f $< -s adv:svc -v -f "$(FUX_NOASNEEDED)"

client: client.c
	buildclient -o $@ -f $<

clean:
	-rm -f server client tuxconfig ULOG.* stdout stderr access.*
