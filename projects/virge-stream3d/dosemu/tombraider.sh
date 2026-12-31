# Runs in the Debian guest, started by "make tombraider": the demo of Tomb Raider in DOSEMU, with
# its polygons drawn by the ViRGE through vs3d.ko. Ends when the game is left.
cat libplugin_sdl.so > /usr/lib/dosemu/libplugin_sdl.so
openvt -s -w -- sh -c "cd /games/TOMB; VS3D_PHD_LOG=/tmp/phd.log SDL_VIDEODRIVER=fbcon \
	dosemu -S -I 'X { updatefreq 2 }' -K /games/TOMB -E TOMB.EXE >/tmp/sdl.log 2>&1"
./vs3d-restore >/dev/null 2>&1
cat /tmp/phd.log
echo ok
