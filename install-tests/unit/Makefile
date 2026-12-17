include ../mk/domain.mk

check: test-fml32 test-expr test-view32 test-client test-hardening test-flags test-fml16 test-view16 test-mt test-atmiheader tuxconfig
	FLDTBLDIR32=../../tests FIELDTBLS32=fields VIEWDIR32=. VIEWFILES32=view32test.V ./test-fml32 -r console
	FLDTBLDIR32=../../tests FIELDTBLS32=fields ./test-expr -r console
	FLDTBLDIR32=../../tests FIELDTBLS32=fields VIEWDIR32=. VIEWFILES32=view32test.V ./test-view32 -r console
	./test-client -r console
	FLDTBLDIR32=../../tests FIELDTBLS32=fields VIEWDIR32=. VIEWFILES32=view32test.V ./test-hardening -r console
	FLDTBLDIR32=../../tests FIELDTBLS32=fields ./test-flags -r console
	FLDTBLDIR=../../tests:$(TUXDIR)/udataobj FIELDTBLS=fields,Usysflds ./test-fml16 -r console
	VIEWDIR=. VIEWFILES=view16test.V ./test-view16 -r console
	FLDTBLDIR32=../../tests FIELDTBLS32=fields ./test-mt -r console
	./test-atmiheader -r console

# += keeps the arch flags the domain exports for AIX
CFLAGS += -I../../tests -I$(TUXDIR)/include

fml32.o: ../../tests/compat/fml32.cpp view32test.h
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) -I.
expr.o: ../../tests/compat/expr.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS)
view32.o: ../../tests/compat/view32.cpp view32test.h
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) -I.
tests-main.o: ../../tests/tests-main.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS)
client.o: client.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS)

view32test.h view32test.V: ../../tests/compat/view32test.v
	FLDTBLDIR32=../../tests FIELDTBLS32=fields viewc32 -d . ../../tests/compat/view32test.v

view16test.h view16test.V: ../../tests/compat/view16test.v
	FLDTBLDIR=../../tests FIELDTBLS=fields16 viewc -d . ../../tests/compat/view16test.v

fml16.o: ../../tests/compat/fml16.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS)
view16.o: ../../tests/compat/view16.cpp view16test.h
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) -I.

test-fml16: fml16.o tests-main.o
	CC="$(CXX)" buildclient -o $@ -f "fml16.o tests-main.o" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

mt.o: ../../tests/compat/mt.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) -pthread

test-mt: mt.o tests-main.o
	CC="$(CXX)" buildclient -o $@ -f "mt.o -pthread tests-main.o" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

atmiheader.o: ../../tests/compat/atmiheader.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS)

test-atmiheader: atmiheader.o tests-main.o
	CC="$(CXX)" buildclient -o $@ -f "atmiheader.o tests-main.o" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-view16: view16.o tests-main.o
	CC="$(CXX)" buildclient -o $@ -f "view16.o tests-main.o" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-fml32: fml32.o tests-main.o
	CC="$(CXX)" buildclient -o $@ -f "fml32.o tests-main.o" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-expr: expr.o tests-main.o
	CC="$(CXX)" buildclient -o $@ -f "expr.o tests-main.o" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-view32: view32.o tests-main.o
	CC="$(CXX)" buildclient -o $@ -f "view32.o tests-main.o" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-client: client.o tests-main.o
	CC="$(CXX)" buildclient -o $@ -f "client.o tests-main.o" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

hardening.o: ../../tests/compat/hardening.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS)

test-hardening: hardening.o tests-main.o
	CC="$(CXX)" buildclient -o $@ -f "hardening.o tests-main.o" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

flags.o: ../../tests/compat/flags.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS)

test-flags: flags.o tests-main.o
	CC="$(CXX)" buildclient -o $@ -f "flags.o tests-main.o" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

clean:
	-rm -f *.o ubbconfig tuxconfig test-client ULOG.* stdout stderr access.* *.o test-fml32 test-expr test-view32 test-hardening test-flags test-fml16 test-view16 test-atmiheader view32test.h view32test.V view16test.h view16test.V

# static archives leave libfuxedo's OpenSSL references to the final
# link; plain -lssl -lcrypto keeps libstdc++ resolving from the compiler
# (a -L ahead of them shadows the threaded libstdc++ on AIX)
FUX_SSL_LIBS ?= -lssl -lcrypto
# AIX: export all symbols, like libtool's executable links
FUX_BEXPALL ?= $(shell [ "`uname -s`" = AIX ] && echo -Wl,-bexpall)
