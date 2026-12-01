// Barometer XL — plugin processor. Owns the engine (4 tape voices + delay bus) and, from session 2 on, the
// controller (STOCH / CLOCK / gestures / grid), so the plugin keeps playing with its window closed.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/TapeVoice.h"
#include "dsp/DelayEngine.h"
#include <atomic>
#include <memory>

// UI → audio thread command (lock-free FIFO)
struct Cmd { int voice = 0; int type = 0; double a = 0, b = 0; };
enum CmdType { C_PLAY = 1, C_REC, C_CLEAR, C_RATE, C_SEND, C_LOOP, C_DLY_TIME, C_DLY_FB, C_DLY_ENGINE, C_DLY_OTIS_RATE, C_MON };

class BarometerProcessor : public juce::AudioProcessor {
public:
    BarometerProcessor();
    ~BarometerProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Barometer XL"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    void push(const Cmd& c);                     // from the UI thread

    // status for the UI (written on the audio thread)
    std::atomic<double> hostBpm{ 0 }, hostPpq{ 0 }; std::atomic<bool> hostPlaying{ false };
    std::atomic<float> inPeak{ 0 }, outPeak{ 0 };   // max since the UI last read them (UI resets to 0)
    std::atomic<bool> monitorOn{ true };
    struct VoiceUi { std::atomic<float> phase{ 0 }, loopE{ 8 }, tape{ 0 }, recRamp{ 0 }, out{ 0 }; std::atomic<bool> playing{ false }, rec{ false }; };
    VoiceUi vui[4];
    static constexpr int kStateVersion = 1;

private:
    static constexpr int NV = 4;
    double sr = 48000; int maxBlock = 512;
    std::unique_ptr<bxl::TapeVoice> voices[NV];
    std::unique_ptr<bxl::DelayEngine> delay;
    bool playing[NV] = {}, recording[NV] = {}; double sends[NV] = {}; double monLvl = 0.8; bool monOn = true; float monG = 0.8f;
    juce::AudioBuffer<float> inBuf, vbuf, sendBuf, dlyOut;
    juce::AbstractFifo fifo{ 512 }; std::array<Cmd, 512> cmds;
    void apply(const Cmd& c);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BarometerProcessor)
};
