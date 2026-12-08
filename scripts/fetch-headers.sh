#!/bin/sh
# Copy the third-party SDK headers the NDK does not ship into vendor/ (untracked).
# Override the locations with SANA_INC, AHI_INC and CGX_INC.
set -eu
cd "$(dirname "$0")/.."
TC="${TC:-$HOME/Development/amiopenrtc2/toolchain/amiga-gcc}"
SANA_INC="${SANA_INC:-$TC/projects/NDK3.2/SANA+RoadshowTCP-IP/include}"
# AHI and CyberGraphX come from the second (GCC 16) toolchain's include tree
SDK_INC="${SDK_INC:-$HOME/opt/amiga16/m68k-amigaos/include}"
V=vendor/include
rm -rf "$V"
mkdir -p "$V/devices" "$V/libraries" "$V/proto" "$V/inline" "$V/clib" "$V/defines" "$V/cybergraphx" "$V/cybergraphics"
cp "$SANA_INC/devices/sana2.h" "$SANA_INC/devices/sana2specialstats.h" "$V/devices/"
cp "$SDK_INC/devices/ahi.h" "$V/devices/"
for d in proto inline clib defines libraries; do
	for f in "$SDK_INC/$d"/ahi*.h "$SDK_INC/$d"/cybergraphics*.h; do
		[ -f "$f" ] && cp "$f" "$V/$d/"
	done
done
cp "$SDK_INC/cybergraphx/"*.h "$V/cybergraphx/"
cp "$SDK_INC/cybergraphx/cybergraphics.h" "$V/cybergraphics/"
# MUI 3.8 developer headers
MUI_INC="${MUI_INC:-$HOME/Development/amipkg/vendor/mui/include}"
rm -rf vendor/mui
mkdir -p vendor/mui
cp -R "$MUI_INC/." vendor/mui/
echo "headers copied to $V and vendor/mui"
