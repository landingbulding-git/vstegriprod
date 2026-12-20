#include "PluginEditor.h"
#include "KeyStore.h"

namespace colours
{
    const juce::Colour background { 0xff16181d };
    const juce::Colour panel      { 0xff20232a };
    const juce::Colour accent     { 0xff4fb3ff };
    const juce::Colour text       { 0xffe6e6e6 };
    const juce::Colour dim        { 0xff8a8f98 };
}

//==============================================================================
WaveformView::WaveformView (juce::AudioFormatManager& fm) : thumbnail (512, fm, cache)
{
    thumbnail.addChangeListener (this);
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}

WaveformView::~WaveformView()
{
    thumbnail.removeChangeListener (this);
}

void WaveformView::setFile (const juce::File& f)
{
    file = f;
    if (file.existsAsFile())
        thumbnail.setSource (new juce::FileInputSource (file));
    else
        thumbnail.clear();
    repaint();
}

void WaveformView::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.setColour (colours::panel);
    g.fillRoundedRectangle (area, 6.0f);

    if (thumbnail.getTotalLength() <= 0.0)
    {
        g.setColour (colours::dim);
        g.drawText ("Your sample will appear here", getLocalBounds(), juce::Justification::centred);
        return;
    }

    g.setColour (colours::accent);
    thumbnail.drawChannels (g, getLocalBounds().reduced (8, 20), 0.0, thumbnail.getTotalLength(), 1.0f);

    g.setColour (colours::text);
    g.setFont (13.0f);
    g.drawText (file.getFileName(), getLocalBounds().reduced (8, 2).removeFromTop (18), juce::Justification::centredLeft);
    g.setColour (colours::dim);
    g.drawText ("drag me onto a track  ->", getLocalBounds().reduced (8, 2).removeFromBottom (18),
                juce::Justification::centredRight);
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || ! file.existsAsFile() || e.getDistanceFromDragStart() < 6)
        return;
    dragging = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles (juce::StringArray (file.getFullPathName()), false, this);
}

void WaveformView::mouseUp (const juce::MouseEvent&)
{
    dragging = false;
}

//==============================================================================
PromptSamplerEditor::PromptSamplerEditor (PromptSamplerProcessor& p)
    : AudioProcessorEditor (&p), proc (p), waveform (p.formatManager), settings (p.generator)
{
    title.setText ("PromptSampler", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold)));
    title.setColour (juce::Label::textColourId, colours::text);
    addAndMakeVisible (title);

    bpmLabel.setJustificationType (juce::Justification::centredRight);
    bpmLabel.setColour (juce::Label::textColourId, colours::dim);
    addAndMakeVisible (bpmLabel);

    promptBox.setTextToShowWhenEmpty ("Describe a sound, e.g. \"dirty, vinyl-crackly drum loop, 92 BPM\"", colours::dim);
    promptBox.setFont (juce::Font (juce::FontOptions (16.0f)));
    promptBox.setText (proc.lastPrompt, false);
    promptBox.onReturnKey = [this] { startGeneration(); };
    addAndMakeVisible (promptBox);

    modeBox.addItemList ({ "Auto", "Loop", "One-shot" }, 1);
    modeBox.setSelectedId (1, juce::dontSendNotification);
    modeBox.setTooltip ("Auto lets Claude decide from your words");
    addAndMakeVisible (modeBox);

    barsBox.addItemList ({ "Bars: auto", "1 bar", "2 bars", "4 bars", "8 bars" }, 1);
    barsBox.setSelectedId (1, juce::dontSendNotification);
    addAndMakeVisible (barsBox);

    variationsBox.addItemList ({ "1 take", "2 takes", "3 takes", "4 takes" }, 1);
    variationsBox.setSelectedId (1, juce::dontSendNotification);
    addAndMakeVisible (variationsBox);

    packBox.addItem ("Pack: 1", 1);
    packBox.addItem ("Pack: 4", 4);
    packBox.addItem ("Pack: 8", 8);
    packBox.setSelectedId (1, juce::dontSendNotification);
    packBox.setTooltip ("Cut one paid generation into 4 or 8 loops (Loop mode) or one-shots (kit), billed as one generation.");
    addAndMakeVisible (packBox);

    generateButton.setColour (juce::TextButton::buttonColourId, colours::accent.darker (0.3f));
    generateButton.onClick = [this] { startGeneration(); };
    addAndMakeVisible (generateButton);

    playButton.onClick = [this] { proc.togglePreview(); };
    addAndMakeVisible (playButton);

    settingsButton.onClick = [this] { showSettings (true); };
    addAndMakeVisible (settingsButton);

    openFolderButton.onClick = [this]
    {
        auto file = proc.getSelectedSample();
        if (file.existsAsFile())
            file.revealToUser();
    };
    addAndMakeVisible (openFolderButton);

    updateButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2e7d32));
    updateButton.onClick = [this] { showUpdateMenu(); };
    addChildComponent (updateButton);

    statusLabel.setColour (juce::Label::textColourId, colours::dim);
    addAndMakeVisible (statusLabel);

    addAndMakeVisible (waveform);

    historyList.setColour (juce::ListBox::backgroundColourId, colours::panel);
    historyList.setRowHeight (22);
    addAndMakeVisible (historyList);

    proc.addChangeListener (this);
    refreshFromProcessor();
    settings.onClose = [this] { showSettings (false); };
    addChildComponent (settings);

    setBusy (proc.generator.isBusy(), proc.generator.isBusy() ? "Generating..." : "");
    updateKeyWarning();

    // Look for a newer signed release (at most every 6 hours, shared by all instances).
    juce::Component::SafePointer<PromptSamplerEditor> safeThis (this);
    proc.updater.checkAsync ([safeThis] (Updater::Info info)
    {
        if (safeThis == nullptr || ! info.available)
            return;
        safeThis->updateVersion = info.version;
        safeThis->updateButton.setButtonText (Updater::isScheduled() ? "Update ready" : "Update to " + info.version);
        safeThis->updateButton.setVisible (true);
        safeThis->resized();
    });

    setResizable (true, true);
    setResizeLimits (600, 380, 1400, 1000);
    setSize (760, 480);
    startTimer (500);
}

