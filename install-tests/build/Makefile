include ../mk/domain.mk

check:
	buildserver -h; test $$? -ne 0
	buildclient -h; test $$? -ne 0
	buildtms -h; test $$? -ne 0
	buildserver -zinvalid_option; test $$? -ne 0
	buildclient -zinvalid_option; test $$? -ne 0
	buildtms -zinvalid_option; test $$? -ne 0
	buildserver -o server -f server.c -s SERVICE -v -f "$(FUX_NOASNEEDED)" -r does_not_exist; test $$? -ne 0
	# CC comes from the harness env: platforms without a cc driver
	# pass their C++ driver (buildserver pins the stub to C)
	CC="$(CC)" CFLAGS="$(CXXFLAGS)" buildtms -o server -v -r NONE
	buildserver -o server -f server.c -s SERVICE -v -f "$(FUX_NOASNEEDED)" -r NONE
	buildserver -o server -f server.c -s SERVICE -v -f "$(FUX_NOASNEEDED)"
	buildserver -o server -f server.c -s ANOTHER:SERVICE -v -f "$(FUX_NOASNEEDED)"
	buildserver -o server -f server.c -s "SERVICE,ANOTHER:SERVICE" -v -f "$(FUX_NOASNEEDED)"
	buildclient -o client -f client.c -v -f "$(FUX_NOASNEEDED)"
	./server -h; test $$? -ne 0
	./server -v
	./server -zinvalid_option; test $$? -ne 0

clean:
	-rm -f *.o client server ULOG.* stdout stderr access.* \
	  spy++ spy-*.log spy-*.norm spy-*.oracle.log spy-*.oracle.norm \
	  spy-client spy-server spy-serverxx spy-tms spy-rm.log spy-rm-* \
	  spy-stub.log spy-stub.log.stub spy-stub-srv


# Command-line guard: run the build tools with a fake compiler that
# records its argv, then compare the produced line against the pinned
# golden. Any future platform #if that tampers with flags, ordering, or
# the stub language pin shows up here. With ORACLE_TUXDIR set, the same
# procedure runs against Oracle and the two normalized lines must
# match.
SPY := $(abspath spy-cc.sh)
SPYXX := $(abspath spy++)

SPY_TOOL_client = buildclient -o spy-client -f client.c -v -f "-spy-userflag"
SPY_CC_client = $(SPY)
SPY_TOOL_server = buildserver -o spy-server -f server.c -s SPY:SERVICE -r NONE -v -f "-spy-userflag"
SPY_CC_server = $(SPY)
SPY_TOOL_serverxx = buildserver -o spy-serverxx -f server.c -s SPY:SERVICE -r NONE -v -f "-spy-userflag"
SPY_CC_serverxx = $(SPYXX)
SPY_TOOL_tms = buildtms -o spy-tms -r NONE -v
SPY_CC_tms = $(SPY)

check: check-spy

check-spy: spy++ spy-client.norm spy-server.norm spy-serverxx.norm spy-tms.norm
	@for t in client server serverxx tms; do \
	  if ! cmp -s spy-$$t.norm spy-$$t.golden; then \
	    echo "spy: $$t command line drifted from the pinned golden:"; \
	    diff spy-$$t.golden spy-$$t.norm || true; \
	    exit 1; \
	  fi; \
	done
	@echo "spy: build-tool command lines match the pinned golden"
	# RM link-flags pin (customer regression): the resource manager
	# entry's lflags appear exactly once and the $LFLAGS environment
	# variable is ignored entirely, matching the platform build tools
	# (pinned against 12.2.2 and 22.1 with a spy driver)
	grep -q '^SPYRM:' $(TUXDIR)/udataobj/RM 2>/dev/null || \
	  echo 'SPYRM:tmnull_switch:spy-rm1.o -lspy-rm2' >> $(TUXDIR)/udataobj/RM
	@for t in "buildclient -o spy-rm-cl" "buildserver -o spy-rm-srv -s SVC" "buildtms -o spy-rm-tms"; do \
	  rm -f spy-rm.log; \
	  env -i PATH="$(TUXDIR)/bin:/bin:/usr/bin" TUXDIR="$(TUXDIR)" \
	    LD_LIBRARY_PATH="$(LD_LIBRARY_PATH)" \
	    SPY_LOG=$(CURDIR)/spy-rm.log CC="$(abspath spy-cc.sh)" \
	    CFLAGS="-spy-cflags" LFLAGS="-spy-lflags" $$t -r SPYRM -v; \
	  grep -q -- '-spy-lflags' spy-rm.log && \
	    { echo "spy: env LFLAGS leaked into the $$t line"; exit 1; }; \
	  test `grep -o 'spy-rm1\.o' spy-rm.log | wc -l` -eq 1 && \
	  test `grep -o -- '-lspy-rm2' spy-rm.log | wc -l` -eq 1 || \
	    { echo "spy: RM lflags not exactly once in the $$t line"; exit 1; }; \
	done
	@echo "spy: RM lflags emitted once, env LFLAGS ignored"
	# stub-shape pin (customer regression): a trailing comma in -s
	# NAME, must not produce a nameless service in the generated stub;
	# the platform drops the empty token (12.2.2 stub pinned)
	@rm -f spy-stub.log spy-stub.log.stub
	@env -i PATH="$(TUXDIR)/bin:/bin:/usr/bin" TUXDIR="$(TUXDIR)" \
	    LD_LIBRARY_PATH="$(LD_LIBRARY_PATH)" \
	    SPY_LOG=$(CURDIR)/spy-stub.log CC="$(abspath spy-cc.sh)" \
	    buildserver -o spy-stub-srv -s "SPYCM1,SPYCM2," -s SPYCM3 -v
	@! grep -q 'void (TPSVCINFO' spy-stub.log.stub || \
	    { echo "spy: nameless service declaration in the stub:"; \
	      grep 'void (TPSVCINFO' spy-stub.log.stub | head -2; exit 1; }
	@grep -q 'SPYCM1' spy-stub.log.stub && \
	grep -q 'SPYCM2' spy-stub.log.stub && \
	grep -q 'SPYCM3' spy-stub.log.stub || \
	    { echo "spy: comma-list services missing from the stub"; exit 1; }
	@echo "spy: stub carries no nameless services"
