CFLAGS ?= -O3 -std=c99 -Wall -Wextra -pedantic
.PHONY: test clean
test: isa verify
	./isa > run.txt
	diff -u results.txt run.txt
	./verify
isa: isa.c
	$(CC) $(CFLAGS) $< -o $@
verify: verify.c
	$(CC) $(CFLAGS) $< -o $@
clean:
	rm -f isa verify plans.bin run.txt
