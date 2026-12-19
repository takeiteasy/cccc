# make CC=../../tools/cccc-cc
CFLAGS = -std=c23 -O2 -g -Wall -Wextra -Wno-unused-parameter -MMD -MP
LDLIBS = -lm

OBJS = main.o worker.o

app: $(OBJS)
	$(CC) $(LDFLAGS) $(OBJS) $(LDLIBS) -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

-include $(OBJS:.o=.d)

clean:
	rm -f app $(OBJS) $(OBJS:.o=.d)

.PHONY: clean
