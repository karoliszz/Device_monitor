#include <stdio.h>
#include <cjson/cJSON.h>
#include "telemetry.h"

static bool getNumber(const cJSON *obj, const char *name, double *out) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, name);
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    *out = item->valuedouble;
    return true;
}

bool parseTelemetry(const char *text, size_t len, Telemetry *t) {
    cJSON *json = cJSON_ParseWithLength(text, len);
    if (json == NULL) {
        return false;
    }

    bool ok = false;
    double ts;
    double battery;

    const cJSON *id = cJSON_GetObjectItemCaseSensitive(json, "device_id");
    if (!cJSON_IsString(id) || id->valuestring == NULL) goto done;
    snprintf(t->device_id, sizeof t->device_id, "%s", id->valuestring);

    if (!getNumber(json, "temperature", &t->temperature)) goto done;
    if (!getNumber(json, "humidity", &t->humidity)) goto done;
    if (t->humidity < 0 || t->humidity > 100) {
        fprintf(stderr, "Invalid humidity value: %.2f\n", t->humidity);
        goto done;
    }
    if (!getNumber(json, "battery", &battery)) goto done;
    if (battery < 0 || battery > 100 || battery != (int)battery) {
        fprintf(stderr, "Invalid battery value: %.2f\n", battery);
        goto done;
    }
    t->battery = (int)battery;
    if (!getNumber(json, "timestamp", &ts)) goto done;
    t->timestamp = (long long)ts;

    ok = true;

done:
    cJSON_Delete(json);
    return ok;
}