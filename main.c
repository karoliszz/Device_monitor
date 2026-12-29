#include <stdio.h>
#include <mosquitto.h>
#include <signal.h>
#include <unistd.h>
#include <cjson/cJSON.h>

static volatile sig_atomic_t running = 1;

static void handleSigint(int sig) {
    (void)sig;
    running = 0;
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
    (void)userdata;
    (void)mosq;
    
    cJSON *json = cJSON_Parse(msg->payload);
    if (json == NULL){
        fprintf(stderr, "malformed JSON on %s\n", msg->topic);
        return;
    }
    //id
    cJSON *device_id_json = cJSON_GetObjectItemCaseSensitive(json, "device_id");
    if (!cJSON_IsString(device_id_json) || (device_id_json->valuestring == NULL)) {
        fprintf(stderr, "missing device_id on %s\n", msg->topic);
        cJSON_Delete(json);
        return;
    }
    char *device_id = device_id_json->valuestring;

    //temperature
    cJSON *temperature_json = cJSON_GetObjectItemCaseSensitive(json, "temperature");
    if (!cJSON_IsNumber(temperature_json)) {
        fprintf(stderr, "missing temperature on %s\n", msg->topic);
        cJSON_Delete(json);
        return;
    }
    double temperature = temperature_json->valuedouble;

    //humidity
    cJSON *humidity_json = cJSON_GetObjectItemCaseSensitive(json, "humidity");
    if (!cJSON_IsNumber(humidity_json)) {
        fprintf(stderr, "missing humidity on %s\n", msg->topic);
        cJSON_Delete(json);
        return;
    }
    double humidity = humidity_json->valuedouble;

    //battery
    cJSON *battery_json = cJSON_GetObjectItemCaseSensitive(json, "battery");
    if (!cJSON_IsNumber(battery_json)) {
        fprintf(stderr, "missing battery on %s\n", msg->topic);
        cJSON_Delete(json);
        return;
    }
    int battery = battery_json->valueint;

    //timestamp
    cJSON *timestamp_json = cJSON_GetObjectItemCaseSensitive(json, "timestamp");
    if (!cJSON_IsNumber(timestamp_json)) {
        fprintf(stderr, "missing timestamp on %s\n", msg->topic);
        cJSON_Delete(json);
        return;
    }
    long long timestamp = (long long)timestamp_json->valueint;

    //printf("%s: %.*s\n", msg->topic, msg->payloadlen, (char *)msg->payload);
    printf("reading from %s:\n  temp: %f, humidity: %f, battery: %i, timestamp: %i\n",device_id,temperature,humidity,battery,timestamp);

    cJSON_Delete(json);
    
    //change topic later
    //mosquitto_publish(mosq, NULL, "iot/devices/<device_id>/alert", msg->payloadlen, msg->payload, msg->qos, msg->retain);
}


//int main(int argc, char **argv) 
int main(void)
{ 
    struct mosquitto *mosq;
    mosquitto_lib_init();
    mosq = mosquitto_new(NULL,true,NULL);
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

    printf("hello\n");
    return 0;
}