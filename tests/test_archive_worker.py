"""Run the production SD worker while a filesystem operation is held."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

class ArchiveWorkerTest(unittest.TestCase):
    def test_block_failure_and_context_change(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            (path/'freertos').mkdir()
            (path/'freertos/FreeRTOS.h').write_text(r"""
#pragma once
#include <thread>
#include <condition_variable>
#include <mutex>
#include <chrono>
#include <stdexcept>
#include <cassert>
struct Task {
    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    bool notified=false, finished=false;
} task;
using TaskHandle_t=Task*;
constexpr int pdTRUE=1, pdPASS=1, portMAX_DELAY=-1, tskIDLE_PRIORITY=0;
void ulTaskNotifyTake(int,int){
    std::unique_lock<std::mutex> lock(task.mutex);
    task.cv.wait(lock,[]{return task.notified || task.finished;});
    if (task.finished) throw std::runtime_error("host shutdown");
    task.notified=false;
}
void xTaskNotifyGive(TaskHandle_t t){
    std::lock_guard<std::mutex> lock(t->mutex);
    t->notified=true;t->cv.notify_one();
}
bool allowWorker=false;
int xTaskCreate(void(*start)(void*),const char*,int,void* context,int,TaskHandle_t* handle){
    if (!allowWorker) return 0;
    *handle=&task;
    task.thread=std::thread([=]{try { start(context); } catch(const std::runtime_error&) {}});
    return pdPASS;
}
""")
            (path/'freertos/task.h').write_text('#pragma once\n')
            (path/'test.cpp').write_text(r"""
#define main existing_archive_fixture
#include "sd_journal_archive_test.cpp"
#undef main
#include "traffic/DeferredJournalArchive.h"
struct HeldSD : Filesystem {
    std::mutex mutex;
    std::condition_variable cv;
    bool hold=true, entered=false;
    File open(const char* path,const char* mode){
        std::unique_lock<std::mutex> lock(mutex);
        entered=true;cv.notify_one();cv.wait(lock,[this]{return !hold;});
        return Filesystem::open(path,mode);
    }
};
int main(){
    HeldSD fs; DeferredJournalArchive<HeldSD> worker(fs);auto r=record();
    worker.configure(2026,"GC",0);
    assert(!worker.storeVerified(r) && !worker.busy() && !worker.pending());
    allowWorker=true;
    assert(!worker.storeVerified(r));
    {std::unique_lock<std::mutex> lock(fs.mutex);
     assert(fs.cv.wait_for(lock,std::chrono::seconds(2),[&]{return fs.entered;}));}
    // The foreground returns every time an actual archive file is held open.
    for(unsigned passage=0;passage<100;++passage)
        assert(!worker.storeVerified(r) && worker.pending() && worker.busy());
    worker.invalidate();
    {std::lock_guard<std::mutex> lock(fs.mutex);fs.hold=false;fs.cv.notify_one();}
    auto finish=[&]{
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        while(worker.busy()){assert(std::chrono::steady_clock::now()<deadline);std::this_thread::yield();}
    };
    finish();
    // Stale completion must not authorize a checkpoint or retirement.
    assert(!worker.storeVerified(r));finish();assert(worker.storeVerified(r));
    fs.failRead=true;assert(!worker.isVerified(r));finish();
    assert(!worker.isVerified(r) && !worker.pending());
    fs.failRead=false;assert(!worker.isVerified(r));finish();assert(worker.isVerified(r));
    // A different root must independently verify its own copy.
    assert(!worker.isVerified(r));finish();worker.configure(2026,"CC",0);
    assert(!worker.isVerified(r));finish();assert(!worker.isVerified(r) && !worker.pending());
    assert(fs.files.count("/GC/2026/TrafficJournal/0000000009.bin")==1);
    {std::lock_guard<std::mutex> lock(task.mutex);task.finished=true;task.cv.notify_one();}
    task.thread.join();
}
""")
            exe=path/'test'
            subprocess.run(['g++','-std=c++17','-pthread','-Wall','-Wextra','-Werror',
                            '-I'+str(path),'-I'+str(ROOT/'tests'),
                            '-I'+str(ROOT/'include'),str(path/'test.cpp'),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True,timeout=8)
