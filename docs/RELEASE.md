# Release packaging

`scripts/package.sh <version>` builds `dist/Amitosh-<version>.lha` (uses
AmigaDiskKit's `lha create`; nothing from the archive is needed on the Amiga)
and then verifies it. Three modes:

    scripts/package.sh 0.1.0                 build, archive, verify
    scripts/package.sh --lharc-amiga 0.1.0   build, stage dist/Amitosh-0.1.0, print the AmigaOS commands
    scripts/package.sh --verify dist/Amitosh-0.1.0.lha   verify only

**Do not call an archive ready unless `--verify` prints `archive verified`.**
Verification unpacks the archive with `unar` (The Unarchiver, `brew install unar`;
falls back to host `lha`/lhasa if unar is missing; override with
`AMITOSH_UNPACKER="cmd {archive} {dir}"`), checks that the layout below is there
including the icons, that the launcher, Prepare Amitosh and the three CPU
builds start with the hunk magic `000003f3`, and that the unpacked tree is
identical (files and bytes) to the staged tree `dist/Amitosh-<version>/` next to
the archive. It does not run anything. An archive that cannot be unpacked fails it.
`tests/package_verify_test.sh` (part of `make test`) builds a tiny archive with
AmigaDiskCLI and checks it unpacks with folders; it skips if AmigaDiskCLI or unar is absent.

**Pluggable archiver:** `AMITOSH_ARCHIVER="cmd {src} {out}"` replaces the default
(`{src}` is `dist/Amitosh-<version>`, `{out}` the `.lha` to write). The archive
root must hold `Amitosh.info`, `README.txt` and the `Amitosh` drawer.

**lhasa and AmigaDiskKit archives (2026-12-06):** archives from AmigaDiskKit's
`lha create` are fine (real LhA 2.15 on the Amiga unpacks all 29 files with
folders), but lhasa lists the path separators as `?` and cannot extract them.
That is why verification uses `unar`, which reads them correctly. The alternative
of making the archive on the Amiga (`scripts/package.sh --lharc-amiga <ver>`, then
`lha -r a RAM:Amitosh-<ver>.lha Amitosh Amitosh.info README.txt`) still works.

`make test` runs all host tests before a release (see GUI.md).

Layout of the archive:

    Amitosh.info              drawer icon
    README.txt
    Amitosh/                  drag this drawer anywhere
      Amitosh                 launcher (src/amiga/launcher/launcher.c, 3 KB)
      Amitosh Settings (MUI), Amitosh Settings (GadTools), First Boot Assistant
                              the same launcher; the icon's tool types
                              (GADTOOLS, ASSISTANT) say what to start
      Prepare Amitosh         reserves low Chip RAM (src/amiga/PrepareEmul.asm)
      CPU/Amitosh.020|.040|.060
      Docs/

The launcher picks the build from `SysBase->AttnFlags`, gives it a 200000 byte
stack, and passes `ASSISTANT` / `GADTOOLS` on. There is no installer script and
no dependency on IconX, Installer or MUI (MUI is used when present).

Tested on the Amigo guest (68060, OS 3.2.3) only: launcher from a Shell, both
assistants and the GadTools settings. Not yet tested: starting from a Workbench
double-click, Start/Finish in the assistants, real hardware.
