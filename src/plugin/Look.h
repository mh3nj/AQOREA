#pragma once
#include "Palette.h"
#include <BinaryData.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace aq
{
inline juce::Colour rgb (std::uint32_t v) { return juce::Colour (0xff000000u | v); }

class Look : public juce::LookAndFeel_V4
{
public:
    Palette p = kPalettes[0];

    Look()
        : regular (juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_otf, BinaryData::InterRegular_otfSize)),
          semibold (juce::Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_otf, BinaryData::InterSemiBold_otfSize))
    {
        setTheme (0);
    }

    juce::Font font (float h, bool bold = false) const
    {
        return juce::Font (juce::FontOptions (bold ? semibold : regular).withHeight (h));
    }

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override { return f.isBold() ? semibold : regular; }

    void setTheme (int i)
    {
        p = kPalettes[juce::jlimit (0, kThemes - 1, i)];
        setColour (juce::ResizableWindow::backgroundColourId, rgb (p.bg));
        setColour (juce::Label::textColourId, rgb (p.text));
        setColour (juce::Label::textWhenEditingColourId, rgb (p.text));
        setColour (juce::TextEditor::textColourId, rgb (p.text));
        setColour (juce::TextEditor::backgroundColourId, rgb (p.raised));
        setColour (juce::TextEditor::highlightColourId, rgb (p.accent).withAlpha (0.35f));
        setColour (juce::TextEditor::highlightedTextColourId, rgb (p.text));
        setColour (juce::TextEditor::outlineColourId, rgb (p.line));
        setColour (juce::TextEditor::focusedOutlineColourId, rgb (p.accent));
        setColour (juce::CaretComponent::caretColourId, rgb (p.accent));
        setColour (juce::TextButton::buttonColourId, rgb (p.raised));
        setColour (juce::TextButton::buttonOnColourId, rgb (p.accent));
        setColour (juce::TextButton::textColourOffId, rgb (p.text));
        setColour (juce::TextButton::textColourOnId, rgb (p.onAccent));
        setColour (juce::ComboBox::backgroundColourId, rgb (p.raised));
        setColour (juce::ComboBox::textColourId, rgb (p.text));
        setColour (juce::ComboBox::outlineColourId, rgb (p.line));
        setColour (juce::ComboBox::arrowColourId, rgb (p.muted));
        setColour (juce::ComboBox::focusedOutlineColourId, rgb (p.accent));
        setColour (juce::PopupMenu::backgroundColourId, rgb (p.raised));
        setColour (juce::PopupMenu::textColourId, rgb (p.text));
        setColour (juce::PopupMenu::highlightedBackgroundColourId, rgb (p.accent));
        setColour (juce::PopupMenu::highlightedTextColourId, rgb (p.onAccent));
        setColour (juce::Slider::trackColourId, rgb (p.accent));
        setColour (juce::Slider::backgroundColourId, rgb (p.line));
        setColour (juce::Slider::thumbColourId, rgb (p.text));
        setColour (juce::Slider::textBoxTextColourId, rgb (p.text));
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, rgb (p.raised));
        setColour (juce::ToggleButton::textColourId, rgb (p.text));
        setColour (juce::ToggleButton::tickColourId, rgb (p.accent));
        setColour (juce::ToggleButton::tickDisabledColourId, rgb (p.muted));
        setColour (juce::ListBox::backgroundColourId, rgb (p.surface));
        setColour (juce::ScrollBar::thumbColourId, rgb (p.line));
        setColour (juce::TooltipWindow::backgroundColourId, rgb (p.raised));
        setColour (juce::TooltipWindow::textColourId, rgb (p.text));
        setColour (juce::TooltipWindow::outlineColourId, rgb (p.line));
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return font (juce::jmin (13.5f, h * 0.55f), true); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (13.0f); }
    juce::Font getPopupMenuFont() override { return font (13.5f); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = bg;
        if (down) c = c.darker (0.12f); else if (over) c = c.brighter (0.08f);
        if (! b.isEnabled()) c = c.withAlpha (0.45f);
        juce::Path path;
        const int e = b.getConnectedEdgeFlags();
        const bool l = (e & juce::Button::ConnectedOnLeft) != 0, rt = (e & juce::Button::ConnectedOnRight) != 0;
        path.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 5.0f, 5.0f, ! l, ! rt, ! l, ! rt);
        g.setColour (c); g.fillPath (path);
        g.setColour (b.hasKeyboardFocus (false) ? rgb (p.accent) : rgb (p.line));
        g.strokePath (path, juce::PathStrokeType (1.0f));
    }

private:
    juce::Typeface::Ptr regular, semibold;
};
}
