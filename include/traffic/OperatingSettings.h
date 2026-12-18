#pragma once
#include "OperatingPolicy.h"
void initializeOperatingSettings();
void publishOperatingSettings();
bool handleOperatingCommand(const char* topic,const char* message);
void serviceShowSchedule();
bool officialShowNow();
int effectiveShowEnd();
int effectiveExtension();
void recordOfficialVehicle();
void invalidateShowSummaryForDate(uint32_t date);
bool writeOfficialSummaries();
int readNightlyReport(bool buckets,String& csv);
void applyOperatingDetector(int alarmMs,int detectMs);
const char* summaryExportStatus();
bool officialSeriesCanStart();
int operatingSeasonEndDate();
int operatingDownDate();

void serviceEventReset();

bool clockMaintenanceMinute(int minute);
