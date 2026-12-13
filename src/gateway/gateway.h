// EdgeLink — application initialization, task management and shared state.
#pragma once

#include <Arduino.h>

#include "telemetry.h"

namespace gateway {

// State shared by the three FreeRTOS tasks.
//
// The queue carries samples from the poll task to the network task. The mutex
// protects the latest sample that the display task renders. The counters are
// written by a single task each and read by the others, so they are volatile.
struct SharedState {
  QueueHandle_t sampleQueue = nullptr;
  SemaphoreHandle_t latestMutex = nullptr;
  MeterSample latestSample = {};

  volatile uint32_t consecutiveFailures = 0;
  volatile uint32_t totalPolls = 0;
  volatile uint32_t totalErrors = 0;
  volatile uint32_t droppedSamples = 0;

  volatile bool networkUp = false;
  bool displayReady = false;
};

extern SharedState state;

// Initializes the hardware, creates the shared resources and starts the tasks.
void begin();

// Stores a sample in the shared "latest" slot (mutex protected).
void publishLatest(const MeterSample &sample);

// Copies the latest sample out. Returns false if the mutex stayed busy.
bool copyLatest(MeterSample &out, uint32_t timeoutMs);

}  // namespace gateway
