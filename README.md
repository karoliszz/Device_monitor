# IoT Device Monitor

A command-line application in C that connects to an MQTT broker, receives telemetry from multiple IoT devices, displays it, and publishes alerts when sensor values are abnormal.

It uses:

- **libmosquitto** for MQTT
- **cJSON** for parsing and creating JSON
- **Mosquitto** as the MQTT broker

A Python simulator (`mqtt_simulator.py`) publishes test data from three devices.

## Dependencies

On Ubuntu:

```bash
sudo apt update
sudo apt install build-essential libmosquitto-dev libcjson-dev mosquitto mosquitto-clients python3-full python3-venv
```

## Building

```bash
make        # builds ./iot_monitor
make clean  # removes it
```

The code compiles with `-Wall -Wextra -Werror`.

Source files:

| File | Contents |
|---|---|
| `main.c` | MQTT connection, callbacks, device list, alerts, command-line options |
| `telemetry.c`, `telemetry.h` | parsing and validating telemetry JSON |
| `test.c` | unit tests for the parser |

## Starting the broker

```bash
sudo systemctl enable --now mosquitto
sudo systemctl status mosquitto   # should show "active (running)"
```

## Running the simulator

In its own terminal:

```bash
python3 -m venv venv
source venv/bin/activate
pip install "paho-mqtt>=2.0"
python mqtt_simulator.py
```

## Running the monitor

```bash
./iot_monitor [-H host] [-P port] [-o logfile] [-t temp] [-u humidity] [-b battery] [-q qos] [-h]
```

| Option | Meaning | Default |
|---|---|---|
| `-H HOST` | broker hostname or IP | `localhost` |
| `-P PORT` | broker port | `1883` |
| `-o FILE` | log messages, alerts and errors to FILE | no log |
| `-t TEMP` | high temperature threshold, °C | `30` |
| `-u HUM` | high humidity threshold, % | `80` |
| `-b BAT` | low battery threshold, % | `20` |
| `-q QOS` | MQTT QoS level, 0 or 1 | `0` |
| `-h` | show help | |

Examples:

```bash
./iot_monitor
./iot_monitor -H 192.168.1.100 -P 1883 -o monitor.log
./iot_monitor -t 35 -b 15 -q 1
```

Press **Ctrl+C** to stop (SIGINT; SIGTERM from `systemctl stop` is handled the same way). The program disconnects, stops the network loop, closes the log file and frees its resources before exiting.

## Running as a systemd service

`iot_monitor.service` runs the monitor in the background, starts it at boot after Mosquitto, and restarts it if it fails.

Install and start it:

```bash
make
sudo install -m 755 iot_monitor /usr/local/bin/iot_monitor
sudo cp iot_monitor.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now iot_monitor
```

Check and control it:

```bash
sudo systemctl status iot_monitor    # should show "active (running)"
journalctl -u iot_monitor -f         # live output
sudo systemctl stop iot_monitor      # clean shutdown via SIGTERM
```

Remove it:

```bash
sudo systemctl disable --now iot_monitor
sudo rm /etc/systemd/system/iot_monitor.service /usr/local/bin/iot_monitor
sudo systemctl daemon-reload
```

The service runs as a temporary unprivileged user (`DynamicUser=yes`). Its output goes to the systemd journal, so it uses no `-o` log file.

## MQTT topics and messages

**Telemetry** (received), topic `iot/devices/<device_id>/telemetry`, subscribed to with the wildcard `iot/devices/+/telemetry`:

```json
{"device_id": "sensor_01", "temperature": 24.5, "humidity": 56.2, "battery": 85, "timestamp": 1794301200}
```

**Alerts** (published), topic `iot/devices/<device_id>/alert`:

```json
{"device_id": "sensor_01", "alert": "LOW_BATTERY", "value": 15, "timestamp": 1794301200}
```

Alert types: `HIGH_TEMPERATURE`, `HIGH_HUMIDITY`, `LOW_BATTERY`.

## How it works

- Connecting and receiving are asynchronous: `mosquitto_loop_start` runs the network loop in a background thread, and `mosquitto_connect_async` starts the connection. Messages are handled in callbacks, while the main thread waits for Ctrl+C.
- Each message is parsed with cJSON and validated. All five fields must be present with the right types, humidity must be 0–100, and battery a whole number from 0–100. Invalid messages are reported and ignored.
- The latest data for each device is stored in a list (up to 32 devices), protected by a mutex because both threads use it.
- Every 10 seconds, a summary of all devices is printed. A device that hasn't sent anything for over 10 seconds is shown as OFFLINE.
- If the connection is lost, libmosquitto reconnects automatically (1 to 30 seconds between attempts) and the program subscribes again.

