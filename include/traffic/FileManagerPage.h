#pragma once
// Shared embedded UI: remains accessible when SD is offline.
static const char fileManagerPage[] PROGMEM = R"CCPAGE(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Counter File Manager</title>
<link rel="stylesheet" href="/counter-theme.css"><style>
*{box-sizing:border-box}body{margin:0;background:#f3f4f8;color:#202a36;font:17px Arial,sans-serif}header{background:var(--accent,#475569);color:white;padding:22px max(20px,calc((100% - 1080px)/2))}h1{font-size:30px;margin:0 0 10px}main{max-width:1120px;margin:auto;padding:20px}section{background:white;padding:20px;margin:0 0 18px;border-radius:10px}h2{font-size:22px;margin:0 0 14px}button,a.button{background:var(--accent,#475569);color:white;border:0;border-radius:5px;padding:11px 15px;cursor:pointer;font:inherit;text-decoration:none;display:inline-block}button.danger{background:#af2727}input{padding:10px;border:1px solid #aab0b7;border-radius:5px;font:inherit;max-width:100%}.row{display:flex;gap:10px;flex-wrap:wrap;align-items:center;margin:10px 0}.status{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:10px}.metric{padding:12px;background:#eef1f6;border-radius:6px;overflow-wrap:anywhere}.metric strong{display:block;margin-top:7px}.bad{background:#ffe5df}.good{background:#e3f3e7}pre{white-space:pre;overflow:auto;text-align:left;background:#f5f6f8;padding:14px;font-size:14px}small,.note{color:#536173;line-height:1.5}.message{padding:12px;background:#fff2cb;white-space:pre-wrap}summary{cursor:pointer;font-weight:bold;padding:8px}code{overflow-wrap:anywhere}label{display:inline-block}#directory{flex:1;min-width:150px}
</style></head><body><header><h1 id="title">Counter File Manager</h1><div id="identity">Connecting…</div></header><main>
<section><h2>Storage and recovery</h2><div class="status" id="health">Loading device status…</div><p class="note">After a clean day, the counter releases old flash records overnight and keeps a reboot checkpoint. If an SD write fails, inspect the card and the Home Assistant storage warning. Flash space for offline counting is limited.</p><div id="archives" class="note"></div><div class="row"><a class="button" href="/showSummary.html">View daily show reports</a><a class="button" href="/showSummaryBuckets.html">View hourly show buckets</a><a class="button" href="/ShowSummary.csv">Download show summary CSV</a><a class="button" href="/ShowSummaryBuckets.csv">Download hourly show buckets</a><button onclick="refresh()">Refresh status and files</button></div></section>
<div id="message" role="status" class="message" hidden></div>
<section><h2>Time and synchronization</h2>
<div class="status" id="clocks">Checking clocks…</div>
<p class="note">Wisconsin local time. The RTC dates vehicle records and resets. Positive RTC offset means the recording clock is ahead of NTP. Corrections wait for quiet daytime minutes. RTC adjustments shown are since boot.</p>
<details><summary>Time servers</summary>
<form class="row" id="timeForm" onsubmit="saveTime(event)">
<label>Park <input id="primary" maxlength="95" required></label>
<label>Backup <input id="backup" maxlength="95" required></label>
<button id="applyTime" type="submit">Apply without reboot</button></form>
<p id="timeResult" role="status"></p></details></section>
<section><h2>Files</h2><div class="row"><button onclick="navigate(season)">Current season</button><button onclick="navigate('/')">SD root / settings</button><button onclick="navigate(season+'/TrafficJournal')">Journal archive</button></div><div class="row"><label for="directory">Directory</label><input id="directory" placeholder="Active season folder"><button onclick="navigate(document.getElementById('directory').value)">Open</button></div><p class="note">Season folders contain counts, traffic logs and summaries. SD root contains device settings and older files. Recovery snapshots and journal archives are system-managed; preserve them.</p><pre id="files">Loading…</pre></section>
<section><h2>Download a file</h2><div class="row"><label for="filename">File name</label><input id="filename" placeholder="EnterLog.csv"><button onclick="downloadFile()">Download</button></div><small>Downloads use the directory shown above. Open folders by entering their path.</small></section>
<section><details><summary>Maintenance: upload, rename or delete</summary><p class="note">Back up before cleanup. Do not delete active counts, settings, recovery files or journal archives to clear a warning. Obsolete ClosedCounts snapshots can be deleted after backup confirmation once a newer current-day checkpoint is verified. Journal records may be deleted only after retirement from both live flash banks, for a prior day and after backup confirmation. Active checkpoints remain protected.</p><div class="row"><input type="file" id="upload"><button onclick="uploadFile('/upload')">Upload here</button><button onclick="uploadFile('/uploadToData')">Upload supporting page to /data</button></div><div class="row"><input id="oldname" placeholder="Old file name"><input id="newname" placeholder="New file name"><button onclick="renameFile()">Rename</button></div><div class="row"><button class="danger" onclick="deleteFile()">Delete named download file</button></div></details></section>
</main><script>
let season='',busy=false;
function message(text){const el=document.getElementById('message');el.textContent=text;el.hidden=!text;}
async function get(url,options){const r=await fetch(url,options);const t=await r.text();if(!r.ok)throw Error(t||r.statusText);return t;}
function metric(label,value,ok){const box=document.createElement('div');box.className='metric'+(ok===undefined?'':ok?' good':' bad');box.textContent=label;const v=document.createElement('strong');v.textContent=value;box.appendChild(v);return box;}
function archiveMetric(state, reason) {
    // These states describe scheduled or ongoing work. Only OK confirms completion.
    const label = 'Journal maintenance';
    if (state === 'IDLE') return metric(label, 'Idle', true);
    if (state === 'WAITING_FOR_DAY_CLOSE') return metric(label, 'Waiting for day close');
    if (state === 'SD_RECOVERY_REQUIRED' && reason === 'PREBOOT_PASSAGE_UNCONFIRMED')
        return metric(label, 'Pre-reboot passage unverified · flash records held', false);
    if (state === 'SD_RECOVERY_REQUIRED') return metric(label, reason || 'Inspect SD — records held', false);
    if (state === 'CHECKING_PREBOOT_HISTORY') return metric(label, 'Checking pre-reboot records');
    if (state === 'RELEASING_CLOSED_DAY') return metric(label, 'Freeing closed-day flash');
    if (state === 'SAVING_RECOVERY') return metric(label, 'Saving recovery records');
    if (state === 'RECOVERY_SAVED_NEEDS_REVIEW') return metric(label, 'Recovery saved — inspect SD', false);
    if (state === 'DEFERRED_UNTIL_MIDNIGHT') return metric(label, 'Scheduled for midnight');
    if (state === 'NOT_ATTEMPTED') return metric(label, 'Awaiting first check');
    if (state === 'ARCHIVING_BEFORE_SHOW') return metric(label, 'Archiving before show');
    if (state === 'VERIFYING_ARCHIVE') return metric(label, 'Verifying archive');
    return metric(label, state, state === 'OK');
}
let timeLoaded=false;
async function readTime(){
    const grid=document.getElementById('clocks');
    try{
        const s=JSON.parse(await get('/timeStatus'));
        if(!timeLoaded){
            for(const key of ['primary','backup'])document.getElementById(key).value=s[key];
            timeLoaded=true;
        }
        const delta=s.correctionMs;
        grid.replaceChildren(
            metric('Recording clock',s.rtcHealth,s.rtcHealth==='Aligned'),
            metric('RTC offset',s.rtcOffsetMs==null?'Unavailable':s.rtcOffsetMs+' ± '+s.rtcUncertaintyMs+' ms'),
            metric('RTC last adjusted',s.rtcLastSync),
            metric('RTC correction',s.rtcCorrectionMs==null?'None':s.rtcCorrectionMs+' ms'),
            metric('System source',s.source),metric('Active NTP server',s.active),
            metric('Last sync',s.lastSync+(s.lastServer?' · '+s.lastServer:'')),
            metric('System correction',delta===null?'Unavailable':(delta>0?'+':'')+delta+' ms'),
            metric('RTC sample',s.rtc+' · '+s.rtcAgeSec+' s ago',s.rtc!=='Unavailable' && s.rtcAgeSec<15),
            metric('System time',s.system),
            metric('System sync',s.health,s.source==='NTP'),
            metric('Time settings',s.pending?'Applying':s.saved?'Saved':'Volatile',s.saved));
    }catch(e){grid.textContent='Time status unavailable. Retrying…';}
}
async function saveTime(e){
    e.preventDefault();
    const button=document.getElementById('applyTime'),result=document.getElementById('timeResult');
    button.disabled=true;
    try{
        const body=new URLSearchParams();
        for(const key of ['primary','backup'])body.set(key,document.getElementById(key).value.trim());
        result.textContent=await get('/timeSettings',{method:'POST',headers:{'X-Park-Time':'1'},body});
        await readTime();
    }catch(err){result.textContent=err.message;}
    finally{button.disabled=false;}
}
readTime();
setInterval(readTime,5000);
async function status() {
    const s = JSON.parse(await get('/storageStatus'));
    const gate = s.device === 'espGateCounter';
    season = s.seasonFolder;
    document.title = (gate ? 'Gate' : 'Car') + ' Counter File Manager';
    document.getElementById('title').textContent = document.title;
    document.getElementById('identity').textContent = s.device + ' · ' + s.firmware;
    document.getElementById('archives').textContent = 'Season: ' + season + ' · SD recovery records: ' + season + '/TrafficJournal · SD files are not automatically deleted.';
    const grid = document.getElementById('health');
    grid.replaceChildren(
        metric('SD', s.sdAvailable ? 'Available' : 'OFFLINE', s.sdAvailable),
        metric('Count recovery', s.countsReady ? 'Ready' : 'PENDING', s.countsReady),
        metric('Flash journal', s.journalHealth, s.journalHealth === 'OK'),
        archiveMetric(s.journalArchive, s.sdRecoveryReason),
        metric('Free journal records', s.journalFreeRecords, s.journalFreeRecords > 0),
        metric('Beam capture', s.beamCaptureHealth, s.beamCaptureHealth === 'OK'),
        metric('Capture drops', s.beamCaptureDropped, s.beamCaptureDropped === 0),
        metric(gate ? 'Daily exits' : 'Daily entries', s.daily),
        metric(gate ? 'Season exits' : 'Show total', s.show)
    );
    if (!gate && s.passageDebugSaveFailures !== undefined) {
        grid.appendChild(metric('Passage debug save failures since boot', s.passageDebugSaveFailures, s.passageDebugSaveFailures === 0));
    }
    return s;
}
async function list(){document.getElementById('files').textContent=await get('/listFiles');}
async function navigate(dir){if(!dir)return;if(busy)return;busy=true;try{await get('/changeDirectory?dir='+encodeURIComponent(dir));document.getElementById('directory').value=dir;await list();message('');}catch(e){message(e.message);}finally{busy=false;}}
async function refresh(){try{await status();await list();message('');}catch(e){message(e.message);}}
function downloadFile(){const name=document.getElementById('filename').value.trim();if(name)window.location.href='/download?filename='+encodeURIComponent(name);else message('Enter a file name first.');}
async function deleteFile(){const name=document.getElementById('filename').value.trim();if(!name||!confirm('Permanently delete '+name+' from the displayed directory?'))return;const snapshot=/^(ClosedCounts-\d{8}|\d{10})\.bin$/.test(name);if(snapshot&&!confirm('Confirm you have downloaded/backed up '+name+'. The device will refuse deletion if it is current, undated or still needed for recovery or flash reuse.'))return;try{message(await get('/delete?filename='+encodeURIComponent(name)+(snapshot?'&backup=confirmed':'')));await list();}catch(e){message(e.message);}}
async function renameFile(){const a=document.getElementById('oldname').value.trim(),b=document.getElementById('newname').value.trim();if(!a||!b)return;try{message(await get('/rename?old='+encodeURIComponent(a)+'&new='+encodeURIComponent(b)));await list();}catch(e){message(e.message);}}
async function uploadFile(url){const f=document.getElementById('upload').files[0];if(!f)return;const form=new FormData();form.append('file',f);try{message(await get(url,{method:'POST',body:form}));await list();}catch(e){message(e.message);}}
async function start(){try{const s=await status();document.getElementById('directory').value=s.currentDirectory||season;await list();}catch(e){message(e.message);}setInterval(()=>status().catch(e=>message(e.message)),10000);}
start();
</script></body></html>
)CCPAGE";
