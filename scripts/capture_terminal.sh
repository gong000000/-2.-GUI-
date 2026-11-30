#!/bin/bash
# 서버 콘솔/테스트 실행 결과를 xterm으로 캡처
set -e
cd "$(dirname "$0")/.."
pkill -x xterm 2>/dev/null || true
pkill -x retrotalk-serve 2>/dev/null || true
pkill -x Xvfb 2>/dev/null || true
rm -rf data/report-term
mkdir -p data/report-term docs/screenshots

Xvfb :98 -screen 0 1200x800x24 >/tmp/retrotalk-xvfb-term.log 2>&1 &
XPID=$!
trap 'pkill -x xterm 2>/dev/null || true; kill $XPID 2>/dev/null || true' EXIT
sleep 1
export DISPLAY=:98

xterm -geometry 120x40+10+10 -bg '#0b0b0b' -fg '#d8d8d8' \
      -fa 'D2Coding' -fs 10 -title 'RetroTalk Server Console' \
      -e bash -lc "cd '$PWD'; ./build/retrotalk-server --port 9093 \
          --db data/report-term/term.db --files data/report-term/files \
          --log data/report-term/server.log --motd assets/motd.txt; echo; read -r" &
sleep 3
SWID=$(xdotool search --name 'RetroTalk Server Console' | head -1)
if [ -n "$SWID" ]; then
    import -window "$SWID" docs/screenshots/server-start.png
fi
xdotool type --delay 40 "stats"
xdotool key Return
sleep 0.6
xdotool type --delay 40 "users"
xdotool key Return
sleep 0.6
xdotool type --delay 40 "rooms"
xdotool key Return
sleep 1.2
if [ -n "$SWID" ]; then
    import -window "$SWID" docs/screenshots/server-console.png
fi
pkill -x xterm 2>/dev/null || true
pkill -x retrotalk-serve 2>/dev/null || true
sleep 1

xterm -geometry 120x40+10+10 -bg '#0b0b0b' -fg '#d8d8d8' \
      -fa 'D2Coding' -fs 10 -title 'RetroTalk Test Results' \
      -e bash -lc "cd '$PWD'; make test; echo; echo '--- test finished ---'; read -r" &
sleep 9
TWID=$(xdotool search --name 'RetroTalk Test Results' | head -1)
if [ -n "$TWID" ]; then
    import -window "$TWID" docs/screenshots/test-results.png
fi
pkill -x xterm 2>/dev/null || true
echo "terminal screenshots saved"
