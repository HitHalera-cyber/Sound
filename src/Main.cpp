#include "Workspace.h"

namespace sound
{
class Window final : public juce::DocumentWindow
{
public:
    Window()
        : DocumentWindow("Sound", juce::Colour(0xff141519), closeButton | minimiseButton | maximiseButton)
    {
        setUsingNativeTitleBar(true);
        setResizable(true, true);
        setResizeLimits(1030, 720, 3400, 2200);
        setContentOwned(new Workspace(), false);
        const auto bounds = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        centreWithSize(std::min(1330, bounds.getWidth()), std::min(870, bounds.getHeight()));
        setVisible(true);
        if (auto* content = getContentComponent())
            content->grabKeyboardFocus();
    }

    void activeWindowStatusChanged() override
    {
        DocumentWindow::activeWindowStatusChanged();
        if (auto* content = getContentComponent(); isActiveWindow() && content && !content->hasKeyboardFocus(true))
            content->grabKeyboardFocus();
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};

class SoundApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Sound"; }
    const juce::String getApplicationVersion() override { return SOUND_VERSION; }
    bool moreThanOneInstanceAllowed() override { return false; }
    void initialise(const juce::String&) override
    {
        installRussianTranslations();
        window = std::make_unique<Window>();
    }
    void shutdown() override
    {
        window.reset();
        juce::LocalisedStrings::setCurrentMappings(nullptr);
    }
    void systemRequestedQuit() override { quit(); }

private:
    std::unique_ptr<Window> window;
};
}

START_JUCE_APPLICATION(sound::SoundApplication)