PromptSamplerEditor::~PromptSamplerEditor()
{
    proc.removeChangeListener (this);
}

void PromptSamplerEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
}

void PromptSamplerEditor::resized()
{
    auto area = getLocalBounds().reduced (12);

    auto top = area.removeFromTop (28);
    bpmLabel.setBounds (top.removeFromRight (160));
    if (updateButton.isVisible())
    {
        top.removeFromRight (8);
        updateButton.setBounds (top.removeFromRight (130).reduced (0, 2));
    }
    title.setBounds (top);
    area.removeFromTop (8);

    auto promptRow = area.removeFromTop (36);
    generateButton.setBounds (promptRow.removeFromRight (110));
    promptRow.removeFromRight (8);
    promptBox.setBounds (promptRow);
    area.removeFromTop (8);

    auto options = area.removeFromTop (26);
    modeBox.setBounds (options.removeFromLeft (110));
    options.removeFromLeft (8);
    barsBox.setBounds (options.removeFromLeft (110));
    options.removeFromLeft (8);
    variationsBox.setBounds (options.removeFromLeft (100));
    options.removeFromLeft (8);
    packBox.setBounds (options.removeFromLeft (90));
    options.removeFromLeft (8);
    settingsButton.setBounds (options.removeFromRight (90));
    area.removeFromTop (6);

    statusLabel.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);

    auto history = area.removeFromRight (juce::jmax (200, area.getWidth() / 3));
    area.removeFromRight (10);
    historyList.setBounds (history);

    auto transport = area.removeFromBottom (30);
    playButton.setBounds (transport.removeFromLeft (80));
    transport.removeFromLeft (8);
    openFolderButton.setBounds (transport.removeFromLeft (110));
    area.removeFromBottom (8);
    waveform.setBounds (area);

    settings.setBounds (getLocalBounds());
}

void PromptSamplerEditor::startGeneration()
{
    const auto prompt = promptBox.getText().trim();
    if (busy || prompt.isEmpty())
        return;

    GenerateRequest request;
    request.prompt = prompt;
    request.mode = modeBox.getSelectedId() == 2 ? "loop" : modeBox.getSelectedId() == 3 ? "oneshot" : "auto";
    const int barChoices[] = { 0, 1, 2, 4, 8 };
    request.bars = barChoices[juce::jlimit (0, 4, barsBox.getSelectedId() - 1)];
    request.variations = juce::jlimit (1, 4, variationsBox.getSelectedId());
    request.pack = juce::jlimit (1, 8, packBox.getSelectedId());
    request.hostBpm = proc.getHostBpm();

    setBusy (true, "Generating");
    juce::Component::SafePointer<PromptSamplerEditor> safe (this);
    proc.generate (request, [safe] (bool ok, juce::String message)
    {
        if (safe == nullptr)
            return;
        safe->setBusy (false, message);
        juce::ignoreUnused (ok);
    });
}

void PromptSamplerEditor::setBusy (bool b, const juce::String& status)
{
    busy = b;
    dots = 0;
    generateButton.setEnabled (! b);
    generateButton.setButtonText (b ? "Working..." : "Generate");
    statusLabel.setText (status, juce::dontSendNotification);
}

void PromptSamplerEditor::showSettings (bool show)
{
    if (show)
    {
        settings.refresh();
        settings.toFront (true);
    }
    settings.setVisible (show);
    if (! show)
        updateKeyWarning();
}

