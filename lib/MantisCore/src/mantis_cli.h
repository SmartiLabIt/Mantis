// Mantis - console command line: line reader, tokenizer, command table.
// Pure C++17, no Arduino: the same code runs on the device and in the host unit tests.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <cstddef>
#include <cstdint>

namespace mantis {

// Where command output goes: the serial console on the device, a string in the tests.
class Output {
public:
    virtual ~Output() = default;
    virtual void write(const char* text) = 0;

    void print(const char* text) { write(text); }
    void println(const char* text = "");
    void printf(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
};

// Splits a line into words, in place: the line is modified and argv points into it.
//  - spaces and tabs separate words;
//  - double quotes group words with spaces: say "hello world" -> [say] [hello world];
//  - inside quotes, a backslash takes the next character as it is: "a \"b\"" -> [a "b"].
// Returns the number of words, kUnclosedQuote or kTooManyWords.
constexpr int kUnclosedQuote = -1;
constexpr int kTooManyWords = -2;
int tokenize(char* line, const char* argv[], int maxWords);

using CommandFn = void (*)(int argc, const char* const argv[], Output& out, void* ctx);

struct Command {
    const char* name;   // the first word, matched without regard to case
    const char* usage;  // the arguments, e.g. "<channel> [seconds]"; "" if none
    const char* help;   // one line
    CommandFn fn;
    void* ctx;          // passed back to fn, e.g. the tool that owns the command
};

enum class DispatchResult : uint8_t { Ok, Empty, Unknown, BadQuotes, TooManyWords };

class CommandTable {
public:
    // Every command of every tool must fit: one that does not is not added. The S3 registers about 80,
    // so 64 dropped the last ones (the display commands) without a word; dropped() reports it.
    static constexpr int kMaxCommands = 128;
    static constexpr int kMaxWords = 12;

    // False if the table is full, the name is empty or already taken.
    bool add(const Command& cmd);
    const Command* find(const char* name) const;
    int count() const { return count_; }
    int dropped() const { return dropped_; }  // commands refused because the table was full
    const Command& at(int i) const { return cmds_[i]; }

    // Runs one line; the line is modified in place.
    DispatchResult dispatch(char* line, Output& out) const;

    // All commands, or only the one named by `name`.
    void printHelp(Output& out, const char* name = nullptr) const;

private:
    Command cmds_[kMaxCommands] {};
    int count_ = 0;
    int dropped_ = 0;
};

// Collects typed characters into a line. Accepts CR, LF or CRLF as the end of a line,
// handles backspace, ignores other control characters.
class LineReader {
public:
    static constexpr size_t kMaxLength = 160;

    // Feeds one character; true when a line is complete and available in line().
    bool feed(char c);
    char* line() { return buf_; }
    // Characters of the line being typed: 0 once a line is complete, until the next one starts.
    size_t length() const { return ready_ ? 0 : len_; }
    // True if the completed line was longer than kMaxLength and has been cut.
    bool truncated() const { return truncated_; }

private:
    char buf_[kMaxLength + 1] {};
    size_t len_ = 0;
    bool ready_ = false;
    bool lastWasCr_ = false;
    bool overflow_ = false;
    bool truncated_ = false;
};

// Case-insensitive ASCII comparison, for command names.
bool equalsIgnoreCase(const char* a, const char* b);

}  // namespace mantis
