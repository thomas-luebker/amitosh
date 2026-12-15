# Amitosh - Macintosh 68k for AmigaOS 3.x
# make [CPU=68020|68040|68060]    (needs bebbo's amiga-gcc and vasm)

TOOLCHAIN ?= $(HOME)/opt/amiga
CC   = $(TOOLCHAIN)/bin/m68k-amigaos-gcc
CXX  = $(TOOLCHAIN)/bin/m68k-amigaos-g++
VASM = $(TOOLCHAIN)/bin/vasmm68k_mot
NDK  = $(TOOLCHAIN)/m68k-amigaos/ndk-include

CPU   ?= 68040
BUILD  = build/$(CPU)
# Every build runs without an FPU (68020/030 have none built in; 68LC040/EC040
# and 68LC060/EC060 neither): soft-float code and libraries. The host code does
# next to no floating point, so there is no separate FPU build. The Mac still
# gets the real FPU when exec reports one. (vasm still assembles the few
# deliberate FPU instructions in asm_support.asm, reached only with an FPU.)
FPUFLAG = -msoft-float
B      = src/basilisk
A      = $(B)/AmigaOS

# The core does raw low-memory accesses and swaps stacks: keep GCC conservative
OPT ?= -O1 -fno-omit-frame-pointer -fno-strict-aliasing -fno-delete-null-pointer-checks
# bebbo's peephole passes without "e" (dead assignments + redundant loads): it drops
# a needed clr.l before a move.w. 68020 build, set_gamma_table(): after "moveq #-50,d0"
# the zero extension of gFormulaSize was removed, the size came out as -65268, and the
# memcpy that followed (CopyMem, ~4 GB) wrote over all of memory: the 7.5.5 boot hung
# in the video driver's SetGamma (docs/BACKLOG.md, item 15a). Default is abcefhilmnprsz0.
BBB = -fbbb=abcfhilmnprsz0
CXXFLAGS = $(EXTRADEFS) $(OPT) $(BBB) -m$(CPU) $(FPUFLAG) -noixemul -fno-exceptions \
           -Wno-multichar -fpermissive -DHAVE_P96API=0 \
           -I$(B)/include -I$(B)/native_cpu -I$(A) -Ivendor/include
# Generated header dependencies: editing a header rebuilds what includes it
DEPFLAGS = -MMD -MP
LDFLAGS  = -noixemul
# Link the 68020 libraries for every CPU: with -m68040/-m68060 gcc picks the
# libm881 multilib (FPU code in printf and libm) even with -msoft-float.
LINKFLAGS = -m68020 $(FPUFLAG) -noixemul

COMMON = main prefs prefs_items rom_patches slot_rom rsrc_patches emul_op \
         macos_util xpram timer adb serial ether sony disk cdrom scsi video \
         audio extfs user_strings
HOST   = main_amiga prefs_amiga sys_amiga xpram_amiga timer_amiga clip_amiga \
         serial_amiga ether_amiga ether_nat scsi_amiga video_amiga audio_amiga \
         extfs_amiga user_strings_amiga imagefmt cdimage file64_amiga cdaudio_amiga agent_amiga profile_amiga mountcmd diskthread_amiga hostctl hostctl_amiga super_amiga appdrop_amiga wheel_amiga qdaccel_amiga

OBJS = $(COMMON:%=$(BUILD)/%.o) $(HOST:%=$(BUILD)/%.o) \
       $(BUILD)/prefs_editor.o $(BUILD)/settings.o $(BUILD)/disklist.o $(BUILD)/displaypref.o $(BUILD)/config.o $(BUILD)/precheck.o $(BUILD)/assistant.o $(BUILD)/ahipick.o $(BUILD)/notes.o \
       $(BUILD)/gui_mui.o $(BUILD)/gui_gadtools.o \
       $(BUILD)/gui_assistant_mui.o $(BUILD)/gui_assistant_gadtools.o $(BUILD)/muistubs.o $(BUILD)/kprintf.o $(BUILD)/report.o $(BUILD)/asm_support.o $(BUILD)/super_asm.o

all: $(BUILD)/Amitosh $(BUILD)/PrepareEmul $(BUILD)/Launcher

$(BUILD)/Launcher: src/amiga/launcher/launcher.c | $(BUILD)
	$(CC) -Os $(BBB) -m68000 -noixemul -Wall -o $@ $< -s

$(BUILD)/PrepareEmul: $(BUILD)/prep_start.o $(BUILD)/ReserveLow.o $(BUILD)/PrepareEmul.o
	$(CC) -nostdlib -o $@ $^ -lamiga
