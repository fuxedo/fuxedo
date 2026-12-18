include ../mk/domain.mk

# THREADSTACKSIZE is fuxedo-only coverage: the platform accepts the
# parameter but ignores it on Linux (pinned on 12.2.2), fuxedo honors
# the documented semantics: the configured stack for every dispatch
# thread after the initial one, OS default when unset
check: tssrv tsdef tscli txclamp tuxconfig
	-rm -f ULOG.* sized.out def.out
	-tmboot -y
	sleep 3
	for i in 1 2 3 4 5 6; do ./tscli STACKQRY >> sized.out & done; wait
	for i in 1 2 3 4 5 6; do ./tscli DEFQRY >> def.out & done; wait
	cat sized.out def.out
	# AIX pthreads grow stacks and ignore pthread_attr_setstacksize, so
	# the configured THREADSTACKSIZE stays the platform default there;
	# elsewhere fuxedo applies it to every dispatch thread after the
	# initial one, the OS default when unset
	if [ "`uname -s`" != AIX ]; then \
		grep -q '^4194304$$' sized.out; \
		grep -q '^4194304$$' def.out; test $$? -ne 0; \
	fi
	# MAXTRANTIME=5 caps tpbegin timeouts (0 = uncapped default)
	TT=100 ./txclamp | grep -q '^5$$'
	TT=3 ./txclamp | grep -q '^3$$'
	tmshutdown -y
	-tmshutdown -y -k KILL

tssrv: tssrv.c
	buildserver -t -o $@ -f $< -s STACKQRY -v -f "$(FUX_RT_LIB)"

tsdef: tssrv.c
	buildserver -t -o $@ -f $< -s DEFQRY:STACKQRY -v -f "$(FUX_RT_LIB)"

tscli: tscli.c
	buildclient -o $@ -f $< -v -f "$(FUX_RT_LIB)"

txclamp: txclamp.c
	buildclient -o $@ -f $< -v -f "$(FUX_RT_LIB)"

clean:
	-rm -f *.o ubbconfig tuxconfig tssrv tsdef tscli txclamp ULOG.* sized.out def.out stdout stderr access.*
