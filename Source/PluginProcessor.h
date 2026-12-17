// Barometer XL — plugin processor. Owns the engine (4 tape voices + delay bus) and the controller, which runs on
// the audio thread between engine chunks (split on the host's 24-PPQN ticks), so it plays with the window closed.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "dsp/TapeVoice.h"
#include "dsp/DelayEngine.h"
#include "ctl/Controller.h"
#include "GridLink.h"
#include "State.h"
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
    C_SEND, C_MON,     // send level (voice, a) / monitor (a = on, b = level)
    C_DLY_DIV_UNUSED, C_DLY_FB, C_DLY_ENGINE_UNUSED, C_DLY_OTIS_RATE_UNUSED,
    C_MODE,            // a = 0 TAPE, 1 STOCH
    C_PG,              // a = cell, b = down
    C_ARM, C_PRESSURE, /* a = 0..4 */
    C_CK_KEY,          // a = key char code, b = down
    C_CK_NOTE,         /* a = 0..7 */
    // delay bus (voice field = side h where it matters)
    C_DLY_DIV,         // h, a = division index
    C_DLY_LINK, C_DLY_FBJ /* h, a = held */, C_DLY_FLT /* a = −1..1 */, C_DLY_CLR /* a = L, b = R */, C_DLY_GLIDE /* a */,
    C_DLY_FREE /* a */, C_DLY_FT /* h, a = seconds */, C_SNAP_DOWN /* a = slot */, C_SNAP_UP /* a */, C_DLY_GREC, C_DLY_GPLAY,
    C_OT_SPEED /* a = semitones (free) */, C_OT_SEMI /* a */, C_OT_NOTE /* a = 0..11 */, C_OT_FLIP, C_OT_MUL /* a = factor */,
    C_OT_LOCK /* a */, C_OT_SLEW /* a */, C_OT_LEARN, C_OT_MAP /* a = ch*128+cc */,
    C_GRID_KEY,        /* a = x, b = y, voice = down */
    C_CLR_NOW, C_DLY_GREC_RAW,
    C_TAPE_LOADED      /* voice: its tape was filled from the saved set */,
    C_TRIG             /* voice 0–3 or 4 = delay; a = field (0 on, 1 dir, 2 ch), b = value */,
    C_SETLOOP_SNAP     /* as C_SETLOOP; CLOCK snaps both points to 1/4 steps (Shift+drag) */,
    C_LANE_ON          /* voice: a = 1 on / 0 off (bypassed) */,
    C_OCT              /* voice: a = octave −2…+2 */,
    C_EX               /* voice: a = 1 CLOCK keys / 0 TAPE keys, b = key index: switch it off/on (Shift+click) */,
    C_PAN              /* voice: a = PAN fader −1…+1 */ };

// what the UI shows (copied out of the controller once per block)
struct UiVoice {
    bool playing, rec, envOn, thrArmed, micro, stut, gRec, gPlay, gQuant, armed, seqActive; int recArm, div, bpos, gN, gLenT, pressure, seqCell, seqStep; double gLen;
    double home[2], phase2[2], rate2[2], engLoop[2]; int loopBars, homeBars, seqI, seqN; bool seqPending; char queued[16], ckQueued[16]; uint32_t ovVersion;
    int ckNv, ckHalf, ckGlide, ckQi, ckPair; bool ckDot, ckTri, ckPitch, ckShuffle, ckRoll, ckFreeze, ckCombo; double ckPv[2]; uint32_t ckFlash[bxl::NUM_CK]; bool ckHeld[bxl::NUM_CK];
    double hr[2], loopS, loopE, phase, tapePk, out, env; double params[bxl::NUM_PARAMS]; uint32_t flash[bxl::NUM_COMMANDS];
    bxl::TrigSeq trig; bool on; double beat; int oct; uint32_t exTape, exClock; double panPos; bool gDub; double tapeLen, qgrid;
};
struct UiState { bxl::TrigSeq dtrig; uint8_t leds[128]; bool dlyPage; bool gridOn; bxl::DlyState dly; int dlySnapHeld; UiVoice v[bxl::NV]; bool quant, hostPlaying, monOn; int mode; double bpm, ppq; int tick; float inPk, outPk; float pgLvl[64], pgFlash[64]; bool pgLatched[64]; };

