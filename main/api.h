#pragma once
#include "desk.h"
#include <functional>

// The "Custom" assistant: speech to text, chat and text to speech straight
// from the board to any service with OpenAI-style addresses. The conversation
// so far goes with every question.
namespace api {
void start(); // after net::setup()
bool ready();
bool set(int field, const char *text);
void web(bool on); // lets the chat service search the web
void probe();  // tries the three services in the background
void forget(); // starts a new conversation
// The settings page for a phone on the same Wi-Fi, open only while the board
// shows its own. Changes need the code on the screen.
void serve(bool on);
unsigned revision();
void snapshot(desk::ApiView &view, desk::Talk &talk);
// As xz::talk(). True when there is an answer, spoken or only written.
bool talk(const int16_t *pcm, int samples, const std::function<bool(const int16_t *, int)> &sink,
          const std::function<bool()> &cancelled);
// Reads a short greeting in the chosen voice. False when nothing was heard;
// the reason is then in the note.
bool sample(const std::function<bool(const int16_t *, int)> &sink, const std::function<bool()> &cancelled);
} // namespace api
