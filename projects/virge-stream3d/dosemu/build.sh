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
	for f in dosemu/vs3d_out.c dosemu/vs3d_out.h driver/vs3d_ioctl.h driver/vs3d_regs.h; do ln -s /p/$f src/plugin/sdl/; done
	./configure --build=i586-pc-linux-gnu --host=i586-pc-linux-gnu --prefix=/usr --libdir=/usr/lib --sysconfdir=/etc/dosemu \
		--with-x11fontdir=/usr/share/fonts/X11/misc/dosemu --with-syshdimagedir=/var/lib/dosemu >configure.log 2>&1
	touch configured
fi
cd $S
make >make.log 2>&1 || { tail -30 make.log; exit 1; }
find . -name "libplugin_sdl.so" -exec strip -o $B/libplugin_sdl.so {} \;
ls -la $B/libplugin_sdl.so
