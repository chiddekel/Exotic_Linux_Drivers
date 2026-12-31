CFLAGS ?= -O2 -Wall -Wextra -std=gnu89
KDIR ?= /lib/modules/$(shell uname -r)/build
all: demo bridge
demo: demo.c game.h potok.h
	$(CC) $(CFLAGS) demo.c -o demo
bridge: bridge.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function bridge.c -o bridge
module:
	$(MAKE) -C $(KDIR) M=$(CURDIR)/kernel modules
test: all test_hub test_evolve fixed test_slot test_schedule test_isa test_rop test_tri test_fifo test_stream phase test_resident test_resident_scene test_relation check_plans test_dual check_dual test_rrs check_rrs test_grpo check_grpo redundant test_redundant_hw check_redundant test_red_epoch test_local_scene check_direct atlascompile test_lifetime test_temporal test_natural test_flow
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
	./test_relation
	./test_dual
	./test_rrs
	./test_grpo
	./redundant
	./test_redundant_hw
	./test_red_epoch
	./test_local_scene
	./test_lifetime
	./test_temporal
	./test_natural
	./test_flow
	./test_isa
	./test_schedule
	./fixed
	./test_slot
	./test_evolve
	./test_hub
	./atlascompile
	./bridge stream streamed.ppm < SCENE.PTK
	./bridge local local.ppm < SCENE.PTK
	./bridge direct direct.ppm < SCENE.PTK
	cmp local.ppm direct.ppm
	./bridge fused fused.ppm < SCENE.PTK
	cmp direct.ppm fused.ppm
	./bridge atlas atlas.ppm < SCENE.PTK
	cmp fused.ppm atlas.ppm
	./bridge residency residency.ppm < SCENE.PTK
	cmp atlas.ppm residency.ppm
	./bridge temporal temporal.ppm < SCENE.PTK
	cmp residency.ppm temporal.ppm
	./bridge residency-demo - < SCENE.PTK > residency-demo.raw
	./bridge temporal-demo - < SCENE.PTK > temporal-demo.raw
	cmp residency-demo.raw temporal-demo.raw
	./bridge natural-demo - < SCENE.PTK > natural-demo.raw
	cmp residency-demo.raw natural-demo.raw
	./bridge flow-demo - < SCENE.PTK > flow-demo.raw
	cmp natural-demo.raw flow-demo.raw
clean:
	rm -f hubcompile hub.check test_hub test_evolve slots.bin fixed test_slot test_schedule catalog.stamp balanced.bin stable.bin test_isa isa_compile isa_export isa_demo.check plans.bin isa_report.txt test_flow flow-demo.raw test_natural natural-demo.raw test_temporal temporal.ppm residency-demo.raw temporal-demo.raw residency-demo.ppm test_lifetime residency.ppm atlascompile atlas.ppm fused.ppm directcompile direct_plans.check direct.ppm demo bridge test_rop test_tri test_fifo test_stream phase test_resident test_resident_scene relcompile test_relation rel_plans.check dualcompile test_dual dual_plans.check rrscompile test_rrs rrs_plans.check grpo test_grpo grpo_plans.check redundant redcompile test_redundant_hw test_red_epoch test_local_scene redundant_plans.check streamed.ppm local.ppm SCENE.PTK last.ppm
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

relcompile: relcompile.c relcompile.h relation.h rop.h
	$(CC) $(CFLAGS) -Wno-unused-function relcompile.c -o relcompile

.PHONY: check_plans regen_plans
regen_plans: relcompile
	./relcompile --header > rel_plans.h

check_plans: relcompile
	./relcompile --header > rel_plans.check
	cmp rel_plans.h rel_plans.check
	rm -f rel_plans.check

test_relation: test_relation.c relcompile.h relation.h rel_hw.h rel_plans.h fifo.h delta.h tri.h rop.h
	$(CC) $(CFLAGS) -Wno-unused-function test_relation.c -o test_relation

dualcompile: dualcompile.c dualcompile.h dual.h relation.h rop.h
	$(CC) $(CFLAGS) -Wno-unused-function dualcompile.c -o dualcompile

test_dual: test_dual.c test_dual_model.h dualcompile.h dual.h dual_hw.h dual_plans.h relcompile.h rel_hw.h
	$(CC) $(CFLAGS) -Wno-unused-function test_dual.c -o test_dual

.PHONY: regen_dual check_dual
regen_dual: dualcompile
	./dualcompile --header > dual_plans.h

check_dual: dualcompile
	./dualcompile --header > dual_plans.check
	cmp dual_plans.h dual_plans.check
	rm -f dual_plans.check

