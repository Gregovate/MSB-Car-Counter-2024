#include <limits.h>
#include "traffic/Firmware.h"
#include <Preferences.h>

namespace {
traffic::OperatingSettings settings;
Preferences settingsPrefs;
int resetArmedDate=0;
String settingsHealth="DEFAULTS_NOT_YET_CONFIGURED";
// Preserve the last event after health recovers; broker retention survives reconnects.
String lastSettingsRejection;
uint32_t settingsRejectionCount=0;
void recordSettingsRejection(const char* reason,int field,int receivedDate,const DateTime& now) {
    char diagnostic[480];
    snprintf(diagnostic,sizeof(diagnostic),
        "{\"reason\":\"%s\",\"field\":%d,\"receivedIssuedDate\":%d,"
        "\"acceptedIssuedDate\":%d,\"recordingYear\":%d,\"rtcReady\":%s,"
        "\"rtcLocal\":\"%04d-%02d-%02d %02d:%02d:%02d\",\"uptimeMs\":%lu,\"rejectionCount\":%lu}",
        reason,field,receivedDate,settings.issuedDate,recordingYear(),rtcReady ? "true":"false",
        now.year(),now.month(),now.day(),now.hour(),now.minute(),now.second(),
        static_cast<unsigned long>(millis()),static_cast<unsigned long>(++settingsRejectionCount));
    lastSettingsRejection=diagnostic;
    Serial.print("Operating settings rejected: ");Serial.println(lastSettingsRejection);
}
// At midnight HA can lead the counter RTC by a few seconds. Keep one fully
// parsed transaction in RAM until the clock catches up; duplicate MQTT packets
// must not extend the deadline. Normal operation does no extra RTC or SD reads.
traffic::OperatingSettings rolloverSettings;
uint32_t rolloverStartedMs=0;
uint32_t rolloverWaitMs=0;
int expiredRolloverDate=0;
String healthBeforeRejection;
bool gateDevice() { return String(THIS_MQTT_CLIENT)=="espGateCounter"; }
int settingsToday() {
    DateTime n=rtc.now();
    return n.year()*10000+n.month()*100+n.day();
}
String settingsText(const traffic::OperatingSettings& s) {
    char b[180];
    snprintf(b,sizeof(b),"1,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",
        s.start,s.end,s.resetOffset,s.grace,s.extension,s.issuedDate,
        s.alarmMs,s.detectMs,s.endDate,s.downDate,s.issuedDate/10000);
    return String(b);
}
bool readSettingsCopy(const char* path,traffic::OperatingSettings& out) {
    File f=recordingOpen(path,FILE_READ);
    if (!f || f.size()>180) { f.close();return false; }
    size_t size=f.size();String value=f.readString();f.close();
    return value.length()==size && traffic::parseOperatingSettings(value.c_str(),out,recordingYear());
}
bool writeSettingsCopy(const char* path,const traffic::OperatingSettings& value) {
    String text=settingsText(value);
    File f=recordingOpen(path,FILE_WRITE);
    size_t written=f ? f.print(text):0;f.flush();f.close();
    traffic::OperatingSettings check;
    return written==text.length() && readSettingsCopy(path,check) && settingsText(check)==text;
}
void armUpcomingReset() {
    DateTime now=rtc.now();
    resetArmedDate=now.hour()*60+now.minute()<=settings.start+settings.resetOffset?settingsToday():0;
}
void applyDetectorSettings() {
    // Device-specific detector semantics remain intact; only accepted setpoints change.
    applyOperatingDetector(settings.alarmMs,settings.detectMs);
}
}

void initializeOperatingSettings() {
    settingsHealth="DEFAULTS_NOT_YET_CONFIGURED";
    rolloverSettings.issuedDate=0;
    expiredRolloverDate=0;
    settings=traffic::OperatingSettings{};
    if (gateDevice()) { settings.resetOffset=10;settings.grace=25;settings.detectMs=100; }
    settings.issuedDate=recordingYear()*10000+101;
    settings.endDate=recordingYear()*10000+1231;
    settings.downDate=recordingYear()*10000+1224;
    settingsPrefs.begin("traffic-ops",false);
    traffic::OperatingSettings saved;
    String nvs=settingsPrefs.getString("settings","");
    if (readSettingsCopy("/operating-settings.a",saved) ||
        readSettingsCopy("/operating-settings.b",saved) ||
        traffic::parseOperatingSettings(nvs.c_str(),saved,recordingYear())) {
        settings=saved;settingsHealth="OK_RESTORED";
    }
    applyDetectorSettings();
    armUpcomingReset();
}

