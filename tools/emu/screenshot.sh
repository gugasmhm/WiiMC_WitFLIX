#!/bin/bash
# Liga o boot.dol no Dolphin, com um cartao SD montado a partir de uma pasta,
# e fotografa a tela. Uso: screenshot.sh pasta-apps-witflix
set -x
APP="$1"
export HOME="$PWD/emu-home"
USERDIR="$HOME/dolphin"
mkdir -p "$USERDIR/Load/WiiSDSync/apps/witflix" shots
cp -r "$APP"/. "$USERDIR/Load/WiiSDSync/apps/witflix/"
export DISPLAY=:99
Xvfb :99 -screen 0 800x600x24 &
sleep 2
EMU=$(command -v dolphin-emu-nogui || echo /usr/games/dolphin-emu-nogui)
timeout 150 "$EMU" -u "$USERDIR" -p x11 -v "Software Renderer" \
  -C Dolphin.Core.WiiSDCard=True -C Dolphin.Core.WiiSDCardEnableFolderSync=True \
  -C Dolphin.Core.WiiSDCardAllowWrites=True -C Dolphin.DSP.Backend="No Audio Output" \
  -C Logger.Options.WriteToConsole=True -C Logger.Logs.OSREPORT=True -C Logger.Logs.OSREPORT_HLE=True \
  -e "$APP/boot.dol" > shots/dolphin.log 2>&1 &
for t in 30 60 100 140; do
  sleep $((t - ${last:-0})); last=$t
  import -window root "shots/tela-$t.png" || true
done
wait
ls -l shots
tail -40 shots/dolphin.log
