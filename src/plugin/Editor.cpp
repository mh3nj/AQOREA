#include "Editor.h"
#include "Panels.h"

namespace aq
{
Editor::Editor (Processor& p) : juce::AudioProcessorEditor (p), proc (p), session (p.session), wave (p.session, look)
{
    setLookAndFeel (&look);
    tooltips.setLookAndFeel (&look);
    list = std::make_unique<ShotList> (session, look, *this);
    inspector = std::make_unique<Inspector> (session, look);
    drag = std::make_unique<DragHandle> (session, look, *this);

    button (simple, "Simple", "Extract and export.", [this] { session.advanced = false; refresh(); resized(); });
    button (advanced, "Advanced", "Detection controls, one-shot editing, MIDI and diagnostics.", [this] { session.advanced = true; refresh(); resized(); });
    simple.setConnectedEdges (juce::Button::ConnectedOnRight);
    advanced.setConnectedEdges (juce::Button::ConnectedOnLeft);
    button (undo, "Undo", "Undo the last one-shot edit (Ctrl/Cmd+Z).", [this] { session.undo(); });
    button (redo, "Redo", "Redo (Ctrl/Cmd+Shift+Z).", [this] { session.redo(); });
    button (info, "i", kInfoText, [this] { showInfo(); });

    for (int i = 0; i < kThemes; ++i) theme.addItem (kPalettes[i].name, i + 1);
    theme.setTooltip ("Colour theme");
    theme.setTitle ("Colour theme");
    theme.onChange = [this] { session.theme = theme.getSelectedId() - 1; refresh(); };
    addAndMakeVisible (theme);

    button (import, "Import", "Open an audio file. You can also drop one on the window.", [this] { chooseFile(); });
    button (capture, "Capture", "Record the plugin input. Nothing is recorded until you press this.", [this]
    {
        if (proc.recorder.isRecording()) { proc.stopCapture(); refresh(); }
        else confirmReplace ([this] { proc.startCapture(); refresh(); });
    });
    button (clear, "Clear", "Remove the source and its one-shots from this session. Files on disk stay.", [this] { confirmReplace ([this] { session.clearSource(); }); });

    juce::TextButton* modes[] = { &transient, &musical, &texture };
    const char* titles[] = { "Transient", "Musical", "Texture" };
    const char* tips[] = { "Drums, percussion, plucks, short effects.", "Piano, guitar, bass, synth notes.", "Pads, vocals, ambience. Check the regions by hand." };
    for (int i = 0; i < 3; ++i)
    {
        button (*modes[i], titles[i], tips[i], [this, i] { session.settings.mode = (Mode) i; refresh(); });
        modes[i]->setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
    }

    button (extract, "Extract", "Find one-shots. Regions you edited by hand are kept.", [this] { session.extract(); });
    button (exportButton, "Export", "Save WAV files (E).", [this] { exportMenu(); });
    button (play, "Play", "Play the selected one-shots (Space).", [this] { session.playSelected (loop.getToggleState()); });
    button (loop, "Loop", "Loop the next Play.", [] {});
    loop.setClickingTogglesState (true);
    button (original, "Source", "Play the whole original recording.", [this] { session.playSource(); });
    button (context, "In context", "Play the source from 1 s before to 1 s after the selection.", [this] { session.playInContext(); });
    button (stop, "Stop", "Stop playback.", [this] { session.stop(); });
    button (verify, "Verify copy", "Export the selection to a temporary file and compare it sample by sample with the source.", [this]
    {
        const auto m = session.verifySelected();
        session.setStatus (m, ! m.startsWith ("Verified"));
    });
    button (fit, "Fit", "Show the whole recording (F). Scroll to zoom, Shift+scroll to move.", [this] { wave.fit(); });

    name.setEditable (false, true);
    name.setTooltip ("Double-click to rename (R).");
    name.onTextChange = [this]
    {
        const auto text = name.getText().trim();
        if (text.isEmpty() || session.find (session.primarySelection()) == nullptr) { refresh(); return; }
        session.beginEdit();
        session.find (session.primarySelection())->name = text.toStdString();
        session.commit();
    };
    details.setJustificationType (juce::Justification::topLeft);
    details.setMinimumHorizontalScale (1.0f);

    for (auto* c : std::initializer_list<juce::Component*> { &wave, list.get(), inspector.get(), drag.get(), &name, &details, &status, &captureTime })
        addAndMakeVisible (c);

    if (auto x = juce::parseXML (juce::String::createStringFromData (BinaryData::mark_svg, BinaryData::mark_svgSize)))
        mark = juce::Drawable::createFromSVG (*x);
    if (auto x = juce::parseXML (juce::String::createStringFromData (BinaryData::wordmark_svg, BinaryData::wordmark_svgSize)))
        wordmark = juce::Drawable::createFromSVG (*x);

    setWantsKeyboardFocus (true);
    // Read first: setting the limits resizes the editor and would overwrite these.
    const int w = session.editorWidth, h = session.editorHeight;
    setResizable (true, true);
    setResizeLimits (940, 620, 2200, 1400);
    session.addChangeListener (this);
    setSize (w, h);
    refresh();
    startTimerHz (30);
}

Editor::~Editor()
{
    // Audio stops with the window so nothing keeps playing unseen.
    session.stop();
    session.removeChangeListener (this);
    tooltips.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void Editor::button (juce::TextButton& b, const juce::String& text, const juce::String& tip, std::function<void()> fn)
{
    b.setButtonText (text);
    b.setTooltip (tip);
    b.onClick = std::move (fn);
    b.setWantsKeyboardFocus (false);
    addAndMakeVisible (b);
}

void Editor::applyTheme()
{
    look.setTheme (session.theme);
    // The wordmark ships in Charcoal Plum; recolour it for the current theme.
    if (auto x = juce::parseXML (juce::String::createStringFromData (BinaryData::wordmark_svg, BinaryData::wordmark_svgSize)))
    {
        wordmark = juce::Drawable::createFromSVG (*x);
        if (wordmark) wordmark->replaceColour (juce::Colour (0xff25232b), rgb (look.p.text));
    }
    if (auto x = juce::parseXML (juce::String::createStringFromData (BinaryData::mark_svg, BinaryData::mark_svgSize)))
    {
        mark = juce::Drawable::createFromSVG (*x);
        if (mark) mark->replaceColour (juce::Colour (0xffd95743), rgb (look.p.accent));
    }
    shownTheme = session.theme;
    sendLookAndFeelChange();
}

void Editor::refresh()
{
    if (shownTheme != session.theme) applyTheme();
    theme.setSelectedId (session.theme + 1, juce::dontSendNotification);
    const bool recording = proc.recorder.isRecording();
    const bool has = session.source != nullptr;
    const bool sel = has && ! session.selection.empty();

    simple.setToggleState (! session.advanced, juce::dontSendNotification);
    advanced.setToggleState (session.advanced, juce::dontSendNotification);
    transient.setToggleState (session.settings.mode == Mode::Transient, juce::dontSendNotification);
    musical.setToggleState (session.settings.mode == Mode::Musical, juce::dontSendNotification);
    texture.setToggleState (session.settings.mode == Mode::Texture, juce::dontSendNotification);
    undo.setEnabled (session.canUndo());
    redo.setEnabled (session.canRedo());
    capture.setButtonText (recording ? "Stop capture" : "Capture");
    capture.setToggleState (recording, juce::dontSendNotification);
    captureTime.setVisible (recording);
    clear.setEnabled (has || ! session.regions.empty());
    extract.setEnabled (has && ! session.analyzing && ! session.loading && ! recording);
    extract.setButtonText (session.analyzing ? "Analysing ..." : "Extract");
    extract.setColour (juce::TextButton::buttonColourId, rgb (look.p.accent));
    extract.setColour (juce::TextButton::textColourOffId, rgb (look.p.onAccent));
    exportButton.setEnabled (has && ! session.exporting);
    for (auto* b : { &play, &context, &verify }) b->setEnabled (sel);
    original.setEnabled (has);
    drag->setEnabled (sel);

    auto* r = session.find (session.primarySelection());
    name.setFont (look.font (17.0f, true));
    name.setText (r != nullptr ? juce::String (r->name) : juce::String ("No one-shot selected"), juce::dontSendNotification);
    name.setEnabled (r != nullptr);
    juce::String d;
    if (r != nullptr && has)
    {
        const double sr = session.source->sampleRate;
        d << formatSeconds ((double) r->size() / sr) << ", starts at " << juce::String ((double) r->start / sr, 3) << " s";
        if (session.selection.size() > 1) d << "  (+" << (int) session.selection.size() - 1 << " more)";
        d << "\n";
        if (r->pitchHz > 0) d << "Pitch " << midiName (hzToMidi (r->pitchHz)) << " (" << juce::String (r->pitchHz, 1) << " Hz)";
        else d << "No clear pitch";
        if (r->midiNote >= 0) d << ", MIDI " << midiName (r->midiNote);
        d << "\n";
        if (r->manual) d << "Set by hand";
        else d << "Confidence " << juce::roundToInt (r->confidence * 100) << "%" << (r->confidence < 0.6f ? ", check the edges" : "");
        if (r->cutByNext) d << "\nOverlaps the next event";
    }
    details.setText (d, juce::dontSendNotification);
    details.setColour (juce::Label::textColourId, rgb (look.p.muted));
    details.setFont (look.font (12.5f));

    juce::String s = session.status;
    if (has && session.source->channels() > proc.getTotalNumOutputChannels() && session.source->channels() > 1)
        s << "  Preview plays channels 1-" << proc.getTotalNumOutputChannels() << " of " << session.source->channels() << "; export keeps all.";
    status.setText (s, juce::dontSendNotification);
    status.setTooltip (s);
    status.setFont (look.font (12.5f));
    status.setColour (juce::Label::textColourId, rgb (session.statusIsError ? look.p.accent : look.p.muted));

    inspector->setVisible (session.advanced);
    inspector->refresh();
    if (laidOutAdvanced != session.advanced) resized();
    wave.refresh();
    list->refresh();
    drag->repaint();
    repaint();
}

void Editor::paint (juce::Graphics& g)
{
    const auto& p = look.p;
    g.fillAll (rgb (p.bg));
    if (mark) mark->drawWithin (g, { 16.0f, 14.0f, 28.0f, 28.0f }, juce::RectanglePlacement::centred, 1.0f);
    if (wordmark) wordmark->drawWithin (g, { 52.0f, 19.0f, 110.0f, 18.0f }, juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid, 1.0f);
    g.setColour (rgb (p.line));
    g.drawHorizontalLine (55, 0.0f, (float) getWidth());
    g.setColour (rgb (p.surface));
    g.fillRect (previewArea);
    if (proc.recorder.isRecording())
    {
        g.setColour (rgb (p.accent));
        g.fillEllipse ((float) captureTime.getX() - 12.0f, (float) captureTime.getBounds().getCentreY() - 4.0f, 8.0f, 8.0f);
    }
}

void Editor::resized()
{
    session.editorWidth = getWidth();
    session.editorHeight = getHeight();
    laidOutAdvanced = session.advanced;
    auto r = getLocalBounds();

    auto header = r.removeFromTop (56).reduced (16, 13);
    info.setBounds (header.removeFromRight (40));
    theme.setBounds (header.removeFromRight (140));
    header.removeFromRight (12);
    redo.setBounds (header.removeFromRight (60));
    header.removeFromRight (6);
    undo.setBounds (header.removeFromRight (60));
    auto seg = juce::Rectangle<int> (getWidth() / 2 - 92, header.getY(), 184, header.getHeight());
    simple.setBounds (seg.removeFromLeft (92));
    advanced.setBounds (seg);

    auto tools = r.removeFromTop (52).reduced (16, 10);
    import.setBounds (tools.removeFromLeft (76)); tools.removeFromLeft (8);
    capture.setBounds (tools.removeFromLeft (108)); tools.removeFromLeft (8);
    clear.setBounds (tools.removeFromLeft (64)); tools.removeFromLeft (20);
    captureTime.setBounds (tools.removeFromLeft (64));
    exportButton.setBounds (tools.removeFromRight (90)); tools.removeFromRight (8);
    extract.setBounds (tools.removeFromRight (120)); tools.removeFromRight (20);
    fit.setBounds (tools.removeFromRight (44)); tools.removeFromRight (12);
    texture.setBounds (tools.removeFromRight (80));
    musical.setBounds (tools.removeFromRight (80));
    transient.setBounds (tools.removeFromRight (84));

    status.setBounds (r.removeFromBottom (28).reduced (12, 2));
    if (session.advanced) { inspector->setBounds (r.removeFromRight (312).withTrimmedLeft (1)); }

    auto bottom = r.removeFromBottom (juce::jlimit (228, 340, getHeight() * 36 / 100));
    wave.setBounds (r.reduced (16, 0));
    bottom.reduce (16, 0);
    bottom.removeFromTop (10);
    previewArea = bottom.removeFromRight (session.advanced && getWidth() < 1080 ? 262 : 290);
    bottom.removeFromRight (10);
    listArea = bottom;
    list->setBounds (listArea);

    auto pv = previewArea.reduced (12, 10);
    name.setBounds (pv.removeFromTop (24));
    drag->setBounds (pv.removeFromBottom (34));
    pv.removeFromBottom (8);
    auto row2 = pv.removeFromBottom (28); pv.removeFromBottom (6);
    auto row1 = pv.removeFromBottom (28); pv.removeFromBottom (6);
    details.setBounds (pv);
    const int third = (row1.getWidth() - 12) / 3;
    play.setBounds (row1.removeFromLeft (third)); row1.removeFromLeft (6);
    stop.setBounds (row1.removeFromLeft (third)); row1.removeFromLeft (6);
    loop.setBounds (row1);
    original.setBounds (row2.removeFromLeft (third)); row2.removeFromLeft (6);
    context.setBounds (row2.removeFromLeft (third)); row2.removeFromLeft (6);
    verify.setBounds (row2);
}

void Editor::timerCallback()
{
    wave.tick();
    if (proc.recorder.isRecording())
    {
        const int s = (int) proc.recorder.seconds();
        captureTime.setText (juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2), juce::dontSendNotification);
    }
    else if (captureTime.isVisible()) refresh();
}

void Editor::confirmReplace (std::function<void()> then)
{
    if (! session.hasUserWork()) { then(); return; }
    const auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon,
        "Replace the current source?", "Your edited, renamed or mapped one-shots will be removed. Export them first to keep them.",
        "Replace", "Cancel", this);
    juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer<Editor> (this), then] (int ok)
    {
        if (safe != nullptr && ok == 1) then();
    });
}

