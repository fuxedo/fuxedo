# Higher-level compatibility tests driven through tuxedo-python.
#
# Requires:
#   TUXDIR           - fuxedo (or Oracle Tuxedo) installation
#   TUXEDO_PYTHON    - path to the tuxedo-python bindings source
#                      (default: ../../tuxedo-python, the bindings clone)
#
# Usage:
#   make -C pytests check

ifndef TUXDIR
$(error TUXDIR is not set)
endif

override TUXDIR := $(abspath $(TUXDIR))
override TUXEDO_PYTHON := $(abspath $(if $(TUXEDO_PYTHON),$(TUXEDO_PYTHON),../../tuxedo-python))
export TUXDIR
export TUXEDO_PYTHON
PYV := $(shell python3 -c 'import sys; print(f"{sys.version_info.major}{sys.version_info.minor}")')
PYBUILDROOT := $(CURDIR)/scratch/tuxedo-python
PYBUILD = $(firstword $(wildcard $(PYBUILDROOT)/lib.*cpython-$(PYV)))

export PATH := $(TUXDIR)/bin:$(PATH)
export LD_LIBRARY_PATH := $(TUXDIR)/lib
export PYTHONPATH = $(PYBUILD):$(CURDIR)
export TMPDIR := $(CURDIR)/scratch/tmp
export FLDTBLDIR32 := $(TUXDIR)/udataobj
unexport LD_PRELOAD
unexport LIBRARY_PATH
unexport CPATH
unexport C_INCLUDE_PATH
unexport CPLUS_INCLUDE_PATH
# 22.1 moved SRVCNM and friends from tpadm to Usysfl32
ifneq ($(wildcard $(TUXDIR)/udataobj/Usysfl32),)
export FIELDTBLS32 := tpadm,Usysfl32
else
export FIELDTBLS32 := tpadm
endif

TESTS := $(sort $(wildcard test_*.py))

.PHONY: check module $(TESTS)

check: module $(TESTS)
	@echo "pytests: all tests passed"

module:
	@rm -rf "$(PYBUILDROOT)"
	@mkdir -p "$(TMPDIR)"
	@echo "building tuxedo-python module from $(TUXEDO_PYTHON) against $(TUXDIR)"
	@(cd "$(TUXEDO_PYTHON)" && TUXDIR="$(TUXDIR)" python3 setup.py build --build-base "$(PYBUILDROOT)")
	@PYBUILD=$$(ls -d "$(PYBUILDROOT)"/lib.*cpython-$(PYV) 2>/dev/null | head -1); \
		test -n "$$PYBUILD" || { echo "tuxedo-python build output not found under $(PYBUILDROOT)"; exit 1; }; \
		PYTHONPATH="$$PYBUILD:$(CURDIR)" python3 check_runtime.py

$(TESTS): module
	python3 $@

clean:
	rm -rf scratch __pycache__