$(BUILD)/prep_start.o: src/amiga/prep_start.asm | $(BUILD)
	$(VASM) $(ASMDEFS) -Fhunk -m68020 -quiet -I$(NDK) -o $@ $<
$(BUILD)/ReserveLow.o: src/amiga/ReserveLow.asm | $(BUILD)
	$(VASM) $(ASMDEFS) -Fhunk -m68020 -quiet -I$(NDK) -o $@ $<
$(BUILD)/PrepareEmul.o: src/amiga/PrepareEmul.asm | $(BUILD)
	$(VASM) $(ASMDEFS) -Fhunk -m68020 -phxass -quiet -I$(NDK) -o $@ $<

$(BUILD)/Amitosh: $(OBJS)
	$(CXX) $(LINKFLAGS) -o $@ $(OBJS) -lamiga

$(BUILD)/%.o: $(B)/%.cpp vendor/include | $(BUILD)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c -o $@ $<
$(BUILD)/%.o: $(A)/%.cpp vendor/include | $(BUILD)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c -o $@ $<
$(BUILD)/%.o: src/amiga/%.cpp vendor/include | $(BUILD)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c -o $@ $<
# The preference windows are plain C; muistubs.c must stay its own unit
GUIFLAGS = -O2 $(BBB) -m$(CPU) $(FPUFLAG) -noixemul -Wall -Wno-pointer-sign -Ivendor/include -Ivendor/mui
$(BUILD)/%.o: src/amiga/gui/%.c vendor/include | $(BUILD)
	$(CC) $(GUIFLAGS) $(DEPFLAGS) -c -o $@ $<
$(BUILD)/kprintf.o: src/amiga/kprintf.c | $(BUILD)
	$(CC) -O2 $(BBB) -m$(CPU) $(FPUFLAG) -noixemul $(EXTRADEFS) $(DEPFLAGS) -c -o $@ $<
# "Send report" and the freeze report: knows which CPU it was built for
$(BUILD)/report.o: src/amiga/report.c vendor/include | $(BUILD)
	$(CC) $(GUIFLAGS) -DAMITOSH_CPU=\"$(CPU)\" -Isrc/amiga $(DEPFLAGS) -c -o $@ $<
$(BUILD)/asm_support.o: $(A)/asm_support.asm | $(BUILD)
	$(VASM) $(ASMDEFS) -Fhunk -m68020 -m68882 -phxass -quiet -I$(NDK) -o $@ $<

$(BUILD)/super_asm.o: $(A)/super_asm.asm | $(BUILD)
	$(VASM) $(ASMDEFS) -Fhunk -m68020 -m68882 -phxass -quiet -I$(NDK) -o $@ $<

-include $(OBJS:.o=.d)

vendor/include:
	scripts/fetch-headers.sh
$(BUILD):
	mkdir -p $@

clean:
	rm -rf build

# Host tests (run on the Mac, not the Amiga). Every test must pass; the first
# failure stops make with a non-zero status.
#   tickclock_test     the real src/basilisk/AmigaOS/tickclock.h (pref tickirq)
#   clock_test         the real src/basilisk/AmigaOS/clocklogic.h (Mac time zone from the Amiga)
#   keylayout_test     the real src/basilisk/AmigaOS/keylayout.h (Mac keyboard layout from the Amiga keymap)
#   wheel_test         the real src/basilisk/AmigaOS/wheel_logic.h (which scroll arrow a wheel step clicks)
#   bootwait_test      src/basilisk/include/boot_wait.h (the ROM's wait for a SCSI startup disk)
#   disklist_test      the real src/amiga/gui/disklist.c
#   displaypref_test   the real src/amiga/gui/displaypref.c (the Display setting and its pref strings)
#   picklist_test      src/amiga/gui/picklist.h (when a cycle becomes a list requester)
#   clip_test          clipboard text: Mac Roman <-> ISO-8859-1, CR <-> LF, IFF FTXT (cliptext.h)
#   extfsname_test     names in the volume "Amiga": Mac Roman <-> ISO-8859-1, %XX, round trips (extfsname.h)
#   mount_test         also the drag and drop rules: mount or copy, names, drawer limits
#   agent_tail_test    the log tail / file path logic of host functions 12 and 13 (mountcmd.cpp)
#   hostctl_test       remote control: command lines, keys, PNG, window/menu reading (hostctl.cpp)
#   macagent_test      the C code that runs in the Mac (tools/macagent/mac) on a fake Mac
#   notes_test         src/amiga/gui/notes.h (ENVARC:Amitosh_notes: the notes shown once)
#   precheck_amiga_test the real src/amiga/gui/precheck.c on tests/shim/amiga
#   prefs_test         the real src/amiga/prefs_editor.cpp on tests/shim/prefs
#   diskthread_test    the real diskthread_amiga.cpp on tests/shim/diskthread (pthreads)
#   nat_test           the real ether_nat.cpp ("ether nat") on tests/shim/nat, AddressSanitizer
#   present_sched_test src/basilisk/include/present_sched.h (which bands the presenter looks at, its CPU budget)
#   qdaccel_test       src/basilisk/include/qdaccel.h (which QuickDraw BitBlt calls go to the graphics card)
#   diskcache_test     src/basilisk/include/diskcache.h (read cache for disk image files)
#   privinline_test    src/basilisk/include/privinline.h (the "save SR, mask interrupts" idiom becomes a jsr)
#   report_test        src/amiga/report_logic.h: the freeze watch (30 s without Mac Ticks), CPU names, hints
#   fmt_check          RawDoFmt formats (amiga.lib sprintf, kprintf, hlog, ...) in Amiga-built code:
#                      no 16-bit %d/%x/%u/%c, no sprintf return value (tests/fmt_check.py)
# Python tests: every tools/macagent/test_*.py and tools/amitoshctl/test_*.py.
TESTDIR = build/tests
HOSTCC ?= cc
HOSTCXX ?= c++
PYTESTS = $(wildcard tools/macagent/test_*.py tools/amitoshctl/test_*.py tools/docicon/test_*.py)

