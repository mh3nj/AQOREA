#pragma once
#include "Editor.h"

namespace aq
{
inline juce::String formatSeconds (double s)
{
    return s < 1.0 ? juce::String (juce::roundToInt (s * 1000.0)) + " ms" : juce::String (s, 2) + " s";
}

class ShotList : public juce::Component, private juce::ListBoxModel
{
public:
    ShotList (Session& s, Look& l, Editor& e) : session (s), look (l), editor (e)
    {
        box.setModel (this);
        box.setRowHeight (26);
        box.setMultipleSelectionEnabled (true);
        addAndMakeVisible (box);
    }

    void resized() override { auto r = getLocalBounds(); r.removeFromTop (24); box.setBounds (r); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (rgb (look.p.surface));
        g.setColour (rgb (look.p.muted));
        g.setFont (look.font (11.0f, true));
        auto r = getLocalBounds().removeFromTop (24).reduced (10, 0);
        g.drawText ("ONE-SHOTS  " + juce::String ((int) session.regions.size()), r.removeFromLeft (200), juce::Justification::centredLeft);
        g.drawText (compact() ? "CONF." : "CONFIDENCE", r.removeFromRight (confWidth()), juce::Justification::centredRight);
        g.drawText ("NOTE", r.removeFromRight (noteWidth()), juce::Justification::centred);
        g.drawText (compact() ? "LEN." : "LENGTH", r.removeFromRight (lengthWidth()), juce::Justification::centredRight);
        g.setColour (rgb (look.p.line));
        g.drawHorizontalLine (23, 0.0f, (float) getWidth());
    }

    void refresh()
    {
        const juce::ScopedValueSetter<bool> guard (updating, true);
        box.updateContent();
        juce::SparseSet<int> sel;
        for (size_t i = 0; i < session.regions.size(); ++i)
            if (session.selection.count (session.regions[i].id) != 0) sel.addRange ({ (int) i, (int) i + 1 });
        box.setSelectedRows (sel, juce::dontSendNotification);
        const int first = session.indexOf (session.primarySelection());
        if (first >= 0 && session.selection.size() == 1) box.scrollToEnsureRowIsOnscreen (first);
        box.repaint();
        repaint();
    }

private:
    bool compact() const    { return getWidth() < 440; }
    int confWidth() const   { return compact() ? 54 : 90; }
    int noteWidth() const   { return compact() ? 38 : 60; }
    int lengthWidth() const { return compact() ? 66 : 80; }

    int getNumRows() override { return (int) session.regions.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= getNumRows()) return;
        const auto& r = session.regions[(size_t) row];
        const auto& p = look.p;
        if (selected) { g.fillAll (rgb (p.raised)); g.setColour (rgb (p.accent)); g.fillRect (0, 0, 3, h); }
        auto a = juce::Rectangle<int> (0, 0, w, h).reduced (10, 0);
        g.setColour (rgb (p.text));
        g.setFont (look.font (13.0f, selected));
        auto right = a.removeFromRight (confWidth());
        auto note = a.removeFromRight (noteWidth());
        auto len = a.removeFromRight (lengthWidth());
        g.drawText (juce::String (r.name), a, juce::Justification::centredLeft, true);
        g.setColour (rgb (p.muted));
        g.setFont (look.font (12.0f));
        const double sr = session.source ? session.source->sampleRate : 0.0;
        g.drawText (sr > 0 ? formatSeconds ((double) r.size() / sr) : juce::String ("-"), len, juce::Justification::centredRight);
        g.drawText (r.midiNote >= 0 ? juce::String (midiName (r.midiNote)) : r.pitchHz > 0 ? juce::String (midiName (hzToMidi (r.pitchHz))) : juce::String ("-"),
                    note, juce::Justification::centred);
        g.drawText (r.manual ? juce::String ("manual") : juce::String (juce::roundToInt (r.confidence * 100)) + "%" + (r.confidence < 0.6f ? " ?" : ""),
                    right, juce::Justification::centredRight);
    }

