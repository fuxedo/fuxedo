include ../mk/domain.mk

check:
	! buildserver -h
	! buildclient -h
	! buildtms -h
	! buildserver -zinvalid_option
	! buildclient -zinvalid_option
	! buildtms -zinvalid_option
	! buildserver -o server -f server.c -s SERVICE -v -f "$(FUX_NOASNEEDED)" -r does_not_exist
	CC="$(CXX)" CFLAGS="$(CXXFLAGS)" buildtms -o server -v -r NONE
	buildserver -o server -f server.c -s SERVICE -v -f "$(FUX_NOASNEEDED)" -r NONE
	buildserver -o server -f server.c -s SERVICE -v -f "$(FUX_NOASNEEDED)"
	buildserver -o server -f server.c -s ANOTHER:SERVICE -v -f "$(FUX_NOASNEEDED)"
	buildserver -o server -f server.c -s "SERVICE,ANOTHER:SERVICE" -v -f "$(FUX_NOASNEEDED)"
	buildclient -o client -f client.c -v -f "$(FUX_NOASNEEDED)"
	! ./server -h
	./server -v
	! ./server -zinvalid_option

clean:
	-rm -f *.o client server ULOG.* stdout stderr access.*