test:
	@set -e; mkdir -p $(TESTDIR); \
	echo "== fmt_check"; python3 tests/fmt_check.py; \
	echo "== bbb_check"; python3 tests/bbb_check.py $(CXX) $(OPT) $(BBB); \
	for t in emulop imagefmt cdimage video video_direct present_sched qdaccel mount vroot agent_tail hostctl privpatch hwpatch tickclock chipcheck profile serial crash bootwait clip extfsname clknomem hwpriv abs4 report clock keylayout wheel diskcache privinline; do\
		echo "== $${t}_test"; $(HOSTCC) -Wall -o $(TESTDIR)/$${t}_test tests/$${t}_test.c; $(TESTDIR)/$${t}_test; \
	done; \
	echo "== macagent_test"; $(HOSTCC) -Wall -Wno-multichar -o $(TESTDIR)/macagent_test tests/macagent_test.c; $(TESTDIR)/macagent_test; \
	for t in precheck assistant displaypref picklist textwrap notes; do \
		echo "== $${t}_test"; $(HOSTCC) -Wall -Isrc/amiga/gui -o $(TESTDIR)/$${t}_test tests/$${t}_test.c; $(TESTDIR)/$${t}_test; \
	done; \
	echo "== disklist_test"; $(HOSTCC) -Wall -Isrc/amiga/gui -o $(TESTDIR)/disklist_test tests/disklist_test.c src/amiga/gui/disklist.c; $(TESTDIR)/disklist_test; \
	echo "== precheck_amiga_test"; $(HOSTCC) -Wall -Wno-unused-function -Itests/shim/amiga -Isrc/amiga/gui -o $(TESTDIR)/precheck_amiga_test tests/precheck_amiga_test.c; $(TESTDIR)/precheck_amiga_test; \
	echo "== prefs_test"; $(HOSTCXX) -std=c++11 -Wall -Itests/shim/prefs -Isrc/amiga -Isrc/amiga/gui -o $(TESTDIR)/prefs_test tests/prefs_test.cpp; $(TESTDIR)/prefs_test; \
	echo "== diskthread_test"; $(HOSTCXX) -std=c++11 -Wall -Wno-unused-function -pthread -Itests/shim/diskthread -o $(TESTDIR)/diskthread_test tests/diskthread_test.cpp; $(TESTDIR)/diskthread_test; \
	echo "== timer_test"; $(HOSTCXX) -std=c++11 -Wall -Wno-parentheses -Itests/shim/timer -Isrc/basilisk/include -Isrc/basilisk/AmigaOS -o $(TESTDIR)/timer_test tests/timer_test.cpp; $(TESTDIR)/timer_test; \
	echo "== nat_test"; $(HOSTCXX) -std=c++11 -Wall -Wno-unused-function -g -fsanitize=address,undefined -fno-sanitize-recover=all -include tests/shim/nat/amiga_shim.h -Itests/shim/nat -Isrc/basilisk/include -o $(TESTDIR)/nat_test tests/nat_test.cpp; $(TESTDIR)/nat_test; \
	echo "== package_verify_test";sh tests/package_verify_test.sh; \
	for p in $(PYTESTS); do echo "== $$p"; python3 $$p; done; \
	echo "ALL HOST TESTS PASSED"
.PHONY: all clean test
