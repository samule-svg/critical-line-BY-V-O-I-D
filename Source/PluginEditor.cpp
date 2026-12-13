#include "PluginEditor.h"
#include "BinaryData.h"

namespace summit::ui
{
//==============================================================================
LookAndFeel::LookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, colours::accent.withAlpha (0.4f));
    setColour (juce::Label::textColourId, colours::text);
    setColour (juce::ComboBox::backgroundColourId, colours::panel);
    setColour (juce::ComboBox::outlineColourId, colours::panelEdge);
    setColour (juce::ComboBox::textColourId, colours::text);
    setColour (juce::ComboBox::arrowColourId, colours::accent);
    setColour (juce::PopupMenu::backgroundColourId, colours::panel);
    setColour (juce::PopupMenu::textColourId, colours::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::accent.withAlpha (0.3f));
    setColour (juce::TextButton::buttonColourId, colours::panel);
    setColour (juce::TextButton::textColourOffId, colours::text);
    setColour (juce::ToggleButton::textColourId, colours::text);
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                    float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float track = juce::jmax (2.0f, radius * 0.09f); // thinner track = crisper look
    const float angle = startAngle + pos * (endAngle - startAngle);
    const bool enabled = slider.isEnabled();
    // Square (butt) ends and mitred joints instead of rounded caps -> sharper knob
    const juce::PathStrokeType sharpStroke (track, juce::PathStrokeType::mitered, juce::PathStrokeType::butt);

    // body with a thin crisp outline
    const float br = radius * 0.70f;
    g.setColour (colours::panel.brighter (0.15f));
    g.fillEllipse (c.x - br, c.y - br, br * 2.0f, br * 2.0f);
    g.setColour (colours::panelEdge.brighter (0.25f));
    g.drawEllipse (c.x - br, c.y - br, br * 2.0f, br * 2.0f, 1.0f);

    // background arc
    juce::Path bgArc;
    bgArc.addCentredArc (c.x, c.y, radius - track, radius - track, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::panelEdge);
    g.strokePath (bgArc, sharpStroke);

    // value arc: bipolar ranges (e.g. -12..+12 dB) draw from the centre
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float zeroPos = bipolar ? (float) slider.valueToProportionOfLength (0.0) : 0.0f;
    const float from = startAngle + zeroPos * (endAngle - startAngle);
    if (std::abs (angle - from) > 0.001f)
    {
        juce::Path valArc;
        valArc.addCentredArc (c.x, c.y, radius - track, radius - track, 0.0f,
                              juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (enabled ? colours::accent : colours::dimText);
        g.strokePath (valArc, sharpStroke);
    }

    // pointer: tapered needle with a sharp tip
    juce::Path needle;
    const float tip = br * 0.92f, base = br * 0.25f, hw = juce::jmax (1.5f, radius * 0.045f);
    needle.addTriangle (-hw, -base, hw, -base, 0.0f, -tip);
    g.setColour (enabled ? colours::text : colours::dimText);
    g.fillPath (needle, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
}

void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();

    if (b.getButtonText().isEmpty())
    {
        // power button: circle with a glowing dot
        const float d = juce::jmin (r.getWidth(), r.getHeight());
        auto circle = r.withSizeKeepingCentre (d, d);
        g.setColour (on ? colours::accent : colours::panelEdge.brighter (highlighted ? 0.3f : 0.0f));
        g.drawEllipse (circle.reduced (1.5f), 1.5f);
        g.fillEllipse (circle.reduced (d * 0.32f));
        return;
    }

    // text toggles, pill shaped. Bypass lights up red; tabs and solo use the accent.
    const bool accentStyle = b.getProperties().contains ("accentToggle");
    const auto onCol = accentStyle ? colours::accent : colours::gr;
    g.setColour (on ? onCol.withAlpha (0.9f) : colours::panel.brighter (highlighted ? 0.1f : 0.0f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (on ? onCol : colours::panelEdge);
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
    g.setColour (on ? (accentStyle ? colours::bg : juce::Colours::white) : colours::text);
    g.setFont (font (r.getHeight() < 20.0f ? 11.0f : 13.0f, true));
    g.drawText (b.getButtonText(), r, juce::Justification::centred);
}

juce::Label* LookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (font (12.0f));
    l->setJustificationType (juce::Justification::centred);
    return l;
}

//==============================================================================
Knob::Knob (juce::AudioProcessorValueTreeState& apvts, const char* paramId, const juce::String& title)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    addAndMakeVisible (slider);

    label.setText (title, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (font (12.0f, true));
    label.setColour (juce::Label::textColourId, colours::dimText);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId, slider);

    if (auto* p = apvts.getParameter (paramId))
    {
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
        slider.setTooltip (p->getName (64) + "  (double-click to reset)");
    }
}

void Knob::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (16));
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, juce::jmax (40, r.getWidth()), 18);
    slider.setBounds (r);
}

//==============================================================================
Section::Section (juce::AudioProcessorValueTreeState& apvts, const juce::String& t, const char* powerParamId, int cols)
    : title (t), columns (juce::jmax (1, cols))
{
    if (powerParamId != nullptr)
    {
        power.setTooltip ("Enable / disable " + title);
        power.onStateChange = [this] { repaint(); }; // title dims when the section is off
        addAndMakeVisible (power);
        powerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, powerParamId, power);
    }
}

void Section::addKnob (juce::AudioProcessorValueTreeState& apvts, const char* paramId, const juce::String& t)
{
    knobs.push_back (std::make_unique<Knob> (apvts, paramId, t));
    addAndMakeVisible (*knobs.back());
}

void Section::addHeaderToggle (juce::AudioProcessorValueTreeState& apvts, const char* paramId, const juce::String& text)
{
    headerToggle.setButtonText (text);
    headerToggle.getProperties().set ("accentToggle", true);
    headerToggle.setTooltip ("Listen to this band on its own");
    addAndMakeVisible (headerToggle);
    headerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId, headerToggle);
    resized();
}

juce::Rectangle<int> Section::getContentArea() const
{
    auto r = getLocalBounds().reduced (8).withTrimmedTop (26);
    if (activityStyle != ActivityStyle::none)
        r.removeFromTop (14);
    return r;
}

juce::Rectangle<int> Section::activityBounds() const
{
    return getLocalBounds().reduced (12, 0).withTrimmedTop (32).withHeight (8);
}

bool Section::isActive() const
{
    return powerAttachment == nullptr || power.getToggleState();
}

