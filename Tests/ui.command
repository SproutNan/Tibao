#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
d=$(mktemp -d)
for name in service menu resident; do
  clang -mmacosx-version-min=13.0 -fobjc-arc "Tests/$name.m" -framework Cocoa -framework ApplicationServices -framework QuartzCore -framework IOKit -framework Carbon -framework CoreGraphics -framework Security -framework SystemConfiguration -framework ServiceManagement -o "$d/$name"
  codesign -f -s - --options runtime "$d/$name"
  "$d/$name"
done
