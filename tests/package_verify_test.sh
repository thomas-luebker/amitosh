#!/bin/sh
# Builds a tiny archive with AmigaDiskCLI "lha create" and checks that unar-based verification
# unpacks it with its folders and the same bytes. Skips cleanly without AmigaDiskCLI/unar.
cd "$(dirname "$0")/.."
CLI="$HOME/Development/AmigaDiskKit/.build/release/AmigaDiskCLI"
[ -x "$CLI" ] || CLI=$(command -v AmigaDiskCLI)
if [ -z "$CLI" ] || [ ! -x "$CLI" ]; then echo "SKIP: AmigaDiskCLI not available"; exit 0; fi
command -v unar >/dev/null 2>&1 || { echo "SKIP: unar not available"; exit 0; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
S="$T/Amitosh-9.9.9"; mkdir -p "$S/Amitosh/CPU" "$S/Amitosh/Docs with space"
printf 'hello' > "$S/README.txt"
printf '\000\000\003\363rest' > "$S/Amitosh/CPU/Amitosh.020"
printf 'doc' > "$S/Amitosh/Docs with space/a b.txt"
"$CLI" lha create "$T/Amitosh-9.9.9.lha" "$S" >/dev/null 2>&1 || { echo "SKIP: lha create failed"; exit 0; }
O="$T/out"; mkdir "$O"
unar -q -D -o "$O" "$T/Amitosh-9.9.9.lha" || { echo "FAIL: unar"; exit 1; }
diff -r "$S" "$O" || { echo "FAIL: unpacked tree differs"; exit 1; }
# the real verify must reject this tiny archive (it lacks the release files) but not on unpacking
out=$(scripts/package.sh --verify "$T/Amitosh-9.9.9.lha" 2>&1)
echo "$out" | grep -q "MISSING Amitosh/Amitosh" || { echo "FAIL: verify did not run layout checks: $out"; exit 1; }
echo "$out" | grep -q "cannot unpack" && { echo "FAIL: verify could not unpack"; exit 1; }
echo "package_verify_test ok"
