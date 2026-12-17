# DFR1154 camera → UART → ESP32-S3 → 4G (GSM) photo upload

Take a photo on a **DFRobot ESP32-S3 AI Camera (DFR1154)**, move it over a plain UART to
another ESP32-S3, and upload it to a server over 4G with a **SIMCom A7670C** modem.

```
 DFR1154 camera          ESP32-S3                A7670C
+--------------+  UART  +-------------+  UART  +-----------+   4G
|  OV3660      | 2 Mbaud|             | 115200 |           |  ----->  HTTP server
|  camera_node |<------>| gsm_sender  |<------>|  SIM card |
+--------------+  JPEG  +-------------+   AT   +-----------+
```

## Contents

| Path | What it is |
|---|---|
| `camera_node/` | Firmware for the DFR1154. Sends one JPEG each time it receives `C`. |
| `gsm_sender/` | Firmware for the main ESP32-S3. Requests a photo and POSTs it through the modem. |
| `tools/live_view.py` | Shows the camera in a browser on your laptop. |
| `docs/test_log_50_uploads.txt` | Raw log of the 50-upload test. |

## Hardware

- DFRobot ESP32-S3 AI Camera, DFR1154 (OV3660 sensor, hardware JPEG)
- ESP32-S3 dev board or custom ESP32-S3 board
- SIMCom A7670C-LANS 4G module, 4G antenna, SIM with data

## Wiring

| From | To |
|---|---|
| Camera `43/T` (TX) | ESP32-S3 `GPIO40` (RX) |
| Camera `44/R` (RX) | ESP32-S3 `GPIO39` (TX) |
| Camera `GND` | ESP32-S3 `GND` |
| Modem `TXD` | ESP32-S3 `GPIO43` (RX) |
| Modem `RXD` | ESP32-S3 `GPIO44` (TX) |
| Modem `GND` | ESP32-S3 `GND` |

Pins are constants at the top of `gsm_sender/src/main.cpp`; change them for your board.
On our bench the camera was powered through its own USB / power connector. Give the modem a
supply that can handle its transmit current peaks.

## Build and flash

Needs [PlatformIO](https://platformio.org/). Always name the port when more than one board is
plugged in.

```sh
cd camera_node
pio run -t upload --upload-port COM6     # camera board

cd ../gsm_sender
pio run -t upload --upload-port COM5     # main board
pio device monitor --port COM5
```

## Use

Type a letter in the serial monitor of the main board:

| Key | Action |
|---|---|
| `s` | Print modem, SIM, signal and network status |
| `p` | Take a photo and dump it over USB |
| `u` | Take a photo and upload it once |
| `g` | Take and upload 50 photos in a row |

Set your own server in `kUrl`. The default is `httpbin.org`, a **public** test server, so do
not upload anything private with it.

If the modem has no IP address (`AT+CGPADDR` under `s`), set the APN of your operator first,
for example `AT+CGDCONT=1,"IP","<your-apn>"`.

Live view (close the serial monitor first):

```sh
pip install pyserial
python tools/live_view.py COM5
# open http://127.0.0.1:8080
```

## UART frame format

The main board sends one byte, `C` (0x43). The camera answers with:

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | Magic `0xCA 0xFE` |
| 2 | 1 | Type: `1` = JPEG, `2` = text status |
| 3 | 2 | Sequence number, little endian |
| 5 | 4 | Payload length, little endian (max 60000) |
| 9 | len | Payload |
| 9 + len | 4 | CRC32 of the payload, little endian |

The receiver resynchronises on the magic bytes, so ESP32 boot messages on the line are ignored.

## Test results

### Modem and network

| Check | Result |
|---|---|
| Module | A7670C-LANS |
| SIM | Ready |
| Signal (`AT+CSQ`) | 30 of 31 |
| Network | Airtel, LTE Band 1, registered, data attached |
| Ping 8.8.8.8 | 4/4 replies, 83 ms average |
| HTTP GET example.com | 200, about 1 s |

### Camera over UART

640x480, JPEG quality 10, about 15 KB per frame. Live view over USB ran at about 3 fps
(60 frames in 20 s).

### 50 photo uploads in a row

HTTP POST, `Content-Type: image/jpeg`, 17,722-byte photo, to `http://httpbin.org/status/200`.
While uploading, the ESP32-S3 also kept receiving frames from the camera on a second task and
ran an SPI read/write check against an nRF24L01 every 5 ms, to see whether the upload
disturbs UART or SPI.

| Measurement | Result |
|---|---|
| Successful uploads | **50 / 50** (HTTP 200) |
| Time per photo | min 2.80 s, median 3.03 s, max 3.29 s |
| Total time | 152 s |
| Hangs or resets | none |
| Camera UART | 360 frames received, 0 CRC errors, 0 timeouts |
| SPI | 33,806 checks, 0 errors |
| Longest gap in the 5 ms task | 5 ms |
| Free heap | 197,392 bytes, unchanged from first to last upload |

Raw output: [docs/test_log_50_uploads.txt](docs/test_log_50_uploads.txt)

### How to read these results

- The run used a bench program that uploaded one fixed photo 50 times and had the extra SPI
  check built in. `gsm_sender/` is a cleaned-up version of it: same modem sequence, but it
  uploads a fresh photo each time and has no SPI code.
- httpbin only confirms that the request arrived. Image integrity on the server side was not
  checked.
- Signal was very strong and the run was about 2.5 minutes. Weak signal and long runs are not
  covered.
- Plain HTTP was tested. HTTPS and MQTT were not.

## License

[MIT](LICENSE)
