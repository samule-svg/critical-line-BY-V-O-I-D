#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

namespace summit::ui
{
namespace colours
{
    const juce::Colour bg        { 0xff08080a }; // near-black
    const juce::Colour panel     { 0xff111114 };
    const juce::Colour panelEdge { 0xff26262c };
    const juce::Colour text      { 0xffe2e2e6 };
    const juce::Colour dimText   { 0xff85858f };
    const juce::Colour accent    { 0xffe88a8c }; // pale red
    const juce::Colour accent2   { 0xff4fb3d9 }; // cool blue for level meters
    const juce::Colour gr        { 0xffd8352f }; // deeper red for gain reduction / overs (distinct from the accent)
    const juce::Colour ok        { 0xff6cc070 };
}

inline juce::Font font (float h, bool bold = false)
{
    auto opts = juce::FontOptions (h);
    return juce::Font (bold ? opts.withStyle ("Bold") : opts);
}

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
};

//==============================================================================
class Knob final : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState&, const char* paramId, const juce::String& title);
    void resized() override;

private:
    juce::Slider slider;
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

//==============================================================================
// Rounded panel with a title and an optional power button.
class Section final : public juce::Component
{
public:
    Section (juce::AudioProcessorValueTreeState&, const juce::String& title, const char* powerParamId, int columns);
    void addKnob (juce::AudioProcessorValueTreeState&, const char* paramId, const juce::String& title);
    void setContentTopInset (int px) { topInset = px; resized(); }
    void setContentLeftInset (int px) { leftInset = px; resized(); }
    void setContentBottomInset (int px) { bottomInset = px; resized(); }
    // A text toggle in the header (e.g. SOLO), placed where the power button would be.
    void addHeaderToggle (juce::AudioProcessorValueTreeState&, const char* paramId, const juce::String& text);

    // Small live meter under the title. Bipolar: transient gain change (-12..+12 dB).
    // Otherwise: reduction amount (0..12 dB).
    enum class ActivityStyle { none, bipolar, reduction };
    void setActivityStyle (ActivityStyle s) { activityStyle = s; resized(); }
    void setActivity (float db) { if (! juce::exactlyEqual (db, activityDb)) { activityDb = db; repaint (activityBounds()); } }
    juce::Rectangle<int> getContentArea() const;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::Rectangle<int> activityBounds() const;
    bool isActive() const;

    juce::String title;
    int columns = 2, topInset = 0, leftInset = 0, bottomInset = 0;
    juce::ToggleButton power, headerToggle;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttachment, headerAttachment;
    ActivityStyle activityStyle = ActivityStyle::none;
    float activityDb = 0.0f;
    std::vector<std::unique_ptr<Knob>> knobs;
};

//==============================================================================
class EqCurve final : public juce::Component
{
public:
    explicit EqCurve (SummitMasterProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override { rebuild(); }
    void refresh(); // called from the editor's timer

private:
    SummitMasterProcessor& proc;
    std::vector<float> lastValues;
    juce::Path curve;
    void rebuild();
};

//==============================================================================
// Frequency strip for the drums page: the three bands, crossover points, band
// gains and live transient activity.
class DrumBandView final : public juce::Component
{
public:
    explicit DrumBandView (SummitMasterProcessor&);
    void paint (juce::Graphics&) override;
    void setActivity (const float* db3);
    void refresh(); // timer: re-read parameters

private:
    SummitMasterProcessor& proc;
    float act[3] = { 0, 0, 0 };
    std::vector<float> lastValues;
};

//==============================================================================
// Equal-loudness contours (ISO 226) with the live one-third-octave spectrum of the
// output drawn on the same dB SPL scale (using the "SPL at 0 dBFS" calibration).
class ContourGraph final : public juce::Component
{
public:
    explicit ContourGraph (SummitMasterProcessor&);
    void paint (juce::Graphics&) override;
    void update(); // timer, only while the page is visible

    // Perceived level of six regions in phon (relative to MID) and the program's
    // estimated loudness level around 1 kHz in phon.
    static constexpr int kRegions = 6;
    const std::array<float, kRegions>& getRegionPhon() const noexcept { return regionPhon; }
    float getProgramPhon() const noexcept { return programPhon; }
    bool hasSignal() const noexcept { return signalPresent; }

private:
    SummitMasterProcessor& proc;
    summit::ThirdOctaveAnalyzer analyzer;
    std::vector<float> scopeCopy;
    std::array<float, summit::ThirdOctaveAnalyzer::kBands> bandsNow {}, bandsSmooth {};
    std::array<float, kRegions> regionPhon {};
    float programPhon = 0.0f;
    bool signalPresent = false;
};

class BalanceView final : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
    void setValues (const std::array<float, ContourGraph::kRegions>& v, bool valid);

private:
    std::array<float, ContourGraph::kRegions> values {};
    bool hasValues = false;
};

//==============================================================================
class MeterPanel final : public juce::Component
{
public:
    explicit MeterPanel (SummitMasterProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void update(); // timer

private:
    struct Ballistic
    {
        float value = -150.0f, hold = -150.0f;
        int holdFrames = 0;
        void push (float v, float fallPerFrame);
    };
    void drawVBar (juce::Graphics&, juce::Rectangle<float>, float db, float holdDb, float minDb, float maxDb,
                   juce::Colour, const juce::String& caption, bool fromTop = false);

    SummitMasterProcessor& proc;
    Ballistic inPk, outPk, tp, compGr, limGr;
    float lufsM = -150.0f, lufsS = -150.0f, lufsI = -150.0f, corr = 1.0f, tpMax = -150.0f;
    juce::TextButton resetButton { "Reset" };
    juce::Rectangle<int> barsArea, numbersArea;
};

} // namespace summit::ui

//==============================================================================
class SummitMasterEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SummitMasterEditor (SummitMasterProcessor&);
    ~SummitMasterEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kBaseW = 1180, kBaseH = 680;   // the design size; the window scales it
    static constexpr int kHeaderH = 78;                  // tall enough for the logo's pen strokes to read

private:
    void timerCallback() override;

    SummitMasterProcessor& proc;
    summit::ui::LookAndFeel lnf;
    juce::Component content; // laid out at kBaseW x kBaseH, scaled as a whole when resizing
    juce::Image logo1x, logo2x; // the V/O/I/D logo (from Thesia): the image gives the strokes, paint gives the ink

    void showPage (int page);

    juce::Component masterPage, drumPage, contoursPage;
    juce::ToggleButton masterTab { "MASTER" }, drumTab { "DRUMS" }, contoursTab { "CONTOURS" };

    summit::ui::Section input, eq, comp, sat, stereo, limiter, output;
    summit::ui::EqCurve eqCurve;

    summit::ui::Section drumBands, kickSec, snareSec, hatsSec, punchSec, clipSec, bass808Sec;
    summit::ui::DrumBandView bandView;

    summit::ui::Section contourSec, monitorSec, balanceSec;
    summit::ui::ContourGraph contourGraph;
    summit::ui::BalanceView balanceView;
    juce::ToggleButton modeButtons[3]; // OFF / COMPENSATE / SIMULATE (texts set in the constructor)
    juce::TextButton matchButton { "Match to program" };
    juce::Label monitorNote;
    bool monitorEqWasActive = false;
    summit::ui::MeterPanel meters;
    juce::ComboBox presetBox;
    juce::ToggleButton bypassButton { "Bypass" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
    juce::TooltipWindow tooltips { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SummitMasterEditor)
};
