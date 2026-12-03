"""Use a real socket pair to exercise backpressure and split MQTT packets."""
from pathlib import Path
import subprocess
import unittest
import tempfile

ROOT = Path(__file__).resolve().parents[1]

class MqttSocketTest(unittest.TestCase):
    def test_partial_receive_and_backpressure(self):
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)
            (path/'lwip').mkdir()
            (path/'lwip/sockets.h').write_text('#include <sys/socket.h>\n')
            (path/'WiFiClient.h').write_text(r"""
#pragma once
#include <stdint.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
struct WiFiClient {
    int descriptor=-1;
    int fd()const{return descriptor;}
    virtual size_t write(const uint8_t*,size_t)=0;
    virtual size_t write(uint8_t)=0;
    virtual int available(){int n=0;return ioctl(fd(),FIONREAD,&n)==0?n:0;}
    virtual int read(uint8_t* p,size_t n){return recv(fd(),p,n,MSG_DONTWAIT);}
    virtual int read(){uint8_t b;return read(&b,1)==1?b:-1;}
    virtual int peek(){uint8_t b;return recv(fd(),&b,1,MSG_DONTWAIT|MSG_PEEK)==1?b:-1;}
    virtual void stop(){if(descriptor>=0)close(descriptor);descriptor=-1;}
};
""")
            (path/'test.cpp').write_text(r"""
#include <cassert>
#include <cstring>
#include <vector>
#include "traffic/MqttSocket.h"
int main(){
    traffic::MqttSocket client;
    int pair[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,pair)==0);client.descriptor=pair[0];
    // Subscriber must not enter a packet parser while one body byte is missing.
    const uint8_t bytes[]={0x30,0x80,0x01};
    for(auto b:bytes){assert(send(pair[1],&b,1,0)==1);assert(client.available()==0);}
    uint8_t body[128]={};
    assert(send(pair[1],body,127,0)==127);assert(client.available()==0);
    assert(send(pair[1],body,1,0)==1);assert(client.available()==131 && client.peek()==0x30);
    uint8_t out[131];assert(client.read(out,5)==5 && client.available()==126);
    assert(client.read(out+5,126)==126 && !memcmp(out,bytes,3) && !memcmp(out+3,body,128));
    // An oversized message cannot hide the following keepalive response.
    client.setReceiveLimit(32);
    assert(send(pair[1],bytes,3,0)==3 && send(pair[1],body,128,0)==128);
    uint8_t pong[]={0xd0,0};assert(send(pair[1],pong,2,0)==2);
    assert(!client.available());assert(client.available()==2);
    assert(client.read()==0xd0 && client.read()==0 && !client.available());
    assert(client.write(pong,2)==2 && recv(pair[1],out,2,0)==2 && !memcmp(out,pong,2));
    // Fill the real TCP-like stream buffer. This call cannot enter a timed retry.
    std::vector<uint8_t> fill(4096);
    while(send(client.fd(),fill.data(),fill.size(),MSG_DONTWAIT)>0){}
    assert(client.write(fill.data(),fill.size())==0 && client.fd()==-1);
    close(pair[1]);
    assert(socketpair(AF_UNIX,SOCK_STREAM,0,pair)==0);client.descriptor=pair[0];
    const uint8_t malformed[]={0x30,0xff,0xff,0xff,0xff};assert(send(pair[1],malformed,5,0)==5);
    assert(client.available()==0 && client.fd()==-1);close(pair[1]);
}
""")
            exe=path/'test'
            subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-I'+str(path),
                            '-I'+str(ROOT/'include'),str(path/'test.cpp'),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True,timeout=5)