    void selectedRowsChanged (int) override
    {
        if (updating) return;
        session.selection.clear();
        const auto rows = box.getSelectedRows();
        for (int i = 0; i < rows.size(); ++i)
            if (rows[i] < getNumRows()) session.selection.insert (session.regions[(size_t) rows[i]].id);
        session.sendChangeMessage();
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (row < getNumRows() && ! e.mods.isCommandDown() && ! e.mods.isShiftDown())
        {
            const auto& r = session.regions[(size_t) row];
            session.player.play ({ { r.start, r.end, r.id } }, false);
        }
    }

    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override
    {
        juce::Array<juce::var> ids;
        for (int i = 0; i < rows.size(); ++i)
            if (rows[i] < getNumRows()) ids.add ((int) session.regions[(size_t) rows[i]].id);
        std::vector<std::uint32_t> v;
        for (auto& x : ids) v.push_back ((std::uint32_t) (int) x);
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<juce::Component> (&editor), v]
        {
            if (auto* ed = dynamic_cast<Editor*> (safe.getComponent())) ed->dragOut (v);
        });
        return {};
    }

    void deleteKeyPressed (int) override { session.removeSelected(); }

    Session& session;
    Look& look;
    Editor& editor;
    juce::ListBox box;
    bool updating = false;
};

class DragHandle : public juce::Component, public juce::SettableTooltipClient
{
public:
    DragHandle (Session& s, Look& l, Editor& e) : session (s), look (l), editor (e)
    {
        setTooltip ("Drag the selected one-shots into your DAW or a folder. If your host refuses the drop, use Export.");
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void paint (juce::Graphics& g) override
    {
        const float dash[] = { 4.0f, 3.0f };
        juce::Path box, dashed;
        box.addRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f);
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, box, dash, 2);
        g.setColour (rgb (isMouseOver() ? look.p.accent : look.p.line));
        g.fillPath (dashed);
        g.setColour (rgb (session.selection.empty() ? look.p.muted : look.p.text));
        g.setFont (look.font (13.0f, true));
        g.drawText ("Drag WAV out", getLocalBounds(), juce::Justification::centred);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { sent = false; repaint(); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (sent || e.getDistanceFromDragStart() < 6) return;
        sent = true;
        editor.dragOut ({ session.selection.begin(), session.selection.end() });
    }
    void mouseUp (const juce::MouseEvent&) override { sent = false; }

private:
    Session& session;
    Look& look;
    Editor& editor;
    bool sent = false;
};

