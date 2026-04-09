/*
 * Richard GUI - A minimal multi-process GUI stack for native Linux.
 * Copyright (C) 2026  Richard Qin
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "rgui/client/runtime.h"
#include "rgui/common/ascii_bitmap_font.h"
#include "rgui/common/runtime_paths.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <linux/input-event-codes.h>

namespace {

constexpr std::uint32_t kBgColor = 0xFF08110AU;
constexpr std::uint32_t kTextColor = 0xFF5FFF7AU;
constexpr std::uint32_t kHeaderColor = 0xFF8AFF9DU;
constexpr std::uint32_t kBorderColor = 0xFF1C3B25U;
constexpr auto kIdleSleep = std::chrono::milliseconds(4);

constexpr rgui::common::u32 kInputModifierShift = 1U << 0;
constexpr rgui::common::u32 kInputModifierCtrl = 1U << 1;
constexpr rgui::common::u32 kInputModifierCapsLock = 1U << 4;

struct TerminalState {
  std::deque<std::string> lines;
  std::string input;
  bool should_exit = false;
};

void PutPixel(rgui::client::ICanvas* canvas, int x, int y, std::uint32_t argb) {
  if (canvas == nullptr || x < 0 || y < 0) {
    return;
  }
  if (x >= static_cast<int>(canvas->Width()) || y >= static_cast<int>(canvas->Height())) {
    return;
  }

  auto* pixels = static_cast<std::uint8_t*>(canvas->Pixels());
  const std::size_t offset =
      static_cast<std::size_t>(y) * static_cast<std::size_t>(canvas->StrideBytes()) +
      static_cast<std::size_t>(x) * sizeof(std::uint32_t);
  std::memcpy(pixels + offset, &argb, sizeof(argb));
}

void FillRect(rgui::client::ICanvas* canvas, rgui::common::Rect rect, std::uint32_t color) {
  if (canvas == nullptr) {
    return;
  }

  const int left = std::max(0, rect.x);
  const int top = std::max(0, rect.y);
  const int right = std::min(rect.x + static_cast<int>(rect.width), static_cast<int>(canvas->Width()));
  const int bottom = std::min(rect.y + static_cast<int>(rect.height), static_cast<int>(canvas->Height()));
  if (right <= left || bottom <= top) {
    return;
  }

  for (int y = top; y < bottom; ++y) {
    for (int x = left; x < right; ++x) {
      PutPixel(canvas, x, y, color);
    }
  }
}

void DrawGlyph(rgui::client::ICanvas* canvas, int x, int y, char ch, std::uint32_t color) {
  const auto* glyph = rgui::common::GetAsciiGlyph8x8(static_cast<unsigned char>(ch));
  for (int row = 0; row < rgui::common::kAsciiBitmapFont8x8Height; ++row) {
    for (int col = 0; col < rgui::common::kAsciiBitmapFont8x8Width; ++col) {
      if ((glyph[row] & (1U << col)) == 0U) {
        continue;
      }
      PutPixel(canvas, x + col, y + row, color);
    }
  }
}

void DrawString(rgui::client::ICanvas* canvas, int x, int y, std::string_view text, std::uint32_t color) {
  int pen_x = x;
  for (char ch : text) {
    DrawGlyph(canvas, pen_x, y, ch, color);
    pen_x += rgui::common::kAsciiBitmapFont8x8Width + 1;
  }
}

void PushLine(TerminalState* term, const std::string& line, std::size_t max_keep = 512U) {
  if (term == nullptr) {
    return;
  }
  term->lines.push_back(line);
  while (term->lines.size() > max_keep) {
    term->lines.pop_front();
  }
}

void EmitWrapped(TerminalState* term, std::string_view text, std::size_t columns) {
  if (term == nullptr) {
    return;
  }
  if (columns == 0U) {
    PushLine(term, std::string(text));
    return;
  }

  std::size_t i = 0;
  while (i < text.size()) {
    const std::size_t count = std::min(columns, text.size() - i);
    PushLine(term, std::string(text.substr(i, count)));
    i += count;
  }
  if (text.empty()) {
    PushLine(term, "");
  }
}

void ExecuteCommand(TerminalState* term, std::string_view command_line, std::size_t columns) {
  if (term == nullptr) {
    return;
  }

  std::string command_text(command_line);
  PushLine(term, "> " + command_text);

  std::istringstream iss(command_text);
  std::string cmd;
  iss >> cmd;
  if (cmd.empty()) {
    return;
  }

  if (cmd == "help") {
    EmitWrapped(term, "commands: help clear echo about exit", columns);
    return;
  }
  if (cmd == "clear") {
    term->lines.clear();
    return;
  }
  if (cmd == "about") {
    EmitWrapped(term, "Richard GUI demo terminal", columns);
    EmitWrapped(term, "type help to list commands", columns);
    return;
  }
  if (cmd == "echo") {
    std::string rest;
    std::getline(iss, rest);
    if (!rest.empty() && rest.front() == ' ') {
      rest.erase(rest.begin());
    }
    EmitWrapped(term, rest, columns);
    return;
  }
  if (cmd == "exit") {
    term->should_exit = true;
    return;
  }

  EmitWrapped(term, "unknown command: " + cmd, columns);
}

bool IsPressOrRepeat(const rgui::client::WindowInputEvent& event) {
  return event.state == 1U || event.state == 2U;
}

bool ToPrintableAscii(rgui::common::u32 keycode,
                      rgui::common::u32 modifiers,
                      char* out_char) {
  if (out_char == nullptr) {
    return false;
  }

  const bool shift = (modifiers & kInputModifierShift) != 0U;
  const bool caps = (modifiers & kInputModifierCapsLock) != 0U;

  if (keycode >= KEY_A && keycode <= KEY_Z) {
    const bool upper = shift ^ caps;
    const char base = upper ? 'A' : 'a';
    *out_char = static_cast<char>(base + static_cast<char>(keycode - KEY_A));
    return true;
  }

  if (keycode >= KEY_1 && keycode <= KEY_9) {
    static constexpr char kPlain[] = "123456789";
    static constexpr char kShifted[] = "!@#$%^&*(";
    const int idx = static_cast<int>(keycode - KEY_1);
    *out_char = shift ? kShifted[idx] : kPlain[idx];
    return true;
  }
  if (keycode == KEY_0) {
    *out_char = shift ? ')' : '0';
    return true;
  }

  switch (keycode) {
  case KEY_SPACE:
    *out_char = ' ';
    return true;
  case KEY_MINUS:
    *out_char = shift ? '_' : '-';
    return true;
  case KEY_EQUAL:
    *out_char = shift ? '+' : '=';
    return true;
  case KEY_LEFTBRACE:
    *out_char = shift ? '{' : '[';
    return true;
  case KEY_RIGHTBRACE:
    *out_char = shift ? '}' : ']';
    return true;
  case KEY_BACKSLASH:
    *out_char = shift ? '|' : '\\';
    return true;
  case KEY_SEMICOLON:
    *out_char = shift ? ':' : ';';
    return true;
  case KEY_APOSTROPHE:
    *out_char = shift ? '"' : '\'';
    return true;
  case KEY_GRAVE:
    *out_char = shift ? '~' : '`';
    return true;
  case KEY_COMMA:
    *out_char = shift ? '<' : ',';
    return true;
  case KEY_DOT:
    *out_char = shift ? '>' : '.';
    return true;
  case KEY_SLASH:
    *out_char = shift ? '?' : '/';
    return true;
  default:
    return false;
  }
}

void HandleKeyEvent(TerminalState* term,
                    const rgui::client::WindowInputEvent& event,
                    std::size_t columns,
                    bool* out_dirty) {
  if (term == nullptr || out_dirty == nullptr || !IsPressOrRepeat(event)) {
    return;
  }

  if ((event.modifiers & kInputModifierCtrl) != 0U && event.keycode == KEY_L) {
    term->lines.clear();
    *out_dirty = true;
    return;
  }

  if (event.keycode == KEY_BACKSPACE) {
    if (!term->input.empty()) {
      term->input.pop_back();
      *out_dirty = true;
    }
    return;
  }

  if (event.keycode == KEY_ENTER) {
    ExecuteCommand(term, term->input, columns);
    term->input.clear();
    *out_dirty = true;
    return;
  }

  if (event.keycode == KEY_TAB) {
    term->input.push_back(' ');
    term->input.push_back(' ');
    *out_dirty = true;
    return;
  }

  char printable = '\0';
  if (ToPrintableAscii(event.keycode, event.modifiers, &printable)) {
    term->input.push_back(printable);
    *out_dirty = true;
  }
}

void RenderTerminal(rgui::client::ICanvas* canvas, const TerminalState& term) {
  if (canvas == nullptr) {
    return;
  }

  FillRect(canvas,
           {.x = 0, .y = 0, .width = canvas->Width(), .height = canvas->Height()},
           kBgColor);

  FillRect(canvas, {.x = 0, .y = 0, .width = canvas->Width(), .height = 18}, 0xFF102317U);
  DrawString(canvas, 4, 5, "Richard Terminal", kHeaderColor);

  FillRect(canvas,
           {.x = 0, .y = 18, .width = canvas->Width(), .height = 1},
           kBorderColor);

  constexpr int kCharAdvance = rgui::common::kAsciiBitmapFont8x8Width + 1;
  constexpr int kLineHeight = rgui::common::kAsciiBitmapFont8x8Height + 2;
  constexpr int kLeftPadding = 4;
  constexpr int kTopPadding = 24;
  constexpr int kBottomPadding = 4;

  const int width = static_cast<int>(canvas->Width());
  const int height = static_cast<int>(canvas->Height());
  const std::size_t columns = (width > kLeftPadding * 2)
      ? static_cast<std::size_t>((width - kLeftPadding * 2) / kCharAdvance)
      : 0U;
  const int max_rows = (height > (kTopPadding + kBottomPadding))
      ? (height - kTopPadding - kBottomPadding) / kLineHeight
      : 0;
  if (columns == 0U || max_rows <= 0) {
    return;
  }

  std::vector<std::string> wrapped;
  wrapped.reserve(term.lines.size() + 1U);
  for (const std::string& line : term.lines) {
    if (line.empty()) {
      wrapped.push_back("");
      continue;
    }
    std::size_t i = 0;
    while (i < line.size()) {
      const std::size_t count = std::min(columns, line.size() - i);
      wrapped.push_back(line.substr(i, count));
      i += count;
    }
  }

  const std::string prompt_line = "$ " + term.input + "_";
  if (prompt_line.empty()) {
    wrapped.push_back("");
  } else {
    std::size_t i = 0;
    while (i < prompt_line.size()) {
      const std::size_t count = std::min(columns, prompt_line.size() - i);
      wrapped.push_back(prompt_line.substr(i, count));
      i += count;
    }
  }

  const int total_rows = static_cast<int>(wrapped.size());
  const int start_row = std::max(0, total_rows - max_rows);
  int y = kTopPadding;
  for (int i = start_row; i < total_rows; ++i) {
    DrawString(canvas, kLeftPadding, y, wrapped[static_cast<std::size_t>(i)], kTextColor);
    y += kLineHeight;
  }
}

} // namespace

int main() {
  auto runtime = rgui::client::CreateClientRuntime();
  if (!runtime) {
    std::cerr << "failed to create client runtime\n";
    return EXIT_FAILURE;
  }

  const std::string socket_path = rgui::common::ResolveIpcSocketPath();
  const rgui::common::Status connect_status = runtime->Connect(socket_path, "demo_terminal");
  if (!connect_status.ok()) {
    std::cerr << "terminal connect failed: " << connect_status.message() << "\n";
    return EXIT_FAILURE;
  }

  rgui::client::IWindow* window = runtime->CreateWindow(
      {.x = 180, .y = 120, .width = 640, .height = 360}, 0);
  if (window == nullptr) {
    std::cerr << "terminal create window failed\n";
    return EXIT_FAILURE;
  }

  const rgui::common::Status title_status = window->SetTitle("Terminal");
  if (!title_status.ok()) {
    std::cerr << "terminal set title failed: " << title_status.message() << "\n";
    return EXIT_FAILURE;
  }

  TerminalState terminal{};
  PushLine(&terminal, "Richard GUI minimal terminal");
  PushLine(&terminal, "type help for commands");

  bool dirty = true;
  while (true) {
    const rgui::common::Status pump_status = runtime->PumpOnce();
    if (!pump_status.ok()) {
      const std::string_view message = pump_status.message();
      if (message == "server requested window close" ||
          message == "server requested client shutdown") {
        return EXIT_SUCCESS;
      }
      std::cerr << "terminal pump failed: " << message << "\n";
      return EXIT_FAILURE;
    }

    const int width = static_cast<int>(window->Canvas()->Width());
    const std::size_t columns = (width > 8)
        ? static_cast<std::size_t>((width - 8) / (rgui::common::kAsciiBitmapFont8x8Width + 1))
        : 0U;

    const auto events = window->ConsumeInputEvents();
    for (const auto& event : events) {
      if (event.type != rgui::client::WindowInputEventType::kKey) {
        continue;
      }
      HandleKeyEvent(&terminal, event, columns, &dirty);
    }

    if (terminal.should_exit) {
      return EXIT_SUCCESS;
    }

    if (dirty) {
      RenderTerminal(window->Canvas(), terminal);
      const rgui::common::Status commit_status =
          window->CommitDamage({{.x = 0,
                                 .y = 0,
                                 .width = window->Canvas()->Width(),
                                 .height = window->Canvas()->Height()}});
      if (!commit_status.ok()) {
        std::cerr << "terminal commit failed: " << commit_status.message() << "\n";
        return EXIT_FAILURE;
      }
      dirty = false;
    }

    if (events.empty()) {
      std::this_thread::sleep_for(kIdleSleep);
    }
  }

  return EXIT_SUCCESS;
}
