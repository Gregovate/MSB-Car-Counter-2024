#define TRAFFIC_OPERATING_TEST
#define main count_recovery_scenarios
#include "count_recovery_test.cpp"
#undef main
#include "../src/services/OperatingSettings.cpp"
#include "../src/services/EnvironmentService.cpp"
#include "../src/services/ShowSummary.cpp"

void configure(bool gate,int extension=0) {
    THIS_MQTT_CLIENT=gate ? "espGateCounter":"espCarCounter";
    initializeOperatingSettings();
    settings=traffic::OperatingSettings{};
    settings.resetOffset=gate ? 10:-1;settings.grace=gate ? 25:10;
    settings.issuedDate=20261127;settings.endDate=20261231;settings.downDate=20261224;
    settings.extension=extension;settingsHealth="OK";
}
void vehicle() {
    serviceCountState();serviceEventReset();++totalDailyCars;++hourlyCount[rtc.now().hour()];
    recordOfficialVehicle();assert(persistCountState());
}
void testMidnightSettings() {
    const char* topic="msb/traffic/TestCounter/Config/operatingSettings";
    const char* tomorrow="1,1020,1260,10,25,0,20261207,60000,100,20261231,20261224,2026";
    const char* revised="1,1020,1260,10,25,0,20261207,61000,100,20261231,20261224,2026";
    legacy();
    rtc.current=DateTime(2026,12,6,23,59,59);
    configure(true);
    settings.issuedDate=20261206;
    const auto originalFiles=disk;
    const int daily=totalDailyCars,season=totalShowCars;
    const auto rejections=settingsRejectionCount;
    messages.clear();
    handleOperatingCommand(topic,tomorrow);
    ticks+=1300;
    handleOperatingCommand(topic,revised);
    serviceShowSchedule();
    assert(settings.issuedDate==20261206 && disk==originalFiles && messages.empty());
    rtc.current=DateTime(2026,12,7,0,0,1);
    ticks+=700;
    serviceShowSchedule(); // No MQTT replay needed, even when counts aren't ready.
    assert(settingsHealth=="OK" && settings.issuedDate==20261207 && settings.alarmMs==61000);
    assert(settingsRejectionCount==rejections && totalDailyCars==daily && totalShowCars==season);
    traffic::OperatingSettings persisted;
    assert(readSettingsCopy("/operating-settings.a",persisted) && persisted.issuedDate==20261207);
    assert(readSettingsCopy("/operating-settings.b",persisted) && persisted.alarmMs==61000);

    // Expire a duplicate on the original deadline when the RTC doesn't tick.
    rtc.current=DateTime(2026,12,6,23,59,59);
    configure(true);
    settings.issuedDate=20261206;
    handleOperatingCommand(topic,tomorrow);
    ticks+=1750;
    handleOperatingCommand(topic,tomorrow);
    ticks+=250;
    serviceShowSchedule();
    assert(settingsHealth=="REJECTED_INVALID_SETTINGS" && settings.issuedDate==20261206);
    assert(lastSettingsRejection.find("FUTURE_ISSUED_DATE")!=std::string::npos);
    handleOperatingCommand(topic,tomorrow);
    assert(rolloverSettings.issuedDate==0);
    rtc.current=DateTime(2026,12,7,0,0,1);
    handleOperatingCommand(topic,tomorrow);
    assert(settingsHealth=="OK" && settings.issuedDate==20261207);

    // A current configuration replay resolves a rejection without hiding SD faults.
    settingsHealth="SAVE_FAILED_KEEP_PREVIOUS";
    handleOperatingCommand(topic,"malformed");
    assert(settingsHealth=="REJECTED_INVALID_SETTINGS");
    handleOperatingCommand(topic,tomorrow);
    assert(settingsHealth=="SAVE_FAILED_KEEP_PREVIOUS");

    // Month-end uses the actual calendar. A later date or a newer malformed
    // payload must never be applied by a pending rollover.
    rtc.current=DateTime(2026,11,30,23,59,55);
    configure(true);
    settings.issuedDate=20261130;
    const char* first="1,1020,1260,10,25,0,20261201,60000,100,20261231,20261224,2026";
    handleOperatingCommand(topic,tomorrow);
    assert(settingsHealth=="REJECTED_INVALID_SETTINGS" && rolloverSettings.issuedDate==0);
    handleOperatingCommand(topic,first);
    assert(rolloverSettings.issuedDate==20261201);
    handleOperatingCommand(topic,"malformed");
    assert(rolloverSettings.issuedDate==0 && settings.issuedDate==20261130);
    handleOperatingCommand(topic,first);
    rtc.current=DateTime(2026,12,1,0,0,1);ticks+=6000;
    serviceShowSchedule();
    assert(settings.issuedDate==20261201 && settingsHealth=="OK");
}

