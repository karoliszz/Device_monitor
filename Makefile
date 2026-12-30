CC = gcc
CFLAGS = -Wall -Wextra -Werror -g -pthread
LDLIBS = -lmosquitto -lcjson -lm -pthread

all: iot_monitor

iot_monitor: main.c
	$(CC) $(CFLAGS) main.c -o iot_monitor $(LDLIBS)

clean:
	rm -f iot_monitor