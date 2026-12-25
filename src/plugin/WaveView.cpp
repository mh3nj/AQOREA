#include "WaveView.h"

namespace aq
{
namespace { constexpr int kRuler = 20, kBar = 10; constexpr float kGrip = 6.0f; }

WaveView::WaveView (Session& s, Look& l) : session (s), look (l)
{
    addAndMakeVisible (canvas);
    addChildComponent (head);
    addAndMakeVisible (bar);
    bar.addListener (this);
    bar.setAutoHide (false);
}

void WaveView::resized()
{
    auto r = getLocalBounds();
    bar.setBounds (r.removeFromBottom (kBar));
    canvas.setBounds (r);
    if (shown) setView (viewStart, spp);
}

void WaveView::refresh()
{
    if (shown != session.source) { shown = session.source; shownPeaks = session.peaks; if (shown) fit(); }
    bar.setVisible (shown != nullptr);
    canvas.repaint();
    repaint();
}

void WaveView::fit()
{
    if (shown) setView (0, (double) shown->length() / std::max (1, getWidth()));
}

void WaveView::setView (double start, double perPixel)
{
    if (! shown) return;
    const double len = (double) shown->length(), w = std::max (1, getWidth());
    spp = juce::jlimit (1.0 / 16.0, std::max (1.0 / 16.0, len / w), perPixel);
    viewStart = juce::jlimit (0.0, std::max (0.0, len - w * spp), start);
    bar.setRangeLimits (0.0, len, juce::dontSendNotification);
    bar.setCurrentRange (viewStart, w * spp, juce::dontSendNotification);
    canvas.repaint();
}

void WaveView::zoom (double factor, float x)
{
    const double anchor = viewStart + x * spp;
    const double next = spp / factor;
    setView (anchor - x * next, next);
}

void WaveView::scrollBarMoved (juce::ScrollBar*, double start) { setView (start, spp); }

Index WaveView::sampleAt (double x) const
{
    if (! shown) return 0;
    return juce::jlimit<Index> (0, shown->length(), (Index) std::llround (viewStart + x * spp));
}

void WaveView::tick()
{
    const Index p = session.player.playhead();
    const bool on = shown != nullptr && p >= 0 && xOf (p) >= 0 && xOf (p) < getWidth();
    head.setVisible (on);
    if (on)
    {
        head.colour = rgb (look.p.text);
        head.setBounds ((int) xOf (p), kRuler, 1, canvas.getHeight() - kRuler);
        head.repaint();
    }
}

void WaveView::paint (juce::Graphics& g) { g.fillAll (rgb (look.p.surface)); }

void WaveView::drawWave (juce::Graphics& g)
{
    const auto& p = look.p;
    const int w = canvas.getWidth(), h = canvas.getHeight();
    g.fillAll (rgb (p.surface));

    if (! shown || shownPeaks == nullptr)
    {
        g.setColour (rgb (p.text));
        g.setFont (look.font (18.0f, true));
        g.drawText (session.loading ? "Loading ..." : "Drop audio here", 0, h / 2 - 26, w, 24, juce::Justification::centred);
        g.setColour (rgb (p.muted));
        g.setFont (look.font (13.0f));
        g.drawText ("WAV, AIFF, FLAC, MP3 or OGG. Or press Capture to record the plugin input.",
                    0, h / 2 + 4, w, 20, juce::Justification::centred);
        return;
    }

    const auto& a = *shown;
    const Index visibleFrom = sampleAt (0), visibleTo = sampleAt (w);

    // Ruler
    const double secPerPx = spp / a.sampleRate;
    double step = 0.0001;
    for (double s : { 0.0001, 0.0002, 0.0005, 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 30.0, 60.0, 300.0 })
    { step = s; if (s / secPerPx >= 70) break; }
    g.setFont (look.font (10.5f));
    for (double t = std::floor (viewStart / a.sampleRate / step) * step; t <= (double) visibleTo / a.sampleRate; t += step)
    {
        const float x = (float) xOf ((Index) (t * a.sampleRate));
        g.setColour (rgb (p.line));
        g.drawVerticalLine ((int) x, (float) kRuler - 4, (float) h);
        g.setColour (rgb (p.muted));
        g.drawText (juce::String (t, step < 0.001 ? 4 : step < 0.01 ? 3 : step < 0.1 ? 2 : 1) + "s",
                    (int) x + 3, 3, 60, 14, juce::Justification::left);
    }

    // Region bands
    for (auto& r : session.regions)
    {
        if (r.end < visibleFrom || r.start > visibleTo) continue;
        const bool sel = session.selection.count (r.id) != 0;
        const float x0 = (float) xOf (r.start), x1 = (float) xOf (r.end);
        g.setColour (sel ? rgb (p.accent).withAlpha (0.16f) : rgb (p.text).withAlpha (0.045f));
        g.fillRect (juce::Rectangle<float> (x0, (float) kRuler, std::max (1.0f, x1 - x0), (float) (h - kRuler)));
    }

    // One thin bar per one-shot, on two rows, so overlapping tails can be seen.
    for (size_t i = 0; i < session.regions.size(); ++i)
    {
        const auto& r = session.regions[i];
        if (r.end < visibleFrom || r.start > visibleTo) continue;
        g.setColour (session.selection.count (r.id) != 0 ? rgb (p.accent) : rgb (p.muted).withAlpha (0.7f));
        const float x0 = (float) xOf (r.start);
        g.fillRect (juce::Rectangle<float> (x0, (float) kRuler + (i % 2 ? 3.0f : 0.0f), std::max (2.0f, (float) xOf (r.end) - x0 - 1.0f), 2.0f));
    }

    // Channels
    const int lanes = std::min (8, a.channels());
    const float laneH = (float) (h - kRuler) / (float) lanes;
    std::vector<std::pair<float, float>> selected;
    for (auto& r : session.regions)
        if (session.selection.count (r.id) != 0) selected.emplace_back ((float) xOf (r.start), (float) xOf (r.end));

    for (int c = 0; c < lanes; ++c)
    {
        const float mid = (float) kRuler + laneH * ((float) c + 0.5f), amp = laneH * 0.46f;
        g.setColour (rgb (p.line));
        g.drawHorizontalLine ((int) mid, 0.0f, (float) w);
        auto colourAt = [&] (float x)
        {
            for (auto& s : selected) if (x >= s.first && x < s.second) return rgb (p.accent);
            return rgb (p.wave);
        };
        if (spp >= 2.0)
        {
            for (int x = 0; x < w; ++x)
            {
                const Index from = (Index) (viewStart + x * spp);
                if (from >= a.length()) break;
                const auto m = shownPeaks->range (a, c, from, (Index) (viewStart + (x + 1) * spp) + 1);
                g.setColour (colourAt ((float) x));
                const float top = mid - juce::jlimit (-1.0f, 1.0f, m.hi) * amp;
                const float bottom = mid - juce::jlimit (-1.0f, 1.0f, m.lo) * amp;
                g.fillRect ((float) x, top, 1.0f, std::max (1.0f, bottom - top));
            }
        }
        else // individual samples
        {
            juce::Path line;
            for (Index i = visibleFrom; i <= std::min (a.length() - 1, visibleTo + 1); ++i)
            {
                const float x = (float) xOf (i), y = mid - juce::jlimit (-1.0f, 1.0f, a.ch[(size_t) c][(size_t) i]) * amp;
                if (i == visibleFrom) line.startNewSubPath (x, y); else line.lineTo (x, y);
                if (spp < 0.2) { g.setColour (colourAt (x)); g.fillEllipse (x - 2, y - 2, 4, 4); }
            }
            g.setColour (rgb (p.wave));
            g.strokePath (line, juce::PathStrokeType (1.0f));
        }
    }
    if (a.channels() > lanes)
    {
        g.setColour (rgb (p.muted));
        g.drawText ("Showing 8 of " + juce::String (a.channels()) + " channels", w - 220, h - 18, 214, 14, juce::Justification::right);
    }

    // Weak candidates (Advanced)
    if (session.advanced)
    {
        g.setColour (rgb (p.muted));
        for (auto s : session.weak)
            if (s >= visibleFrom && s <= visibleTo) g.fillRect ((float) xOf (s), (float) h - 9.0f, 1.0f, 9.0f);
    }

    // Boundaries
    for (auto& r : session.regions)
    {
        if (r.end < visibleFrom || r.start > visibleTo) continue;
        const bool sel = session.selection.count (r.id) != 0;
        const float x0 = (float) xOf (r.start), x1 = (float) xOf (r.end);
        const bool unsure = ! r.manual && r.confidence < 0.6f;
        g.setColour (sel ? rgb (p.accent) : rgb (p.text).withAlpha (0.55f));
        if (unsure && ! sel) // dashed marker: uncertain detection
            for (int y = kRuler; y < h; y += 8) g.fillRect (x0, (float) y, 1.0f, 4.0f);
        else
            g.fillRect (x0, (float) kRuler, sel ? 2.0f : 1.0f, (float) (h - kRuler));
        juce::Path flag;
        flag.addTriangle (x0, (float) kRuler, x0 + 9.0f, (float) kRuler, x0, (float) kRuler + 9.0f);
        g.fillPath (flag);
        if (sel)
        {
            g.fillRect (x1 - 2.0f, (float) kRuler, 2.0f, (float) (h - kRuler));
            g.fillRoundedRectangle (x0 - 4.0f, (float) h - 22.0f, 9.0f, 18.0f, 3.0f);
            g.fillRoundedRectangle (x1 - 5.0f, (float) h - 22.0f, 9.0f, 18.0f, 3.0f);
            if (session.advanced && r.onset > r.start)
            {
                g.setColour (rgb (p.text).withAlpha (0.8f));
                const float xo = (float) xOf (r.onset);
                for (int y = kRuler; y < h; y += 5) g.fillRect (xo, (float) y, 1.0f, 2.0f);
            }
        }
        if (x1 - x0 > 26)
        {
            g.setColour (rgb (p.muted));
            g.setFont (look.font (10.5f));
            g.drawText (juce::String (session.indexOf (r.id) + 1) + (unsure ? " ?" : ""),
                        (int) x0 + 11, kRuler + 1, 40, 13, juce::Justification::left);
        }
    }

    if (grab == Grab::Create && createTo != createFrom)
    {
        const float x0 = (float) xOf (std::min (createFrom, createTo)), x1 = (float) xOf (std::max (createFrom, createTo));
        g.setColour (rgb (p.accent).withAlpha (0.25f));
        g.fillRect (juce::Rectangle<float> (x0, (float) kRuler, x1 - x0, (float) (h - kRuler)));
    }
}

std::pair<WaveView::Grab, std::uint32_t> WaveView::hit (juce::Point<float> at) const
{
    if (! shown) return { Grab::None, 0 };
    // Handles of the selection take priority over neighbouring boundaries.
    for (auto& r : session.regions)
        if (session.selection.count (r.id) != 0)
        {
            if (std::abs (at.x - (float) xOf (r.start)) <= kGrip) return { Grab::Start, r.id };
            if (std::abs (at.x - (float) xOf (r.end)) <= kGrip)   return { Grab::End, r.id };
            if (session.advanced && std::abs (at.x - (float) xOf (r.onset)) <= kGrip) return { Grab::Onset, r.id };
        }
    for (auto& r : session.regions)
        if (std::abs (at.x - (float) xOf (r.start)) <= kGrip) return { Grab::Start, r.id };
    std::uint32_t inside = 0;
    for (auto& r : session.regions)
        if (at.x >= (float) xOf (r.start) && at.x < (float) xOf (r.end)) inside = r.id;
    return { Grab::None, inside };
}

void WaveView::mouseMove (const juce::MouseEvent& e)
{
    lastMouseX = (float) e.x;
    const auto g = hit (e.position).first;
    setMouseCursor (g == Grab::None ? juce::MouseCursor::NormalCursor : juce::MouseCursor::LeftRightResizeCursor);
}

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    lastMouseX = (float) e.x;
    edited = false;
    grab = Grab::None;
    if (! shown) return;
    const auto h = hit (e.position);

