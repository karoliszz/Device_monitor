CC = gcc
CFLAGS = -Wall -Wextra -Werror -g
LDLIBS = -lmosquitto -lcjson

all: iot_monitor

iot_monitor: main.c
	$(CC) $(CFLAGS) main.c -o iot_monitor $(LDLIBS)

clean:
	rm -f iot_monitor