// Full-panel "enter your license key" screen, shown instead of the normal editor content until
// this device is licensed (AlignProProcessor::render() is the actual enforcement - a licensed
// device applies delay/polarity/phase correction, an unlicensed one passes audio through
// unchanged at the reported lookahead latency, exactly as if BYPASS were on; this is only the
// UI half). Styled with AlignPro's own theme rather than a bolted-on dialog. Ported from
// SecondOut's LicenseGate.h (Amanorsac Studio/Security/license-integration-for-developers.md).
#pragma once
#include "Theme.h"
#include "../License/LicenseClient.h"
#include <functional>

namespace alignpro_plugin {

class LicenseGate final : public juce::Component {
public:
    explicit LicenseGate(amanorsacstudio::LicenseClient& clientIn) : client_(clientIn) {
        keyBox_.setMultiLine(false);
        // Block 1 is the first four letters of the app id ("alignpro" -> "ALIG"), per
        // AmanorsacLicenseIntegrationStandard.md section 3. The studio confirms the real app id
        // when AlignPro is added to the catalog (section 10); this is the placeholder until then.
        keyBox_.setTextToShowWhenEmpty("ALIG-XXXX-XXXX-XXXX", theme::textFaint);
        keyBox_.setFont(theme::font(16.0f));
        keyBox_.setColour(juce::TextEditor::backgroundColourId, theme::panelRaised);
        keyBox_.setColour(juce::TextEditor::outlineColourId, theme::border);
        keyBox_.setColour(juce::TextEditor::focusedOutlineColourId, theme::accent);
        keyBox_.setColour(juce::TextEditor::textColourId, theme::textPrimary);
        keyBox_.setJustification(juce::Justification::centred);
        keyBox_.onReturnKey = [this] { activate(); };
        addAndMakeVisible(keyBox_);

        activateButton_.getProperties().set("style", "primary");
        activateButton_.onClick = [this] { activate(); };
        addAndMakeVisible(activateButton_);

        deactivateButton_.getProperties().set("style", "ghost");
        deactivateButton_.onClick = [this] { deactivate(); };

        statusLabel_.setJustificationType(juce::Justification::centred);
        statusLabel_.setFont(theme::font(13.0f));
        addAndMakeVisible(statusLabel_);

        closeButton_.getProperties().set("style", "ghost");
        closeButton_.onClick = [this] { if (onClose) onClose(); };
    }

    /// Called from the settings menu ("Manage license...") so an already-licensed user can see
    /// their key or deactivate this device without waiting for the license to expire. Shows a
    /// Close button in that case; the licensing enforcement itself is unaffected either way.
    std::function<void()> onClose;

    void paint(juce::Graphics& g) override {
        g.fillAll(theme::background);
        theme::drawPanel(g, getLocalBounds().toFloat().reduced(40.0f), theme::panel, 14.0f);

        auto card = cardBounds();
        g.setFont(theme::font(28.0f, true));
        g.setColour(theme::textPrimary);
        g.drawText("Activate AlignPro", card.withHeight(40), juce::Justification::centred);

        g.setFont(theme::font(15.0f));
        g.setColour(theme::textDim);
        g.drawText("Enter the license key from your Amanorsac Studio purchase to unlock this device.",
                   card.withY(card.getY() + kTitleH + kGap).withHeight(kSubtitleH), juce::Justification::centred);

        auto footer = getLocalBounds().reduced(80, 0);
        g.setFont(theme::font(12.0f));
        g.setColour(theme::textFaint);
        g.drawText("One license activates a limited number of devices at once - deactivate an old machine "
                   "from within the plugin (below) if you need to move it.",
                   footer.withY(getHeight() - 96).withHeight(48), juce::Justification::centred);

        if (client_.getLicenseKey().isNotEmpty()) {
            g.setFont(theme::font(11.0f));
            g.setColour(theme::textFaint);
            g.drawText("Currently on this device: " + client_.getLicenseKey(),
                       footer.withY(getHeight() - 44).withHeight(20), juce::Justification::centred);
        }
    }

