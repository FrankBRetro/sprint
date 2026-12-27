#!/bin/sh
# make.sh page.html out.pdf - prints a manual with Chrome (or Chromium)
cd "$(dirname "$0")"
for c in "$CHROME" google-chrome chromium "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
do command -v "$c" >/dev/null 2>&1 && break; done
"$c" --headless --no-sandbox --disable-gpu --allow-file-access-from-files --no-pdf-header-footer --print-to-pdf="$2" "file://$PWD/$1"
