#pragma once
// GPL-2.0, ppkantorski/ovl-sysmodules, include/gui_main.hpp (6f15441).
// Extracted AutoStartToggleListItem for OmniRec. See NOTICE.
class AutoStartToggleListItem : public tsl::elm::ListItem {
public:
    // value is the initial ON/OFF text used in legacy style; it also keeps
    // m_value non-empty so the Switch 2 pill renders before the first poll.
    AutoStartToggleListItem(const std::string& text, const std::string& value)
        : tsl::elm::ListItem(text, value) {}

    virtual ~AutoStartToggleListItem() {}

    // Running state -> slide. Snaps on the first call, animates on later changes.
    void setRunning(bool running) {
        if (m_switchInit && running == m_running)
            return;
        m_running = running;
        triggerSwitchAnim(running);
    }

    // Auto-start state -> circle colour. Snaps on the first call, animates
    // (eased colour blend) on later changes.
    void setAutoStart(bool autoStart) {
        if (m_autoStartInit && autoStart == m_autoStart)
            return;
        m_autoStart = autoStart;
        triggerAutoStartAnim(autoStart);
    }

protected:
    // Reserve the same 48+66 px value slot ToggleListItem reserves so the label
    // truncates correctly and the pill's right edge lands where the ON/OFF text
    // right edge would. In legacy style, defer to the base reservation.
    virtual s32 valueReservedWidth(tsl::gfx::Renderer* renderer) override {
        m_widthsForSwitch2Style = ult::useSwitch2Style;
        if (ult::useSwitch2Style)
            return 48 + 66;
        return tsl::elm::ListItem::valueReservedWidth(renderer);
    }

    // Force a width recalc the frame the global style flips (see base hook).
    virtual bool valueReservedWidthChanged() override {
        return m_widthsForSwitch2Style != ult::useSwitch2Style;
    }

    // The pill owns the right side; never extend the Switch 2 scissor rightward.
    virtual bool switch2ExtendsRight() override {
        return false;
    }

    // Switch 2 -> sliding pill; legacy -> base ON/OFF text (unchanged).
    virtual void drawValue(tsl::gfx::Renderer* renderer, s32 yOffset, bool useClickTextColor) override {
        if (ult::useSwitch2Style)
            drawSwitch(renderer, yOffset);
        else
            tsl::elm::ListItem::drawValue(renderer, yOffset, useClickTextColor);
    }

private:
    // ---- slide machinery (ported from tsl::elm::ToggleListItem) -------------
    // Eased slide parameter p in [0,1] (0 = off/left, 1 = on/right), recomputed
    // every frame so an interrupted slide resumes smoothly from where it was.
    float currentSwitchP() const {
        if (!m_switchInit)
            return m_switchTargetP;
        const u64 elapsed = ult::nowNs() - m_switchAnimStartNs;
        if (elapsed >= kSwitchSlideNs)
            return m_switchTargetP;
        const float prog = static_cast<float>(elapsed) / static_cast<float>(kSwitchSlideNs);
        const float e = prog * prog * (3.0f - 2.0f * prog);   // smoothstep (ease in-out)
        return m_switchAnimFromP + (m_switchTargetP - m_switchAnimFromP) * e;
    }

    // Begin a slide toward newState. First call snaps (no animation); later
    // calls slide from the current position, so a rapid re-toggle reverses
    // smoothly mid-travel.
    void triggerSwitchAnim(bool newState) {
        const float target = newState ? 1.0f : 0.0f;
        if (!m_switchInit) {
            m_switchInit = true;
            m_switchTargetP = m_switchAnimFromP = target;
            m_switchAnimStartNs = 0;
            return;
        }
        if (target == m_switchTargetP)
            return;   // already heading there
        m_switchAnimFromP   = currentSwitchP();   // smooth interrupt from current pos
        m_switchTargetP     = target;
        m_switchAnimStartNs = ult::nowNs();
    }

    // ---- colour-blend machinery (mirrors the slide, for the circle colour) --
    // Eased blend parameter q in [0,1] (1 = auto-start on / green, 0 = off /
    // red), recomputed every frame so an interrupted blend resumes smoothly.
    float currentAutoStartQ() const {
        if (!m_autoStartInit)
            return m_autoStartTargetQ;
        const u64 elapsed = ult::nowNs() - m_autoStartAnimStartNs;
        if (elapsed >= kAutoStartBlendNs)
            return m_autoStartTargetQ;
        const float prog = static_cast<float>(elapsed) / static_cast<float>(kAutoStartBlendNs);
        const float e = prog * prog * (3.0f - 2.0f * prog);   // smoothstep (ease in-out)
        return m_autoStartFromQ + (m_autoStartTargetQ - m_autoStartFromQ) * e;
    }

