include ../mk/domain.mk

# offline tool smoke tests: no domain, one invocation per tool with a
# real input, pinning the exit status and an output anchor. mkfldhdr,
# viewc32 and viewdis32 also run against Oracle (same CLI); fux is
# fuxedo-only

check:
	rm -rf out && mkdir out
	FLDTBLDIR32=$(CURDIR) FIELDTBLS32=fields mkfldhdr32 -d out fields
	grep -q 'MYFLD1' out/fields.h
	FLDTBLDIR=$(CURDIR) FIELDTBLS=fields mkfldhdr -d out fields
	grep -q 'MYFLD1' out/fields.h
	FLDTBLDIR32=$(CURDIR) FIELDTBLS32=fields VIEWDIR32=. VIEWFILES32=tiny.V viewc32 -d out tiny.v
	test -s out/tiny.V
	FLDTBLDIR32=$(CURDIR) FIELDTBLS32=fields viewdis32 out/tiny.V > out/dis.txt
	grep -q 'VIEW.*tiny' out/dis.txt
	fux --help > out/fux.txt 2>&1
	grep -q 'usage' out/fux.txt
	# the real path: load a tuxconfig and build the mib over it
	sed -e 's|@UNAME@|'`uname -n`'|g' -e 's|@CURDIR@|'$(CURDIR)'|g' \
	  -e 's|@TUXDIR@|$(TUXDIR)|g' ubbconfig.in > ubbconfig
	tmloadcf -y ubbconfig
	fux tuxconfig >> out/fux.txt 2>&1
	! grep -q 'not a fuxedo TUXCONFIG\|cannot' out/fux.txt
	# the view parser's error paths: unknown member type, missing END
	! FLDTBLDIR32=$(CURDIR) FIELDTBLS32=fields viewc32 -d out badtype.v \
	  > out/badtype.out 2>&1
	grep -qi 'unrecognized\|unknown\|error' out/badtype.out
	! FLDTBLDIR32=$(CURDIR) FIELDTBLS32=fields viewc32 -d out noend.v \
	  > out/noend.out 2>&1
	grep -qi 'END\|error' out/noend.out

clean:
	-rm -rf out ubbconfig tuxconfig
