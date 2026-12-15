#!/bin/sh
# Build the tester release: dist/Amitosh-<version>.lha. Needs nothing on the
# Amiga but AmigaOS itself: unpack, drag the Amitosh drawer anywhere, run
# "Prepare Amitosh" once, start "Amitosh".
#
# Usage:
#   scripts/package.sh [VERSION]               build everything and the archive, then verify it
#                                              (e.g. scripts/package.sh 0.2.3; give the version
#                                              of AMITOSH_VERSION in main_amiga.cpp)
#   scripts/package.sh --lharc-amiga [VERSION] build and stage the tree, print the AmigaOS
#                                              commands that make the archive with a real LhA
#   scripts/package.sh --verify ARCHIVE        only check an existing archive (unpack, layout,
#                                              hunk magic); exit 1 and "ARCHIVE NOT READY" if not
# Archive step: AMITOSH_ARCHIVER="cmd {src} {out}" overrides the default
# (AmigaDiskCLI "lha create"). Unpack step of the verification: AMITOSH_UNPACKER="cmd {archive} {dir}"
# overrides the default (unar from The Unarchiver, else host "lha" from lhasa).
# Verification also diffs the unpacked tree against dist/Amitosh-<ver>/ when that exists. See docs/RELEASE.md.
set -e
cd "$(dirname "$0")/.."

# ---- verification: usable on its own ---------------------------------------
verify() {
	ARCHIVE="$1"
	[ -f "$ARCHIVE" ] || { echo "no such archive: $ARCHIVE"; echo "ARCHIVE NOT READY"; return 1; }
	CHK=$(mktemp -d)
	ok=0
	if [ -n "$AMITOSH_UNPACKER" ]; then
		eval "$(echo "$AMITOSH_UNPACKER" | sed "s#{archive}#$ARCHIVE#; s#{dir}#$CHK#")" >/dev/null 2>&1 && ok=1
	elif command -v unar >/dev/null 2>&1; then
		# unar (The Unarchiver) reads LhA path separators correctly, including archives
		# written by AmigaDiskKit that lhasa lists with '?' instead of '/'.
		unar -q -D -o "$CHK" "$ARCHIVE" >/dev/null 2>&1 && ok=1
	else
		{ lha xq "$ARCHIVE" -w="$CHK" || lha -xqw="$CHK" "$ARCHIVE"; } >/dev/null 2>&1 && ok=1
	fi
	if [ $ok = 0 ]; then
		echo "cannot unpack $ARCHIVE (an archive that does not unpack is not releasable)"
		rm -rf "$CHK"; echo "ARCHIVE NOT READY"; return 1
	fi
	fail=0
	for f in "Amitosh/Amitosh" "Amitosh/Amitosh Settings (MUI)" "Amitosh/Amitosh Settings (GadTools)" \
	         "Amitosh/First Boot Assistant" "Amitosh/Prepare Amitosh" \
	         "Amitosh/CPU/Amitosh.020" "Amitosh/CPU/Amitosh.040" "Amitosh/CPU/Amitosh.060"; do
		if [ ! -f "$CHK/$f" ]; then echo "MISSING $f"; fail=1; continue; fi
		magic=$(xxd -p -l 4 "$CHK/$f")
		[ "$magic" = "000003f3" ] || { echo "NOT A HUNK EXECUTABLE: $f ($magic)"; fail=1; }
	done
	for f in Amitosh.info README.txt TESTGUIDE.txt "Amitosh/Shared/Amitosh Control" "Amitosh/Shared/.rsrc/Amitosh Control" "Amitosh/Scripts/amitosh-ctl.rexx" Amitosh/Amitosh.info Amitosh/Docs/README.txt Amitosh/Docs/COPYING \
	         "Amitosh/Amitosh Settings (MUI).info" "Amitosh/Amitosh Settings (GadTools).info" \
	         "Amitosh/First Boot Assistant.info" "Amitosh/Prepare Amitosh.info" \
	         README.txt.info TESTGUIDE.txt.info Amitosh/Docs.info Amitosh/Docs/README.txt.info Amitosh/Docs/TESTGUIDE.txt.info Amitosh/Icons/def_hfv.info; do
		[ -f "$CHK/$f" ] || { echo "MISSING $f"; fail=1; }
	done
	# the unpacked tree must equal the staged tree (same files, same bytes), when it is there
	STAGED="${ARCHIVE%.lha}"
	if [ -d "$STAGED" ]; then
		if ! diff -r "$STAGED" "$CHK" >/dev/null 2>&1; then
			echo "UNPACKED TREE DIFFERS FROM $STAGED:"; diff -rq "$STAGED" "$CHK" | head; fail=1
		fi
	else
		echo "note: no staged tree $STAGED, content comparison skipped"
	fi
	rm -rf "$CHK"
	[ $fail = 0 ] || { echo "ARCHIVE NOT READY"; return 1; }
	echo "archive verified: $ARCHIVE"
	ls -la "$ARCHIVE"
}

if [ "$1" = "--verify" ]; then
	[ -n "$2" ] || { echo "usage: $0 --verify ARCHIVE.lha"; exit 2; }
	verify "$2"; exit $?
fi

MODE=lha
if [ "$1" = "--lharc-amiga" ]; then MODE=amiga; shift; fi
VER="${1:-0.2.3}"
OUT=dist/Amitosh-$VER
D="$OUT/Amitosh"
ARCHIVE="dist/Amitosh-$VER.lha"

