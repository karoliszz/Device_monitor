#include <stdio.h>
#include <mosquitto.h>
#include <signal.h>
#include <unistd.h>
#include <cjson/cJSON.h>
#include <time.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdbool.h>
#define MAX_DEVICES 32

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

enum Alert {
  HIGH_TEMPERATURE,
  HIGH_HUMIDITY,
  LOW_BATTERY
};

typedef struct {
    DeviceList deviceList;
    FILE *log;
    int port;
    char *host;
} AppContext;

static void logLine(FILE *log, const char *format, ...) {
    if (log == NULL) {
        return;
    }
    va_list args;
    va_start(args, format);
    vfprintf(log, format, args);
    va_end(args);
    fflush(log);
}

static Telemetry *findDevice(DeviceList *list, const char *id){
    for(size_t i = 0;i < list->count; i++){
        if(strcmp(list->devices[i].device_id, id) == 0){
            return &list->devices[i];
        }
    }
    return NULL;
}

//returns false if the list is full
static bool updateDevice(AppContext *ctx, const Telemetry *t){
    Telemetry *p = findDevice(&(ctx->deviceList),t->device_id);
    if(p == NULL){
        if(ctx->deviceList.count >= MAX_DEVICES){
            return false;
        }
        ctx->deviceList.devices[ctx->deviceList.count++] = *t;
    }
    else{
        *p = *t;
    }
    return true;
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
    else if(t->humidity>100 || t->humidity<0) goto done;
    if (!getNumber(json, "battery", &battery)) goto done;
    else if(t->battery>100 || t-> battery<0) goto done;
    t->battery = (int)battery;
    if (!getNumber(json, "timestamp", &ts)) goto done;
    t->timestamp = (long long)ts;

    ok = true;

done:
    cJSON_Delete(json);
    return ok;
}

static void publish_alert(struct mosquitto *mosq, Telemetry *device, char topic[128], enum Alert alert, AppContext *ctx){
    char *alertstring;
    double value;
    switch(alert){
    case HIGH_TEMPERATURE:
    {
        alertstring = "HIGH_TEMPERATURE";
        value = device->temperature;
        break;
    }
    case HIGH_HUMIDITY:
    {
        alertstring = "HIGH_HUMIDITY";
        value = device->humidity;
        break;
    }
    case LOW_BATTERY:
    {
        alertstring = "LOW_BATTERY";
        value = device->battery;
        break;
    }
    default:
        return;
    }
    cJSON *json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "device_id", device->device_id);
    cJSON_AddStringToObject(json, "alert", alertstring);
    cJSON_AddNumberToObject(json, "value", value);
    cJSON_AddNumberToObject(json, "timestamp", device->timestamp);
    char *json_str = cJSON_PrintUnformatted(json);

    if(json_str != NULL){
        int src = mosquitto_publish(mosq, NULL, topic, (int)strlen(json_str), json_str, 0, false);
        logLine(ctx->log, "ALERT %s: %s\n", alertstring, json_str);
        printf("ALERT: %s %s (%.2f)\n", device->device_id, alertstring, value);
        if(src != MOSQ_ERR_SUCCESS){
            fprintf(stderr, "publish failed: %s\n", mosquitto_strerror(src));
        }
        
    }
    
    cJSON_free(json_str);
    cJSON_Delete(json);

}

static void on_connect(struct mosquitto *mosq, void *userdata, int rc) 
{
    AppContext *ctx = userdata;
    if(rc == 0){
        printf("Connected to %s:%d\n", ctx->host, ctx->port);
        logLine(ctx->log, "Connected to %s:%d\n", ctx->host, ctx->port);
        int src = mosquitto_subscribe(mosq, NULL, "iot/devices/+/telemetry", 0);
        if (src != MOSQ_ERR_SUCCESS) {
            fprintf(stderr, "Subscribe failed: %s\n", mosquitto_strerror(src));
        }else{
            printf("Subscribed to iot/devices/+/telemetry\n");
            logLine(ctx->log,"Subscribed to iot/devices/+/telemetry\n");
        }
        
    }else{
        fprintf(stderr, "connect failed: %s\n", mosquitto_connack_string(rc));
    }

}
static void on_disconnect(struct mosquitto *mosq, void *userdata, int rc) {
    (void)mosq;
    (void)userdata;
    if (rc != 0) {
        fprintf(stderr, "connection lost, reconnecting...\n");
    }
}

