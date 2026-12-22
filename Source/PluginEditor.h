#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

// The window: a rendered iron-and-steel skin (one picture per school) with the moving parts drawn on top.
// Everything is laid out on a 1440 x 900 design canvas and scaled to the window size.
class SpellEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SpellEditor(SpellProcessor&);
    ~SpellEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    enum class Page { Main, Combo };
    // things the mouse can be on (codes)
    enum Hit
    {
        H_NONE = 0, H_SECTOR = 100, H_POWER = 200, H_KNOB_W = 202, H_KNOB_C, H_CAST, H_COMBO_BTN, H_ADV_BTN,
        H_SLOT_PLAY = 300, H_SLOT_NEW = 310, H_SLOT_DRAG = 320, H_SLOT_ADD = 330, H_SLOT_WAVE = 340, H_SLOT_VARS = 350,
        H_ADV_TIER = 400, H_ADV_PHASES = 410, H_ADV_VARS, H_ADV_LOOP, H_ADV_ALL, H_ADV_OPEN, H_ADV_CHANGE, H_ADV_CLOSE,
        H_C_BACK = 500, H_C_PLAY, H_C_STOP, H_C_MIX, H_C_LAYERS, H_C_CLEAR, H_C_ZOOM_OUT, H_C_ZOOM_IN,
        H_C_CLIP = 600, H_C_X = 610, H_C_MUTE = 620, H_C_SOLO = 630, H_C_VOL = 640, H_C_DEL = 650
    };
    struct Wave { const sb::SpellSound* src = nullptr; std::vector<float> lo, hi; double secs = 0.0; };

    int hitTest(juce::Point<float> p) const;
    juce::Point<float> toDesign(juce::Point<float> p) const { return { p.x / sc, p.y / sc }; }
    void loadBackground();
    void rebuildScaled();
    void refreshWaves();
    void computeWave(Wave& w, const std::shared_ptr<const sb::SpellSound>& s, int width);
    void timerCallback() override;
    void say(const juce::String& msg);
    void dragFiles(const juce::Array<juce::File>& files);

    // drawing
    juce::Font cinzel(float h, float kern = 0.0f) const;
    void glowText(juce::Graphics& g, const juce::String& s, float cx, float baseline, float size, juce::Colour c, float glow, float kern = 0.06f, bool left = false);
    void glowPath(juce::Graphics& g, const juce::Path& p, juce::Colour c, float glow, bool fill, float stroke = 2.0f);
    void drawMain(juce::Graphics& g);
    void drawCombo(juce::Graphics& g);
    void drawAdvanced(juce::Graphics& g);
    void drawWave(juce::Graphics& g, const Wave& w, juce::Rectangle<float> r, juce::Colour c, double playPos, float x0Clip = -1.0f, float x1Clip = 1e9f);
    void drawStudGlow(juce::Graphics& g, float cx, float cy, float r, juce::Colour c, float a);
    void drawKnobValue(juce::Graphics& g, float cx, float cy, float r0, float v, juce::Colour c);
    juce::Colour acc() const;
    static juce::Colour accOf(int school);

    SpellProcessor& proc;
    Page page = Page::Main;
    bool advOpen = false;
    int advTier = 1;
    float sc = 0.8f;
    float physScale = 1.0f;
    int bgSchool = -1;
    juce::Image bgFull, bgScaled, comboFull, comboScaled;
    juce::Typeface::Ptr typeface;
    std::array<Wave, 3> waves;
    std::array<Wave, SpellProcessor::kLanes> laneWaves;
    int lastVersion = -1;
    int lastPlaying = -2;
    int hover = H_NONE, pressed = H_NONE;
    bool dragStarted = false;
    juce::Point<float> downPos;
    float downValue = 0.0f;
    double downOffset = 0.0;
    juce::String status; juce::uint32 statusTime = 0;
    float busyPhase = 0.0f;
    int varsDone = -1, varsTotal = 0, varsSlot = 1;
    int zoom = 1;                              // COMBO timeline: 10, 20, 40 or 60 seconds across
    double viewSecs() const { static const double z[4] = { 10, 20, 40, 60 }; return z[juce::jlimit(0, 3, zoom)]; }
    float tx(double t) const;
    void saveVariations(int slot);
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpellEditor)
};
