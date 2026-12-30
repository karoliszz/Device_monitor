#ifndef TELEMETRY_H
#define TELEMETRY_H

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

typedef struct {
    char device_id[64];
    double temperature;
    double humidity;
    int battery;
    long long timestamp;
    time_t lastSeen;
} Telemetry;

bool parseTelemetry(const char *text, size_t len, Telemetry *t);

#endif