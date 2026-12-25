#pragma once
#include "Look.h"
#include "Session.h"

namespace aq
{
class WaveView : public juce::Component, private juce::ScrollBar::Listener
{
public:
    WaveView (Session&, Look&);
    void refresh();         // session changed
    void tick();            // playhead
    void fit();
    void zoom (double factor, float aroundX);
    Index sampleAtMouse() const { return sampleAt (lastMouseX); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scale) override;

private:
    enum class Grab { None, Start, End, Onset, Create };
    struct Canvas : juce::Component
    {
        explicit Canvas (WaveView& o) : owner (o) { setInterceptsMouseClicks (false, false); setBufferedToImage (true); }
        void paint (juce::Graphics& g) override { owner.drawWave (g); }
        WaveView& owner;
    };
    struct Head : juce::Component
    {
        Head() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override { g.fillAll (colour); }
        juce::Colour colour;
    };

    void drawWave (juce::Graphics&);
    void scrollBarMoved (juce::ScrollBar*, double) override;
    double xOf (Index s) const { return ((double) s - viewStart) / spp; }
    Index sampleAt (double x) const;
    void setView (double start, double samplesPerPixel);
    std::pair<Grab, std::uint32_t> hit (juce::Point<float>) const;

    Session& session;
    Look& look;
    Canvas canvas { *this };
    Head head;
    juce::ScrollBar bar { false };
    std::shared_ptr<const Audio> shown;
    std::shared_ptr<const Peaks> shownPeaks;
    double viewStart = 0, spp = 100;
    float lastMouseX = 0;
    Grab grab = Grab::None;
    std::uint32_t grabbed = 0;
    bool edited = false;
    Index createFrom = 0, createTo = 0;
};
}