void Section::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (r, 8.0f, 1.0f);

    g.setColour (isActive() ? colours::text : colours::dimText);
    g.setFont (font (13.0f, true));
    g.drawText (title, getLocalBounds().reduced (12, 0).removeFromTop (30), juce::Justification::centredLeft);

    if (activityStyle == ActivityStyle::none)
        return;
    auto a = activityBounds().toFloat();
    g.setColour (colours::bg);
    g.fillRoundedRectangle (a, 3.0f);
    const float v = isActive() ? activityDb : 0.0f;
    if (activityStyle == ActivityStyle::bipolar)
    {
        // centre = no change; right (accent) = boost, left (blue) = cut
        const float mid = a.getCentreX();
        const float w = juce::jlimit (-1.0f, 1.0f, v / 12.0f) * a.getWidth() * 0.5f;
        g.setColour (v >= 0.0f ? colours::accent : colours::accent2);
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (mid, mid + w), a.getY() + 1.0f,
                                                                 juce::jmax (mid, mid + w), a.getBottom() - 1.0f));
        g.setColour (colours::dimText.withAlpha (0.6f));
        g.drawVerticalLine ((int) mid, a.getY(), a.getBottom());
    }
    else
    {
        const float w = juce::jlimit (0.0f, 1.0f, v / 12.0f) * a.getWidth();
        g.setColour (colours::gr);
        g.fillRect (a.withWidth (w).reduced (0.0f, 1.0f));
    }
}

void Section::resized()
{
    power.setBounds (getWidth() - 30, 7, 18, 18);
    headerToggle.setBounds (getWidth() - 58, 7, 48, 18);

    auto area = getContentArea().withTrimmedTop (topInset).withTrimmedLeft (leftInset).withTrimmedBottom (bottomInset);
    if (knobs.empty())
        return;
    const int rows = ((int) knobs.size() + columns - 1) / columns;
    const int cw = area.getWidth() / columns;
    const int rh = area.getHeight() / rows;
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const int col = (int) i % columns, row = (int) i / columns;
        knobs[i]->setBounds (area.getX() + col * cw, area.getY() + row * rh, cw, rh);
    }
}

//==============================================================================
EqCurve::EqCurve (SummitMasterProcessor& p) : proc (p)
{
    setInterceptsMouseClicks (false, false);
}

void EqCurve::refresh()
{
    using namespace summit::params;
    std::vector<float> v;
    for (auto* id : { eqOn, lowCut, lsFreq, lsGain, midFreq, midGain, midQ, hsFreq, hsGain })
        v.push_back (proc.apvts.getRawParameterValue (id)->load());
    v.push_back ((float) proc.getSampleRate());
    if (v != lastValues)
    {
        lastValues = v;
        rebuild();
        repaint();
    }
}

static float freqToX (float f, float w) { return w * std::log (f / 20.0f) / std::log (1000.0f); } // 20 Hz .. 20 kHz

void EqCurve::rebuild()
{
    if (lastValues.size() < 10)
        return;
    const bool on = lastValues[0] >= 0.5f;
    const double fs = lastValues[9] > 0.0f ? (double) lastValues[9] : 48000.0;
    using BC = summit::BiquadCoeffs;
    std::vector<BC> stages;
    if (on)
    {
        if (lastValues[1] > 20.0f)
        {
            stages.push_back (BC::highPass (fs, lastValues[1], 0.54119610));
            stages.push_back (BC::highPass (fs, lastValues[1], 1.30656296));
        }
        stages.push_back (BC::lowShelf (fs, lastValues[2], 0.7071, lastValues[3]));
        stages.push_back (BC::peak (fs, lastValues[4], juce::jmax (0.1f, lastValues[6]), lastValues[5]));
        stages.push_back (BC::highShelf (fs, lastValues[7], 0.7071, lastValues[8]));
    }

    const float w = (float) getWidth(), h = (float) getHeight();
    curve.clear();
    const int n = juce::jmax (2, getWidth());
    for (int i = 0; i < n; ++i)
    {
        const double f = 20.0 * std::pow (1000.0, (double) i / (n - 1));
        double mag = 1.0;
        for (auto& s : stages)
            mag *= f < fs * 0.5 ? s.magnitudeAt (fs, f) : 1.0;
        const float db = (float) juce::jlimit (-18.0, 18.0, 20.0 * std::log10 (juce::jmax (mag, 1e-9)));
        const float y = h * 0.5f - db / 18.0f * (h * 0.5f - 4.0f);
        const float x = w * (float) i / (float) (n - 1);
        if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
    }
}

void EqCurve::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::bg);
    g.fillRoundedRectangle (r, 6.0f);

    const float w = r.getWidth(), h = r.getHeight();
    g.setFont (font (10.0f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = freqToX (f, w);
        g.setColour (colours::panelEdge.withAlpha (0.7f));
        g.drawVerticalLine ((int) x, 2.0f, h - 2.0f);
        g.setColour (colours::dimText.withAlpha (0.7f));
        g.drawText (f >= 1000.0f ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                    (int) x + 2, (int) h - 13, 30, 12, juce::Justification::left);
    }
    for (float db : { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f })
    {
        const float y = h * 0.5f - db / 18.0f * (h * 0.5f - 4.0f);
        g.setColour (std::abs (db) < 0.01f ? colours::dimText.withAlpha (0.5f) : colours::panelEdge.withAlpha (0.6f));
        g.drawHorizontalLine ((int) y, 2.0f, w - 2.0f);
        g.setColour (colours::dimText.withAlpha (0.6f));
        g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db), 4, (int) y - 12, 30, 12, juce::Justification::left);
    }

    const bool on = ! lastValues.empty() && lastValues[0] >= 0.5f;
    juce::Path fill (curve);
    fill.lineTo (w, h * 0.5f);
    fill.lineTo (0.0f, h * 0.5f);
    fill.closeSubPath();
    g.setColour ((on ? colours::accent : colours::dimText).withAlpha (0.15f));
    g.fillPath (fill);
    g.setColour (on ? colours::accent : colours::dimText);
    g.strokePath (curve, juce::PathStrokeType (2.0f));
}

//==============================================================================
DrumBandView::DrumBandView (SummitMasterProcessor& p) : proc (p)
{
    setInterceptsMouseClicks (false, false);
}

void DrumBandView::setActivity (const float* db3)
{
    bool changed = false;
    for (int b = 0; b < 3; ++b)
        if (std::abs (db3[b] - act[b]) > 0.05f) { act[b] = db3[b]; changed = true; }
    if (changed)
        repaint();
}

void DrumBandView::refresh()
{
    using namespace summit::params;
    std::vector<float> v;
    for (auto* id : { drumOn, xoverLow, xoverHigh, kickGain, snrGain, hatGain, kickSolo, snrSolo, hatSolo })
        v.push_back (proc.apvts.getRawParameterValue (id)->load());
    if (v != lastValues)
    {
        lastValues = v;
        repaint();
    }
}

void DrumBandView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::bg);
    g.fillRoundedRectangle (r, 6.0f);
    if (lastValues.size() < 9)
        return;

    const bool on = lastValues[0] >= 0.5f;
    const float w = r.getWidth(), h = r.getHeight();
    auto fx = [w] (float f) { return w * std::log (f / 20.0f) / std::log (1000.0f); };
    const float xs[4] = { 0.0f, fx (lastValues[1]), fx (lastValues[2]), w };
    const char* names[3] = { "KICK", "SNARE / BODY", "HATS / AIR" };
    const bool anySolo = lastValues[6] >= 0.5f || lastValues[7] >= 0.5f || lastValues[8] >= 0.5f;
    const float midY = h * 0.55f;

    for (int b = 0; b < 3; ++b)
    {
        const bool audible = ! anySolo || lastValues[(size_t) (6 + b)] >= 0.5f;
        auto band = juce::Rectangle<float>::leftTopRightBottom (xs[b], 2.0f, xs[b + 1], h - 2.0f);
        g.setColour (colours::accent.withAlpha (on && audible ? 0.05f + 0.05f * (float) (2 - b) : 0.02f));
        g.fillRect (band);

        g.setColour (on && audible ? colours::text : colours::dimText);
        g.setFont (font (11.0f, true));
        g.drawText (names[b], band.withHeight (20.0f).translated (0.0f, 4.0f), juce::Justification::centred);

        // band gain line (-12..+12 dB)
        const float gainDb = lastValues[(size_t) (3 + b)];
        const float gy = midY - gainDb / 12.0f * (h * 0.30f);
        g.setColour ((on && audible ? colours::accent : colours::dimText).withAlpha (0.9f));
        g.drawLine (band.getX() + 6.0f, gy, band.getRight() - 6.0f, gy, 2.0f);

        // live transient activity: bar from the gain line, up = boost, down = cut
        if (on && audible)
        {
            const float a = juce::jlimit (-12.0f, 12.0f, act[b]);
            const float bh = a / 12.0f * (h * 0.30f);
            const float cx = band.getCentreX();
            g.setColour ((a >= 0.0f ? colours::accent : colours::accent2).withAlpha (0.8f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (cx - 7.0f, juce::jmin (gy, gy - bh), cx + 7.0f, juce::jmax (gy, gy - bh)));
        }
    }

    // crossover lines + labels
    g.setFont (font (10.0f));
    for (int k = 1; k <= 2; ++k)
    {
        g.setColour (colours::dimText.withAlpha (0.8f));
        g.drawVerticalLine ((int) xs[k], 2.0f, h - 2.0f);
        g.drawText (summit::params::fmtHz (lastValues[(size_t) k]), (int) xs[k] - 40, (int) h - 16, 80, 12, juce::Justification::centred);
    }
}

//==============================================================================
ContourGraph::ContourGraph (SummitMasterProcessor& p) : proc (p)
{
    setInterceptsMouseClicks (false, false);
    scopeCopy.resize ((size_t) summit::ThirdOctaveAnalyzer::kMaxSize);
    bandsSmooth.fill (-150.0f);
}

static constexpr float kRegionEdges[ContourGraph::kRegions + 1] = { 20.0f, 60.0f, 250.0f, 800.0f, 2500.0f, 6000.0f, 16000.0f };

void ContourGraph::update()
{
    const double fs = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    const int n = summit::ThirdOctaveAnalyzer::sizeFor (fs);
    proc.getMeters().readScope (scopeCopy.data(), n);
    analyzer.analyse (scopeCopy.data(), fs, bandsNow);

    // ballistics: fast rise, ~10 dB/s fall at 30 fps
    for (size_t b = 0; b < bandsNow.size(); ++b)
        bandsSmooth[b] = juce::jmax (bandsNow[b], bandsSmooth[b] - 0.35f);

    // perceived level per region: band powers summed, converted to SPL with the
    // calibration, then to phon at the region's geometric centre
    const float cal = proc.apvts.getRawParameterValue (summit::params::elcCal)->load();
    float regionSpl[kRegions];
    double total = 0.0;
    for (int r = 0; r < kRegions; ++r)
    {
        double pw = 0.0;
        for (int b = 0; b < summit::ThirdOctaveAnalyzer::kBands; ++b)
        {
            const double fc = summit::ThirdOctaveAnalyzer::bandCentre (b);
            if (fc >= kRegionEdges[r] && fc < kRegionEdges[r + 1])
                pw += std::pow (10.0, bandsSmooth[(size_t) b] / 10.0);
        }
        total += pw;
        regionSpl[r] = (float) (10.0 * std::log10 (juce::jmax (pw, 1e-15)) + cal);
    }
    signalPresent = 10.0 * std::log10 (juce::jmax (total, 1e-15)) > -80.0;
    float regionAbs[kRegions];
    for (int r = 0; r < kRegions; ++r)
        regionAbs[r] = (float) summit::iso226::phon (std::sqrt ((double) kRegionEdges[r] * kRegionEdges[r + 1]), regionSpl[r]);
    programPhon = regionAbs[3];
    for (int r = 0; r < kRegions; ++r)
        regionPhon[(size_t) r] = regionAbs[r] - regionAbs[3];
    repaint();
}

