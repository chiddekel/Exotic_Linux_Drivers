# game.sh DIRECTORY PROGRAM: runs in the Debian guest, started by "make tombraider", "make descent2",
# "make velocity" or "make whiplash". The game runs in DOSEMU and reaches the ViRGE through Potok:
# the polygons of Tomb Raider, the finished pictures of the others. Ends when the game is left.
cat libplugin_sdl.so > /usr/lib/dosemu/libplugin_sdl.so
openvt -s -w -- sh -c "cd /games/$1; VS3D_PHD_LOG=/tmp/phd.log VS3D_OUT_LOG=/tmp/out.log SDL_VIDEODRIVER=fbcon \
	dosemu -S -I 'X { updatefreq 2 }' -K /games/$1 -E $2 >/tmp/sdl.log 2>&1"
./vs3d-restore >/dev/null 2>&1
cat /tmp/phd.log /tmp/out.log 2>/dev/null
echo ok
