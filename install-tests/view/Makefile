include ../mk/domain.mk

check:
	# Solaris /bin/sh has no ! negation: invert via the exit status
	viewc32 -h; test $$? -ne 0
	viewc32 -n invalid0.v; test $$? -ne 0
	viewc32 -n invalid1.v; test $$? -ne 0
	viewc32 -n invalid2.v; test $$? -ne 0
	viewc32 -n valid0.v
	viewc32 -n valid1.v
	viewc32 -n valid2.v

clean:
