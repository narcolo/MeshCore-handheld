#pragma once

// Shared interface implemented by every joystick text-entry screen in this
// UI (currently HierarchicalTextEditorScreen and T9GridTextEditorScreen),
// so UITask's four gotoRenameNode()/gotoAddHashtagChannel()/
// gotoComposeChannelMessage()/gotoComposeContactMessage() call sites can
// configure and push whichever one is currently active
// (UITask::activeTextEditor(), driven by NodePrefs::keyboard_style_t9)
// without knowing which concrete editor that is.
//
// Purpose lives here (not on either concrete class) precisely because it's
// shared: both editors dispatch their own finish() on the same four
// meanings, just with their own save/send bodies.

#include <helpers/ui/UIScreen.h>

struct ContactInfo;

class TextEntryScreen : public UIScreen {
public:
  enum class Purpose { RENAME_NODE, ADD_HASHTAG_CHANNEL, COMPOSE_CHANNEL_MESSAGE, COMPOSE_CONTACT_MESSAGE };

  // prefill_utf8: existing text to start from (real UTF-8), or nullptr/""
  // for blank. max_len: caller's application-level cap (e.g. MSG_LOG_TEXT_LEN
  // or a NodePrefs field's size) -- each implementation additionally clamps
  // to its own internal buffer capacity.
  virtual void reset(Purpose purpose, const char* prefill_utf8, int max_len) = 0;
  virtual void setChannelIdx(uint8_t idx) = 0;
  virtual void setRecipient(const ContactInfo& c) = 0;
};