    if (e.mods.isPopupMenu())
    {
        const Index at = sampleAt (e.x);
        if (h.second != 0 && session.selection.count (h.second) == 0) session.select (h.second);
        juce::PopupMenu m;
        m.setLookAndFeel (&look);
        m.addItem (1, "Add marker here");
        m.addItem (2, "Split one-shot here", h.second != 0);
        m.addItem (3, "Delete selected", ! session.selection.empty());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                         [safe = juce::Component::SafePointer<WaveView> (this), at, id = h.second] (int choice)
        {
            if (safe == nullptr) return;
            if (choice == 1) safe->session.addMarker (at);
            if (choice == 2) safe->session.splitAt (id, at);
            if (choice == 3) safe->session.removeSelected();
        });
        return;
    }

    grab = h.first;
    grabbed = h.second;
    if (grabbed != 0)
    {
        const bool toggle = e.mods.isCommandDown() || e.mods.isShiftDown();
        if (toggle || session.selection.count (grabbed) == 0) session.select (grabbed, toggle);
        if (grab == Grab::None) session.playSelected (false);
    }
    else
    {
        grab = Grab::Create;
        createFrom = createTo = sampleAt (e.x);
    }
}

void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    lastMouseX = (float) e.x;
    if (! shown) return;
    if (grab == Grab::Create)
    {
        if (e.getDistanceFromDragStart() > 4) createTo = sampleAt (e.x);
        canvas.repaint();
        return;
    }
    if (grab == Grab::None) return;
    auto* r = session.find (grabbed);
    if (r == nullptr) return;
    if (! edited) { session.beginEdit(); edited = true; r = session.find (grabbed); }
    const Index at = sampleAt (e.x);
    if (grab == Grab::Start)
    {
        r->start = std::min (at, r->end - 1);
        r->onset = std::max (r->onset, r->start);
    }
    else if (grab == Grab::End) r->end = r->body = std::max (at, r->start + 1);
    else r->onset = at;
    r->manual = true;
    clampRegion (*r, shown->length());
    canvas.repaint();
}

void WaveView::mouseUp (const juce::MouseEvent&)
{
    if (grab == Grab::Create && std::abs ((double) (createTo - createFrom)) / spp > 4)
        session.addRegion (createFrom, createTo);
    else if (edited) session.commit();
    grab = Grab::None;
    createFrom = createTo = 0;
    canvas.repaint();
}

void WaveView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (shown && hit (e.position).second == 0) session.addMarker (sampleAt (e.x));
}

void WaveView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! shown) return;
    if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
        setView (viewStart - (w.deltaX != 0 ? w.deltaX : w.deltaY) * getWidth() * spp * 0.5, spp);
    else
        zoom (std::pow (2.0, w.deltaY * 1.5), (float) e.x);
}

void WaveView::mouseMagnify (const juce::MouseEvent& e, float scale) { zoom (scale, (float) e.x); }
}
