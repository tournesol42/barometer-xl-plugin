// Barometer XL — plugin processor. Owns the engine (4 tape voices + delay bus) and the controller, which runs on
// the audio thread between engine chunks (split on the host's 24-PPQN ticks), so it plays with the window closed.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/TapeVoice.h"
#include "dsp/DelayEngine.h"
#include "ctl/Controller.h"
#include <atomic>
#include <memory>

// UI → audio thread command (lock-free FIFO)
struct Cmd { int voice = 0; int type = 0; double a = 0, b = 0; };
enum CmdType {
    C_ACTION = 1,      // a = command key (char code), b = 1 for key-up
    C_RATEKEY, C_PLAY_TOGGLE, C_REC_DOWN, C_REC_UP, C_CLR_DOWN, C_CLR_UP, C_ENV, C_GREC, C_GPLAY,
    C_DIV,             // a = ±1
    C_PARAM,           // a = param id, b = value (UI units)
    C_SETLOOP,         // a = start s, b = end s
    C_QUANT,           // a = 0/1
    C_SEND, C_MON,     // send level / monitor (a = on, b = level)
    C_DLY_TIME, C_DLY_FB, C_DLY_ENGINE, C_DLY_OTIS_RATE,
    C_MODE,            // a = 0 TAPE, 1 STOCH
    C_PG,              // a = cell, b = down
    C_ARM, C_PRESSURE, /* a = 0..4 */
    C_CK_KEY,          // a = key char code, b = down
    C_CK_NOTE          /* a = 0..7 */ };

// what the UI shows (copied out of the controller once per block)
struct UiVoice {
    bool playing, rec, envOn, thrArmed, micro, stut, gRec, gPlay, gQuant, armed, seqActive; int recArm, div, bpos, gN, gLenT, pressure, seqCell, seqStep; double gLen;
    int ckNv, ckHalf, ckGlide, ckQi, ckPair; bool ckDot, ckTri, ckPitch, ckShuffle, ckRoll, ckFreeze, ckCombo; double ckPv[2]; uint32_t ckFlash[bxl::NUM_CK]; bool ckHeld[bxl::NUM_CK];
    double hr[2], loopS, loopE, phase, tapePk, out, env; double params[bxl::NUM_PARAMS]; uint32_t flash[bxl::NUM_COMMANDS];
};
struct UiState { UiVoice v[bxl::NV]; bool quant, hostPlaying, monOn; int mode; double bpm, ppq; int tick; float inPk, outPk; float pgLvl[64], pgFlash[64]; bool pgLatched[64]; };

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
    UiState readUi();                            // from the UI thread
    juce::String cellsJson();
    double headPos(int v, int h) const { return voices[v] ? voices[v]->headPos(h) : 0; }   // tests                    // the playground's step names per cell (fixed per session)
    static constexpr int kStateVersion = 1;

private:
    static constexpr int NVX = bxl::NV;
    double sr = 48000; int maxBlock = 512;
    std::unique_ptr<bxl::TapeVoice> voices[NVX];
    std::unique_ptr<bxl::DelayEngine> delay;
    std::unique_ptr<bxl::Controller> ctl;
    double sends[NVX] = {}; double monLvl = 0.8; bool monOn = true; float monG = 0.8f;
    long long sampleClock = 0; int lastTick = INT32_MIN;
    juce::AudioBuffer<float> inBuf, vbuf, sendBuf, dlyOut;
    juce::AbstractFifo fifo{ 1024 }; std::array<Cmd, 1024> cmds;
    juce::SpinLock uiLock; UiState ui{}; double voiceOut[NVX] = {}; float inPk = 0, outPk = 0;
    void apply(const Cmd& c);
    void publish(double bpm, double ppq);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BarometerProcessor)
};
