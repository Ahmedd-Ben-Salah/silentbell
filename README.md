<p align="center">
  <img src="docs/assets/device.jpg" alt="SilentBell: the closed case and the wiring inside" width="100%">
</p>

<p align="center">
  <a href="docs/report.pdf">Project report (French)</a> &nbsp;·&nbsp;
  <a href="docs/diagrams">Diagrams</a> &nbsp;·&nbsp;
  <a href="docs/ESP_IDF.md">ESP-IDF setup</a> &nbsp;·&nbsp;
  <a href="alexa">Alexa skill</a> &nbsp;·&nbsp;
  <a href="ml">Gesture model</a>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/board-ESP32--S3%20N16R8-0B1F3A?style=flat-square" alt="ESP32-S3">
  <img src="https://img.shields.io/badge/framework-ESP--IDF%20v5.5.6-1D4ED8?style=flat-square" alt="ESP-IDF">
  <img src="https://img.shields.io/badge/model-YOLO11n%20int8-1D4ED8?style=flat-square" alt="YOLO11n">
  <img src="https://img.shields.io/badge/protocol-MQTT-6B93F5?style=flat-square" alt="MQTT">
  <img src="https://img.shields.io/badge/licence-MIT-6B93F5?style=flat-square" alt="MIT licence">
</p>

---

A doorbell, a baby crying in the next room, a smoke alarm going off at night. A hearing person notices these without thinking. A deaf or hard of hearing person living alone, or the only one awake, may not notice them at all.

**SilentBell** is a small box that listens to the house for them. It recognises three sounds on the device itself, the fire alarm, the doorbell and a crying baby, and turns each one into something that can be seen and felt: a coloured light in the lid and a vibration. The hearing family follows the events and changes the settings from a phone, and can call the user by voice through Alexa, which makes the lamp blink blue. The user answers with hand gestures, read by a YOLO model that runs on the board.

Everything runs on one ESP32-S3, written in C and C++ on ESP-IDF, without Arduino. Built as the mini project of the Smart Devices course at INSAT (RT3, 2026–2027).

## The device

| Part | Where | Role |
|---|---|---|
| ESP32-S3 WROOM N16R8 | inside | 2 cores at 240 MHz, 16 MB Flash, 8 MB octal PSRAM |
| MAX9814 microphone | front grille, GPIO 1 | sampled at 8 kHz by the ADC in continuous (DMA) mode |
| LM393 sound sensor | front grille, GPIO 19 | digital output, wakes the chip from deep sleep in night mode |
| RGB LED | lid window, GPIO 38 / 47 / 2 | the lamp: one colour per event, LEDC PWM |
| Vibration motor | side wall, GPIO 45 | driven by a 2N2222A, one pattern per event |
| Push button | front, GPIO 21 | short press stops an alert, long press takes a photo for a gesture |
| OV3660 camera | front | optional photo for the gesture model |

The case is 3D printed. The lid is thin white PLA over the LED, so the whole top glows in the alert colour.

## What it hears and what it does

| Sound | How it is recognised | Light | Vibration | Measured |
|---|---|---|---|---|
| **Fire alarm** | steady tone between 2.5 and 4 kHz, very stable pitch | red, flashing 10 s | 20 pulses | detected in 0.6 to 0.9 s |
| **Doorbell** | sudden tonal attack, the same note held, then a decay | yellow, steady 5 s | 3 pulses | detected 0.9 s after the ring |
| **Baby crying** | 580 to 1600 Hz with a gliding pitch, repeated | purple, blinking 8 s | 4 pulses | detected in 2.4 to 6 s |
| Voice, music, claps, doors | | nothing | nothing | 0 false alerts in the tests |

Each window of 1024 samples (127 ms) goes through DC removal, a Hann window and an ESP-DSP FFT. The classifier then looks at the dominant frequency, its stability from one window to the next and the tonality over the last few seconds. The rules were tuned on real recordings captured from the board and replayed offline with `tools/clssim.py`. A full analysis takes at most 1.7 ms per window. The fire alarm always wins over the other alerts, and the microphone is muted while the motor runs so the box never hears itself.

## Talking to the family

<p align="center">
  <img src="docs/diagrams/01_architecture.png" alt="Architecture: sensors, firmware components, broker, phone and Alexa" width="100%">
</p>

The board joins the home Wi-Fi, takes the time from NTP and talks MQTT to a Mosquitto broker. The family uses IoT MQTT Panel on Android.

| Topic | Direction | Content |
|---|---|---|
| `silentbell/status` | board → family | `online`, or `offline` set by the Last Will, retained |
| `silentbell/state` | board → family | device, time, uptime and the active alert, retained |
| `silentbell/event` | board → family | each detected event, QoS 1 |
| `silentbell/history/get` → `silentbell/history` | family ↔ board | the last lines of `history.csv` |
| `silentbell/config` → `silentbell/config/ack` | family ↔ board | a JSON patch, validated, saved, then acknowledged |
| `silentbell/call` | Alexa → board | a name; the lamp blinks blue |
| `silentbell/sign` → `silentbell/sign/result` | family ↔ board | an image name to run through the gesture model, and its result |

The session is persistent, so events sent while the phone was away are delivered when it comes back.

<p align="center">
  <img src="docs/screenshots/app_dashboard_events.png" alt="Family dashboard with events" width="24%">
  <img src="docs/screenshots/app_history.png" alt="History on the phone" width="24%">
  <img src="docs/screenshots/app_config_update.png" alt="Configuration update from the phone" width="24%">
  <img src="docs/screenshots/app_status_offline_lastwill.png" alt="Last Will shown as offline" width="24%">
