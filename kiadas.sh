#!/bin/sh
# Puts a freshly built exe and the readme into frissites/, from where the installed copies update themselves.
set -e
cd "$(dirname "$0")"
mkdir -p frissites
cp "$1" frissites/JatekBotokkal.exe
sed 's/\r$//; s/$/\r/' README.md > frissites/OLVASSEL-botok.txt
cd frissites
for f in JatekBotokkal.exe OLVASSEL-botok.txt; do echo "$(sha256sum "$f" | cut -d' ' -f1) $f $f"; done > lista.txt
cat ../archivum.txt >> lista.txt