rm -rf "$OUT" "$ARCHIVE"; mkdir -p "$D/CPU" "$D/Docs" "$D/Shared" "$D/Scripts" "$D/Icons"
# from scratch: objects do not depend on the Makefile's compiler flags
rm -rf build/68020 build/68040 build/68060
for c in 68020 68040 68060; do make CPU=$c >/dev/null; done
# every build must start without an FPU
for c in 68020 68040 68060; do
	if "${TOOLCHAIN:-$HOME/opt/amiga}/bin/m68k-amigaos-objdump" -t build/$c/Amitosh | grep -q fpucheck; then
		echo "build/$c/Amitosh requires an FPU"; exit 1
	fi
done
L=build/68020/Launcher
cp build/68020/Amitosh "$D/CPU/Amitosh.020"
cp build/68040/Amitosh "$D/CPU/Amitosh.040"
cp build/68060/Amitosh "$D/CPU/Amitosh.060"
cp $L "$D/Amitosh";                          cp icon/Amitosh.info "$D/Amitosh.info"
cp $L "$D/Amitosh Settings (MUI)";           cp icon/amitosh-mui.info "$D/Amitosh Settings (MUI).info"
cp $L "$D/Amitosh Settings (GadTools)";      cp icon/amitosh-gad.info "$D/Amitosh Settings (GadTools).info"
cp $L "$D/First Boot Assistant";             cp icon/amitosh-assist.info "$D/First Boot Assistant.info"
cp build/68020/PrepareEmul "$D/Prepare Amitosh"; cp icon/prepare.info "$D/Prepare Amitosh.info"
cp icon/amitosh-drawer.info "$OUT/Amitosh.info"
cp dist-src/README.txt "$OUT/README.txt"; cp dist-src/README.txt "$D/Docs/README.txt"
cp COPYING NOTICE.md docs/GUI.md docs/BACKLOG.md docs/MACAGENT.md docs/AMITOSHCTL.md "$D/Docs/"
cp dist-src/TESTGUIDE.txt "$OUT/TESTGUIDE.txt"; cp dist-src/TESTGUIDE.txt "$D/Docs/TESTGUIDE.txt"
# Workbench shows only files that have an icon: without these a tester sees neither the
# documents nor the Docs drawer and has no way to read the instructions
for f in "$OUT/README.txt" "$OUT/TESTGUIDE.txt" "$D/Docs/README.txt" "$D/Docs/TESTGUIDE.txt"; do
	python3 tools/docicon/docicon.py "$f.info"
done
cp icon/amitosh-drawer.info "$D/Docs.info"
# project icon for Mac disk images: double-click starts Amitosh with the image (README, "Double-click")
cp icon/def_hfv.info "$D/Icons/def_hfv.info"
# the Mac-side helper, ready to be the Mac's shared folder (data fork + .rsrc + .finf)
python3 tools/macagent/build.py "$D/Shared" >/dev/null
cp tools/amitoshctl/amitosh-ctl.rexx tools/amitoshctl/amitosh-mount.rexx "$D/Scripts/"

# AmitoshAgent is optional and NOT part of the package above: its own folder and archive
AOUT=dist/AmitoshAgent-$VER
AARCHIVE="dist/AmitoshAgent-$VER.lha"
rm -rf "$AOUT" "$AARCHIVE"; mkdir -p "$AOUT"
python3 tools/macagent/macbuild.py "$AOUT/AmitoshAgent" >/dev/null
cp dist-src/AmitoshAgent.txt "$AOUT/AmitoshAgent.txt"
cp COPYING "$AOUT/COPYING"
python3 tools/docicon/docicon.py "$AOUT/AmitoshAgent.txt.info"

if [ $MODE = amiga ]; then
	cat <<EOF
Staged the tree in $OUT (no archive made). To make the archive with a real LhA:

  1. Copy the folder $OUT to the Amiga, e.g. to Work:Amitosh-$VER
     (keep the .info files; the Amiga needs the execute bits only on the
     executables, and AmigaDOS keeps them).
  2. In a Shell on the Amiga:

       CD Work:Amitosh-$VER
       lha -r a RAM:Amitosh-$VER.lha Amitosh Amitosh.info README.txt

     (-r recurses into the Amitosh drawer. The archive root must hold
     Amitosh.info, README.txt and the Amitosh drawer, nothing above them.)
  3. Copy RAM:Amitosh-$VER.lha back to this Mac as $ARCHIVE
  4. Check it here before it goes anywhere:

       scripts/package.sh --verify $ARCHIVE

     Only an archive that prints "archive verified" is releasable.
EOF
	exit 0
fi

# ---- archive ----------------------------------------------------------------
if [ -n "$AMITOSH_ARCHIVER" ]; then
	eval "$(echo "$AMITOSH_ARCHIVER" | sed "s#{src}#$OUT#; s#{out}#$ARCHIVE#")"
else
	CLI="$(cd ~/Development/AmigaDiskKit && swift build -c release --show-bin-path)/AmigaDiskCLI"
	"$CLI" lha create "$ARCHIVE" "$OUT"
fi
if [ -n "$AMITOSH_ARCHIVER" ]; then
	eval "$(echo "$AMITOSH_ARCHIVER" | sed "s#{src}#$AOUT#; s#{out}#$AARCHIVE#")"
else
	"$CLI" lha create "$AARCHIVE" "$AOUT"
fi
echo "optional helper: $AARCHIVE"
verify "$ARCHIVE"