// Advanced workspace: one column, three pages.
class Inspector : public juce::Component
{
public:
    Inspector (Session& s, Look& l) : session (s), look (l)
    {
        const char* titles[] = { "Detection", "One-shot", "Info" };
        for (int i = 0; i < 3; ++i)
        {
            auto& t = tabs[i];
            t.setButtonText (titles[i]);
            t.setClickingTogglesState (true);
            t.setRadioGroupId (7);
            t.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
            t.onClick = [this, i] { page = i; refresh(); resized(); repaint(); };
            addAndMakeVisible (t);
        }
        tabs[0].setToggleState (true, juce::dontSendNotification);
        auto& st = session.settings;

        slider (0, "Sensitivity", "Higher finds more events.", 0, 100, 1, " %",
                [&st] { return st.sensitivity * 100.0; }, [&st] (double v) { st.sensitivity = (float) v / 100.0f; });
        slider (0, "Min spacing", "Shortest gap between two events. 0 uses the mode default.", 0, 1000, 5, " ms",
                [&st] { return (double) st.minSpacingMs; }, [&st] (double v) { st.minSpacingMs = (float) v; });
        slider (0, "Longest tail", "Limit for a full tail that runs into later events. Press Extract or switch the tail policy to apply.", 500, 30000, 100, " ms",
                [&st] { return (double) st.maxTailMs; }, [&st] (double v) { st.maxTailMs = (float) v; });
        slider (0, "Threshold window", "Span of the adaptive threshold.", 50, 1000, 10, " ms",
                [&st] { return (double) st.thresholdWindowMs; }, [&st] (double v) { st.thresholdWindowMs = (float) v; });
        combo (0, "FFT window", "Spectral flux analysis size.", { "Auto", "512", "1024", "2048", "4096", "8192" },
               [&st] { return st.fftSize == 0 ? 1 : juce::roundToInt (std::log2 (st.fftSize / 512.0)) + 2; },
               [&st] (int id) { st.fftSize = id == 1 ? 0 : 512 << (id - 2); });
        combo (0, "Analyse channel", "Which channels drive detection. Export always keeps all channels.",
               { "All", "1", "2", "3", "4", "5", "6", "7", "8" },
               [&st] { return st.analysisChannel + 2; }, [&st] (int id) { st.analysisChannel = id - 2; });
        toggle (0, "Vibrato filter", "Ignores small pitch wobble.", [&st] { return st.vibratoFilter; }, [&st] (bool b) { st.vibratoFilter = b; });
        toggle (0, "Pitch analysis", "Suggests a note. Never changes audio.", [&st] { return st.detectPitch; }, [&st] (bool b) { st.detectPitch = b; });
        slider (0, "Pre-roll", "Audio kept before each attack.", 0, 100, 0.5, " ms",
                [&st] { return (double) st.preRollMs; }, [&st] (double v) { st.preRollMs = (float) v; });
        toggle (0, "Trim silence", "Off keeps everything up to the next event.", [&st] { return st.trimSilence; }, [&st] (bool b) { st.trimSilence = b; });
        slider (0, "Silence level", "Tail ends this far below the file peak.", -90, -30, 1, " dB",
                [&st] { return (double) st.silenceDb; }, [&st] (double v) { st.silenceDb = (float) v; });
        slider (0, "Tail padding", "Extra audio kept after the tail.", 0, 500, 5, " ms",
                [&st] { return (double) st.tailPadMs; }, [&st] (double v) { st.tailPadMs = (float) v; });

        auto ms = [this] (Index samples) { return session.source ? (double) samples * 1000.0 / session.source->sampleRate : 0.0; };
        auto samples = [this] (double v) { return session.source ? (Index) std::llround (v * session.source->sampleRate / 1000.0) : (Index) 0; };
        region ("Start", "Start position in the source.", [ms] (const Region& r) { return ms (r.start); },
                [samples] (Region& r, double v) { r.start = std::min (samples (v), r.end - 1); r.onset = std::max (r.onset, r.start); }, " ms", 0.01);
        region ("End", "End position in the source.", [ms] (const Region& r) { return ms (r.end); },
                [samples] (Region& r, double v) { r.end = r.body = std::max (samples (v), r.start + 1); }, " ms", 0.01);
        region ("Pre-roll", "Audio before the attack.", [ms] (const Region& r) { return ms (r.onset - r.start); },
                [samples] (Region& r, double v) { r.start = std::max<Index> (0, r.onset - samples (v)); }, " ms", 0.1);
        region ("Tail", "Audio after the suggested end.", [ms] (const Region& r) { return ms (r.end - r.body); },
                [samples] (Region& r, double v) { r.end = r.body + samples (v); }, " ms", 1.0);
        region ("MIDI note", "Trigger note, -1 for none. 60 is C3. Never retunes the sample.",
                [] (const Region& r) { return (double) r.midiNote; }, [] (Region& r, double v) { r.midiNote = (int) v; }, "", 1.0);
        region ("Velocity low", "Lowest velocity that plays this layer.",
                [] (const Region& r) { return (double) r.velLow; }, [] (Region& r, double v) { r.velLow = juce::jlimit (1, r.velHigh, (int) v); }, "", 1.0);
        region ("Velocity high", "Highest velocity that plays this layer.",
                [] (const Region& r) { return (double) r.velHigh; }, [] (Region& r, double v) { r.velHigh = juce::jlimit (r.velLow, 127, (int) v); }, "", 1.0);
        action (1, "Trim silence", "Shorten the tail to where the sound fades out.", [this] { session.trimSelected(); });
        action (1, "Use suggested note", "Assign the detected pitch as the MIDI trigger.", [this]
        {
            session.beginEdit();
            for (auto& r : session.regions)
                if (session.selection.count (r.id) != 0 && r.pitchHz > 0) r.midiNote = hzToMidi (r.pitchHz);
            session.commit();
        });
        action (1, "Map selection to pads", "Consecutive MIDI notes starting at C1 (36).", [this] { session.mapSelectedToPads (36); });

        combo (2, "Export format", "Match source keeps the bit depth.", { "Match source", "16-bit PCM", "24-bit PCM", "32-bit PCM", "32-bit float", "8-bit PCM" },
               [this] { return session.exportFormat + 2; }, [this] (int id) { session.exportFormat = id - 2; });
        action (2, "Copy source to folder", "Copy the source next to your project and use that copy, so the project can move with it.", [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Copy the source into", session.sourceFile.getParentDirectory());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this] (const juce::FileChooser& c) { if (c.getResult() != juce::File()) session.copySourceTo (c.getResult()); });
        });
        action (2, "Show storage folder", "Captures and dragged files live here. Projects may refer to them, so AQOREA never deletes them.", [this]
        {
            const auto mb = (double) Session::storageBytes() / 1048576.0;
            session.setStatus ("AQOREA files use " + juce::String (mb, 1) + " MB. Delete only what no project of yours still uses.");
            Session::dataFolder().createDirectory();
            Session::dataFolder().revealToUser();
        });
        patternLabel.setText ("File name  {name} {index} {note} {source}", juce::dontSendNotification);
        pattern.setTooltip ("Tokens: {name} {index} {note} {source}");
        pattern.onTextChange = [this] { session.exportPattern = pattern.getText(); };
        addChildComponent (patternLabel); addChildComponent (pattern);
        info.setJustificationType (juce::Justification::topLeft);
        info.setMinimumHorizontalScale (1.0f);
        addChildComponent (info);
    }

