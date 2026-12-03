#pragma once
#include <WiFiClient.h>
#include <lwip/sockets.h>

namespace traffic {
// This is the single existing PubSubClient connection. A congested socket must
// not hold the detector in the Arduino WiFiClient write retry loop.
class MqttSocket : public WiFiClient {
    uint8_t header[5]{};
    size_t headerSize = 0, headerRead = 0;
    uint32_t bodyLeft = 0;
    bool lengthKnown = false, exposed = false;
    size_t receiveLimit = 256;

    void resetFrame() {
        headerSize = headerRead = bodyLeft = 0;
        lengthKnown = exposed = false;
    }
public:
    void setReceiveLimit(size_t bytes) { receiveLimit = bytes; }

    size_t write(const uint8_t* bytes, size_t length) override {
        if (!length || fd() < 0) return 0;
        const int sent = send(fd(), bytes, length, MSG_DONTWAIT);
        if (sent >= 0 && static_cast<size_t>(sent) == length) return length;
        // A partial MQTT packet cannot be followed by another on this stream.
        // The normal reconnect path republishes the latest absolute totals.
        stop();
        return 0;
    }
    size_t write(uint8_t byte) override { return write(&byte, 1); }

    int available() override {
        if (exposed) return headerSize - headerRead + bodyLeft;
        // PubSubClient waits up to its socket timeout for each missing byte
        // once a packet starts. Expose the frame only when all bytes are here.
        while (!lengthKnown && WiFiClient::available() > 0) {
            uint8_t byte;
            if (WiFiClient::read(&byte, 1) != 1) return 0;
            header[headerSize++] = byte;
            if (headerSize == 1) continue;
            bodyLeft |= uint32_t(byte & 0x7f) << (7 * (headerSize - 2));
            lengthKnown = !(byte & 0x80);
            if (headerSize == sizeof(header) && !lengthKnown) { stop(); return 0; }
        }
        if (!lengthKnown) return 0;
        const int ready = WiFiClient::available();
        if (!lengthKnown || ready < 0) return 0; // The underlying socket can close on error.
        if (bodyLeft + headerSize > receiveLimit) discarding = true;
        if (discarding) {
            // PubSubClient without a Stream ignores oversized packets. Consume
            // bounded chunks even when the complete packet exceeds the TCP window.
            uint8_t discard[128];
            const size_t wanted = bodyLeft < sizeof(discard) ? bodyLeft : sizeof(discard);
            if (ready && wanted) {
                const int n = WiFiClient::read(discard, ready < int(wanted) ? size_t(ready) : wanted);
                if (n > 0) bodyLeft -= n;
            }
        } else if (static_cast<uint32_t>(ready) >= bodyLeft) {
            exposed = true;
            return headerSize + bodyLeft;
        }
        if (discarding && !bodyLeft) { discarding = false; resetFrame(); }
        return 0;
    }
    int read(uint8_t* bytes, size_t length) override {
        if (!length || (!exposed && !available())) return -1;
        size_t n = 0;
        while (n < length && headerRead < headerSize) bytes[n++] = header[headerRead++];
        const size_t wanted = bodyLeft < length - n ? bodyLeft : length - n;
        if (wanted) {
            const int got = WiFiClient::read(bytes + n, wanted);
            if (got <= 0) { stop(); return n ? int(n) : -1; }
            n += got; bodyLeft -= got;
        }
        if (headerRead == headerSize && !bodyLeft) resetFrame();
        return n;
    }
    int read() override {
        uint8_t byte;
        return read(&byte, 1) == 1 ? byte : -1;
    }
    int peek() override {
        if (!exposed && !available()) return -1;
        return headerRead < headerSize ? header[headerRead] : WiFiClient::peek();
    }
    void stop() override {
        discarding = false;
        resetFrame();
        WiFiClient::stop();
    }
private:
    bool discarding = false;
};
}
