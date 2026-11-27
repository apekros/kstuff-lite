#   Copyright (C) 2025 John Törnblom
#
# This file is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; see the file COPYING. If not see
# <http://www.gnu.org/licenses/>.

PS5_HOST ?= ps5
PS5_PORT ?= 9021

ifdef PS5_PAYLOAD_SDK
    include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
else
    $(error PS5_PAYLOAD_SDK is undefined)
endif

LOADER_OPT ?= -O2
CFLAGS += -Wall -Werror
CPPFLAGS += -Iinclude

LDFLAGS += -lz \
           -lSceSystemService \
           -lSceUserService \
           -lSceAppInstUtil \
           -lSceFsInternalForVsh \
           -lsqlite3 \
		   -Wl,-s

# Automatically grab all .c files in src/
SRC := $(shell find src -name '*.c')

all: kstuff.elf

.FORCE:

../ps5-kstuff/payload.bin: .FORCE
	$(MAKE) -C ../ps5-kstuff/

kstuff.elf: ../ps5-kstuff/payload.bin $(SRC) include/shellcore_dynlib_abi.h ../lib/r0gdb-bootstrap.h ../lib/shellcore-imports.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LOADER_OPT) $(SRC) -o $@ $(LDFLAGS)

clean:
	rm -f *.o *.elf tests/*.out

# Runs on the build host, no SDK needed.
HOST_CC ?= cc

HOST_TESTS := ppr_images ppr_worker ppr_readmem ppr_resume ppr_resume_context

host-test: $(HOST_TESTS:%=tests/%.checked)

tests/ppr_resume_context.checked: tests/ppr_resume_context_test.c \
		tests/ppr_resume_context.golden src/ppr/ppr_resume.c \
		src/ppr/ppr_resume.h src/ppr/ppr_resume_policy.c \
		src/ppr/ppr_resume_policy.h
	$(HOST_CC) -O1 -Wall -Wextra -Werror -pthread \
		-o tests/ppr_resume_context_test.out tests/ppr_resume_context_test.c
	./tests/ppr_resume_context_test.out | cmp - tests/ppr_resume_context.golden

tests/ppr_resume.checked: tests/ppr_resume_test.c tests/ppr_resume.golden \
		src/ppr/ppr_resume_policy.c src/ppr/ppr_resume_policy.h
	$(HOST_CC) -O1 -Wall -Wextra -Werror -o tests/ppr_resume_test.out \
		tests/ppr_resume_test.c
	./tests/ppr_resume_test.out | cmp - tests/ppr_resume.golden

tests/ppr_readmem.checked: tests/ppr_readmem_test.c tests/ppr_readmem.golden \
		tests/a53_sim.c tests/a53_sim.h src/ppr/ppr_patch.c \
		src/ppr/readmem_transport.c src/ppr/readmem_transport.h \
		src/ppr/readmem_assets.inc
	$(HOST_CC) -O1 -Wall -Wextra -Werror -Isrc/ppr -o tests/ppr_readmem_test.out \
		tests/ppr_readmem_test.c tests/a53_sim.c src/ppr/ppr_patch.c \
		src/ppr/readmem_transport.c
	./tests/ppr_readmem_test.out | cmp - tests/ppr_readmem.golden

tests/%.checked: tests/%_test.c tests/%.golden src/ppr/ppr_patch.c src/ppr/ppr_patch.h src/ppr/ppr_profiles.inc
	$(HOST_CC) -O1 -Wall -Wextra -Werror -o tests/$*_test.out $<
	./tests/$*_test.out | cmp - tests/$*.golden

.PHONY: host-test

test: kstuff.elf
	$(PS5_DEPLOY) -h $(PS5_HOST) -p $(PS5_PORT) $^
