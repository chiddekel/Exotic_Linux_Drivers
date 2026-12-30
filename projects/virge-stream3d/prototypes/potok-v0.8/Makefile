CFLAGS ?= -O2 -Wall -Wextra -std=gnu89
KDIR ?= /lib/modules/$(shell uname -r)/build
all: demo bridge
demo: demo.c game.h potok.h
	$(CC) $(CFLAGS) demo.c -o demo
bridge: bridge.c core.h scene.h potok.h stream_model.h stream_hw.h stream.h vram.h fifo.h delta.h tri.h rop.h
	$(CC) $(CFLAGS) -Wno-unused-function bridge.c -o bridge
module:
	$(MAKE) -C $(KDIR) M=$(CURDIR)/kernel modules
test: all test_rop test_tri test_fifo test_stream phase test_resident test_resident_scene
	./demo
	./bridge cpu last.ppm < SCENE.PTK
	python3 test.py
	./test_rop
	./test_tri
	./test_fifo
	./test_stream
	./phase
	./test_resident
	./test_resident_scene
	./bridge stream streamed.ppm < SCENE.PTK
clean:
	rm -f demo bridge test_rop test_tri test_fifo test_stream phase test_resident test_resident_scene streamed.ppm SCENE.PTK last.ppm
test_rop: test_rop.c rop.h
	$(CC) $(CFLAGS) test_rop.c -o test_rop

test_tri: test_tri.c test_tri_model.h delta.h tri.h rop.h
	$(CC) $(CFLAGS) -Wno-unused-function test_tri.c -o test_tri

test_fifo: test_fifo.c test_tri_model.h fifo.h delta.h tri.h rop.h
	$(CC) $(CFLAGS) -Wno-unused-function test_fifo.c -o test_fifo

test_stream: test_stream.c stream_model.h stream_hw.h vram.h stream.h scene.h fifo.h delta.h tri.h rop.h
	$(CC) $(CFLAGS) -Wno-unused-function test_stream.c -o test_stream

phase: phase.c
	$(CC) $(CFLAGS) phase.c -o phase

test_resident: test_resident.c resident.h fifo.h delta.h tri.h rop.h
	$(CC) $(CFLAGS) -Wno-unused-function test_resident.c -o test_resident

test_resident_scene: test_resident_scene.c resident_scene.h stream_model.h stream_hw.h vram.h stream.h scene.h fifo.h delta.h tri.h rop.h
	$(CC) $(CFLAGS) -Wno-unused-function test_resident_scene.c -o test_resident_scene