rrscompile: rrscompile.c rrscompile.h rrs.h dual.h relation.h
	$(CC) $(CFLAGS) -Wno-unused-function rrscompile.c -o rrscompile
test_rrs: test_rrs.c rrscompile.h rrs_hw.h rrs_plans.h test_dual_model.h dualcompile.h dual_hw.h
	$(CC) $(CFLAGS) -Wno-unused-function test_rrs.c -o test_rrs
.PHONY: regen_rrs check_rrs
regen_rrs: rrscompile
	./rrscompile --header > rrs_plans.h
check_rrs: rrscompile
	./rrscompile --header > rrs_plans.check
	cmp rrs_plans.h rrs_plans.check
	rm -f rrs_plans.check

grpo: grpo.c grpo.h rrs.h dual.h relation.h rop.h
	$(CC) $(CFLAGS) -Wno-unused-function grpo.c -o grpo
test_grpo: test_grpo.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function test_grpo.c -o test_grpo
.PHONY: regen_grpo check_grpo
regen_grpo: grpo
	./grpo --header > grpo_plans.check && mv grpo_plans.check grpo_plans.h
check_grpo: grpo
	./grpo --header > grpo_plans.check
	cmp grpo_plans.h grpo_plans.check
	rm -f grpo_plans.check

redundant: redundant.c relation.h
	$(CC) $(CFLAGS) -Wno-unused-function redundant.c -o redundant

redcompile: redcompile.c redundant_compile.h redundant_plan.h relation.h
	$(CC) $(CFLAGS) -Wno-unused-function redcompile.c -o redcompile
test_redundant_hw: test_redundant_hw.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function test_redundant_hw.c -o test_redundant_hw
.PHONY: regen_redundant check_redundant
regen_redundant: redcompile
	./redcompile --header > redundant_plans.check && mv redundant_plans.check redundant_plans.h
check_redundant: redcompile
	./redcompile --header > redundant_plans.check
	cmp redundant_plans.h redundant_plans.check
	rm -f redundant_plans.check

test_red_epoch: test_red_epoch.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function test_red_epoch.c -o test_red_epoch

test_local_scene: test_local_scene.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function test_local_scene.c -o test_local_scene

.PHONY: check_direct regen_direct
directcompile: directcompile.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function directcompile.c -o directcompile
check_direct: directcompile
	./directcompile > direct_plans.check
	cmp direct_plans.h direct_plans.check
	rm -f direct_plans.check
regen_direct: directcompile
	./directcompile > direct_plans.check && mv direct_plans.check direct_plans.h

atlascompile: atlascompile.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function atlascompile.c -o atlascompile

test_lifetime: test_lifetime.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function test_lifetime.c -o test_lifetime

test_temporal: test_temporal.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function test_temporal.c -o test_temporal

test_natural: test_natural.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function test_natural.c -o test_natural

test_flow: test_flow.c scene_flow.h scene.h potok.h
	$(CC) $(CFLAGS) -Wno-unused-function test_flow.c -o test_flow

isa_compile: isa_compile.c schedule.h
	$(CC) -O3 -std=c99 -Wall -Wextra $< -o $@
catalog.stamp: isa_compile
	./isa_compile > isa_report.txt
	touch $@
plans.bin balanced.bin stable.bin: catalog.stamp
	@test -f $@ || { rm -f catalog.stamp; $(MAKE) catalog.stamp; }
isa_export: isa_export.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function $< -o $@
test_isa: test_isa.c $(wildcard *.h) plans.bin balanced.bin stable.bin isa_export
	./isa_export 0x0c24 < balanced.bin > isa_demo.check
	cmp isa_demo.h isa_demo.check
	$(CC) $(CFLAGS) -Wno-unused-function $< -o $@

test_schedule: test_schedule.c $(wildcard *.h) plans.bin stable.bin balanced.bin
	$(CC) $(CFLAGS) -Wno-unused-function $< -o $@

fixed: fixed.c relation.h
	$(CC) $(CFLAGS) -Wno-unused-function $< -o $@
test_slot: test_slot.c $(wildcard *.h) balanced.bin
	$(CC) $(CFLAGS) -Wno-unused-function $< -o $@

test_evolve: test_evolve.c $(wildcard *.h)
	$(CC) $(CFLAGS) -Wno-unused-function $< -o $@

hubcompile: hubcompile.c relation.h
	$(CC) -O2 -std=c99 -Wall -Wextra -Wno-unused-function $< -o $@
test_hub: test_hub.c $(wildcard *.h) hubcompile
	./hubcompile > hub.check
	cmp hub_table.h hub.check
	$(CC) $(CFLAGS) -Wno-unused-function $< -o $@
