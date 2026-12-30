CC = gcc
CFLAGS = -Wall -Wextra -Werror -g -pthread
LDLIBS = -lmosquitto -lcjson -lm -pthread

all: iot_monitor

iot_monitor: main.c telemetry.c telemetry.h
	$(CC) $(CFLAGS) main.c telemetry.c -o iot_monitor $(LDLIBS)

test_telemetry: test.c telemetry.c telemetry.h
	$(CC) $(CFLAGS) test.c telemetry.c -o test_telemetry -lcjson

test: test_telemetry
	./test_telemetry

clean:
	rm -f iot_monitor test_telemetry

.PHONY: all test clean