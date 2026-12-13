#pragma once
// Presets kept by the plugin itself: one list per plugin, shared by the VST3 and
// the standalone app, saved in the user's application data. No file dialogs.
// All calls are for the message thread.
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>

class PresetStore
{
public:
    static constexpr const char* defaultName = "Default";
    static constexpr int longestName = 40;

    // excluded: parameter IDs that presets leave alone, such as the footswitch.
    PresetStore (juce::AudioProcessorValueTreeState& stateToUse, juce::File fileToUse, juce::StringArray excludedIds)
        : state (stateToUse), file (std::move (fileToUse)), excluded (std::move (excludedIds))
    {
    }

    static juce::File defaultFile (const juce::String& company, const juce::String& product)
    {
        auto folder = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        folder = folder.getChildFile ("Application Support");
       #endif
        return folder.getChildFile (company).getChildFile (product).getChildFile ("Presets.xml");
    }

    void setFile (const juce::File& newFile)
    {
        file = newFile;
        refresh();
    }

    // Forget what was read, in case another copy of the plugin changed the list.
    void refresh() { cachedName.clear(); }

    // For a newly opened plugin: start from the saved Default, if there is one.
    // A host that restores a project afterwards overrides this.
    void applySavedDefault()
    {
        if (! hasSavedDefault())
            return;

        std::map<juce::String, float> values;

        if (valuesOf (defaultName, values))
            for (auto* parameter : parameters())
                parameter->setValueNotifyingHost (values[parameter->paramID]);
    }

    // True once Default has been saved over; remove() then brings the original back.
    bool hasSavedDefault() const
    {
        const auto xml = read();
        return xml != nullptr && find (*xml, defaultName) != nullptr;
    }

    static juce::String cleanName (const juce::String& typed)
    {
        return typed.removeCharacters ("\r\n\t").trim().substring (0, longestName).trim();
    }

    // The saved presets other than Default, in alphabetical order.
    juce::StringArray names() const
    {
        juce::StringArray result;

        if (const auto xml = read())
            for (const auto* preset : xml->getChildWithTagNameIterator ("Preset"))
                if (! preset->getStringAttribute ("name").equalsIgnoreCase (defaultName))
                    result.add (preset->getStringAttribute ("name"));

        result.removeEmptyStrings();
        result.sortNatural();
        return result;
    }

    // Default always exists.
    bool exists (const juce::String& name) const
    {
        const auto cleaned = cleanName (name);
        return cleaned.equalsIgnoreCase (defaultName) || names().contains (cleaned, true);
    }

    juce::String current() const
    {
        return state.copyState().getProperty (property, defaultName).toString();
    }

    // Saves the present settings, replacing a preset of the same name, Default included.
    bool save (const juce::String& typed)
    {
        auto name = cleanName (typed);

        if (name.isEmpty())
            return false;

        if (name.equalsIgnoreCase (defaultName))
            name = defaultName;

        juce::InterProcessLock::ScopedLockType lock (writing);
        auto xml = read();

        if (xml == nullptr)
        {
            // Keep a copy of a file that cannot be understood before starting afresh.
            if (file.existsAsFile() && ! file.copyFileTo (file.getSiblingFile ("Presets (unreadable).xml")))
                return false;

            xml = std::make_unique<juce::XmlElement> ("Presets");
        }

        if (auto* old = find (*xml, name))
            xml->removeChildElement (old, true);

        auto* preset = xml->createNewChildElement ("Preset");
        preset->setAttribute ("name", name);

        for (auto* parameter : parameters())
        {
            auto* value = preset->createNewChildElement ("Value");
            value->setAttribute ("id", parameter->paramID);
            value->setAttribute ("v", (double) parameter->convertFrom0to1 (parameter->getValue()));
        }

        if (! write (*xml))
            return false;

        select (name);
        return true;
    }

    // Settings a preset does not mention go to their original values.
    bool load (const juce::String& name)
    {
        std::map<juce::String, float> values;

        if (! valuesOf (name, values))
            return false;

        for (auto* parameter : parameters())
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (values[parameter->paramID]);
            parameter->endChangeGesture();
        }

