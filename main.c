#include <stdio.h>
#include <mosquitto.h>
#include <signal.h>
#include <unistd.h>
#include <cjson/cJSON.h>
#include <time.h>
#define MAX_DEVICES 32
#include <string.h>

static volatile sig_atomic_t running = 1;

static void handleSigint(int sig) {
    (void)sig;
    running = 0;
}

typedef struct {
    char device_id[64];
    double temperature;
    double humidity;
    int battery;
    long long timestamp;
} Telemetry;

typedef struct {
    Telemetry devices[MAX_DEVICES];
    size_t count;
} DeviceList;


static Telemetry *findDevice(DeviceList *list, const char *id){
    for(size_t i=0;i<=list->count;i++){
        if(strcmp(list->devices[i].device_id, id) == 0){
            return &list->devices[i];
        }
    }
    return NULL;
}

//returns false if the list is full
static bool updateDevice(DeviceList *list, const Telemetry *t){
    Telemetry *p = findDevice(list,t->device_id);
    if(p == NULL){
        if(list->count >= MAX_DEVICES){
            return false;
        }
        list->devices[list->count++] = *t;
    }
    else{
        *p = *t;
        return true;
    }
    return false;
}

static bool getNumber(const cJSON *obj, const char *name, double *out) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, name);
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    *out = item->valuedouble;
    return true;
}

static bool parseTelemetry(const char *text, size_t len, Telemetry *t) {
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
    if (!getNumber(json, "battery", &battery)) goto done;
    t->battery = (int)battery;
    if (!getNumber(json, "timestamp", &ts)) goto done;
    t->timestamp = (long long)ts;

    ok = true;

done:
    cJSON_Delete(json);
    return ok;
}

static void on_connect(struct mosquitto *mosq, void *userdata, int rc) 
{
    (void)userdata;
    if(rc == 0){
        mosquitto_subscribe(mosq, NULL, "iot/devices/+/telemetry", 0);
    }else{
        fprintf(stderr, "connect failed: %s\n", mosquitto_connack_string(rc));
    }

}



static void on_message(struct mosquitto *mosq, void *userdata,
                       const struct mosquitto_message *msg) 
{
    //(void)userdata;
    (void)mosq;
    
    Telemetry t;
    if (!parseTelemetry(msg->payload, msg->payloadlen, &t)) {
        fprintf(stderr, "Invalid telemetry on %s\n", msg->topic);
        return;
    }
    updateDevice(userdata,&t);
    //printf("%s: %.*s\n", msg->topic, msg->payloadlen, (char *)msg->payload);
    time_t ts = (time_t)(&t)->timestamp;
    struct tm tm;
    localtime_r(&ts, &tm);

    char timeText[16];
    strftime(timeText, sizeof timeText, "%H:%M:%S", &tm);
    printf("reading from %s:\n  temp: %.2f, humidity: %.2f, battery: %i, timestamp: [%s]\n",t.device_id,t.temperature,t.humidity,t.battery,timeText);
    
    //change topic later
    //mosquitto_publish(mosq, NULL, "iot/devices/<device_id>/alert", msg->payloadlen, msg->payload, msg->qos, msg->retain);
}


//int main(int argc, char **argv) 
int main(void)
{ 
    struct mosquitto *mosq;
    DeviceList devices = {0};
    mosquitto_lib_init();
    mosq = mosquitto_new(NULL,true,&devices);
    mosquitto_connect_callback_set(mosq, on_connect);
    mosquitto_message_callback_set(mosq, on_message);

    int rc = mosquitto_connect(mosq, "localhost", 1883, 60);
    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "could not connect: %s\n", mosquitto_strerror(rc));
        mosquitto_destroy(mosq);
        mosquitto_lib_cleanup();
        return 1;
    }
    printf("connected\n");
    signal(SIGINT, handleSigint);

    mosquitto_loop_start(mosq);
    while (running) {
        sleep(1);
    }

    mosquitto_disconnect(mosq);
    mosquitto_loop_stop(mosq, false);
    mosquitto_destroy(mosq);
    mosquitto_lib_cleanup();

    printf("%i\n",devices.devices[0].battery);
    return 0;
}