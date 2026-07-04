/*
 * ESP32 FreeRTOS dual-task sensor
 * -------------------------------
 * Demonstrates the right way to structure an IoT node that both samples a
 * sensor on a fixed cadence AND ships those readings over a slow link: put
 * the two jobs in separate FreeRTOS tasks and hand data between them through
 * a queue. The ESP32 Arduino core already runs FreeRTOS, so this needs no
 * external library and no WiFi/secrets (there is no config.h).
 *
 * Why bother? If you sample and upload in one loop(), a slow network call
 * (a blocking HTTP POST, an MQTT reconnect, a TLS handshake) stalls the whole
 * program and your sampling cadence drifts. Splitting the work means the
 * sensor task keeps sampling on time while the network task blocks on I/O;
 * the queue in the middle absorbs the bursts.
 *
 *   [sensorTask]  --(SensorSample)-->  [ queue ]  -->  [networkTask]
 *    samples every                       buffers        "uploads" each
 *    SAMPLE_INTERVAL_MS                   readings       sample (slow)
 *
 * To make it a real device, replace readSensor() with your actual sensor
 * read (DHT, BME280, ADC, ...) and replace the simulated upload in
 * networkTask() with your MQTT publish / HTTP POST. The task + queue skeleton
 * stays exactly the same.
 *
 * Board: any classic ESP32 dev board (dual-core; uses xTaskCreatePinnedToCore).
 *
 * (c) 2026 Fluidwire. Released under the MIT License.
 * https://github.com/fluidwire
 */

#include <Arduino.h>
#include <math.h>

// FreeRTOS headers ship with the ESP32 Arduino core.
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

// ---- User settings -------------------------------------------------------
const uint32_t SAMPLE_INTERVAL_MS = 500;   // how often the sensor task samples
const uint32_t UPLOAD_LATENCY_MS  = 1500;  // simulated slow "network" upload
const UBaseType_t QUEUE_LENGTH    = 8;     // how many samples the queue buffers
// --------------------------------------------------------------------------

// One reading passed from the sensor task to the network task.
struct SensorSample {
  uint32_t seq;      // running sample number
  uint32_t t_ms;     // millis() when it was sampled
  float    value;    // the reading (degrees C in this demo)
};

static QueueHandle_t sampleQueue = nullptr;

// Stand-in for a real sensor: a slow drift plus a little noise so the output
// looks alive. Swap this out for your DHT/BME280/analogRead() call.
static float readSensor() {
  float drift = 25.0f + 3.0f * sinf(millis() / 5000.0f);
  float noise = (random(-50, 51)) / 100.0f;   // +/- 0.5
  return drift + noise;
}

// Core 1: sample on a fixed cadence and enqueue. Never blocks on the network.
static void sensorTask(void *pv) {
  uint32_t seq = 0;
  TickType_t lastWake = xTaskGetTickCount();

  for (;;) {
    SensorSample s;
    s.seq   = ++seq;
    s.t_ms  = millis();
    s.value = readSensor();

    // Don't wait if the queue is full: dropping a sample is better than
    // stalling the sampler. Report the drop so it's visible.
    if (xQueueSend(sampleQueue, &s, 0) != pdTRUE) {
      Serial.printf("[sensor] queue full, dropped sample #%lu\n",
                    (unsigned long)s.seq);
    } else {
      Serial.printf("[sensor] #%lu  %.2f C  (queued, depth=%u)\n",
                    (unsigned long)s.seq, s.value,
                    (unsigned)uxQueueMessagesWaiting(sampleQueue));
    }

    // Wake on a fixed period regardless of how long the loop body took.
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(SAMPLE_INTERVAL_MS));
  }
}

// Core 0: drain the queue and "upload" each sample. Blocking here is fine --
// it only slows this task, not the sampler.
static void networkTask(void *pv) {
  SensorSample s;
  for (;;) {
    // Block until a sample is available (no busy-waiting, no CPU burned).
    if (xQueueReceive(sampleQueue, &s, portMAX_DELAY) == pdTRUE) {
      Serial.printf("[network] uploading #%lu (%.2f C, age %lu ms)...\n",
                    (unsigned long)s.seq, s.value,
                    (unsigned long)(millis() - s.t_ms));

      // Simulate a slow network round-trip. Replace with your real
      // MQTT publish / HTTP POST. vTaskDelay yields the CPU to other tasks.
      vTaskDelay(pdMS_TO_TICKS(UPLOAD_LATENCY_MS));

      Serial.printf("[network] uploaded  #%lu  (depth now %u)\n",
                    (unsigned long)s.seq,
                    (unsigned)uxQueueMessagesWaiting(sampleQueue));
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);

  Serial.println();
  Serial.println("ESP32 FreeRTOS dual-task sensor started.");
  Serial.printf("Sampling every %lu ms; simulated upload takes %lu ms.\n",
                (unsigned long)SAMPLE_INTERVAL_MS,
                (unsigned long)UPLOAD_LATENCY_MS);
  Serial.printf("Queue buffers up to %u samples.\n", (unsigned)QUEUE_LENGTH);

  sampleQueue = xQueueCreate(QUEUE_LENGTH, sizeof(SensorSample));
  if (sampleQueue == nullptr) {
    Serial.println("FATAL: could not create the sample queue. Halting.");
    for (;;) { delay(1000); }
  }

  // Pin the sampler to core 1 and the network task to core 0 so a busy
  // network task can never steal cycles from on-time sampling.
  xTaskCreatePinnedToCore(sensorTask,  "sensorTask",  4096, nullptr, 2, nullptr, 1);
  xTaskCreatePinnedToCore(networkTask, "networkTask", 4096, nullptr, 1, nullptr, 0);
}

void loop() {
  // Everything runs in the two tasks above; nothing to do here.
  vTaskDelay(pdMS_TO_TICKS(1000));
}