        select (name);
        return true;
    }

    bool remove (const juce::String& name)
    {
        juce::InterProcessLock::ScopedLockType lock (writing);
        const auto xml = read();

        if (xml == nullptr)
            return false;

        auto* preset = find (*xml, name);

        if (preset == nullptr)
            return false;

        xml->removeChildElement (preset, true);

        if (! write (*xml))
            return false;

        refresh();

        // Removing a saved Default goes back to the original settings.
        if (name.equalsIgnoreCase (defaultName))
        {
            if (current() == defaultName)
                load (defaultName);
        }
        else if (current().equalsIgnoreCase (name))
        {
            select (defaultName);
        }

        return true;
    }

    // True when the settings differ from those of the selected preset.
    bool modified()
    {
        const auto name = current();

        if (name != cachedName)
        {
            cache.clear();
            cachedFound = valuesOf (name, cache);
            cachedSavedDefault = hasSavedDefault();
            cachedName = name;
        }

        if (! cachedFound)
            return true;

        for (auto* parameter : parameters())
            if (std::abs (parameter->getValue() - cache[parameter->paramID]) > 1.0e-4f)
                return true;

        return false;
    }

private:
public:
    // As hasSavedDefault(), without reading the file again; follows modified().
    bool savedDefaultSeen() const { return cachedSavedDefault; }

private:
    std::vector<juce::RangedAudioParameter*> parameters() const
    {
        std::vector<juce::RangedAudioParameter*> result;

        for (auto* p : state.processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
                if (! excluded.contains (ranged->paramID))
                    result.push_back (ranged);

        return result;
    }

    // A preset's settings as normalised (0..1) values.
    bool valuesOf (const juce::String& name, std::map<juce::String, float>& values) const
    {
        for (auto* parameter : parameters())
            values[parameter->paramID] = parameter->getDefaultValue();

        const auto xml = read();
        const auto* preset = xml != nullptr ? find (*xml, name) : nullptr;

        // Without a saved version, Default means the original settings.
        if (preset == nullptr)
            return name == defaultName;

        for (auto* parameter : parameters())
            for (const auto* value : preset->getChildWithTagNameIterator ("Value"))
                if (value->getStringAttribute ("id") == parameter->paramID)
                {
                    const auto stored = (float) value->getDoubleAttribute ("v");

                    if (std::isfinite (stored))
                    {
                        const auto range = parameter->getNormalisableRange();
                        values[parameter->paramID] = parameter->convertTo0to1 (
                            juce::jlimit (range.start, range.end, stored));
                    }
                }

        return true;
    }

    static juce::XmlElement* find (const juce::XmlElement& xml, const juce::String& name)
    {
        for (auto* preset : xml.getChildWithTagNameIterator ("Preset"))
            if (preset->getStringAttribute ("name").equalsIgnoreCase (name))
                return preset;

        return nullptr;
    }

    std::unique_ptr<juce::XmlElement> read() const
    {
        if (! file.existsAsFile())
            return std::make_unique<juce::XmlElement> ("Presets");

        auto xml = juce::XmlDocument::parse (file);

        if (xml == nullptr || ! xml->hasTagName ("Presets"))
            return nullptr;

        return xml;
    }

    bool write (const juce::XmlElement& xml) const
    {
        // writeTo goes through a temporary file, so a failure leaves the old list.
        return file.getParentDirectory().createDirectory().wasOk() && xml.writeTo (file);
    }

    void select (const juce::String& name)
    {
        state.state.setProperty (property, name, nullptr);
        cachedName.clear();
    }

    static constexpr const char* property = "preset";

    juce::AudioProcessorValueTreeState& state;
    juce::File file;
    const juce::StringArray excluded;
    juce::InterProcessLock writing { "PresetStore " + juce::String (file.getFullPathName().hashCode64()) };
    std::map<juce::String, float> cache;
    juce::String cachedName;
    bool cachedFound = false, cachedSavedDefault = false;
};
