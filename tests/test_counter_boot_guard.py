"""Exercise the actual startup gate with two simulated application slots."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class CounterBootGuard(unittest.TestCase):
    def test_role_and_rollback(self):
        setup = (ROOT/'src/main.cpp').read_text().split('void setup() {', 1)[1]
        for action in ('initializeBeamCapture(', 'initializeProductionSession(', 'initializeTrafficJournal(', 'initSDCard('):
            self.assertLess(setup.index('counterBoot::allow('), setup.index(action))
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            for sdk in ('esp_ota_ops.h', 'esp_image_format.h', 'nvs.h'):
                (work/sdk).touch()
            src = work/'guard.cpp'
            src.write_text(r"""
#include <cassert>
#include <cstdint>
#include <string>
#include <cstring>
struct esp_partition_t {uint32_t address,size;};
using esp_partition_pos_t=esp_partition_t;
struct esp_image_metadata_t {uint32_t image_len;};
using nvs_handle_t=int;
enum {ESP_OK=0,ESP_ERR_NVS_NOT_FOUND=1,NVS_READWRITE,ESP_IMAGE_VERIFY_SILENT};
esp_partition_t app{0,8192};
std::string image;
uint8_t pin=0;
int reboot=0,selected=0;
bool broken=false,badRead=false,badCommit=false;
int esp_image_verify(int,const esp_partition_pos_t*,esp_image_metadata_t* m) {
    m->image_len=image.size();return broken;
}
int esp_partition_read(const esp_partition_t*,size_t pos,void* to,size_t len){
    assert(pos+len<=image.size());memcpy(to,image.data()+pos,len);return badRead;
}
int nvs_open(const char*,int,int* h){*h=1;return 0;}
int nvs_get_u8(int,const char*,uint8_t* out){*out=pin;return pin?0:1;}
int nvs_set_u8(int,const char*,uint8_t in){pin=in;return 0;}
int nvs_commit(int){return badCommit;}
void nvs_close(int){}
const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*){return &app;}
int esp_ota_set_boot_partition(const esp_partition_t*){++selected;return 0;}
void esp_restart(){++reboot;}
#include "traffic/CounterBootGuard.h"
int main(){
    using namespace counterBoot;
    const std::string car=std::string(1011,'x')+"msb/traffic/CarCounter/System/status"+char(0);
    const std::string gate=std::string(2037,'x')+"msb/traffic/GateCounter/System/status"+char(0);
    assert(!allow(Car));
    image=car+gate;assert(!allow(Gate));
    image=car;broken=true;assert(!allow(Car));broken=false;
    badRead=true;assert(!allow(Car));badRead=false;
    badCommit=true;assert(!allow(Car));badCommit=false;pin=0;
    assert(!selected && !reboot && allow(Car) && pin==Car);
    assert(!allow(Gate) && selected==1 && reboot==1);
    image=gate;assert(!allow(Gate) && selected==1);
    assert(allow(Car));
    pin=0;assert(!allow(Car) && pin==Gate && reboot==2);
    assert(allow(Gate));
    pin=255;assert(!allow(Car) && !allow(Gate) && reboot==2);
}
""")
            exe = work/'guard'
            subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-Os',
                            '-I'+tmp,'-I'+str(ROOT/'include'),str(src),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)