    void resized() override {
        auto card = cardBounds();
        int y = card.getY() + kTitleH + kGap + kSubtitleH + kGap * 2;
        keyBox_.setBounds(card.withY(y).withHeight(kFieldH));
        y += kFieldH + kGap;
        activateButton_.setBounds(card.withY(y).withHeight(kFieldH));
        y += kFieldH + kGap;
        statusLabel_.setBounds(card.withY(y).withHeight(kSubtitleH));

        if (client_.getLicenseKey().isNotEmpty()) {
            deactivateButton_.setBounds(getLocalBounds().withY(getHeight() - 70).withHeight(24).withSizeKeepingCentre(220, 24));
            addAndMakeVisible(deactivateButton_);
        } else {
            removeChildComponent(&deactivateButton_);
        }

        if (client_.isLicensed() && onClose) {
            closeButton_.setBounds(getLocalBounds().removeFromTop(48).removeFromRight(80).reduced(12));
            addAndMakeVisible(closeButton_);
        } else {
            removeChildComponent(&closeButton_);
        }
    }

    /// Called by the editor's poll timer so a manual key entry is not required if a proof is
    /// already valid (e.g. it was just refreshed by the hourly heartbeat).
    void refresh() {
        if (client_.getLicenseKey().isNotEmpty() && keyBox_.getText().isEmpty())
            keyBox_.setText(client_.getLicenseKey(), juce::dontSendNotification);
        resized();
    }

private:
    // Card sizing, design pixels (the editor's fixed 1536x1024 canvas - see Theme.h). The hero
    // block (title/subtitle/field/button/status) is vertically centred in the panel rather than
    // pinned to the top, since this panel is much taller than a typical activation dialog.
    static constexpr int kCardWidth  = 640;
    static constexpr int kTitleH     = 40;
    static constexpr int kSubtitleH  = 28;
    static constexpr int kFieldH     = 44;
    static constexpr int kGap        = 16;

    juce::Rectangle<int> cardBounds() const {
        const int blockH = kTitleH + kGap + kSubtitleH + kGap * 2 + kFieldH + kGap + kFieldH + kGap + kSubtitleH;
        const int y = juce::jmax(96, (getHeight() - blockH) / 2);
        const int x = (getWidth() - kCardWidth) / 2;
        return { x, y, kCardWidth, blockH };
    }

    void activate() {
        const auto key = keyBox_.getText().trim();
        if (key.isEmpty())
            return;

        activateButton_.setEnabled(false);
        statusLabel_.setColour(juce::Label::textColourId, theme::textDim);
        statusLabel_.setText("Checking...", juce::dontSendNotification);

        client_.activate(key, [safe = juce::Component::SafePointer<LicenseGate>(this)](amanorsacstudio::LicenseResult r) {
            auto* self = safe.getComponent();
            if (self == nullptr)
                return;

            self->activateButton_.setEnabled(true);
            if (r.ok) {
                self->statusLabel_.setColour(juce::Label::textColourId, theme::green);
                self->statusLabel_.setText("Activated.", juce::dontSendNotification);
            } else {
                self->statusLabel_.setColour(juce::Label::textColourId, theme::red);
                self->statusLabel_.setText(r.message, juce::dontSendNotification);
            }
            self->resized();
        });
    }

    void deactivate() {
        deactivateButton_.setEnabled(false);
        statusLabel_.setColour(juce::Label::textColourId, theme::textDim);
        statusLabel_.setText("Deactivating...", juce::dontSendNotification);

        client_.deactivateThisDevice([safe = juce::Component::SafePointer<LicenseGate>(this)](amanorsacstudio::LicenseResult r) {
            auto* self = safe.getComponent();
            if (self == nullptr)
                return;
            self->deactivateButton_.setEnabled(true);
            self->statusLabel_.setColour(juce::Label::textColourId, r.ok ? theme::textDim : theme::red);
            self->statusLabel_.setText(r.ok ? "Deactivated. Enter a license key to reactivate." : r.message,
                                       juce::dontSendNotification);
            if (r.ok)
                self->keyBox_.clear();
            self->resized();
        });
    }

    amanorsacstudio::LicenseClient& client_;

    juce::TextEditor keyBox_;
    juce::TextButton activateButton_ { "Activate" };
    juce::TextButton deactivateButton_ { "Deactivate this device" };
    juce::TextButton closeButton_ { "Close" };
    juce::Label statusLabel_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LicenseGate)
};

} // namespace alignpro_plugin
