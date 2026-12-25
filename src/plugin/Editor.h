#pragma once
#include "Look.h"
#include "Processor.h"
#include "WaveView.h"

namespace aq
{
class Inspector;
class ShotList;
class DragHandle;

inline const juce::String kInfoText =
    "developed by Mohsen Jafari(mh3n.com) from Dahgan(dahgan.com) with brand identity design of Parsegan(parsegan.com). you can check for updates: https://github.com/mh3nj/AQOREA";

class Editor : public juce::AudioProcessorEditor,
               public juce::FileDragAndDropTarget,
               public juce::DragAndDropContainer,
               private juce::ChangeListener,
               private juce::Timer
{
public:
    explicit Editor (Processor&);
    ~Editor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void dragOut (const std::vector<std::uint32_t>& ids);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void timerCallback() override;
    void refresh();
    void applyTheme();
    void chooseFile();
    void confirmReplace (std::function<void()>); // asks first if there is work to lose
    void exportMenu();
    void locateSource();
    void chooseFolder (std::function<void (juce::File)>);
    void button (juce::TextButton&, const juce::String& text, const juce::String& tip, std::function<void()>);
    void showInfo();

    Processor& proc;
    Session& session;
    Look look;
    juce::TooltipWindow tooltips { this, 500 };
    std::unique_ptr<juce::Drawable> mark, wordmark;

    juce::TextButton simple, advanced, undo, redo, info;
    juce::ComboBox theme, tails;
    juce::TextButton import, capture, clear, automatic, transient, musical, texture, extract, exportButton, locate;
    juce::TextButton play, loop, original, context, stop, verify, fit;
    std::unique_ptr<DragHandle> drag;
    juce::Label name, details, status, captureTime;

    WaveView wave;
    std::unique_ptr<ShotList> list;
    std::unique_ptr<Inspector> inspector;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> previewArea, listArea;
    juce::Rectangle<int> progressArea;
    int shownTheme = -1;
    float shownProgress = -1;
    bool laidOutAdvanced = false;
};
}
