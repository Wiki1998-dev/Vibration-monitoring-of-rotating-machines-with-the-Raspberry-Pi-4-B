test: test_clock
	./test_clock

test_clock: test_clock.c kernel.h ../../driver/sample_clock.h
	$(CC) -std=gnu11 -O2 -Wall -Wextra -fsanitize=undefined -fno-sanitize-recover=undefined \
		-I. -I../../driver -o $@ $< -lm

clean:
	rm -f test_clock

.PHONY: test clean