    void refresh()
    {
        for (auto& row : rows) if (row->sync) row->sync();
        pattern.setText (session.exportPattern, false);
        juce::String t;
        if (auto a = session.source)
        {
            const char* kinds[] = { "8-bit PCM", "16-bit PCM", "24-bit PCM", "32-bit PCM", "32-bit float", "lossy, decoded" };
            t << "Source\n" << (session.sourceFile != juce::File() ? session.sourceFile.getFileName() : juce::String ("unsaved capture")) << "\n"
              << juce::String (a->sampleRate / 1000.0, 1) << " kHz, " << a->channels() << " ch, " << kinds[(int) a->kind] << "\n"
              << formatSeconds (a->seconds()) << ", " << juce::String (a->length()) << " samples\n\n";
            if (session.analysisMs > 0)
                t << "Analysis\nPeak " << juce::String (session.peakDb, 1) << " dBFS, floor " << juce::String (session.noiseFloorDb, 1) << " dB\n"
                  << "FFT " << session.fftUsed << ", hop " << session.hopUsed << "\n"
                  << juce::String ((int) session.weak.size()) << " weak candidates (ticks under the waveform)\n"
                  << juce::String (session.analysisMs, 0) << " ms\n\n";
            if (auto* r = session.find (session.primarySelection()))
            {
                t << "Selected\nSamples " << juce::String (r->start) << " to " << juce::String (r->end) << "\nAttack at " << juce::String (r->onset) << "\n";
                if (r->pitchHz > 0) t << "Pitch " << juce::String (r->pitchHz, 1) << " Hz\n";
                if (r->cutByNext) t << "Still sounding when the next event starts\n";
            }
        }
        else t = "No source loaded.";
        info.setText (t, juce::dontSendNotification);
        info.setColour (juce::Label::textColourId, rgb (look.p.muted));
        info.setFont (look.font (12.5f));
        patternLabel.setFont (look.font (12.0f));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 10);
        auto head = r.removeFromTop (28);
        const int w = head.getWidth() / 3;
        for (int i = 0; i < 3; ++i) tabs[i].setBounds (i == 2 ? head : head.removeFromLeft (w));
        r.removeFromTop (8);
        // Rows shrink when the window is short so nothing falls off the page.
        int count = 0;
        for (auto& row : rows) count += row->page == page ? 1 : 0;
        const int h = juce::jlimit (22, 32, count > 0 ? r.getHeight() / count : 30);
        for (auto& row : rows)
        {
            const bool on = row->page == page;
            row->control->setVisible (on);
            row->label.setVisible (on && row->labelled);
            if (! on) continue;
            auto line = r.removeFromTop (h).reduced (0, 2);
            row->label.setFont (look.font (12.0f));
            if (row->labelled) row->label.setBounds (line.removeFromLeft (108));
            row->control->setBounds (line);
        }
        patternLabel.setVisible (page == 2); pattern.setVisible (page == 2); info.setVisible (page == 2);
        if (page == 2)
        {
            patternLabel.setBounds (r.removeFromTop (22));
            pattern.setBounds (r.removeFromTop (26));
            r.removeFromTop (10);
            info.setBounds (r);
        }
    }

    void paint (juce::Graphics& g) override { g.fillAll (rgb (look.p.surface)); }