class BarometerProcessor : public juce::AudioProcessor, private juce::Timer, private juce::MidiInputCallback {
public:
    BarometerProcessor();
    ~BarometerProcessor() override;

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
    UiState readUi();                            // from the UI thread (resets the meter peaks)
    UiState peekUi();
    juce::String cellsJson();
    double headPos(int v, int h) const { return voices[v] ? voices[v]->headPos(h) : 0; }   // tests
    double lockedPosDbg(int v, int h) const { return ctl ? ctl->lockedPosPub(v, h) : 0; }   // tests
    // waveform overview for the UI: 2048 bins per head (max of 4), 16-bit, base64; empty if unchanged since `ver`
    juce::String overviewB64(int v, uint32_t& ver);                    // the playground's step names per cell (fixed per session)
    static constexpr int kStateVersion = bxlstate::kVersion;

private:
    static constexpr int NVX = bxl::NV;
    double sr = 48000; int maxBlock = 512;
    std::unique_ptr<bxl::TapeVoice> voices[NVX];
    std::unique_ptr<bxl::DelayEngine> delay;
    std::unique_ptr<bxl::Controller> ctl;
    float sendG[NVX] = {}; double monLvl = 0.8; bool monOn = true; float monG = 0.8f;
    long long sampleClock = 0; int lastTick = INT32_MIN;
    juce::AudioBuffer<float> inBuf, vbuf, sendBuf, dlyOut;
    juce::AbstractFifo fifo{ 1024 }; std::array<Cmd, 1024> cmds;
    juce::SpinLock uiLock; UiState ui{}; double voiceOut[NVX] = {}; float inPk = 0, outPk = 0;
    void apply(const Cmd& c);
    // state save / load: captured and applied on the audio thread
    std::atomic<bool> saveReq{ false }, saveReady{ false }; juce::var savedState;
    juce::SpinLock loadLock; juce::var pendingLoad; std::atomic<bool> hasPendingLoad{ false };
    std::atomic<int> blocksSeen{ 0 };
    // tapes saved with the set (24-bit FLAC, only the written part); decoded off the audio thread, kept until the engine exists
    struct PendingTape { juce::AudioBuffer<float> audio, tail; double sr = 0; };
    std::array<std::unique_ptr<PendingTape>, bxl::NV> pendingTapes;
    std::array<int, bxl::NV> offSmp{};                   // samples since a lane was switched off
    void applyPendingTapes();
public:
    const std::vector<float>* tapeData(int v, int h) { return voices[v] ? &voices[v]->tape(h) : nullptr; }   // tests
private:
    // MIDI CC from any of the Mac's MIDI inputs (as in the browser version) → lock-free queue → audio thread
    void timerCallback() override;                 // (message thread) open newly connected MIDI inputs
public:
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage&) override;
private:
    std::vector<std::unique_ptr<juce::MidiInput>> midiIns; juce::StringArray midiOpen;
    // the Otis MIDI fader mapping is kept between sessions (the browser used localStorage)
    std::unique_ptr<juce::PropertiesFile> settings; int savedMap = -2;
    std::unique_ptr<GridLink> grid;
    // the MIDI input the command sequencers listen to (device name; empty = every input)
    juce::SpinLock trigInLock; juce::String trigIn; bool trigInSet = false;
public:
    bool audioRan() const { return blocksSeen.load() > 0; }
    // ── host parameters: each lane's sliders, automatable in the DAW (Ableton: Configure) ──
    static constexpr int NHP = 11;                       // LEVEL, REC LEVEL, OVERDUB, FILTER, PAN, QUALITY, RATE SLEW, FADE, ENV THR, ENV ATK, ENV REL
    std::array<std::array<juce::AudioParameterFloat*, NHP>, bxl::NV> hostP{};
    std::array<std::array<float, NHP>, bxl::NV> lastHost{};      // audio thread: last value applied from the host
    std::array<std::array<double, NHP>, bxl::NV> gestEnd{};      // message thread: when a slider gesture from the UI ends (ms)
    void setFromUi(int v, int hp, double value);         // a slider moved in the plugin UI → the host parameter (with a touch gesture)
    // 5 more per lane + 1 global, so the total passes 64 and Ableton opens an empty panel (Configure picks what you touch)
    enum { X_OCT, X_SEND, X_LS, X_LE, X_MOVE, NX };
    std::array<std::array<juce::RangedAudioParameter*, NX>, bxl::NV> hostX{};
    std::array<std::array<float, NX>, bxl::NV> lastX{};
    std::array<std::array<std::atomic<float>, NX>, bxl::NV> echoX;   // value the UI just set (already applied by its own command): skip it once
    std::array<std::array<double, NX>, bxl::NV> gestEndX{};
    juce::AudioParameterFloat* hostFb = nullptr; float lastFb = 0; std::atomic<float> echoFb{ -1 }; double gestEndFb = 0;
    void setExtraFromUi(int v, int x, double value, bool echo);   // OCT / send: the host drives; loop: the command drives, the host follows
    void setFbFromUi(double value);
    void uiSetLoop(int v, double s, double e);          // a bracket drag in the plugin: the command (exact, G·REC) + Loop Start/End follow, Move to centre
    void touch(juce::RangedAudioParameter* p, double& gestEnd, float norm);
    void endUiGestures();                                // called by the editor timer
    static int hostIndexOfParam(int pid);                // PARAMS index → host slot (-1: not a host parameter)
    int editorH = 0;                                     // last height the UI asked for (not saved)
    int lanesOn() { const auto u = peekUi(); int n = 0; for (const auto& v : u.v) n += v.on ? 1 : 0; return std::max(1, n); }
    void setTrigInput(const juce::String& name) { const juce::SpinLock::ScopedLockType lk(trigInLock); trigIn = name; trigInSet = true; }
    juce::String getTrigInput() { const juce::SpinLock::ScopedLockType lk(trigInLock); return trigIn; }
    juce::StringArray midiInputNames() const { juce::StringArray a; for (const auto& d : juce::MidiInput::getAvailableDevices()) a.add(d.name); return a; }
private:
    juce::AbstractFifo ccFifo{ 256 }; std::array<std::array<int, 3>, 256> ccs;
    void publish(double bpm, double ppq);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BarometerProcessor)
};