void ContourGraph::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::bg);
    g.fillRoundedRectangle (r, 6.0f);

    const float left = 34.0f, bottom = 18.0f;
    auto plot = r.withTrimmedLeft (left).withTrimmedBottom (bottom).reduced (4.0f, 6.0f);
    auto fx = [&] (double f) { return plot.getX() + plot.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); };
    auto dy = [&] (double db) { return plot.getBottom() - plot.getHeight() * (float) (juce::jlimit (0.0, 130.0, db) / 130.0); };

    // grid
    g.setFont (font (10.0f));
    for (int db = 0; db <= 120; db += 20)
    {
        g.setColour (colours::panelEdge.withAlpha (0.6f));
        g.drawHorizontalLine ((int) dy (db), plot.getX(), plot.getRight());
        g.setColour (colours::dimText.withAlpha (0.8f));
        g.drawText (juce::String (db), 2, (int) dy (db) - 6, (int) left - 6, 12, juce::Justification::centredRight);
    }
    for (float f : { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f })
    {
        g.setColour (colours::panelEdge.withAlpha (0.6f));
        g.drawVerticalLine ((int) fx (f), plot.getY(), plot.getBottom());
        g.setColour (colours::dimText.withAlpha (0.8f));
        // the last label sits flush with the plot's right edge instead of being cut in half
        const int lx = std::min ((int) fx (f) - 15, (int) plot.getRight() - 30);
        g.drawText (f >= 1000.0f ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                    lx, (int) plot.getBottom() + 3, 30, 12, f >= 20000.0f ? juce::Justification::centredRight : juce::Justification::centred);
    }
    g.drawText ("dB SPL", 2, (int) plot.getY() - 4, (int) left + 20, 10, juce::Justification::left);

    // live spectrum (1/3-octave bands) on the SPL scale
    const float cal = proc.apvts.getRawParameterValue (summit::params::elcCal)->load();
    const double fsNow = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    juce::Path spec;
    bool started = false;
    for (int b = 0; b < summit::ThirdOctaveAnalyzer::kBands; ++b)
    {
        const double fc = summit::ThirdOctaveAnalyzer::bandCentre (b);
        if (fc > fsNow * 0.45) break;
        const float x = fx (juce::jlimit (20.0, 20000.0, fc)), y = dy (bandsSmooth[(size_t) b] + cal);
        if (! started) { spec.startNewSubPath (x, plot.getBottom()); started = true; }
        spec.lineTo (x, y);
    }
    if (started)
    {
        const auto end = spec.getCurrentPosition();
        juce::Path fill (spec);
        fill.lineTo (end.x, plot.getBottom());
        fill.closeSubPath();
        g.setColour (colours::accent2.withAlpha (0.18f));
        g.fillPath (fill);
        g.setColour (colours::accent2.withAlpha (0.85f));
        g.strokePath (spec, juce::PathStrokeType (1.5f));
    }

    // contours 20..90 phon (valid range of the standard), listening + reference highlighted
    const float listen = proc.apvts.getRawParameterValue (summit::params::elcListen)->load();
    const float ref = proc.apvts.getRawParameterValue (summit::params::elcRef)->load();
    auto contour = [&] (double phon)
    {
        juce::Path c;
        for (int i = 0; i <= 120; ++i)
        {
            const double f = 20.0 * std::pow (12500.0 / 20.0, i / 120.0);
            const float x = fx (f), y = dy (summit::iso226::spl (f, phon));
            if (i == 0) c.startNewSubPath (x, y); else c.lineTo (x, y);
        }
        return c;
    };
    for (int ph = 20; ph <= 90; ph += 10)
    {
        g.setColour (colours::dimText.withAlpha (0.45f));
        g.strokePath (contour (ph), juce::PathStrokeType (1.0f));
        g.setColour (colours::dimText.withAlpha (0.8f));
        g.drawText (juce::String (ph), (int) fx (12500.0) + 4, (int) dy (summit::iso226::spl (12500.0, ph)) - 6, 30, 12, juce::Justification::left);
    }
    {
        juce::Path refPath, dashed;
        refPath = contour (ref);
        const float dashes[] = { 6.0f, 4.0f };
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, refPath, dashes, 2);
        g.setColour (colours::text.withAlpha (0.8f));
        g.fillPath (dashed);
    }
    g.setColour (colours::accent);
    g.strokePath (contour (listen), juce::PathStrokeType (2.5f));

    // legend
    auto lg = plot.withTrimmedLeft (plot.getWidth() - 250.0f).withHeight (44.0f).translated (-40.0f, 4.0f);
    g.setColour (colours::panel.withAlpha (0.85f));
    g.fillRoundedRectangle (lg, 4.0f);
    g.setFont (font (11.0f));
    auto row = [&] (int i, juce::Colour c, const juce::String& t)
    {
        const float y = lg.getY() + 8.0f + (float) i * 13.0f;
        g.setColour (c);
        g.fillRect (lg.getX() + 8.0f, y + 4.0f, 14.0f, 2.5f);
        g.setColour (colours::text);
        g.drawText (t, (int) lg.getX() + 28, (int) y - 1, 220, 12, juce::Justification::left);
    };
    row (0, colours::accent, "Listening level  " + juce::String (juce::roundToInt (listen)) + " phon");
    row (1, colours::text, "Reference  " + juce::String (juce::roundToInt (ref)) + " phon (dashed)");
    row (2, colours::accent2, signalPresent ? "Program, 1/3 octave  (~" + juce::String (juce::roundToInt (programPhon)) + " phon at 1 kHz)"
                                            : juce::String ("Program, 1/3 octave  (no signal)"));
}

//==============================================================================
void BalanceView::setValues (const std::array<float, ContourGraph::kRegions>& v, bool valid)
{
    values = v;
    hasValues = valid;
    repaint();
}

void BalanceView::paint (juce::Graphics& g)
{
    static const char* names[ContourGraph::kRegions] = { "SUB", "BASS", "LO-MID", "MID", "PRES", "AIR" };
    auto r = getLocalBounds().toFloat();
    const float cw = r.getWidth() / ContourGraph::kRegions;
    const float top = r.getY() + 14.0f, bot = r.getBottom() - 16.0f, mid = (top + bot) * 0.5f;
    g.setColour (colours::dimText.withAlpha (0.5f));
    g.drawHorizontalLine ((int) mid, r.getX(), r.getRight());
    for (int i = 0; i < ContourGraph::kRegions; ++i)
    {
        const float x = r.getX() + cw * (float) i;
        const float v = hasValues ? juce::jlimit (-30.0f, 30.0f, values[(size_t) i]) : 0.0f;
        const float y = mid - v / 30.0f * (bot - top) * 0.5f;
        g.setColour (colours::bg);
        g.fillRoundedRectangle (x + cw * 0.2f, top, cw * 0.6f, bot - top, 3.0f);
        g.setColour (v >= 0.0f ? colours::accent : colours::accent2);
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x + cw * 0.2f, juce::jmin (y, mid), x + cw * 0.8f, juce::jmax (y, mid)));
        g.setColour (colours::text);
        g.setFont (font (11.0f, true));
        g.drawText (hasValues ? ((v >= 0.5f ? "+" : "") + juce::String (juce::roundToInt (v))) : juce::String ("--"),
                    (int) x, (int) r.getY(), (int) cw, 12, juce::Justification::centred);
        g.setColour (colours::dimText);
        g.setFont (font (10.0f, true));
        g.drawText (names[i], (int) x, (int) bot + 3, (int) cw, 12, juce::Justification::centred);
    }
}

//==============================================================================
void MeterPanel::Ballistic::push (float v, float fallPerFrame)
{
    value = juce::jmax (v, value - fallPerFrame);
    if (v >= hold) { hold = v; holdFrames = 45; }
    else if (--holdFrames < 0) hold = juce::jmax (value, hold - fallPerFrame);
}