private:
    struct Row
    {
        int page; bool labelled;
        juce::Label label;
        std::unique_ptr<juce::Component> control;
        std::function<void()> sync;
    };

    Row& add (int pg, const juce::String& text, const juce::String& tip, std::unique_ptr<juce::Component> c, bool labelled = true)
    {
        auto row = std::make_unique<Row>();
        row->page = pg; row->labelled = labelled;
        row->label.setText (text, juce::dontSendNotification);
        row->label.setTooltip (tip);
        row->control = std::move (c);
        if (auto* t = dynamic_cast<juce::SettableTooltipClient*> (row->control.get())) t->setTooltip (tip);
        row->control->setTitle (text); // accessibility name
        addChildComponent (row->label);
        addChildComponent (*row->control);
        rows.push_back (std::move (row));
        return *rows.back();
    }

    static std::unique_ptr<juce::Slider> makeSlider (double lo, double hi, double step, const juce::String& suffix)
    {
        auto s = std::make_unique<juce::Slider> (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
        s->setRange (lo, hi, step);
        s->setTextValueSuffix (suffix);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 76, 22);
        s->setScrollWheelEnabled (false);
        return s;
    }

    void slider (int pg, const juce::String& text, const juce::String& tip, double lo, double hi, double step, const juce::String& suffix,
                 std::function<double()> get, std::function<void (double)> set)
    {
        auto s = makeSlider (lo, hi, step, suffix);
        auto* raw = s.get();
        raw->onValueChange = [raw, set] { set (raw->getValue()); };
        add (pg, text, tip, std::move (s)).sync = [raw, get] { raw->setValue (get(), juce::dontSendNotification); };
    }

    // A number box that edits the first selected one-shot.
    void region (const juce::String& text, const juce::String& tip, std::function<double (const Region&)> get,
                 std::function<void (Region&, double)> set, const juce::String& suffix, double step)
    {
        auto l = std::make_unique<juce::Label>();
        l->setEditable (true);
        auto* raw = l.get();
        raw->onTextChange = [this, raw, set]
        {
            if (session.find (session.primarySelection()) == nullptr || session.source == nullptr) return;
            session.beginEdit();
            auto* r = session.find (session.primarySelection());
            set (*r, raw->getText().getDoubleValue());
            r->midiNote = juce::jlimit (-1, 127, r->midiNote);
            r->manual = true;
            clampRegion (*r, session.source->length());
            session.commit();
        };
        add (1, text, tip, std::move (l)).sync = [this, raw, get, suffix, step]
        {
            auto* r = session.find (session.primarySelection());
            raw->setText (r == nullptr ? juce::String ("-") : juce::String (get (*r), step >= 1 ? 0 : step >= 0.1 ? 1 : 2) + suffix, juce::dontSendNotification);
            raw->setColour (juce::Label::backgroundColourId, rgb (look.p.raised));
        };
    }

    void combo (int pg, const juce::String& text, const juce::String& tip, const juce::StringArray& items,
                std::function<int()> get, std::function<void (int)> set)
    {
        auto c = std::make_unique<juce::ComboBox>();
        c->addItemList (items, 1);
        auto* raw = c.get();
        raw->onChange = [raw, set] { set (raw->getSelectedId()); };
        add (pg, text, tip, std::move (c)).sync = [raw, get] { raw->setSelectedId (get(), juce::dontSendNotification); };
    }

    void toggle (int pg, const juce::String& text, const juce::String& tip, std::function<bool()> get, std::function<void (bool)> set)
    {
        auto b = std::make_unique<juce::ToggleButton>();
        auto* raw = b.get();
        raw->onClick = [raw, set] { set (raw->getToggleState()); };
        add (pg, text, tip, std::move (b)).sync = [raw, get] { raw->setToggleState (get(), juce::dontSendNotification); };
    }

    void action (int pg, const juce::String& text, const juce::String& tip, std::function<void()> fn)
    {
        auto b = std::make_unique<juce::TextButton> (text);
        b->onClick = std::move (fn);
        add (pg, text, tip, std::move (b), false);
    }

    Session& session;
    Look& look;
    juce::TextButton tabs[3];
    std::vector<std::unique_ptr<Row>> rows;
    juce::Label patternLabel, info;
    juce::TextEditor pattern;
    std::unique_ptr<juce::FileChooser> chooser;
    int page = 0;
};
}