void Editor::showInfo()
{
    const auto options = juce::MessageBoxOptions::makeOptionsOk (juce::MessageBoxIconType::InfoIcon,
        "AQOREA", kInfoText, "OK", this);
    juce::AlertWindow::showAsync (options, [](int) {});
}

void Editor::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Open audio", session.sourceFile.getParentDirectory(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& c) { if (c.getResult().existsAsFile()) confirmReplace ([this, f = c.getResult()] { session.loadFile (f); }); });
}

void Editor::chooseFolder (std::function<void (juce::File)> then)
{
    chooser = std::make_unique<juce::FileChooser> ("Export to folder", session.exportFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [then] (const juce::FileChooser& c) { if (c.getResult() != juce::File()) then (c.getResult()); });
}

void Editor::exportMenu()
{
    juce::PopupMenu m;
    m.setLookAndFeel (&look);
    m.addItem (1, "All one-shots ...", ! session.regions.empty());
    m.addItem (2, "Selected one-shots ...", ! session.selection.empty());
    m.addItem (3, "Original recording ...", session.source != nullptr);
    m.addSeparator();
    m.addItem (4, "Show export folder", session.exportFolder.isDirectory());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (exportButton),
                     [safe = juce::Component::SafePointer<Editor> (this)] (int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto* self = safe.getComponent();
        if (choice == 4) { self->session.exportFolder.revealToUser(); return; }
        self->chooseFolder ([self, choice] (juce::File f)
        {
            if (choice == 3) self->session.exportOriginal (f); else self->session.exportRegions (f, choice == 2);
        });
    });
}