int main() {
    testMidnightSettings();
    traffic::OperatingSettings parsed;
    assert(traffic::parseOperatingSettings("1,1020,1260,10,25,30,20261127,60000,100,20261231,20261224,2026",parsed,2026));
    for(const char* invalid:{"", "1,1020,1260,10,25,30,20261127,60000,100,20261231,20261224,2025",
        "1,1020,1260,10,25,31,20261127,60000,100,20261231,20261224,2026",
        "1,1020,1260,10,25,0,20261127,60000x,100,20261231,20261224,2026",
        "1,1020,1260,10,25,0,20261127,60000,100,20261231,20261224,2026,7"})
        assert(!traffic::parseOperatingSettings(invalid,parsed,2026));
    // A future date outside the rollover tolerance is a real rejection.
    legacy();rtc.current=DateTime(2026,11,16,23,59,54);configure(false);
    settings.issuedDate=20261116;
    const char* settingsTopic="msb/traffic/TestCounter/Config/operatingSettings";
    const char* nextDay="1,1020,1260,-1,10,0,20261117,60000,500,20261231,20261224,2026";
    auto beforeDisk=disk;int beforeDaily=totalDailyCars,beforeShow=totalShowCars;
    messages.clear();messageRetained.clear();
    handleOperatingCommand(settingsTopic,nextDay);
    assert(settingsHealth=="REJECTED_INVALID_SETTINGS");
    assert(lastSettingsRejection.find("FUTURE_ISSUED_DATE")!=std::string::npos);
    assert(lastSettingsRejection.find("\"receivedIssuedDate\":20261117")!=std::string::npos);
    assert(lastSettingsRejection.find("\"acceptedIssuedDate\":20261116")!=std::string::npos);
    assert(lastSettingsRejection.find("2026-11-16 23:59:54")!=std::string::npos);
    assert(disk==beforeDisk && totalDailyCars==beforeDaily && totalShowCars==beforeShow);
    bool retainedEvidence=false;
    for(size_t i=0;i<messages.size();++i)
        if(messages[i].first=="msb/traffic/TestCounter/System/settingsLastRejection")
            retainedEvidence=messageRetained[i] && messages[i].second==lastSettingsRejection;
    assert(retainedEvidence);
    String evidence=lastSettingsRejection;
    rtc.current=DateTime(2026,11,17,0,5);handleOperatingCommand(settingsTopic,nextDay);
    assert(settingsHealth=="OK" && settings.issuedDate==20261117);
    assert(lastSettingsRejection==evidence); // Valid retries cannot erase the evidence.
    assert(totalDailyCars==beforeDaily && totalShowCars==beforeShow);
    beforeDisk=disk;
    handleOperatingCommand(settingsTopic,"1,1020,1260,-1,10,0,20261116,60000,500,20261231,20261224,2026");
    assert(lastSettingsRejection.find("STALE_ISSUED_DATE")!=std::string::npos);
    assert(settings.issuedDate==20261117 && disk==beforeDisk);
    handleOperatingCommand(settingsTopic,"1,1020,1260,-1,10,0,20261117,60000,500,20261231,20261224,2025");
    assert(lastSettingsRejection.find("RECORDING_YEAR_MISMATCH")!=std::string::npos);
    assert(settings.issuedDate==20261117 && disk==beforeDisk);
    traffic::OperatingParseDiagnostic detail;
    assert(!traffic::parseOperatingSettings("1,x",parsed,2026,&detail));
    assert(std::string(detail.reason)=="EXPECTED_INTEGER" && detail.field==1);
    assert(!traffic::parseOperatingSettings(nullptr,parsed,2026,&detail));
    assert(std::string(detail.reason)=="MISSING_PAYLOAD");
    assert(!traffic::parseOperatingSettings("1,1020,1260,-1,10,0,20261117,60000,3001,20261231,20261224,2026",parsed,2026,&detail));
    assert(std::string(detail.reason)=="INVALID_DETECT_TIME" && detail.field==8);
    assert(!traffic::parseOperatingSettings("1,1020,1260,-1,10,0,20260230,60000,500,20261231,20261224,2026",parsed,2026,&detail));
    assert(std::string(detail.reason)=="INVALID_DATE" && detail.field==6);
    for(bool gate:{false,true}) for(int extension:{0,15,30}) {
        legacy();rtc.current=DateTime(2026,11,27,4);noteFreshCountFolder();assert(restoreCountState());
        configure(gate,extension);
        assert(settings.start+settings.resetOffset==(gate ? 1030:1019));
        assert(effectiveShowEnd()==(gate ? 1285:1270)+extension);
        rtc.current=DateTime(2026,11,27,16,50);vehicle(); // volunteer enters; raw only
        assert(totalShowCars==0);
        rtc.current=DateTime(2026,11,27,17,gate ? 9:0);vehicle();
        assert(totalShowCars==(gate ? 0:1));
        rtc.current=DateTime(2026,11,27,17,10);vehicle();
        rtc.current=DateTime(2026,11,27,21,0);vehicle();
        int stop=effectiveShowEnd();rtc.current=DateTime(2026,11,27,stop/60,stop%60);vehicle();
        unsigned show=totalShowCars; // exact cutoff excluded
        rtc.current=DateTime(2026,11,27,23,0);vehicle();assert(totalShowCars==int(show));
        assert(hourlyCount[23]==1); // volunteers remain in raw traffic
        assert(writeOfficialSummaries());
        nativeProduction=true;
        assert(writeOfficialSummaries());
        assert(disk["/CC/2026/ShowSummary.csv"].find("2026-11-27,0,0,")!=std::string::npos);
        nativeProduction=false;
        auto csv=disk["/CC/2026/ShowSummaryBuckets.csv"];
        assert(csv.find("After9PM,DailyTotal,ShowTotal,DailyAvgTemp,ExtensionMin")!=std::string::npos);
        // No 21:00 vehicle is misreported in the 20:00-20:59 bucket.
        assert(csv.find(gate ? "2026-11-27,0,1,0,0,0," : "2026-11-27,0,2,0,0,0,")!=std::string::npos);
        assert(csv.find(",1,"+std::to_string(show)+","+std::to_string(show)+",,"+std::to_string(extension)+"\n")!=std::string::npos);
        assert(writeOfficialSummaries());assert(disk["/CC/2026/ShowSummaryBuckets.csv"]==csv);
        reboot();assert(restoreCountState());assert(totalShowCars==int(show));
        assert(officialHourly[21]==1);assert(writeOfficialSummaries());
        assert(disk["/CC/2026/ShowSummaryBuckets.csv"]==csv);
        assert(disk["/CC/2025/ShowSummaryBuckets.csv"]=="OFFICIAL UNCHANGED");
    }
    legacy();rtc.current=DateTime(2026,11,27,4);noteFreshCountFolder();assert(restoreCountState());configure(true);
    rtc.current=DateTime(2026,11,27,17,10);ticks+=10001;serviceShowSchedule();
    for(int i=0;i<7;++i) vehicle();
    reboot();assert(restoreCountState());
    ticks+=10001;serviceShowSchedule();assert(totalDailyCars==7 && officialHourly[17]==7);
    // HA changes reset offset to +12: saved settings are restored on offline boot.
    rtc.current=DateTime(2026,11,27,18);
    const char* command="msb/traffic/TestCounter/Config/operatingSettings";
    assert(handleOperatingCommand(command,"1,1020,1260,12,25,15,20261127,45000,200,20261231,20261224,2026"));
    assert(settings.resetOffset==12 && totalDailyCars==7);
    initializeOperatingSettings();assert(settings.resetOffset==12 && settings.extension==15);
    failWrite="/operating-settings.b";
    handleOperatingCommand(command,"1,1020,1260,14,25,30,20261127,45000,200,20261231,20261224,2026");
    assert(settings.resetOffset==12);failWrite="";
    rtc.current=DateTime(2026,11,28,18);assert(effectiveExtension()==0);
    // Upgrade a legacy sheet, including a blank closing-minute cell and an orphan cumulative row.
    rtc.current=DateTime(2026,11,27,22);configure(false);officialCountsComplete=true;
    const std::string oldHeader="Date,DaysRunning,6PM,7PM,8PM,9PM,DailyTotal,ShowTotal,DailyAvgTemp";
    disk["/CC/2026/ShowSummaryBuckets.csv"]=oldHeader+"\n2026-11-26,0,1,2,3,4,10,10,35.0\n";
    assert(writeOfficialSummaries());assert(disk["/CC/2026/ShowSummaryBuckets.csv"].find("2026-11-26,0,1,2,3,4,0,10,10,35.0,\n")!=std::string::npos);
    const std::string root="/CC/2026/";
    const std::string legacyBuckets=oldHeader+",10PM,ExtensionMin\n2026-11-25,1,8,3,0,0,13,15,31.0,,\n";
    const std::string legacySummary="Date,DaysRunning,Before5,6PM,7PM,8PM,9PM,ShowTotal,DailyAvgTemp,10PM,ExtensionMin\n"
       "2026-11-25,1,0,8,11,11,11,15,31.0,,\n2026-11-24,1,0,4,4,4,4,4,32.0,,\n";
    disk.erase(root+"ShowSummaryBuckets.csv.legacy");
    disk[root+"ShowSummaryBuckets.csv"]=legacyBuckets;
    disk[root+"ShowSummary.csv"]=legacySummary;
    String download;
    auto untouched=disk;
    assert(readNightlyReport(true,download)==200);
    assert(download==std::string(NightlyCsv::buckets)+"\n2026-11-25,1,8,3,0,0,2,13,15,31.0,\n");
    assert(readNightlyReport(false,download)==200);
    assert(download==std::string(NightlyCsv::cumulative)+"\n2026-11-25,1,0,8,11,11,11,13,13,15,31.0,\n2026-11-24,1,0,4,4,4,4,,,4,32.0,\n");
    assert(disk==untouched);
    for(int extra:{0,2}) for(int minutes:{0,30}) {
        configure(false,minutes);
        for(auto& hour:officialHourly)hour=0;
        officialHourly[17]=8;officialHourly[18]=3;officialHourly[21]=extra;
        totalShowCars=25;
        assert(writeOfficialSummaries());
        auto sheet=disk[root+"ShowSummaryBuckets.csv"],cumulative=disk[root+"ShowSummary.csv"];
        auto total=std::to_string(11+extra);
        assert(sheet.find(",8,3,0,0,"+std::to_string(extra)+","+total+",25,")!=std::string::npos);
        assert(cumulative.find(",8,11,11,11,"+total+","+total+",25,")!=std::string::npos);
        assert(sheet.find("2026-11-25,1,8,3,0,0,2,13,15,31.0,")!=std::string::npos);
        assert(cumulative.find("2026-11-25,1,0,8,11,11,11,13,13,15,31.0,")!=std::string::npos);
        assert(cumulative.find("2026-11-24,1,0,4,4,4,4,,,4,32.0,")!=std::string::npos);
        assert(disk[root+"ShowSummary.csv.legacy"]==legacySummary);
        assert(disk[root+"ShowSummaryBuckets.csv.legacy"]==legacyBuckets);
        assert(messages.back().first==MQTT_PUB_SUMMARY);
        assert(summaryCell(messages.back().second,7)=="25");
        assert(summaryCell(messages.back().second,9)==(minutes?total:""));
    }
    auto previous=disk["/CC/2026/ShowSummaryBuckets.csv"];
    failWrite="/CC/2026/ShowSummaryBuckets.csv.pending";assert(!writeOfficialSummaries());
    assert(disk["/CC/2026/ShowSummaryBuckets.csv"]==previous);failWrite="";
    // Foreground stall skips the reset minute; first post-deadline vehicle
    // must be retained after the reset, not zeroed by the delayed scheduler.
    rtc.current=DateTime(2026,11,27,16,58);configure(false);
    flagDailyShowStartReset=false;showResetDate=0;totalDailyCars=99;persistCountState();
    rtc.current=DateTime(2026,11,27,17,1);vehicle();
    assert(totalDailyCars==1 && flagDailyShowStartReset);
    serviceShowSchedule();assert(totalDailyCars==1);
    reboot();assert(restoreCountState());assert(totalDailyCars==1 && !resetCountsForShow());
    // Resume existing correction scenario at 22:00.
    rtc.current=DateTime(2026,11,27,22);
    nativeJournalEnabled=true;assert(nativeJournal.open(true));
    // Fresh manual correction is applied once, never replayed after another vehicle.
    handleOperatingCommand("msb/traffic/TestCounter/Config/countCorrection","20261127220000,daily,20");
    assert(totalDailyCars==20);vehicle();
    handleOperatingCommand("msb/traffic/TestCounter/Config/countCorrection","20261127220000,daily,20");
    assert(totalDailyCars==21);
    auto seasonBefore=totalShowCars;
    auto hourlyBefore=officialDailyPassages();
    rtc.current=DateTime(2026,11,27,22,0,1);
    const char* add="20261127220001,dailyAdd,1";
    handleOperatingCommand("msb/traffic/TestCounter/Config/countCorrection",add);
    assert(totalDailyCars==22 && totalShowCars==seasonBefore && officialDailyPassages()==hourlyBefore);
    vehicle();
    handleOperatingCommand("msb/traffic/TestCounter/Config/countCorrection",add);
    assert(totalDailyCars==23);
    std::cout<<"PASS: actual operating service, HA offsets, SD fallback, seven-car reboot, normal/15/30 extensions, volunteers, summary retries, replay protection\n";
}