    // Begin a colour blend toward newState. First call snaps (no animation);
    // later calls blend from the current colour, so a rapid re-toggle reverses
    // smoothly mid-fade.
    void triggerAutoStartAnim(bool newState) {
        const float target = newState ? 1.0f : 0.0f;
        if (!m_autoStartInit) {
            m_autoStartInit = true;
            m_autoStartTargetQ = m_autoStartFromQ = target;
            m_autoStartAnimStartNs = 0;
            return;
        }
        if (target == m_autoStartTargetQ)
            return;   // already heading there
        m_autoStartFromQ       = currentAutoStartQ();   // smooth interrupt from current colour
        m_autoStartTargetQ     = target;
        m_autoStartAnimStartNs = ult::nowNs();
    }

    // 48x26 pill with a sliding 10px circle. The track lerps on<->off with the
    // slide p (running). The circle colour is the SOLE auto-start indicator:
    // it eases between light green (auto-start on) and light red (off) via the
    // blend q, so toggling auto-start fades rather than snaps.
    void drawSwitch(tsl::gfx::Renderer* renderer, s32 yOffset) {
        (void)yOffset;
        static constexpr s32 kTrackW  = 48;
        static constexpr s32 kTrackH  = 26;
        static constexpr s32 kRadius  = kTrackH / 2;     // 13 (uniform pill radius)
        static constexpr s32 kGap     = 3;               // circle inset from track edge
        static constexpr s32 kCircleR = kRadius - kGap;  // 10

        if (!m_switchInit) {  // lazy snap if setRunning was never called yet
            m_switchInit = true;
            m_switchTargetP = m_switchAnimFromP = (m_running ? 1.0f : 0.0f);
            m_switchAnimStartNs = 0;
        }
        if (!m_autoStartInit) {  // lazy snap if setAutoStart was never called yet
            m_autoStartInit = true;
            m_autoStartTargetQ = m_autoStartFromQ = (m_autoStart ? 1.0f : 0.0f);
            m_autoStartAnimStartNs = 0;
        }

        // Right edge aligns with where the ON/OFF text right edge would land
        // (m_maxWidth already reserved kTrackW); vertically centred in the row.
        const s32 trackX = this->getX() + m_maxWidth + 47;
        const s32 trackY = this->getY() + (this->getHeight() - kTrackH + 2) / 2;

        const float p = currentSwitchP();
        const float q = currentAutoStartQ();

        const tsl::Color trackColor =
            tsl::lerpColor(tsl::s2ToggleOnColor, tsl::s2ToggleOffColor, p);  // p=1 on, p=0 off
        // Circle colour eases between light green (on) and light red (off).
        const tsl::Color circleColor =
            tsl::lerpColor(kAutoStartOnColor, kAutoStartOffColor, q);  // q=1 green, q=0 red

        renderer->drawUniformRoundedRect(trackX, trackY, kTrackW, kTrackH, a(trackColor));

        const s32 circleCX = trackX + kRadius
            + static_cast<s32>(p * static_cast<float>(kTrackW - 2 * kRadius) + 0.5f);
        const s32 circleCY = trackY + kRadius;
        renderer->drawCircle(circleCX, circleCY, static_cast<u16>(kCircleR), true, a(circleColor));
    }

    static constexpr u64 kSwitchSlideNs = 150000000ULL;  // 150 ms quick slide
    bool  m_switchInit        = false;
    float m_switchAnimFromP   = 0.0f;
    float m_switchTargetP     = 0.0f;
    u64   m_switchAnimStartNs = 0;

    // Circle colour blend (auto-start). Mirrors the slide constants/fields.
    // Colours are RGBA4444 (each channel 0-15); a() applies the global fade.
    static constexpr u64 kAutoStartBlendNs = 100000000ULL;  // 100 ms colour fade
    static constexpr tsl::Color kAutoStartOnColor  = tsl::Color(15, 15, 15, 15);  // light green
    static constexpr tsl::Color kAutoStartOffColor = 0xF66F;  // light red
    bool  m_autoStartInit        = false;
    float m_autoStartFromQ       = 0.0f;
    float m_autoStartTargetQ     = 0.0f;
    u64   m_autoStartAnimStartNs = 0;

    // Style under which m_maxWidth was last computed; see valueReservedWidthChanged().
    bool m_widthsForSwitch2Style = ult::useSwitch2Style;

    bool m_running   = false;
    bool m_autoStart = false;
};