int effectiveExtension() { return traffic::extensionForDate(settings,settingsToday()); }
int effectiveShowEnd() { return traffic::officialEnd(settings,settingsToday()); }
bool officialShowNow() {
    if (!countEventClockValid()) return false;
    DateTime now=countEventTime();
    if(now.unixtime()<recordingShowStart().unixtime())return false;
    int date=now.year()*10000+now.month()*100+now.day();
    return traffic::insideOfficialWindow(settings,gateDevice(),date,now.hour()*60+now.minute());
}

void publishOperatingSettings() {
    if (!mqttOnline()) return;
    String base=String(topic_base_path)+"/State/";
    publishMQTT((base+"operatingSettings").c_str(),settingsText(settings),true);
    publishMQTT((base+"showStartMin").c_str(),String(settings.start),true);
    publishMQTT((base+"showEndMin").c_str(),String(effectiveShowEnd()),true);
    publishMQTT((base+"resetMinute").c_str(),String(settings.start+settings.resetOffset),true);
    publishMQTT((base+"countStartMinute").c_str(),String(traffic::officialStart(settings,gateDevice())),true);
    publishMQTT((base+"countEndMinute").c_str(),String(effectiveShowEnd()),true);
    publishMQTT((base+"extensionMinutes").c_str(),String(effectiveExtension()),true);
    publishMQTT((base+"alarmTimeoutMs").c_str(),String(settings.alarmMs),true);
    publishMQTT((base+"carDetectMs").c_str(),String(settings.detectMs),true);
    // Publish evidence before health so warning consumers can retrieve its details.
    if (lastSettingsRejection.length())
        publishMQTT((String(topic_base_path)+"/System/settingsLastRejection").c_str(),lastSettingsRejection,true);
    publishMQTT((String(topic_base_path)+"/System/settingsHealth").c_str(),settingsHealth,true);
    publishMQTT((String(topic_base_path)+"/System/summaryExport").c_str(),summaryExportStatus(),true);
}

