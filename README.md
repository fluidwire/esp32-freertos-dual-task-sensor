# ESP32-FREERTOS-DUAL-TASK-SENSOR — separate sensor-read and network tasks with FreeRTOS

IoT example by [Fluidwire](https://fluidwire.com/).

Sampling a sensor on a fixed cadence while also shipping the readings over a slow link is the most common structural bug in hobby IoT firmware. If both jobs share one `loop()`, a slow network call — a blocking HTTP POST, an MQTT reconnect, a TLS handshake — stalls the whole program and your sampling cadence quietly drifts. The fix is to run the two jobs as separate FreeRTOS tasks and hand data between them through a queue. The ESP32 Arduino core already runs FreeRTOS, so this needs no external library and no WiFi.

```
[sensorTask]  --(SensorSample)-->  [ queue ]  -->  [networkTask]
 samples every                       buffers          "uploads" each
 SAMPLE_INTERVAL_MS                   readings         sample (slow)
```

## What it does

- Runs a **sensor task** pinned to core 1 that samples every 500 ms and pushes each reading onto a FreeRTOS queue
- Runs a **network task** pinned to core 0 that drains the queue and simulates a slow (1500 ms) upload for each sample
- Shows the queue depth growing and shrinking, so you can watch the buffer absorb the mismatch between fast sampling and slow uploading
- Uses `vTaskDelayUntil()` so the sampler wakes on an exact period no matter how long the loop body took
- Drops (rather than blocks on) a sample if the queue is ever full, and prints when that happens
- Carries no secrets and needs no WiFi, so there is **no `config.h`**

The sensor reading is simulated (a slow drift plus a little noise) so the sketch runs on a bare board with nothing wired up. Replace `readSensor()` with your real sensor read and the upload in `networkTask()` with your MQTT publish or HTTP POST — the task-and-queue skeleton stays identical.

## Required hardware

- 1× classic ESP32 dev board (DevKitC, NodeMCU-32, WROOM — any **dual-core** ESP32; the demo pins tasks to both cores)

That's it — no sensor or wiring is required to run the demo, because the reading is generated in software.

## Required libraries

None. FreeRTOS (`freertos/FreeRTOS.h`, `task.h`, `queue.h`) and `xTaskCreatePinnedToCore()` all ship with the **ESP32 Arduino core** (Boards Manager → `esp32` by Espressif Systems). There is nothing to install from Library Manager.

## How to use

1. Open `esp32-freertos-dual-task-sensor.ino` in the Arduino IDE.
2. Optionally tune `SAMPLE_INTERVAL_MS`, `UPLOAD_LATENCY_MS`, and `QUEUE_LENGTH` at the top of the sketch.
3. **Tools → Board → ESP32 Dev Module**, pick the COM port, click **Upload**.
4. Open **Tools → Serial Monitor**, baud **115200**.

## Expected output

Because sampling (every 500 ms) is faster than uploading (every 1500 ms), the queue depth climbs a little, then the network task catches up between bursts. The sampler never skips a beat:

```
ESP32 FreeRTOS dual-task sensor started.
Sampling every 500 ms; simulated upload takes 1500 ms.
Queue buffers up to 8 samples.
[sensor] #1  25.02 C  (queued, depth=1)
[network] uploading #1 (25.02 C, age 1 ms)...
[sensor] #2  25.31 C  (queued, depth=1)
[sensor] #3  25.44 C  (queued, depth=2)
[sensor] #4  25.10 C  (queued, depth=3)
[network] uploaded  #1  (depth now 3)
[network] uploading #2 (25.31 C, age 1502 ms)...
[sensor] #5  24.88 C  (queued, depth=4)
[sensor] #6  25.19 C  (queued, depth=5)
[network] uploaded  #2  (depth now 4)
[network] uploading #3 (25.44 C, age 2503 ms)...
```

## Adapting it to a real device

- Replace `readSensor()` with your actual read — a `dht.readTemperature()`, a `bme.readPressure()`, an `analogRead()`, whatever your hardware exposes. Keep it quick and non-blocking.
- Replace the `vTaskDelay(UPLOAD_LATENCY_MS)` in `networkTask()` with your real network call (MQTT publish, HTTP POST). Blocking there is fine — it only slows that task, not the sampler.
- If a reading matters more than throughput, raise `QUEUE_LENGTH` so bursts are never dropped; if freshness matters more, keep it short and let stale samples fall off.
- The two tasks are pinned to separate cores so a busy network task can never delay on-time sampling. On a single-core ESP32 variant, drop the core numbers (use `xTaskCreate`) and the scheduler still time-slices between them.

## Troubleshooting

- **`[sensor] queue full, dropped sample #N`** — the network task can't keep up. That's the demo working as designed; raise `QUEUE_LENGTH`, lower `UPLOAD_LATENCY_MS`, or slow `SAMPLE_INTERVAL_MS` to change the balance.
- **Nothing prints** — check the Serial Monitor baud is **115200** and the correct COM port is selected.
- **Compile error mentioning `xTaskCreatePinnedToCore`** — make sure an **ESP32** board is selected in Tools → Board; that function is ESP32-specific and won't exist for an AVR/ESP8266 target.
- **Both tasks seem to run but sampling still drifts** — confirm you're using `vTaskDelayUntil()` (fixed period) rather than `vTaskDelay()` (fixed gap after the work) in the sampler.
- **Guru Meditation / reboot loop** — usually a stack too small for what you added to a task. Bump the `4096` stack argument in `xTaskCreatePinnedToCore` for the task you extended.

## License

MIT — see [LICENSE](LICENSE).

## Got stuck?

Drop by [fluidwire.com](https://fluidwire.com/) — we ship IoT building blocks and are happy to help.