</p>

### Alexa

*"Alexa, ask silent bell to call Sami."* The skill in [`alexa/`](alexa) is Alexa hosted (Node.js). It publishes the name on a public broker, and a bridge in the home Mosquitto forwards it to `silentbell/call`. From the voice command to the blue lamp takes about one second.

## Gestures

The user gives commands with four static hand signs, recognised by a **YOLO11n** model quantised to int8 with ESP-PPQ and run by ESP-DL on the board.

| Gesture | Command | Result on the board |
|---|---|---|
| Open palm | `stop_alarm` | stops the current alert, lamp off |
| Fist | `sos` | red alert and an SOS event to the family |
| V sign | `light_on` | white lamp |
| Thumbs up | `light_off` | lamp off |

| | Measured on the board |
|---|---|
| Input | 320 × 320, JPEG from Flash or from the camera |
| Score | 0.88 on all four reference images |
| Inference | about 1.25 s at 160 MHz, in its own FreeRTOS task on core 0 |
| Memory | model 2.8 MB in its own Flash partition, 1 MB of PSRAM while running |

The audio detector keeps running on the other core during inference. Training used a 4 class subset of HaGRID plus our own photos; the scripts are in [`ml/`](ml).

## Power

| Mode | What runs | Approximate current |
|---|---|---|
| Normal | dynamic frequency scaling 80 to 160 MHz, Wi-Fi modem sleep, still reachable by MQTT and Alexa | ≈ 40 mA for the chip, ≈ 100 mA without power management |
| Night | deep sleep; the LM393 sound sensor (ext0) or the button (ext1) wakes it | ≈ 15 µA for the chip |

The settings live in `config.json`, and the family switches between the two modes from the phone.

## Storage

| Partition | Size | Content |
|---|---|---|
| factory | 4 MB | the firmware |
| model | 4 MB | the packed `.espdl` gesture model, flashed with the app |
| storage | 7.9 MB | LittleFS mounted at `/data`: `config.json`, `history.csv`, the gesture images |

`config.json` holds Wi-Fi, broker, colours and vibration per event, sensitivity, energy mode. It is written atomically through a temporary file. `history.csv` lines look like `2026-12-07 08:08:57;call;Sami` and rotate at 64 KB.

## Running it

Needs ESP-IDF v5.5.6 for the esp32s3 target. The full installation, with the VS Code extension, is in [`docs/ESP_IDF.md`](docs/ESP_IDF.md).

```bash
source ~/.espressif/tools/activate_idf_v5.5.6.sh
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

`flash` also writes the gesture model to its partition. The managed components (ESP-DL, ESP-DSP, LittleFS, the camera driver) are fetched on the first build.

On first start the board writes a default `config.json`. Set the network from the serial console:

```
cfg set wifi.ssid MyNetwork
cfg set wifi.pass MyPassword
cfg set mqtt.uri mqtt://192.168.1.10:1883
cfg set mqtt.user silentbell
cfg set mqtt.pass ...
```

Then copy the gesture images to Flash:

```bash
python tools/putsign.py /dev/ttyACM0 ml/signs/*.jpg
```

### The broker

[`broker/mosquitto.conf`](broker/mosquitto.conf) is the configuration used in the tests. Create the password file with `mosquitto_passwd -c broker/passwd silentbell`, add a `family` user, then start it with `mosquitto -c broker/mosquitto.conf`. For Alexa, replace `your_prefix` with a random string, the same one in the bridge and in `alexa/lambda/index.js`.

### Console commands

| Command | What it does |
|---|---|
| `cfg`, `cfg set a.b v`, `cfg reset` | show or change `config.json` |
| `hist [n]`, `hist clear` | read or clear the history |
| `det stat`, `det run [s] [v]` | detector counters, or a live run with the features printed |
| `aud live`, `aud fft` | raw audio levels and the spectrum |
| `led`, `rgb r g b`, `motor`, `btn`, `mic`, `cam`, `wake` | hardware tests, one per part |
| `df` | free space in LittleFS |

### Host tools

| Tool | What it does |
|---|---|
| `tools/audcap.py` | capture an audio window and its spectrum to CSV |
| `tools/clssim.py` | replay the captures in `captures/` through the classifier rules |
| `tools/putsign.py`, `tools/signget.py` | copy a file to or from the board's Flash |
| `tools/camgrab.py` | grab a camera frame over serial |
| `tools/listen.py` | read the console without resetting the board |

## Repository

```
main/         app_main and the night mode loop
components/
  audio/      ADC DMA acquisition, FFT features, rule classifier
  detector/   detection task, button, history logger
  alert/      light and vibration patterns
  storage/    LittleFS, config.json, history.csv
  net/        Wi-Fi, NTP, MQTT topics
  power/      frequency scaling, modem sleep, deep sleep wake sources
  gesture/    YOLO11n on ESP-DL, the packed model
  camera/     OV3660 capture for the gesture
  hw_test/    serial console and hardware tests
alexa/        Alexa skill model and Lambda
broker/       Mosquitto configuration with the Alexa bridge
ml/           dataset preparation, training export, quantisation, reference images, weights
tools/        host scripts for capture, replay and file transfer
captures/     real sound captures used to tune the classifier
docs/         report, diagrams, figures, screenshots, ESP-IDF guide
```

## Team

Anas Abdelmalek Cherif, Mohamed Aziz Abbes and Ahmed Ben Salah, supervised by M. Emir Damergi. INSAT, Université de Carthage.
