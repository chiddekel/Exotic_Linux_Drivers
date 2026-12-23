#!/bin/sh
# Runs inside the container (see "make dosbox"): dosbox/build/dosbox_0.74.orig.tar.gz -> dosbox/build/dosbox
set -e
S=/p/dosbox/build/dosbox-src
if [ ! -f $S/config.h ]; then
	rm -rf $S; mkdir -p $S
	tar -C $S --strip-components=1 --no-same-owner -xzf /p/dosbox/build/dosbox_0.74.orig.tar.gz
	cd $S
	patch -p1 < /p/dosbox/dosbox-0.74-virge.patch
	ln -s /p/dosbox/vga_virge.cpp src/hardware/
	{ aclocal; autoheader; automake --add-missing --copy --include-deps; autoconf; } 2>/dev/null
	# stddef.h: needed by GCC 4.6 and later.
	# --host: configure looks at the kernel, which is 64-bit on the build machine.
	CXXFLAGS="-O2 -march=i586 -mtune=pentium -fomit-frame-pointer -include stddef.h -I/p/driver" CFLAGS="-O2 -march=i586" \
		./configure --build=i586-pc-linux-gnu --host=i586-pc-linux-gnu \
		--disable-opengl --disable-debug LIBS=-lrt >configure.log 2>&1
fi
cd $S
make -j"$(nproc)" >make.log 2>&1 || { grep -A5 error make.log; exit 1; }
strip -o /p/dosbox/build/dosbox src/dosbox
