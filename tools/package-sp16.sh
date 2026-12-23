#!/bin/sh
# The sp16plugins packager checks ARM ELF and the layout of the stick.
set -eu
if [ "$#" -ne 3 ]; then
    echo "Usage: $0 <sp16plugins checkout> <unit .clap> <output.zip>" >&2
    exit 2
fi
case "$3" in
    *.zip) ;;
    *) echo "Output must have a .zip extension" >&2; exit 2 ;;
esac
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
trap 'exit 1' HUP INT TERM
mkdir -p "$stage/docs/licenses"
cp "$2" "$stage/Foundry.clap"
cp "$repo"/docs/control-guides/sp16/README.md "$repo"/docs/control-guides/sp16/*.png "$stage/docs/"
cp "$repo/LICENSE.txt" "$stage/docs/"
cp "$repo"/licenses/*.txt "$stage/docs/licenses/"
cp "$repo/third_party/clap/LICENSE" "$stage/docs/licenses/MIT-CLAP.txt"
# The SP-16 build has no Melodee page: its headers' notice and licence, and that page's font, stay out.
rm "$stage/docs/licenses/MIT-melodee-screen.txt" "$stage/docs/licenses/OFL-departure-mono.txt"
sed -e '/^| Melodee plug-in screen /d' -e '/^| Departure Mono font /d' "$repo/THIRD_PARTY.md" > "$stage/docs/THIRD_PARTY.md"
# Nothing of another device's (SPEC 2.5): not in the binary, not in the text.
if LC_ALL=C grep -aEq 'melodee|sample\.screen|pad_layout' "$stage/Foundry.clap" \
    || LC_ALL=C grep -aiE 'mpc|melodee|akai' "$stage"/docs/*.md "$stage"/docs/*.txt; then
    echo "The SP-16 ZIP would carry another device's screen or text" >&2
    exit 1
fi
sh "$1/template/package.sh" --name "hdslave Foundry" "$stage/Foundry.clap" "$stage/docs" "$3"
