#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "telemetry.h"

static bool parse(const char *json, Telemetry *t) {
    return parseTelemetry(json, strlen(json), t);
}

static void test_valid_message(void) {
    Telemetry t;
    assert(parse("{\"device_id\":\"sensor_01\",\"temperature\":24.5,"
                 "\"humidity\":56.2,\"battery\":85,\"timestamp\":1794301200}", &t));
    assert(strcmp(t.device_id, "sensor_01") == 0);
    assert(t.temperature == 24.5);
    assert(t.humidity == 56.2);
    assert(t.battery == 85);
    assert(t.timestamp == 1794301200);
}

static void test_malformed_json(void) {
    Telemetry t;
    assert(!parse("not json", &t));
    assert(!parse("{\"device_id\":", &t));
}

static void test_missing_field(void) {
    Telemetry t;
    assert(!parse("{\"device_id\":\"sensor_01\",\"temperature\":24.5}", &t));
}

static void test_wrong_type(void) {
    Telemetry t;
    assert(!parse("{\"device_id\":\"sensor_01\",\"temperature\":\"hot\","
                  "\"humidity\":50,\"battery\":80,\"timestamp\":1}", &t));
}

static void test_out_of_range(void) {
    Telemetry t;
    assert(!parse("{\"device_id\":\"s\",\"temperature\":20,"
                  "\"humidity\":50,\"battery\":150,\"timestamp\":1}", &t));
    assert(!parse("{\"device_id\":\"s\",\"temperature\":20,"
                  "\"humidity\":120,\"battery\":50,\"timestamp\":1}", &t));
    assert(!parse("{\"device_id\":\"s\",\"temperature\":20,"
                  "\"humidity\":50,\"battery\":50.5,\"timestamp\":1}", &t));
}

int main(void) {
    test_valid_message();
    test_malformed_json();
    test_missing_field();
    test_wrong_type();
    test_out_of_range();
    printf("All tests passed\n");
    return 0;
}