void PromptSamplerEditor::updateKeyWarning()
{
    if (busy)
        return;
    const auto keys = KeyStore::load();
    if (keys.stability.isEmpty() || keys.claude.isEmpty())
        statusLabel.setText (keys.stability.isEmpty() ? "Add your API keys: click Settings."
                                                      : "No Claude key: prompts are sent to Stability as typed. Click Settings to add one.",
                             juce::dontSendNotification);
    else if (statusLabel.getText().containsIgnoreCase ("Settings"))
        statusLabel.setText ("Ready.", juce::dontSendNotification);
}

void PromptSamplerEditor::showUpdateMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Version " + updateVersion + " is available (you have " + Updater::currentVersion() + ")");
    menu.addItem (1, "Update when Studio One closes");
    menu.addItem (2, "Close Studio One and update now");
    menu.addSeparator();
    menu.addItem (3, "What's new (opens GitHub)");

    juce::Component::SafePointer<PromptSamplerEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&updateButton), [safe] (int choice)
    {
        if (safe == nullptr)
            return;
        if (choice == 1)
            safe->startUpdate (false);
        else if (choice == 3)
            juce::URL ("https://github.com/landingbulding-git/vstegriprod/releases/tag/latest").launchInDefaultBrowser();
        else if (choice == 2)
        {
            auto options = juce::MessageBoxOptions()
                               .withIconType (juce::MessageBoxIconType::QuestionIcon)
                               .withTitle ("Close Studio One and update?")
                               .withMessage ("PromptSampler will download the update, then close Studio One. "
                                             "Studio One asks you to save any unsaved songs first.\n\n"
                                             "Windows will ask for permission to install. Studio One reopens when the update is done.")
                               .withButton ("Close and update")
                               .withButton ("Cancel")
                               .withAssociatedComponent (safe.getComponent());
            juce::AlertWindow::showAsync (options, [safe] (int result)
            {
                if (safe != nullptr && result == 1)
                    safe->startUpdate (true);
            });
        }
    });
}

void PromptSamplerEditor::startUpdate (bool closeHostNow)
{
    updateButton.setEnabled (false);
    updateButton.setButtonText ("Downloading...");
    juce::Component::SafePointer<PromptSamplerEditor> safe (this);
    proc.updater.installAsync (closeHostNow, [safe] (bool ok, juce::String message)
    {
        if (safe == nullptr)
            return;
        safe->updateButton.setEnabled (true);
        safe->updateButton.setButtonText (ok ? "Update ready" : "Update to " + safe->updateVersion);
        if (! safe->busy)
            safe->statusLabel.setText (message, juce::dontSendNotification);
    });
}

void PromptSamplerEditor::refreshFromProcessor()
{
    historyList.updateContent();
    const auto selected = proc.getSelectedSample();
    waveform.setFile (selected);
    const int row = proc.getHistory().indexOf (selected.getFullPathName());
    if (row >= 0)
        historyList.selectRow (row, false, true);
    historyList.repaint();
}

void PromptSamplerEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshFromProcessor();
}

void PromptSamplerEditor::timerCallback()
{
    const auto bpm = proc.getHostBpm();
    bpmLabel.setText (bpm > 0.0 ? "Song tempo: " + juce::String (bpm, 1) + " BPM" : "Song tempo: -",
                      juce::dontSendNotification);
    playButton.setButtonText (proc.isPreviewing() ? "Stop" : "Play");

    if (busy)
    {
        dots = (dots + 1) % 4;
        statusLabel.setText (juce::String ("Generating")
                                 + juce::String::repeatedString (".", dots),
                             juce::dontSendNotification);
    }
}

//==============================================================================
int PromptSamplerEditor::getNumRows()
{
    return proc.getHistory().size();
}

void PromptSamplerEditor::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    const auto& history = proc.getHistory();
    if (! juce::isPositiveAndBelow (row, history.size()))
        return;
    if (selected)
        g.fillAll (colours::accent.withAlpha (0.25f));
    g.setColour (colours::text);
    g.setFont (13.0f);
    g.drawText (juce::File (history[row]).getFileNameWithoutExtension(), 6, 0, width - 12, height,
                juce::Justification::centredLeft, true);
}

void PromptSamplerEditor::selectedRowsChanged (int lastRowSelected)
{
    const auto& history = proc.getHistory();
    if (! juce::isPositiveAndBelow (lastRowSelected, history.size()))
        return;
    const juce::File file (history[lastRowSelected]);
    if (file != proc.getSelectedSample())
        proc.selectSample (file);
}

juce::var PromptSamplerEditor::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    const auto& history = proc.getHistory();
    if (rows.isEmpty() || ! juce::isPositiveAndBelow (rows[0], history.size()))
        return {};
    return history[rows[0]];
}

bool PromptSamplerEditor::shouldDropFilesWhenDraggedExternally (const juce::DragAndDropTarget::SourceDetails& details,
                                                                juce::StringArray& files, bool& canMoveFiles)
{
    const juce::File file (details.description.toString());
    if (! file.existsAsFile())
        return false;
    files.add (file.getFullPathName());
    canMoveFiles = false;
    return true;
}
