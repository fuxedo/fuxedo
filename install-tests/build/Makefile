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
	-rm -f *.o client server ULOG.* stdout stderr access.*