MeterPanel::MeterPanel (SummitMasterProcessor& p) : proc (p)
{
    resetButton.setTooltip ("Reset integrated loudness and true-peak max");
    resetButton.onClick = [this]
    {
        proc.getMeters().resetIntegratedRequest.store (true);
        tpMax = -150.0f;
    };
    addAndMakeVisible (resetButton);
}

void MeterPanel::resized()
{
    auto r = getLocalBounds().reduced (10).withTrimmedTop (26);
    numbersArea = r.removeFromBottom (230);
    barsArea = r;
    resetButton.setBounds (numbersArea.getRight() - 60, numbersArea.getY() + 2, 60, 20);
}

void MeterPanel::update()
{
    auto& m = proc.getMeters();
    const float fall = 1.5f; // dB per frame at 30 fps
    inPk.push  (summit::EngineMeters::consume (m.inPeakDb), fall);
    outPk.push (summit::EngineMeters::consume (m.outPeakDb), fall);
    const float tpNow = summit::EngineMeters::consume (m.outTruePeakDb);
    tp.push (tpNow, fall);
    tpMax = juce::jmax (tpMax, tpNow);
    compGr.push (summit::EngineMeters::consume (m.compGrDb, 0.0f), fall);
    limGr.push  (summit::EngineMeters::consume (m.limGrDb, 0.0f), fall);
    lufsM = m.lufsM.load(); lufsS = m.lufsS.load(); lufsI = m.lufsI.load();
    corr = m.correlation.load();
    repaint();
}

void MeterPanel::drawVBar (juce::Graphics& g, juce::Rectangle<float> r, float db, float holdDb, float minDb, float maxDb,
                           juce::Colour col, const juce::String& caption, bool fromTop)
{
    auto cap = r.removeFromBottom (16);
    g.setColour (colours::dimText);
    g.setFont (font (10.0f, true));
    g.drawText (caption, cap, juce::Justification::centred);

    g.setColour (colours::bg);
    g.fillRoundedRectangle (r, 3.0f);
    auto prop = [&] (float v) { return juce::jlimit (0.0f, 1.0f, (v - minDb) / (maxDb - minDb)); };
    const float p = prop (db);
    auto bar = r.reduced (2.0f);
    if (fromTop)
    {
        g.setColour (col);
        g.fillRect (bar.withHeight (bar.getHeight() * p));
    }
    else
    {
        // fixed gradient over the full bar so the colour indicates level: blue -> amber -> red at 0 dB
        juce::ColourGradient grad (col, 0.0f, bar.getBottom(), colours::gr, 0.0f, bar.getY(), false);
        grad.addColour (0.85, colours::accent);
        g.setGradientFill (grad);
        g.fillRect (bar.withTrimmedTop (bar.getHeight() * (1.0f - p)));
    }
    if (holdDb > minDb)
    {
        const float hp = prop (holdDb);
        const float y = fromTop ? bar.getY() + bar.getHeight() * hp : bar.getBottom() - bar.getHeight() * hp;
        g.setColour (colours::text);
        g.fillRect (bar.getX(), y - 1.0f, bar.getWidth(), 2.0f);
    }
}

void MeterPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (r, 8.0f, 1.0f);
    g.setColour (colours::text);
    g.setFont (font (13.0f, true));
    g.drawText ("METERS", getLocalBounds().reduced (12, 0).removeFromTop (30), juce::Justification::centredLeft);

    // bars: IN, OUT (peak, dBFS) and gain reduction for comp + limiter
    auto bars = barsArea.toFloat();
    const float bw = bars.getWidth() / 4.0f;
    drawVBar (g, bars.removeFromLeft (bw).reduced (5, 0), inPk.value, inPk.hold, -48.0f, 0.0f, colours::accent2, "IN");
    drawVBar (g, bars.removeFromLeft (bw).reduced (5, 0), outPk.value, outPk.hold, -48.0f, 0.0f, colours::accent2, "OUT");
    drawVBar (g, bars.removeFromLeft (bw).reduced (5, 0), compGr.value, compGr.hold, 0.0f, 20.0f, colours::gr, "COMP", true);
    drawVBar (g, bars.removeFromLeft (bw).reduced (5, 0), limGr.value, limGr.hold, 0.0f, 20.0f, colours::gr, "LIM", true);

    // numbers
    auto n = numbersArea.toFloat();
    auto fmtL = [] (float v) { return v <= -70.0f ? juce::String ("--.-") : juce::String (v, 1); };

    g.setColour (colours::dimText);
    g.setFont (font (11.0f, true));
    g.drawText ("LOUDNESS (LUFS)", n.removeFromTop (24), juce::Justification::centredLeft);

    auto row = [&] (const juce::String& name, const juce::String& value, juce::Colour c, float size)
    {
        auto rr = n.removeFromTop (size + 10.0f);
        g.setColour (colours::dimText);
        g.setFont (font (12.0f));
        g.drawText (name, rr, juce::Justification::centredLeft);
        g.setColour (c);
        g.setFont (font (size, true));
        g.drawText (value, rr, juce::Justification::centredRight);
    };
    row ("Integrated", fmtL (lufsI), colours::accent, 26.0f);
    row ("Short-term", fmtL (lufsS), colours::text, 17.0f);
    row ("Momentary", fmtL (lufsM), colours::text, 17.0f);
    n.removeFromTop (4.0f);
    row ("True peak max", tpMax <= -70.0f ? juce::String ("--.-") : juce::String (tpMax, 2) + " dBTP",
         tpMax > -0.1f ? colours::gr : colours::text, 15.0f);

    // correlation: -1 .. +1
    n.removeFromTop (6.0f);
    g.setColour (colours::dimText);
    g.setFont (font (11.0f));
    g.drawText ("Correlation  -1", n.removeFromTop (14.0f), juce::Justification::centredLeft);
    g.drawText ("+1", n.withY (n.getY() - 14.0f).withHeight (14.0f), juce::Justification::centredRight);
    auto cb = n.removeFromTop (12.0f);
    g.setColour (colours::bg);
    g.fillRoundedRectangle (cb, 3.0f);
    const float cx = cb.getX() + cb.getWidth() * (corr + 1.0f) * 0.5f;
    const float mid = cb.getCentreX();
    g.setColour (corr < 0.0f ? colours::gr : colours::ok);
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (cx, mid), cb.getY() + 2, juce::jmax (cx, mid), cb.getBottom() - 2));
    g.setColour (colours::dimText);
    g.drawVerticalLine ((int) mid, cb.getY(), cb.getBottom());
}

} // namespace summit::ui