void Editor::dragOut (const std::vector<std::uint32_t>& ids)
{
    const auto files = session.writeDragFiles (ids);
    if (files.isEmpty()) return;
    if (! performExternalDragDropOfFiles (files, false, this))
        session.setStatus ("This system refused the drag. The files are in " + juce::File (files[0]).getParentDirectory().getFullPathName(), true);
}

bool Editor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg")) return true;
    return false;
}

void Editor::filesDropped (const juce::StringArray& files, int, int)
{
    // Our own dragged files must not replace the source.
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg") && ! juce::File (f).isAChildOf (Session::dataFolder().getChildFile ("Dragged")))
        {
            confirmReplace ([this, file = juce::File (f)] { session.loadFile (file); });
            if (files.size() > 1) session.setStatus ("One source at a time. Using " + juce::File (f).getFileName() + ".");
            return;
        }
}

bool Editor::keyPressed (const juce::KeyPress& k)
{
    const bool cmd = k.getModifiers().isCommandDown();
    const auto c = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) k.getKeyCode());
    auto step = [this] (int delta)
    {
        if (session.regions.empty()) return;
        const int i = juce::jlimit (0, (int) session.regions.size() - 1, session.indexOf (session.primarySelection()) + delta);
        session.select (session.regions[(size_t) i].id);
        session.playSelected (false);
    };
    if (k == juce::KeyPress::spaceKey)
    {
        if (session.player.playhead() >= 0) session.stop();
        else if (! session.selection.empty()) session.playSelected (loop.getToggleState());
        else session.playSource();
        return true;
    }
    if (cmd && c == 'z') { if (k.getModifiers().isShiftDown()) session.redo(); else session.undo(); return true; }
    if (cmd && c == 'a') { session.selectAll(); return true; }
    if (cmd && c == 'd') { session.duplicateSelected(); return true; }
    if (cmd) return false;
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { session.removeSelected(); return true; }
    if (k == juce::KeyPress::leftKey || k == juce::KeyPress::upKey) { step (-1); return true; }
    if (k == juce::KeyPress::rightKey || k == juce::KeyPress::downKey) { step (1); return true; }
    if (c == 'e') { exportMenu(); return true; }
    if (c == 'f') { wave.fit(); return true; }
    if (c == 'm') { session.addMarker (wave.sampleAtMouse()); return true; }
    if (c == 'r' && session.find (session.primarySelection()) != nullptr) { name.showEditor(); return true; }
    if (k.getTextCharacter() == '+' || k.getTextCharacter() == '=') { wave.zoom (1.5, (float) wave.getWidth() * 0.5f); return true; }
    if (k.getTextCharacter() == '-') { wave.zoom (1.0 / 1.5, (float) wave.getWidth() * 0.5f); return true; }
    return false;
}
}
