CC = gcc
CFLAGS = -Wall -Wextra -pthread -std=c11
LDFLAGS = -pthread -lrt

all: scheduler logger report

scheduler: src/scheduler.c src/common.h
	$(CC) $(CFLAGS) src/scheduler.c -o scheduler $(LDFLAGS)

logger: src/logger.c
	$(CC) -Wall -Wextra -std=c11 src/logger.c -o logger

report: src/report.c src/common.h
	$(CC) $(CFLAGS) src/report.c -o report $(LDFLAGS)

clean:
	rm -f scheduler logger report schedule.log