//==============================================================================
using namespace summit::ui;
namespace P = summit::params;

SummitMasterEditor::SummitMasterEditor (SummitMasterProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      input   (p.apvts, "INPUT", nullptr, 1),
      eq      (p.apvts, "EQUALIZER", P::eqOn, 8),
      comp    (p.apvts, "GLUE COMPRESSOR", P::compOn, 4),
      sat     (p.apvts, "SATURATE", P::satOn, 1),
      stereo  (p.apvts, "STEREO", P::widthOn, 1),
      limiter (p.apvts, "LIMITER", P::limOn, 1),
      output  (p.apvts, "OUTPUT", nullptr, 1),
      eqCurve (p),
      drumBands (p.apvts, "DRUM BANDS", P::drumOn, 2),
      kickSec   (p.apvts, "KICK", nullptr, 3),
      snareSec  (p.apvts, "SNARE / BODY", nullptr, 3),
      hatsSec   (p.apvts, "HATS / AIR", nullptr, 3),
      punchSec  (p.apvts, "PUNCH  (parallel)", P::punchOn, 4),
      clipSec   (p.apvts, "DRUM CLIP", P::clipOn, 2),
      bass808Sec (p.apvts, "808", P::b808On, 6),
      bandView (p),
      contourSec (p.apvts, "EQUAL-LOUDNESS CONTOURS  (Fletcher-Munson / ISO 226)", nullptr, 1),
      monitorSec (p.apvts, "MONITOR EQ  (listening only, never rendered)", nullptr, 3),
      balanceSec (p.apvts, "PERCEIVED BALANCE  (phon vs MID)", nullptr, 1),
      contourGraph (p),
      meters  (p)
{
    setLookAndFeel (&lnf);

    // ---------------- master page
    input.addKnob (p.apvts, P::inGain, "Gain");

    eq.addKnob (p.apvts, P::lowCut, "Low Cut");
    eq.addKnob (p.apvts, P::lsFreq, "Low Freq");
    eq.addKnob (p.apvts, P::lsGain, "Low Gain");
    eq.addKnob (p.apvts, P::midFreq, "Mid Freq");
    eq.addKnob (p.apvts, P::midGain, "Mid Gain");
    eq.addKnob (p.apvts, P::midQ, "Mid Q");
    eq.addKnob (p.apvts, P::hsFreq, "High Freq");
    eq.addKnob (p.apvts, P::hsGain, "High Gain");
    eq.setContentTopInset (150);

    comp.addKnob (p.apvts, P::compThr, "Threshold");
    comp.addKnob (p.apvts, P::compRatio, "Ratio");
    comp.addKnob (p.apvts, P::compAtt, "Attack");
    comp.addKnob (p.apvts, P::compRel, "Release");
    comp.addKnob (p.apvts, P::compKnee, "Knee");
    comp.addKnob (p.apvts, P::compMakeup, "Makeup");
    comp.addKnob (p.apvts, P::compMix, "Mix");
    comp.addKnob (p.apvts, P::compScHpf, "SC HPF");

    sat.addKnob (p.apvts, P::satDrive, "Drive");
    sat.addKnob (p.apvts, P::satMix, "Mix");

    stereo.addKnob (p.apvts, P::width, "Width");
    stereo.addKnob (p.apvts, P::monoBass, "Mono Bass");

    limiter.addKnob (p.apvts, P::limGain, "Gain");
    limiter.addKnob (p.apvts, P::limCeiling, "Ceiling");
    limiter.addKnob (p.apvts, P::limRelease, "Release");

    output.addKnob (p.apvts, P::outGain, "Trim");

    for (auto* c : std::initializer_list<juce::Component*> { &input, &eq, &comp, &sat, &stereo, &limiter, &output })
        masterPage.addAndMakeVisible (c);
    masterPage.addAndMakeVisible (eqCurve); // after eq so it sits on top of the section panel

    // ---------------- drums page
    drumBands.addKnob (p.apvts, P::xoverLow, "Kick | Snare");
    drumBands.addKnob (p.apvts, P::xoverHigh, "Snare | Hats");
    drumBands.setContentLeftInset (560);

    struct BandUi { summit::ui::Section* sec; const char *atk, *sus, *gain, *solo; };
    for (auto& b : { BandUi { &kickSec, P::kickAtk, P::kickSus, P::kickGain, P::kickSolo },
                     BandUi { &snareSec, P::snrAtk, P::snrSus, P::snrGain, P::snrSolo },
                     BandUi { &hatsSec, P::hatAtk, P::hatSus, P::hatGain, P::hatSolo } })
    {
        b.sec->addKnob (p.apvts, b.atk, "Attack");
        b.sec->addKnob (p.apvts, b.sus, "Sustain");
        b.sec->addKnob (p.apvts, b.gain, "Gain");
        b.sec->addHeaderToggle (p.apvts, b.solo, "SOLO");
        b.sec->setActivityStyle (Section::ActivityStyle::bipolar);
    }

    punchSec.addKnob (p.apvts, P::punchThr, "Threshold");
    punchSec.addKnob (p.apvts, P::punchAtk, "Attack");
    punchSec.addKnob (p.apvts, P::punchRel, "Release");
    punchSec.addKnob (p.apvts, P::punchMix, "Mix");
    punchSec.setActivityStyle (Section::ActivityStyle::reduction);

    clipSec.addKnob (p.apvts, P::clipDrive, "Drive");
    clipSec.addKnob (p.apvts, P::clipSoft, "Softness");
    clipSec.setActivityStyle (Section::ActivityStyle::reduction);

    // 808: the sub band of the mix. Meter: how hard the glue is pulling loud notes down
    bass808Sec.addKnob (p.apvts, P::b808Freq, "Freq");
    bass808Sec.addKnob (p.apvts, P::b808Mono, "Mono");
    bass808Sec.addKnob (p.apvts, P::b808Glue, "Glue");
    bass808Sec.addKnob (p.apvts, P::b808Harm, "Harmonics");
    bass808Sec.addKnob (p.apvts, P::b808Char, "Character");
    bass808Sec.addKnob (p.apvts, P::b808Gain, "Gain");
    bass808Sec.setActivityStyle (Section::ActivityStyle::reduction);

    for (auto* c : std::initializer_list<juce::Component*> { &drumBands, &kickSec, &snareSec, &hatsSec, &punchSec, &bass808Sec, &clipSec })
        drumPage.addAndMakeVisible (c);
    drumPage.addAndMakeVisible (bandView);

    // ---------------- contours page
    monitorSec.addKnob (p.apvts, P::elcListen, "Listen");
    monitorSec.addKnob (p.apvts, P::elcRef, "Reference");
    monitorSec.addKnob (p.apvts, P::elcCal, "SPL @ 0 dBFS");
    monitorSec.setContentTopInset (30);
    monitorSec.setContentBottomInset (18); // room for the note under the knobs
    const char* modeNames[3] = { "OFF", "COMPENSATE", "SIMULATE" };
    for (int i = 0; i < 3; ++i)
    {
        auto& b = modeButtons[i];
        b.setButtonText (modeNames[i]);
        b.getProperties().set ("accentToggle", true);
        b.setRadioGroupId (1002, juce::dontSendNotification);
        b.onClick = [this, i]
        {
            if (! modeButtons[i].getToggleState()) return;
            if (auto* prm = proc.apvts.getParameter (P::elcMode))
            {
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (prm->convertTo0to1 ((float) i));
                prm->endChangeGesture();
            }
        };
        contoursPage.addAndMakeVisible (b);
    }
    modeButtons[0].setTooltip ("Monitor EQ off");
    modeButtons[1].setTooltip ("Hear a quiet monitoring level with the balance of the reference level");
    modeButtons[2].setTooltip ("Hear how quiet playback (the Listen level) will sound");
    matchButton.setTooltip ("Set Listen to the program's measured level (needs the SPL calibration to be right)");
    matchButton.onClick = [this]
    {
        if (! contourGraph.hasSignal()) return;
        if (auto* prm = proc.apvts.getParameter (P::elcListen))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 (juce::jlimit (20.0f, 100.0f, contourGraph.getProgramPhon())));
            prm->endChangeGesture();
        }
    };
    monitorNote.setText ("Bypassed automatically when FL Studio renders. Not included in the meters.", juce::dontSendNotification);
    monitorNote.setFont (font (10.5f));
    monitorNote.setColour (juce::Label::textColourId, colours::dimText);
    monitorNote.setJustificationType (juce::Justification::centredLeft);
    for (auto* c : std::initializer_list<juce::Component*> { &contourSec, &monitorSec, &balanceSec })
        contoursPage.addAndMakeVisible (c);
    for (auto* c : std::initializer_list<juce::Component*> { &contourGraph, &balanceView, &matchButton, &monitorNote })
        contoursPage.addAndMakeVisible (c);
    for (auto& b : modeButtons) b.toFront (false);

    // Pages cover the whole content area but only their children take clicks.
    for (auto* pg : { &masterPage, &drumPage, &contoursPage })
    {
        pg->setInterceptsMouseClicks (false, true);
        content.addChildComponent (pg);
    }
    content.addAndMakeVisible (meters);

    // ---------------- header
    for (auto* t : { &masterTab, &drumTab, &contoursTab })
    {
        t->getProperties().set ("accentToggle", true);
        t->setRadioGroupId (1001, juce::dontSendNotification);
        content.addAndMakeVisible (t);
    }
    masterTab.onClick = [this] { if (masterTab.getToggleState()) showPage (0); };
    drumTab.onClick   = [this] { if (drumTab.getToggleState()) showPage (1); };
    contoursTab.onClick = [this] { if (contoursTab.getToggleState()) showPage (2); };

    for (int i = 0; i < p.getNumPrograms(); ++i)
        presetBox.addItem (p.getProgramName (i), i + 1);
    presetBox.setTextWhenNothingSelected ("Presets");
    presetBox.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedId() - 1;
        if (idx >= 0)
            proc.setCurrentProgram (idx);
    };
    content.addAndMakeVisible (presetBox);

    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, P::bypass, bypassButton);
    content.addAndMakeVisible (bypassButton);

    addAndMakeVisible (content);

    setResizable (true, true);
    setResizeLimits (kBaseW * 2 / 3, kBaseH * 2 / 3, kBaseW * 2, kBaseH * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) kBaseW / (double) kBaseH);
    logo1x = juce::ImageCache::getFromMemory (BinaryData::logo_1x_png, BinaryData::logo_1x_pngSize);
    logo2x = juce::ImageCache::getFromMemory (BinaryData::logo_2x_png, BinaryData::logo_2x_pngSize);
    setSize (kBaseW, kBaseH);

    showPage (proc.uiPage.load());
    startTimerHz (30);
}