namespace {
void rejectSettings(const char* reason,int field,int issuedDate,const DateTime& now,const char* health) {
    if (!settingsHealth.startsWith("REJECTED_")) healthBeforeRejection=settingsHealth;
    recordSettingsRejection(reason,field,issuedDate,now);
    settingsHealth=health;
    publishOperatingSettings();
}

void applySettings(const traffic::OperatingSettings& proposed,const DateTime& now) {
    const int today=now.year()*10000+now.month()*100+now.day();
    const int minute=now.hour()*60+now.minute();
    if (proposed.issuedDate>today || proposed.issuedDate<settings.issuedDate) {
        rejectSettings(proposed.issuedDate>today ? "FUTURE_ISSUED_DATE":"STALE_ISSUED_DATE",
                       6,proposed.issuedDate,now,"REJECTED_INVALID_SETTINGS");
        return;
    }
    const int extension=traffic::extensionForDate(settings,today);
    if (proposed.issuedDate==today && extension>proposed.extension && minute>=settings.end) {
        rejectSettings("EXTENSION_REDUCTION",5,proposed.issuedDate,now,"REJECTED_EXTENSION_REDUCTION");
        return;
    }
    if (proposed.extension>extension && minute>=traffic::officialEnd(settings,today)) {
        rejectSettings("EXTENSION_AFTER_CUTOFF",5,proposed.issuedDate,now,"REJECTED_EXTENSION_AFTER_CUTOFF");
        return;
    }
    if (settingsText(proposed)!=settingsText(settings)) {
        // Verify both SD copies before acknowledging a change. Keep the old
        // primary intact if writing the backup fails.
        if (!writeSettingsCopy("/operating-settings.b",proposed) ||
            !writeSettingsCopy("/operating-settings.a",proposed)) {
            settingsHealth="SAVE_FAILED_KEEP_PREVIOUS";publishOperatingSettings();return;
        }
        detectCar();
        settings=proposed;
        bool nvsOk=settingsPrefs.putString("settings",settingsText(settings))==settingsText(settings).length();
        settingsHealth=nvsOk ? "OK":"OK_SD_NVS_FAILED";
        applyDetectorSettings();
        armUpcomingReset();
        // A new day's settings may arrive before yesterday's counts roll over.
        invalidateShowSummaryForDate(today);
    } else if (settingsHealth.startsWith("REJECTED_")) {
        // HA retransmitted the active configuration. Preserve any storage fault.
        settingsHealth=healthBeforeRejection;
    }
    publishOperatingSettings();
}

void receiveSettings(const char* message) {
    traffic::OperatingSettings proposed;
    traffic::OperatingParseDiagnostic diagnostic;
    const DateTime now=rtc.now();
    if (!traffic::parseOperatingSettings(message,proposed,recordingYear(),&diagnostic)) {
        rolloverSettings.issuedDate=0;
        rejectSettings(diagnostic.reason,diagnostic.field,diagnostic.issuedDate,now,"REJECTED_INVALID_SETTINGS");
        return;
    }
    if (rtcReady && now.hour()==23 && now.minute()==59 && now.second()>=55 &&
        proposed.issuedDate!=expiredRolloverDate && now.isValid() && !rtc.lostPower()) {
        const int date=proposed.issuedDate;
        const DateTime midnight(date/10000,date/100%100,date%100);
        const uint32_t secondsAhead=midnight.unixtime()-now.unixtime();
        if (secondsAhead>=1 && secondsAhead<=5 && date>=settings.issuedDate) {
            if (!rolloverSettings.issuedDate) {
                rolloverStartedMs=millis();
                rolloverWaitMs=(secondsAhead+1)*1000UL;
            }
            rolloverSettings=proposed;
            return;
        }
    }
    // A newer command supersedes any queued transaction.
    rolloverSettings.issuedDate=0;
    applySettings(proposed,now);
}

void serviceRolloverSettings() {
    if (!rolloverSettings.issuedDate ||
        static_cast<uint32_t>(millis()-rolloverStartedMs)<rolloverWaitMs) return;
    const auto proposed=rolloverSettings;
    rolloverSettings.issuedDate=0;
    const DateTime now=rtc.now();
    if (!rtcReady || !now.isValid() || rtc.lostPower() || proposed.issuedDate/10000!=recordingYear()) {
        rejectSettings("ROLLOVER_CLOCK_INVALID",6,proposed.issuedDate,now,"REJECTED_INVALID_SETTINGS");
        return;
    }
    const int today=now.year()*10000+now.month()*100+now.day();
    if (proposed.issuedDate!=today) {
        expiredRolloverDate=proposed.issuedDate;
        rejectSettings(proposed.issuedDate>today ? "FUTURE_ISSUED_DATE":"ROLLOVER_DATE_MISSED",
                       6,proposed.issuedDate,now,"REJECTED_INVALID_SETTINGS");
        return;
    }
    applySettings(proposed,now);
}
}

bool handleOperatingCommand(const char* topic,const char* message) {
    if (String(topic)==String(topic_base_path)+"/Config/countCorrection") {
        // Non-retained HA manual action, valid for 60 seconds, at most once.
        // Record its id before applying so broker replay cannot erase later cars.
        String request(message);
        int split=request.indexOf(',');int second=request.indexOf(',',split+1);
        if (split!=14 || second<0 || !countsReady()) return true;
        String stamp=request.substring(0,split),kind=request.substring(split+1,second);
        String value=request.substring(second+1);
        uint32_t corrected=0;
        for (unsigned int i=0;i<value.length();++i) {
            char c=value[i];
            if (c<'0' || c>'9' || corrected>(2147483647UL-(c-'0'))/10) return true;
            corrected=corrected*10+(c-'0');
        }
        const bool addOne=kind=="dailyAdd" && value=="1";
        if (!value.length() || (!addOne && kind!="daily" && kind!="show")) return true;
        for (unsigned int i=0;i<stamp.length();++i) if(stamp[i]<'0' || stamp[i]>'9') return true;
        DateTime now=rtc.now();/* Allow full RTC component ranges; format widths are minimums. */ char day[24];
        snprintf(day,sizeof(day),"%04d%02d%02d",now.year(),now.month(),now.day());
        int hh=stamp.substring(8,10).toInt(),mm=stamp.substring(10,12).toInt(),ss=stamp.substring(12,14).toInt();
        int age=now.hour()*3600+now.minute()*60+now.second()-(hh*3600+mm*60+ss);
        if (stamp.substring(0,8)!=day || hh>23 || mm>59 || ss>59 || age<0 || age>60 ||
            stamp<=settingsPrefs.getString("correction","")) return true;
        detectCar(); // Correction supersedes every already captured passage.
        uint32_t nonce=DateTime(now.year(),now.month(),now.day(),hh,mm,ss).unixtime();
        // Resolve the relative request on the foreground count owner after replay.
        if (addOne) {
            serviceCountState(false);
            serviceEventReset();
            const DateTime appliedAt=rtc.now();
            if (appliedAt.unixtime()<nonce || appliedAt.unixtime()-nonce>60 ||
                appliedAt.day()!=now.day() || totalDailyCars<0 || totalDailyCars==INT_MAX) return true;
            corrected=static_cast<uint32_t>(totalDailyCars)+1;
        }
        if(!correctCountState(addOne || kind=="daily",corrected,nonce)){publishCountHealth();return true;}
        settingsPrefs.putString("correction",stamp); // Journal also retains replay identity.
        saveDailyTotal();saveShowTotal();KeepMqttAlive();return true;
    }
    if (String(topic)!=String(topic_base_path)+"/Config/operatingSettings") return false;
    receiveSettings(message);
    return true;
}