ifdef ORACLE_TUXDIR
	@for t in client server serverxx tms; do \
	  $(MAKE) --no-print-directory -s spy-$$t.oracle.norm SPY_TUXDIR=$(ORACLE_TUXDIR) || exit 1; \
	done
	@for t in client server serverxx tms; do \
	  if ! cmp -s spy-$$t.norm spy-$$t.oracle.norm; then \
	    echo "spy: oracle $$t command line differs:"; \
	    diff spy-$$t.norm spy-$$t.oracle.norm || true; \
	    exit 1; \
	  fi; \
	done
	@echo "spy: oracle command lines match"
endif

spy++: spy-cc.sh
	cp spy-cc.sh spy++
	chmod +x spy++

# one capture environment per tool; the spy++ driver name exercises the
# .c-to-C language pin a C++ driver gets
spy-%.log: spy-cc.sh spy++
	@rm -f $@
	@env -i PATH="$(TUXDIR)/bin:/bin:/usr/bin" \
	    TUXDIR="$(TUXDIR)" \
	    LD_LIBRARY_PATH="$(LD_LIBRARY_PATH)" \
	    SPY_LOG=$(abspath $@) \
	    CC="$(SPY_CC_$*)" CXX="$(SPY)" \
	    CFLAGS="-spy-cflags" CXXFLAGS="-spy-cxxflags" LFLAGS="-spy-lflags" \
	    $(SPY_TOOL_$*)

# normalization pins the variable parts (install root, generated stub
# name, buildlibs platform tokens) so one golden serves every platform
SPY_SED = -e "s|$$(pwd)/||g" \
	  -e "s|$(TUXDIR)|@TUXDIR@|g" \
	  -e 's|fuxedo-[A-Za-z0-9]*\.c|stub.c|g' \
	  -e 's|[A-Za-z][A-Za-z0-9-]*[0-9][A-Za-z0-9-]*\.c|stub.c|g' \
	  -e 's|-Wl,-R[^ ]*||g' \
	  -e 's|-Wl,--exclude-libs,ALL||g' \
	  -e 's| *<-lperfstat>||g' \
	  -e 's| *<-lstdc++fs>||g' \
	  -e 's| *<-lstdc++>||g' \
	  -e 's|< <|<|g' \
	  -e 's|^spy ||' \
	  -e 's|  *| |g' -e 's|> <|>\|<|g'

spy-%.norm: spy-%.log
	@sed $(SPY_SED) $< > $@

spy-%.oracle.norm: spy-cc.sh spy++
	@rm -f spy-$*.oracle.log
	@env -i PATH="$(SPY_TUXDIR)/bin:/bin:/usr/bin" \
	    TUXDIR="$(SPY_TUXDIR)" \
	    SPY_LOG=$(abspath spy-$*.oracle.log) \
	    CC="$(SPY_CC_$*)" CXX="$(SPY)" \
	    CFLAGS="-spy-cflags" CXXFLAGS="-spy-cxxflags" LFLAGS="-spy-lflags" \
	    $(SPY_TOOL_$*)
	@sed $(SPY_SED) -e "s|$(SPY_TUXDIR)|@TUXDIR@|g" spy-$*.oracle.log > $@
