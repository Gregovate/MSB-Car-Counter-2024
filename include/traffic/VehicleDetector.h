#pragma once
#include "RuntimeState.h"

// Service interface; definitions are compiled once in src/services.
void countTheCar();
void detectCar();
void beginLiveDetection();

void publishPassageDebugState();
void resetPassageDebugConnection();
bool handlePassageDebugCommand(const char* topic,const char* message);

bool vehicleArchFeedbackActive();

uint32_t passageDebugSaveFailures();

bool passageNeedsPromptService();

// Read-only RAM history, independent of passage debug and the SD card.
bool writePassageTrace(Print& out);
