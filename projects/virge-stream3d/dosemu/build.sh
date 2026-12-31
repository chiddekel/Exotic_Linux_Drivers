#!/bin/sh
# Runs inside the container (see "make dosemu"): builds libplugin_sdl.so of DOSEMU 1.4.0+svn.2080
# with the output of vs3d_out.c. Everything else of DOSEMU stays the package of Debian 7.
set -e
B=/p/dosemu/build
S=$B/src
if [ ! -f $S/configured ]; then
	mkdir -p $S
	tar -C $S --strip-components=1 --no-same-owner -xjf $B/dosemu_1.4.0+svn.2080.orig.tar.bz2
	tar -C $S --no-same-owner -xzf $B/dosemu_1.4.0+svn.2080-1.debian.tar.gz
	cd $S
	for p in $(cat debian/patches/series); do patch -s -p1 < debian/patches/$p; done
	patch -p1 < /p/dosemu/dosemu-1.4.0-vs3d.patch
	./configure --build=i586-pc-linux-gnu --host=i586-pc-linux-gnu --prefix=/usr --libdir=/usr/lib --sysconfdir=/etc/dosemu \
		--with-x11fontdir=/usr/share/fonts/X11/misc/dosemu --with-syshdimagedir=/var/lib/dosemu >configure.log 2>&1
	touch configured
fi
cd $S
for f in dosemu/vs3d_out.c dosemu/vs3d_out.h dosemu/vs3d_phd.c dosemu/vs3d_phd.h dosemu/vs3d_fill.c dosemu/vs3d_fill.h driver/vs3d_ioctl.h driver/vs3d_regs.h \
	engine/phd.c potok/potok.c potok/virge.c potok/cpu.c potok/relation.c potok/picture.c potok/spans.c lib/vs3d.c lib/setup.c lib/config.c; do ln -sf /p/$f src/plugin/sdl/; done
sed -i -e 's/^CFILES=sdl.c .*/CFILES=sdl.c vs3d_out.c vs3d_phd.c vs3d_fill.c phd.c potok.c virge.c cpu.c relation.c picture.c spans.c vs3d.c setup.c config.c keyb_SDL.c mouse_SDL.c snd_o_SDL.c/' \
	-e 's|^ALL_CPPFLAGS+=$(SDL_CFLAGS).*|ALL_CPPFLAGS+=$(SDL_CFLAGS) -I/p/engine -I/p/potok -I/p/lib -march=i586 -mtune=pentium|' src/plugin/sdl/Makefile
rm -f src/plugin/sdl/*.[do]	# no objects of other headers or flags
make >make.log 2>&1 || { tail -30 make.log; exit 1; }
find . -name "libplugin_sdl.so" -exec strip -o $B/libplugin_sdl.so {} \;
ls -la $B/libplugin_sdl.so
