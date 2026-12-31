include ../mk/domain.mk

# AIX: the Catch2 implementation is compiled into every test object
# instead of a shared tests-main object - two objects make the binder
# duplicate libstdc++ archive members and the duplicate typeinfo leaves
# catch(const std::exception&) unmatched (see the top-level Makefile.am)
ifeq ($(shell uname -s),AIX)
catchmain := -include $(abspath ../../tests/tests-main.cpp)
testmain :=
else
catchmain :=
testmain := tests-main.o
endif

check: test-fml32 test-expr test-view32 test-client test-hardening test-flags test-fml16 test-fuzz test-errno test-tx test-view16 test-mt test-atmiheader test-impexp tuxconfig
	FLDTBLDIR32=../../tests FIELDTBLS32=fields VIEWDIR32=. VIEWFILES32=view32test.V ./test-fml32 -r console
	FLDTBLDIR32=../../tests FIELDTBLS32=fields ./test-expr -r console
	FLDTBLDIR32=../../tests FIELDTBLS32=fields VIEWDIR32=. VIEWFILES32=view32test.V ./test-view32 -r console
	./test-client -r console
	FLDTBLDIR32=../../tests FIELDTBLS32=fields VIEWDIR32=. VIEWFILES32=view32test.V ./test-hardening -r console
	FLDTBLDIR32=../../tests FIELDTBLS32=fields ./test-flags -r console
	FLDTBLDIR=../../tests:$(TUXDIR)/udataobj FIELDTBLS=fields,Usysflds ./test-fml16 -r console
	FLDTBLDIR=../../tests:$(TUXDIR)/udataobj FIELDTBLS=fields,fields16 ./test-fuzz -r console
	./test-errno -r console
	./test-tx -r console
	VIEWDIR=. VIEWFILES=view16test.V ./test-view16 -r console
	FLDTBLDIR32=../../tests FIELDTBLS32=fields ./test-mt -r console
	./test-atmiheader -r console
	FLDTBLDIR32=../../tests FIELDTBLS32=fields VIEWDIR32=. VIEWFILES32=view32test.V VIEWDIR=. VIEWFILES=view16test.V FLDTBLDIR=../../tests:$(TUXDIR)/udataobj FIELDTBLS=fields,Usysflds ./test-impexp -r console

# += keeps the arch flags the domain exports for AIX
CFLAGS += -I../../third_party/catch/ -I../../tests -I$(TUXDIR)/include

fml32.o: ../../tests/compat/fml32.cpp view32test.h
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain) -I.
expr.o: ../../tests/compat/expr.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain)
view32.o: ../../tests/compat/view32.cpp view32test.h
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain) -I.
tests-main.o: ../../tests/tests-main.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS)
client.o: client.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain)

view32test.h view32test.V: ../../tests/compat/view32test.v
	FLDTBLDIR32=../../tests FIELDTBLS32=fields viewc32 -d . ../../tests/compat/view32test.v

view16test.h view16test.V: ../../tests/compat/view16test.v
	FLDTBLDIR=../../tests FIELDTBLS=fields16 viewc -d . ../../tests/compat/view16test.v

fml16.o: ../../tests/compat/fml16.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain)

impexp.o: ../../tests/compat/impexp.cpp view32test.h view16test.h
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain) -I.
fuzz.o: ../../tests/compat/fuzz.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain)

errno.o: ../../tests/compat/errno.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain)

test-fuzz: fuzz.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "fuzz.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

tx.o: ../../tests/compat/tx.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain)

test-tx: tx.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "tx.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-errno: errno.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "errno.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"
view16.o: ../../tests/compat/view16.cpp view16test.h
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain) -I.

test-fml16: fml16.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "fml16.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

mt.o: ../../tests/compat/mt.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain) -pthread

test-mt: mt.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "mt.o -pthread $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

atmiheader.o: ../../tests/compat/atmiheader.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain)

test-atmiheader: atmiheader.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "atmiheader.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-impexp: impexp.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "impexp.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-view16: view16.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "view16.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-fml32: fml32.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "fml32.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-expr: expr.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "expr.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-view32: view32.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "view32.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

test-client: client.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "client.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

hardening.o: ../../tests/compat/hardening.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain)

test-hardening: hardening.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "hardening.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

flags.o: ../../tests/compat/flags.cpp
	$(CXX) -c -o $@ $< $(CXXFLAGS) $(CFLAGS) $(catchmain)

test-flags: flags.o $(testmain)
	CC="$(CXX)" buildclient -o $@ -f "flags.o $(testmain)" -v -f "$(CXXFLAGS) $(FUX_BEXPALL) $(FUX_NOASNEEDED) $(FUX_SSL_LIBS)"

clean:
	-rm -f *.o ubbconfig tuxconfig test-client ULOG.* stdout stderr access.* *.o test-fml32 test-expr test-view32 test-hardening test-flags test-fml16 test-fuzz test-errno test-tx test-view16 test-atmiheader test-impexp view32test.h view32test.V view16test.h view16test.V

# static archives leave libfuxedo's OpenSSL references to the final
# link; plain -lssl -lcrypto keeps libstdc++ resolving from the compiler
# (a -L ahead of them shadows the threaded libstdc++ on AIX)
FUX_SSL_LIBS ?= -lssl -lcrypto
# AIX: export all symbols, like libtool's executable links
FUX_BEXPALL ?= $(shell [ "`uname -s`" = AIX ] && echo -Wl,-bexpall)