SummitMasterEditor::~SummitMasterEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void SummitMasterEditor::showPage (int page)
{
    page = juce::jlimit (0, 2, page);
    proc.uiPage.store (page);
    masterPage.setVisible (page == 0);
    drumPage.setVisible (page == 1);
    contoursPage.setVisible (page == 2);
    masterTab.setToggleState (page == 0, juce::dontSendNotification);
    drumTab.setToggleState (page == 1, juce::dontSendNotification);
    contoursTab.setToggleState (page == 2, juce::dontSendNotification);
}

void SummitMasterEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);

    // header is painted here, scaled with the content
    const float s = (float) getWidth() / (float) kBaseW;
    g.addTransform (juce::AffineTransform::scale (s));
    // Title, then the hand-drawn V/O/I/D logo, drawn in the title's ink
    const float midY = 12.0f + kHeaderH * 0.5f;
    const auto titleFont = font (22.0f, true), lineFont = font (22.0f);
    const float w1 = juce::GlyphArrangement::getStringWidth (titleFont, "CRITICAL");
    const float w2 = juce::GlyphArrangement::getStringWidth (lineFont, "LINE");
    g.setColour (colours::text);
    g.setFont (titleFont);
    g.drawText ("CRITICAL", juce::Rectangle<float> (18.0f, midY - 15.0f, w1 + 4.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (colours::accent);
    g.setFont (lineFont);
    g.drawText ("LINE", juce::Rectangle<float> (18.0f + w1 + 9.0f, midY - 15.0f, w2 + 4.0f, 30.0f), juce::Justification::centredLeft);
    const auto& logo = g.getInternalContext().getPhysicalPixelScaleFactor() >= 1.5f ? logo2x : logo1x;
    if (logo1x.isValid() && logo.isValid())
    {
        const float h = (float) kHeaderH - 4.0f, w = h * (float) logo1x.getWidth() / (float) logo1x.getHeight();
        g.setColour (colours::text);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (logo, juce::Rectangle<float> (18.0f + w1 + w2 + 24.0f, midY - h * 0.5f, w, h), juce::RectanglePlacement::stretchToFit, true);
    }

    // Warning whenever the monitor EQ is changing what you hear (shown on every page)
    if (monitorEqWasActive)
    {
        const juce::Rectangle<float> w (590.0f, 12.0f + kHeaderH * 0.5f - 12.0f, 138.0f, 24.0f);
        g.setColour (colours::gr.withAlpha (0.18f));
        g.fillRoundedRectangle (w, 12.0f);
        g.setColour (colours::gr);
        g.drawRoundedRectangle (w, 12.0f, 1.0f);
        g.setFont (font (11.0f, true));
        g.drawText ("MONITOR EQ ON", w, juce::Justification::centred);
    }
}

void SummitMasterEditor::resized()
{
    const float s = (float) getWidth() / (float) kBaseW;
    content.setBounds (0, 0, kBaseW, kBaseH);
    content.setTransform (juce::AffineTransform::scale (s));
    masterPage.setBounds (0, 0, kBaseW, kBaseH);
    drumPage.setBounds (0, 0, kBaseW, kBaseH);
    contoursPage.setBounds (0, 0, kBaseW, kBaseH);

    auto r = juce::Rectangle<int> (0, 0, kBaseW, kBaseH).reduced (12);
    auto header = r.removeFromTop (kHeaderH);
    const int tabY = header.getCentreY() - 12;
    masterTab.setBounds (250, tabY, 96, 24);
    drumTab.setBounds (354, tabY, 96, 24);
    contoursTab.setBounds (458, tabY, 112, 24);
    bypassButton.setBounds (header.removeFromRight (90).withSizeKeepingCentre (90, 26));
    header.removeFromRight (10);
    presetBox.setBounds (header.removeFromRight (220).withSizeKeepingCentre (220, 26));
    r.removeFromTop (6);

    meters.setBounds (r.removeFromRight (250));
    r.removeFromRight (10);
    const int gap = 10;
    const auto left = r; // area shared by both pages

    // ---------------- master page
    {
        auto a = left;
        auto top = a.removeFromTop ((a.getHeight() - gap) / 2);
        a.removeFromTop (gap);
        auto bottom = a;

        input.setBounds (top.removeFromLeft (110));
        top.removeFromLeft (gap);
        eq.setBounds (top);
        eqCurve.setBounds (eq.getBounds().reduced (8).withTrimmedTop (26).withHeight (142));

        const int unit = (bottom.getWidth() - 4 * gap) / 9; // comp gets 4 units, 4 small sections 1.25 each
        comp.setBounds (bottom.removeFromLeft (unit * 4)); bottom.removeFromLeft (gap);
        sat.setBounds (bottom.removeFromLeft (unit + unit / 4)); bottom.removeFromLeft (gap);
        stereo.setBounds (bottom.removeFromLeft (unit + unit / 4)); bottom.removeFromLeft (gap);
        limiter.setBounds (bottom.removeFromLeft (unit + unit / 4)); bottom.removeFromLeft (gap);
        output.setBounds (bottom);
    }

    // ---------------- drums page
    {
        auto a = left;
        drumBands.setBounds (a.removeFromTop (170));
        bandView.setBounds (drumBands.getBounds().reduced (8).withTrimmedTop (26).withWidth (548));
        a.removeFromTop (gap);

        auto bands = a.removeFromTop (220);
        const int bw = (bands.getWidth() - 2 * gap) / 3;
        kickSec.setBounds (bands.removeFromLeft (bw)); bands.removeFromLeft (gap);
        snareSec.setBounds (bands.removeFromLeft (bw)); bands.removeFromLeft (gap);
        hatsSec.setBounds (bands);
        a.removeFromTop (gap);

        // in signal-flow order: Punch, then the 808 band, then the clipper before the limiter
        const int knobW = (a.getWidth() - 2 * gap) / 12;
        punchSec.setBounds (a.removeFromLeft (knobW * 4)); a.removeFromLeft (gap);
        bass808Sec.setBounds (a.removeFromLeft (knobW * 6)); a.removeFromLeft (gap);
        clipSec.setBounds (a);
    }

    // ---------------- contours page
    {
        auto a = left;
        contourSec.setBounds (a.removeFromTop (382));
        contourGraph.setBounds (contourSec.getBounds().reduced (8).withTrimmedTop (26));
        a.removeFromTop (gap);
        monitorSec.setBounds (a.removeFromLeft (540));
        a.removeFromLeft (gap);
        balanceSec.setBounds (a);
        balanceView.setBounds (balanceSec.getBounds().reduced (12).withTrimmedTop (26));

        auto m = monitorSec.getBounds().reduced (12).withTrimmedTop (26);
        auto pills = m.removeFromTop (22);
        modeButtons[0].setBounds (pills.removeFromLeft (64)); pills.removeFromLeft (6);
        modeButtons[1].setBounds (pills.removeFromLeft (118)); pills.removeFromLeft (6);
        modeButtons[2].setBounds (pills.removeFromLeft (100));
        matchButton.setBounds (pills.removeFromRight (130));
        monitorNote.setBounds (monitorSec.getX() + 12, monitorSec.getBottom() - 22, 516, 16);
    }
}

void SummitMasterEditor::timerCallback()
{
    meters.update();
    eqCurve.refresh();
    bandView.refresh();

    auto& m = proc.getMeters();
    float act[3];
    for (int b = 0; b < 3; ++b)
        act[b] = summit::EngineMeters::consume (m.drumBandDb[b], 0.0f);
    bandView.setActivity (act);
    kickSec.setActivity (act[0]);
    snareSec.setActivity (act[1]);
    hatsSec.setActivity (act[2]);
    punchSec.setActivity (summit::EngineMeters::consume (m.punchGrDb, 0.0f));
    clipSec.setActivity (summit::EngineMeters::consume (m.clipDb, 0.0f));
    bass808Sec.setActivity (summit::EngineMeters::consume (m.bass808GrDb, 0.0f));

    if (contoursPage.isVisible())
    {
        contourGraph.update();
        balanceView.setValues (contourGraph.getRegionPhon(), contourGraph.hasSignal());
    }
    const int mode = juce::roundToInt (proc.apvts.getRawParameterValue (P::elcMode)->load());
    for (int i = 0; i < 3; ++i)
        if (modeButtons[i].getToggleState() != (i == mode))
            modeButtons[i].setToggleState (i == mode, juce::dontSendNotification);
    const bool monActive = m.monitorEqActive.load();
    if (monActive != monitorEqWasActive)
    {
        monitorEqWasActive = monActive;
        repaint(); // header warning
    }

    // keep the preset box in sync if the host changed the program
    const int id = proc.getCurrentProgram() + 1;
    if (presetBox.getSelectedId() != id)
        presetBox.setSelectedId (id, juce::dontSendNotification);
}
