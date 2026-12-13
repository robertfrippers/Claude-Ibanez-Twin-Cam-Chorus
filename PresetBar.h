#pragma once
// The strip across the top of the editor: choose, step through, save and delete presets.
#include <juce_gui_basics/juce_gui_basics.h>
#include "Presets.h"

class PresetBar final : public juce::Component, private juce::Timer
{
public:
    static constexpr int height = 42;

    explicit PresetBar (PresetStore& storeToUse) : store (storeToUse)
    {
        for (auto* button : { &previous, &next, &save, &remove, &confirm, &cancel })
        {
            button->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff26262a));
            button->setColour (juce::TextButton::textColourOffId, juce::Colour (0xfff2efe8));
            addChildComponent (button);
        }

        previous.setTitle ("Previous preset");
        next.setTitle ("Next preset");
        box.setTitle ("Preset");
        box.refill = [this] { fill(); };
        box.onChange = [this]
        {
            const int id = box.getSelectedId();

            if (id > 0)
                store.load (box.getItemText (box.indexOfItemId (id)));

            update();
        };
        addChildComponent (box);

        name.setTitle ("Preset name");
        name.setInputRestrictions (PresetStore::longestName);
        name.setSelectAllWhenFocused (true);
        name.setTextToShowWhenEmpty ("Type a name, then press Enter", juce::Colours::grey);
        name.onTextChange = [this] { confirm.setButtonText ("OK"); };
        name.onReturnKey = [this] { finishSaving(); };
        name.onEscapeKey = [this] { setNaming (false); };
        addChildComponent (name);

        previous.onClick = [this] { step (-1); };
        next.onClick = [this] { step (1); };
        save.onClick = [this] { setNaming (true); };
        confirm.onClick = [this] { finishSaving(); };
        cancel.onClick = [this] { setNaming (false); };
        remove.onClick = [this]
        {
            // The first press asks; a second within three seconds deletes, or on
            // Default brings back the original settings.
            if (askingFor == 0)
            {
                remove.setButtonText ("SURE?");
                askingFor = 30;
                return;
            }

            store.remove (store.current());
            stopAsking();
            update();
        };

        fill();
        setNaming (false);
        startTimerHz (10);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0d0d0f));
        g.setColour (juce::Colour (0xfff2efe8));
        g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        g.drawText ("PRESET", 14, 0, 56, height, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (10, 7);
        area.removeFromLeft (62);
        auto naming = area;
        previous.setBounds (area.removeFromLeft (30));
        area.removeFromLeft (4);
        remove.setBounds (area.removeFromRight (70));
        area.removeFromRight (6);
        save.setBounds (area.removeFromRight (64));
        area.removeFromRight (10);
        next.setBounds (area.removeFromRight (30));
        area.removeFromRight (4);
        box.setBounds (area);

        cancel.setBounds (naming.removeFromRight (74));
        naming.removeFromRight (6);
        confirm.setBounds (naming.removeFromRight (90));
        naming.removeFromRight (10);
        name.setBounds (naming);
    }

private:
    // Reads the list again each time it opens, in case another copy of the plugin changed it.
    struct List final : juce::ComboBox
    {
        std::function<void()> refill;

        void showPopup() override
        {
            if (refill != nullptr)
                refill();

            juce::ComboBox::showPopup();
        }
    };

    void fill()
    {
        store.refresh();
        box.clear (juce::dontSendNotification);
        box.addItem (PresetStore::defaultName, 1);
        const auto saved = store.names();

        if (! saved.isEmpty())
            box.addSeparator();

        for (int i = 0; i < saved.size(); ++i)
            box.addItem (saved[i], i + 2);

        update();
    }

    // Shows the selected preset, with a star once the settings have moved away from it.
    void update()
    {
        const auto current = store.current();
        const bool changed = store.modified();
        const bool onDefault = current == PresetStore::defaultName;
        remove.setEnabled (! onDefault || store.savedDefaultSeen());

        if (askingFor == 0)
            remove.setButtonText (onDefault ? "RESET" : "DELETE");

        if (box.isPopupActive())
            return;

        int match = 0;

        for (int i = 0; i < box.getNumItems(); ++i)
            if (box.getItemText (i) == current)
                match = box.getItemId (i);

        if (! changed && match != 0)
        {
            if (box.getSelectedId() != match)
                box.setSelectedId (match, juce::dontSendNotification);
        }
        else
        {
            const auto text = changed ? current + " *" : current;

            if (box.getText() != text || box.getSelectedId() != 0)
                box.setText (text, juce::dontSendNotification);
        }
    }

    void step (int direction)
    {
        fill();
        auto all = store.names();
        all.insert (0, PresetStore::defaultName);
        const int at = juce::jmax (0, all.indexOf (store.current()));
        store.load (all[(at + direction + all.size()) % all.size()]);
        update();
    }

    void setNaming (bool shouldName)
    {
        stopAsking();

        for (auto* c : std::initializer_list<juce::Component*> { &previous, &next, &box, &save, &remove })
            c->setVisible (! shouldName);

        for (auto* c : std::initializer_list<juce::Component*> { &name, &confirm, &cancel })
            c->setVisible (shouldName);

        confirm.setButtonText ("OK");

        if (shouldName)
        {
            name.setText (store.current(), false);

            if (isShowing())
                name.grabKeyboardFocus();
        }
        else
        {
            fill();
        }
    }

    void finishSaving()
    {
        const auto chosen = PresetStore::cleanName (name.getText());

        if (chosen.isEmpty())
        {
            confirm.setButtonText ("NEW NAME");
            return;
        }

        // A name already in use needs a second press.
        if (store.exists (chosen) && confirm.getButtonText() != "REPLACE?")
        {
            confirm.setButtonText ("REPLACE?");
            return;
        }

        if (store.save (chosen))
            setNaming (false);
        else
            confirm.setButtonText ("FAILED");
    }

    void stopAsking()
    {
        askingFor = 0;
        remove.setButtonText (store.current() == PresetStore::defaultName ? "RESET" : "DELETE");
    }

    void timerCallback() override
    {
        if (askingFor > 0 && --askingFor == 0)
            stopAsking();

        if (box.isVisible())
            update();
    }

    PresetStore& store;
    List box;
    juce::TextEditor name;
    juce::TextButton previous { "<" }, next { ">" }, save { "SAVE" }, remove { "DELETE" },
        confirm { "OK" }, cancel { "CANCEL" };
    int askingFor = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetBar)
};