// Foreground clock snapshot for the live display. A passage at a date or
// armed reset boundary waits for its dated count before showing a new number.
unsigned long liveCountWindowMs() {
    if(!countEventCanApply() || productionBlocked() ||
       (!productionActive() && productionDateMatches())) return 0;
    DateTime now=countEventTime();
    int seconds=now.hour()*3600+now.minute()*60+now.second();
    int until=86400-seconds;
    int date=now.year()*10000+now.month()*100+now.day();
    if(date==resetArmedDate && !flagDailyShowStartReset && date<=settings.endDate &&
       date!=settings.downDate && recordingShowSeasonActive()) {
        int toReset=(settings.start+settings.resetOffset)*60-seconds;
        if(toReset<until)until=toReset;
    }
    return until>1 ? static_cast<unsigned long>(until-1)*1000UL : 0;
}

void serviceEventReset() {
    if(!countsReady() || !recordingShowSeasonActive())return;
    DateTime now=countEventTime();int date=now.year()*10000+now.month()*100+now.day();
    int minute=now.hour()*60+now.minute(),deadline=settings.start+settings.resetOffset;
    if(minute<deadline){resetArmedDate=date;return;}
    if(date==resetArmedDate && date<=settings.endDate && date!=settings.downDate && !flagDailyShowStartReset)
        resetCountsForShow();
}

void serviceShowSchedule() {
    serviceRolloverSettings();
    if (settings.endDate/10000!=recordingYear()) initializeOperatingSettings();
    if (!countsReady() || !recordingShowSeasonActive()) return;
    DateTime now=rtc.now();int minute=now.hour()*60+now.minute();
    const int today=now.year()*10000+now.month()*100+now.day();
    if (today>settings.endDate || today==settings.downDate) return;
    // A boot after the deadline never arms a retroactive reset. An uptime
    // stall may cross the minute: drain old events, then catch up this armed reset.
    detectCar();
    serviceEventReset();
    static unsigned long lastSummaryAttempt=0;
    // A detector drain can cross midnight. Only export the day we scheduled.
    const uint32_t scheduledDate=static_cast<uint32_t>(today);
    if (minute>=traffic::officialEnd(settings,today) && completedShowSummaryDate!=scheduledDate &&
        millis()-lastSummaryAttempt>=10000UL && officialCountDate()==scheduledDate) {
        lastSummaryAttempt=millis();
        writeOfficialSummaries();
    }
}

bool officialSeriesCanStart() {
    DateTime now=rtc.now();
    return !recordingShowSeasonActive() || now.hour()*60+now.minute()<traffic::officialStart(settings,gateDevice());
}

int operatingSeasonEndDate() {
    return settings.endDate/10000==recordingYear() ? settings.endDate:recordingYear()*10000+1231;
}
int operatingDownDate() {
    return settings.downDate/10000==recordingYear() ? settings.downDate:recordingYear()*10000+1224;
}

bool clockMaintenanceMinute(int minute) {
    // Use the active HA schedule, including the earlier entry reset.
    return minute+30<settings.start && minute+30<settings.start+settings.resetOffset;
}
