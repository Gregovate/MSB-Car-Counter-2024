"""Exercise the same date lookup, integrity checks and hourly arithmetic as the web report."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class Occupancy(unittest.TestCase):
    def test_paired_archives_and_uncertainty(self):
        js = (ROOT/'include/traffic/OccupancyPage.h').read_text().split('<script>')[1].split('let output=[];')[0]
        harness = r'''
const assert=require('node:assert/strict');
const epoch=s=>Date.parse('2026-11-27T'+s+'Z')/1000;
let damaged=false,missing=false,wrongTotal=false;
const archive=[
    [7,20261126,0,0],[3,20261127,0,0],[1,20261127,epoch('17:00:00'),1],
    [1,20261127,epoch('17:08:00'),2],[8,20261127,epoch('21:00:00'),2],
    [3,20261128,0,0]
];
global.fetch=async url=>{
    const q=url.searchParams;
    if(!q.has('first'))return {ok:true,json:async()=>({device:'espCarCounter',floor:1,last:6})};
    const start=+q.get('first'),count=+q.get('count');
    const bytes=new Uint8Array(count*320);
    for(let i=0;i<count;i++){
        const b=bytes.subarray(i*320,(i+1)*320),v=new DataView(b.buffer,b.byteOffset,320);
        const put=(n,x)=>v.setUint32(n*4,x,true);
        const [kind,date,at,total]=archive[start+i-1];
        put(0,0x4d53424a);put(1,start+i);put(2,2);put(5,at);put(16,kind);
        put(19,kind===8?1260:total-1);put(20,0x4d534232);put(21,start+i);put(22,date);
        put(24,total);put(67,kind===8&&wrongTotal?3:total);put(74,1);
        put(75,hash(b.slice(80,300)));put(76,hash(b.slice(0,304)));put(77,0x434d4954);
        if(damaged)b[160]^=1;
    }
    return {ok:true,arrayBuffer:async()=>missing?bytes.slice(0,319).buffer:bytes.buffer};
};
(async()=>{
    const car=await readNight('car',20261127);
    assert.deepEqual(car.issues,[]);assert.equal(car.times.length,2);
    const gate={times:[epoch('17:13:00'),epoch('21:24:59')],lastHour:21,issues:[]};
    const rows=hourly('2026-11-27',car,gate);
    assert.deepEqual(rows[0].slice(2,8),[2,1,1,1,2,2]);
    assert.equal(rows[3][5],1);assert.equal(rows[4][5],0);
    gate.times=[epoch('17:00:00'),epoch('17:00:00'),epoch('17:15:00')];
    const negative=hourly('2026-11-27',car,gate)[0];
    assert.equal(negative[5],-1);assert.equal(negative[6],0);assert.equal(negative[7],1);
    assert.match(negative[8],/negative/);
    wrongTotal=true;assert.match((await readNight('car',20261127)).issues.join(','),/disagree/);
    damaged=true;await assert.rejects(readNight('car',20261127),/Invalid journal/);
    damaged=false;missing=true;await assert.rejects(readNight('car',20261127),/missing journal/);
})().catch(e=>{console.error(e);process.exitCode=1;});
'''
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/'occupancy.js'
            path.write_text(js+harness)
            subprocess.run(['node',str(path)],check=True)

    def test_nightly_balance_during_lull_reboot_and_resets(self):
        program = r'''
#include "traffic/DatedOccupancy.h"
#include <cassert>
int main(){
    traffic::EntranceReading reading;
    const uint32_t sunday = 20261129, stamp = 1795980432; // 19:27:12 local RTC
    int cars;
    assert(!reading.balance(sunday, 545, cars));
    assert(reading.accept("20261129,573,1795980432", sunday, stamp + 25));
    assert(reading.balance(sunday, 545, cars) && cars == 28);
    assert(reading.accept("20261129,573,1795980432", sunday, stamp + 25));
    // No entrance for 20 minutes. Gate continues to compute each exit.
    assert(reading.balance(sunday, 546, cars) && cars == 27);
    assert(reading.balance(sunday, 547, cars) && cars == 26);
    // After reboot, recover the same absolute count from the retained payload.
    char retained[48]; reading.encode(retained);
    traffic::EntranceReading restarted;
    assert(restarted.accept(retained, sunday, stamp + 1200));
    assert(restarted.balance(sunday, 547, cars) && cars == 26);
    assert(!restarted.accept("20261129,572,1795980431", sunday, stamp + 1200));
    assert(!restarted.accept("20261129,4294967296,1795980432", sunday, stamp));
    assert(!restarted.balance(20261130, 0, cars));
    assert(!restarted.accept(retained, 20261130, stamp + 86400));
    assert(restarted.accept("20261130,0,1795996800", 20261130, 1795996800));
    assert(restarted.balance(20261130, 0, cars) && cars == 0);
    assert(restarted.accept("20261130,5,1796029200", 20261130, 1796029200));
    assert(restarted.accept("20261130,0,1796057940", 20261130, 1796057940));
    assert(restarted.accept("20261130,3,1796058360", 20261130, 1796058360));
    // Gate resets its own daytime exits later, preserving those three entries.
    assert(restarted.balance(20261130, 0, cars) && cars == 3);
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/'live.cpp'
            path.write_text(program)
            exe = Path(tmp)/'live'
            subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-I'+str(ROOT/'include'),str(path),'-o',str(exe)],check=True)
            subprocess.run([exe],check=True)
