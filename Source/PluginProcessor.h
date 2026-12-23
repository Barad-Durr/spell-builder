#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include "SpellSynth.h"

// Spell Builder: an instrument. Choose a side, LIGHT or DARK, SPELL or ULTIMATE, press CAST, get three sounds (SHORT, MEDIUM, LONG).
class SpellProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    SpellProcessor();
    ~SpellProcessor() override;

    // ---- AudioProcessor
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Spell Builder"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // ---- what the user picks
    int getSchool() const { return school; }
    int getPower() const { return power; }          // 0 = spell, 1 = ultimate
    float getWeight() const { return weight; }
    float getCharacter() const { return character; }
    void setSchool(int s);
    void setPower(int p);
    void setWeight(float w) { weight = juce::jlimit(0.0f, 1.0f, w); }
    void setCharacter(float c) { character = juce::jlimit(0.0f, 1.0f, c); }
    void knobsChanged(); // re-make the three sounds with the same seeds (called when a knob is let go)

    // ---- the three result slots
    struct SlotView { std::shared_ptr<const sb::SpellSound> snd; sb::SpellRequest req; bool busy = false; };
    SlotView getSlot(int k) const;
    void cast();                  // three brand new sounds
    void reroll(int k);           // a new sound in one slot only
    void play(int k);             // listen to a slot (stops what was playing)
    void stop();
    int  playingWhat() const { return playingId.load(); } // 0..2 slot, 10 combo, -1 nothing
    double playPosition() const;  // 0..1 of the sound now playing
    bool anyBusy() const;
    int  getVersion() const { return version.load(); }

    // ---- COMBO: four layers placed in time
    static constexpr int kLanes = 4;
    struct Lane { std::shared_ptr<const sb::SpellSound> snd; sb::SpellRequest req; bool used = false; double offset = 0.0; float volDb = 0.0f; bool mute = false, solo = false; bool busy = false; };
    Lane getLane(int i) const;
    int  addToCombo(int slot);    // returns the layer it went to, or -1 when all four are full
    void removeLane(int i);
    void clearCombo();
    static constexpr double kMaxOffset = 56.0;
    void setLaneOffset(int i, double sec);
    void setLaneVol(int i, float db);
    void setLaneMute(int i, bool m);
    void setLaneSolo(int i, bool s);
    int  lanesUsed() const;
    void playCombo();
    double comboLength() const;

    // ---- saving files
    juce::File getExportFolder() const;
    void setExportFolder(const juce::File& f);
    juce::File exportSlot(int k);                      // one WAV, returns the file (or a non-existing File on failure)
    juce::File exportComboMix();
    juce::Array<juce::File> exportComboLayers();
    juce::Array<juce::File> exportPhases(int k);       // CHARGE / CAST / BODY / TAIL as separate files
    // close variations of the sound in the slot (same recipe, slightly different every time): made for random containers
    void exportVariationsAsync(int k, int count, std::function<void(int done, int total, bool finished, juce::File folder)> progress);
    juce::File exportLoop(int k, double seconds);
    juce::Array<juce::File> exportAllThree();
    static juce::String tierName(int t) { return sb::SpellRenderer::tierName(t); }
    static juce::String soundName(const sb::SpellRequest& q) { return juce::String(sb::SpellRenderer::schoolName(q.school)) + " " + sb::SpellRenderer::powerName(q.power); }
    juce::String currentName() const { return juce::String(sb::SpellRenderer::schoolName(school)) + " " + sb::SpellRenderer::powerName(power); }

private:
    void timerCallback() override;
    void startRender(int k, uint64_t seed);
    void startLaneRender(int i);
    std::shared_ptr<const sb::SpellSound> mixCombo() const;
    bool writeWav(const juce::File& f, const std::vector<float>& l, const std::vector<float>& r, double sr) const;
    juce::File uniqueFile(const juce::String& base) const;
    void keepAlive(const std::shared_ptr<const sb::SpellSound>& s);
    sb::SpellRequest requestFor(int tier, uint64_t seed) const;
    static uint64_t newSeed();
    static juce::String fileBase(const sb::SpellRequest& q);

    int school = sb::LIGHT, power = 0;
    float weight = 0.5f, character = 0.4f;
    double renderSr = 48000.0;

    mutable std::mutex dataLock;               // guards slots, lanes, seeds (message + worker threads)
    std::array<SlotView, 3> slots;
    std::array<uint64_t, 3> seeds {};
    std::array<int, 3> slotToken {};
    std::array<Lane, kLanes> lanes;
    std::array<int, kLanes> laneToken {};
    std::atomic<int> version { 0 };
    juce::File exportFolder;
    juce::ThreadPool pool { 3 };

    // playback: the audio thread only sees raw pointers; the sounds are kept alive here (freed on the message thread)
    struct Voice { const sb::SpellSound* s = nullptr; int pos = 0; float gain = 1.0f; float fade = 1.0f; bool releasing = false; };
    juce::SpinLock voiceLock;
    std::array<Voice, 2> voices;              // the new one + the one fading out
    std::atomic<int> playingId { -1 };
    std::atomic<const sb::SpellSound*> playingSound { nullptr };
    std::atomic<int> playingPos { 0 };
    std::array<std::atomic<const sb::SpellSound*>, 3> midiSlot {};
    std::mutex keepLock;
    std::vector<std::pair<std::shared_ptr<const sb::SpellSound>, juce::uint32>> keep;
    std::shared_ptr<const sb::SpellSound> comboMix;
    void startVoice(const sb::SpellSound* s, float gain, int id);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpellProcessor)
};