static void on_message(struct mosquitto *mosq, void *userdata,
                       const struct mosquitto_message *msg) 
{
    AppContext *ctx = userdata;
    Telemetry t;
    if (!parseTelemetry(msg->payload, msg->payloadlen, &t)) {
        fprintf(stderr, "invalid telemetry on %s\n", msg->topic);
        return;
    }
    bool ok = updateDevice(ctx,&t);
    if(!ok){
        printf("could not add new device, list might be full");
    }
    //printf("%s: %.*s\n", msg->topic, msg->payloadlen, (char *)msg->payload);
    time_t ts = (time_t)t.timestamp;
    struct tm tm;
    localtime_r(&ts, &tm);

    char timeText[16];
    strftime(timeText, sizeof timeText, "%H:%M:%S", &tm);
    //printf("reading from %s:\n  temp: %.2f, humidity: %.2f, battery: %i, timestamp: [%s]\n",t.device_id,t.temperature,t.humidity,t.battery,timeText);
    printf("\n[%s] Device: %s\nTemperature: %.2f C\nHumidity:    %.2f %%\nBattery:     %i %%\n",timeText,t.device_id,t.temperature,t.humidity,t.battery);
    logLine(ctx->log,"\n[%s] Device: %s\nTemperature: %.2f C\nHumidity:    %.2f %%\nBattery:     %i %%\n",timeText,t.device_id,t.temperature,t.humidity,t.battery);

    //publish alerts
    char topic[128];
    snprintf(topic, sizeof topic, "iot/devices/%s/alert", t.device_id);

    if(t.temperature>30){
        publish_alert(mosq,&t,topic,HIGH_TEMPERATURE,ctx);    
    }
    if(t.humidity>80){
        publish_alert(mosq,&t,topic,HIGH_HUMIDITY,ctx);
    }
    if(t.battery<20){
        publish_alert(mosq,&t,topic,LOW_BATTERY,ctx);
    }
    
}

static void print_usage(const char *program) {
    printf("Usage: %s [-H host] [-P port] [-o logfile] [-h]\n", program);
    printf("  -H HOST  MQTT broker host (default: localhost)\n");
    printf("  -P PORT  MQTT broker port (default: 1883)\n");
    printf("  -o FILE  log received messages and alerts to FILE\n");
    printf("  -h       show this help\n");
}


int main(int argc, char **argv)
{ 
    AppContext ctx = {0};

    ctx.host = "localhost";
    ctx.port = 1883;
    ctx.log = NULL;
    char *logPath = NULL;

    int opt;
    while ((opt = getopt(argc, argv, "H:P:o:h")) != -1) {
        switch (opt) {
            case 'H': //host
                ctx.host = optarg;
                break;
            case 'P': //port
                char *end;
                long longport = strtol(optarg, &end, 10);

                if(longport < 1 || longport > 65535 || end == optarg || *end != '\0'){
                    fprintf(stderr, "Invalid port: %s\n", optarg);
                    return 1;
                }
                ctx.port = (int)longport;
                break;
            case 'o': //optional log file
                logPath = optarg;
                break;
            case 'h': //help
                print_usage(argv[0]);
                return 0;
            default:
                print_usage(argv[0]);
                return 1;
        }
    }
    
    if (logPath != NULL) {
        ctx.log = fopen(logPath, "a");
        if (ctx.log == NULL) {
            perror(logPath);
            return 1;
        }
    }

    struct mosquitto *mosq;
    mosquitto_lib_init();
    mosq = mosquitto_new(NULL,true,&ctx);
    mosquitto_connect_callback_set(mosq, on_connect);
    mosquitto_message_callback_set(mosq, on_message);
    mosquitto_disconnect_callback_set(mosq, on_disconnect);
    mosquitto_reconnect_delay_set(mosq, 1, 30, true);

    signal(SIGINT, handleSigint);
    
    int rc = mosquitto_loop_start(mosq);
    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "could not start network loop: %s\n", mosquitto_strerror(rc));
        mosquitto_destroy(mosq);
        mosquitto_lib_cleanup();
        return 1;
    }


    rc = mosquitto_connect_async(mosq, ctx.host, ctx.port, 60);
    printf("connecting to %s:%i\n",ctx.host,ctx.port);
    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "could not start connecting: %s\n", mosquitto_strerror(rc));
    }
    while (running) {
        sleep(1);
    }

    mosquitto_disconnect(mosq);
    mosquitto_loop_stop(mosq, false);
    if (ctx.log != NULL) {
        fclose(ctx.log);
    }
    mosquitto_destroy(mosq);
    mosquitto_lib_cleanup();

    return 0;
}