## Testing

### Unit tests

```bash
make test
```

This builds `test_telemetry` and runs it. The tests check that `parseTelemetry`:

- reads every field of a valid message correctly;
- rejects malformed JSON;
- rejects messages with missing fields or wrong types;
- rejects out-of-range values (battery 150, humidity 120, and a battery value of 50.5).

The rejected cases print their reason, such as `Invalid battery value: 150.00`. The run ends with `All tests passed`.

### Manual tests

Run the broker, the simulator and the monitor, plus this in another terminal to watch alerts:

```bash
mosquitto_sub -h localhost -t 'iot/devices/+/alert' -v
```

| # | Scenario | How to test | Expected result |
|---|---|---|---|
| 1 | Connect to broker | start `./iot_monitor` | `Connected to localhost:1883` and `Subscribed to iot/devices/+/telemetry` |
| 2 | Multiple devices | run the simulator | readings from sensor_01, sensor_02 and sensor_03 |
| 3 | Parse and display JSON | run the simulator | each reading shown with time, device, temperature, humidity and battery |
| 4 | High temperature | wait for a reading above 30 °C | `ALERT: ... HIGH_TEMPERATURE` |
| 5 | High humidity | wait for a reading above 80 % | `ALERT: ... HIGH_HUMIDITY` |
| 6 | Low battery | sensor_03 starts at 18 % | `ALERT: sensor_03 LOW_BATTERY` |
| 7 | Alerts published | watch `mosquitto_sub` | alert JSON on `iot/devices/<id>/alert` |
| 8 | Malformed JSON | `mosquitto_pub -h localhost -t 'iot/devices/test/telemetry' -m 'not json'` | `invalid telemetry on iot/devices/test/telemetry`, no crash |
| 9 | Reconnection | `sudo systemctl stop mosquitto`, then `start` | `connection lost, reconnecting...`, then `Connected` again |
| 10 | Graceful exit | press Ctrl+C | program exits cleanly |

An out-of-range value is also rejected:

```bash
mosquitto_pub -h localhost -t 'iot/devices/test/telemetry' \
  -m '{"device_id":"test","temperature":20,"humidity":50,"battery":150,"timestamp":1798556449}'
```

### Results

Example output:

```
connecting to localhost:1883
Connected to localhost:1883
Subscribed to iot/devices/+/telemetry

[19:28:08] Device: sensor_03
Temperature: 21.28 C
Humidity:    48.19 %
Battery:     18 %
ALERT: sensor_03 LOW_BATTERY (18.00)
```

Rejected message:

```
Invalid battery value: 150.00
invalid telemetry on iot/devices/test/telemetry
```

### QoS 1

Start the monitor with `./iot_monitor -q 1`, then publish a test message at QoS 1. `-d` prints the MQTT packets:

```bash
mosquitto_pub -d -q 1 -h localhost -t 'iot/devices/test/telemetry' \
  -m '{"device_id":"test","temperature":20,"humidity":50,"battery":80,"timestamp":1798658890}'
```

```
Client null sending CONNECT
Client null received CONNACK (0)
Client null sending PUBLISH (d0, q1, r0, m1, 'iot/devices/test/telemetry', ... (87 bytes))
Client null received PUBACK (Mid: 1, RC:0)
Client null sending DISCONNECT
```

`q1` and the broker's `PUBACK` show the message was sent at QoS 1 and acknowledged, and the monitor displays the `test` reading.

To check the monitor's own alerts at QoS 1, subscribe with debug output and look for `q1` on the received `PUBLISH` lines:

```bash
mosquitto_sub -d -q 1 -h localhost -t 'iot/devices/+/alert'
```

## Known limitations

- At most 32 devices are tracked. Messages from further devices are displayed but not stored.
- The simulator publishes with QoS 0, so telemetry arrives at QoS 0 even with `-q 1`. With QoS 1, a resent message may cause an alert to be published twice.
- If the broker is not running at start-up, the program retries forever and prints no error while it waits.
- Connecting to an unreachable host can take about two minutes before failing, as decided by the operating system.
- The offline timeout (10 seconds) is fixed in the code.