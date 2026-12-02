// Barometer XL — monome grid via serialosc (OSC over UDP, message thread).
// serialosc lists devices on port 12002; we ask each grid to send its keys to our port with prefix /bxl, and send
// LED levels back as two 8×8 quadrant maps (only the quadrants that changed). Hot-plug: /serialosc/notify.
#pragma once
#include <juce_osc/juce_osc.h>
#include <functional>
#include <array>

class GridLink : private juce::OSCReceiver::Listener<juce::OSCReceiver::MessageLoopCallback>, private juce::Timer {
public:
    std::function<void(int x, int y, bool down)> onKey;          // → processor command queue
    std::function<void(uint8_t* leds)> getLeds;                   // ← controller LED frame (128 levels)
    std::atomic<bool> connected{ false };
    juce::String deviceId;

    GridLink() {
        for (int p = 13090; p < 13190 && myPort == 0; p++) if (rx.connect(p)) myPort = p;   // first free UDP port
        rx.addListener(this);
        tx.connect("127.0.0.1", 12002);
        query();
        startTimerHz(60);
    }
    ~GridLink() override { stopTimer(); allOff(); rx.removeListener(this); rx.disconnect(); }

private:
    juce::OSCReceiver rx; juce::OSCSender tx, dev; int myPort = 0, devPort = 0;
    std::array<int, 128> sent{}; int tick = 0;

    void query() {
        if (!myPort) return;
        tx.send("/serialosc/list", juce::String("127.0.0.1"), myPort);
        tx.send("/serialosc/notify", juce::String("127.0.0.1"), myPort);
    }
    void claim(const juce::String& id, int port) {
        deviceId = id; devPort = port;
        dev.disconnect(); dev.connect("127.0.0.1", port);
        dev.send("/sys/port", myPort);
        dev.send("/sys/host", juce::String("127.0.0.1"));
        dev.send("/sys/prefix", juce::String("/bxl"));
        sent.fill(-1); connected = true;
    }
    void oscMessageReceived(const juce::OSCMessage& m) override {
        const auto a = m.getAddressPattern().toString();
        if (a == "/serialosc/device" && m.size() >= 3) {                  // id, type ("monome 128" …), port
            if (m[0].isString() && m[2].isInt32() && (!connected || m[0].getString() == deviceId)) claim(m[0].getString(), m[2].getInt32());
        } else if (a == "/serialosc/add") { query(); }
        else if (a == "/serialosc/remove") { if (m.size() >= 1 && m[0].isString() && m[0].getString() == deviceId) { connected = false; devPort = 0; } query(); }
        else if (a == "/bxl/grid/key" && m.size() >= 3) {
            auto iv = [&](int i) { return m[i].isInt32() ? m[i].getInt32() : (int)m[i].getFloat32(); };
            if (onKey) onKey(iv(0), iv(1), iv(2) != 0);
        }
    }
    // LEDs at 60 Hz: send a quadrant (/grid/led/level/map x_off y_off + 64 levels) only when one of its keys changed
    void timerCallback() override {
        if (++tick % 120 == 0 && !connected) query();             // retry discovery every 2 s while no grid
        if (!connected || !getLeds) return;
        uint8_t L[128]; getLeds(L);
        for (int q = 0; q < 2; q++) {
            bool changed = false;
            for (int y = 0; y < 8 && !changed; y++) for (int x = 0; x < 8; x++) if (sent[(size_t)(y * 16 + q * 8 + x)] != L[y * 16 + q * 8 + x]) { changed = true; break; }
            if (!changed) continue;
            juce::OSCMessage msg("/bxl/grid/led/level/map", q * 8, 0);
            for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) { const int i = y * 16 + q * 8 + x; msg.addInt32(L[i] & 15); sent[(size_t)i] = L[i]; }
            dev.send(msg);
        }
    }
    void allOff() { if (connected) dev.send("/bxl/grid/led/level/all", 0); }
};
