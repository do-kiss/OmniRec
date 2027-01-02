#pragma once
#include "features.hpp"
namespace omnirec {
Info snapshot();
uint64_t connectOverlay(uint64_t combos);
uint32_t setBackground(uint32_t enable);
uint32_t configure(uint64_t request);
uint32_t liveSettings();
uint32_t dotState();
uint32_t menuPacket();
bool recordingOpen();
bool captureRunning();
bool ownMenuVisible();
uint32_t menuWakeSequence();
bool wantsMenuFrame();
bool recordsLayer(VideoLayer layer);
uint32_t videoBadge();
uint64_t hudPacket();
shortcut::Set shortcutConfig();
void replayShortcutInput();
void pauseShortcutInput(unsigned source);
bool sessionEnabled();
uint32_t captureMapping(uint64_t pad);
uint64_t feedbackDeadline(uint64_t now);
bool retainLightService();
bool captureHeld(bool shared,bool allowTap,bool& fast,unsigned& hint,unsigned& event,const shortcut::Set& set);
void shortcutInput(bool down,bool completed,unsigned source=0);
void openingMenu(bool opening);
void menuFrame();
bool indicatorRunning();
bool menuKeys(uint32_t held);
void dotClosed();
void menuAction(uint32_t command);
uint32_t controllerState();
void saveShown();
}
