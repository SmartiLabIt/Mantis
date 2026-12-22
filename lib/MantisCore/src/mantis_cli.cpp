// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_cli.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace mantis {

// ---- Output ----------------------------------------------------------------------------------

void Output::println(const char* text) {
    write(text);
    write("\r\n");
}

void Output::printf(const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    write(buf);
}

// ---- tokenizer -------------------------------------------------------------------------------

int tokenize(char* line, const char* argv[], int maxWords) {
    int argc = 0;
    char* r = line;  // reads
    char* w = line;  // writes: never ahead of r, since quotes and escapes only remove characters
    for (;;) {
        while (*r == ' ' || *r == '\t') ++r;
        if (*r == '\0') break;
        if (argc == maxWords) return kTooManyWords;
        argv[argc++] = w;
        bool quoted = false;
        while (*r != '\0') {
            const char c = *r;
            if (quoted) {
                if (c == '\\' && r[1] != '\0') {
                    *w++ = r[1];
                    r += 2;
                } else if (c == '"') {
                    quoted = false;
                    ++r;
                } else {
                    *w++ = c;
                    ++r;
                }
            } else if (c == ' ' || c == '\t') {
                ++r;
                break;
            } else if (c == '"') {
                quoted = true;
                ++r;
            } else {
                *w++ = c;
                ++r;
            }
        }
        if (quoted) return kUnclosedQuote;
        *w++ = '\0';
    }
    return argc;
}

// ---- command table ---------------------------------------------------------------------------

bool equalsIgnoreCase(const char* a, const char* b) {
    for (;; ++a, ++b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return false;
        if (ca == '\0') return true;
    }
}

bool CommandTable::add(const Command& cmd) {
    if (cmd.name == nullptr || cmd.name[0] == '\0' || cmd.fn == nullptr) return false;
    if (count_ >= kMaxCommands) {
        ++dropped_;
        return false;
    }
    if (find(cmd.name) != nullptr) return false;
    cmds_[count_++] = cmd;
    return true;
}

const Command* CommandTable::find(const char* name) const {
    for (int i = 0; i < count_; ++i) {
        if (equalsIgnoreCase(cmds_[i].name, name)) return &cmds_[i];
    }
    return nullptr;
}

DispatchResult CommandTable::dispatch(char* line, Output& out) const {
    const char* argv[kMaxWords];
    const int argc = tokenize(line, argv, kMaxWords);
    if (argc == kUnclosedQuote) {
        out.println("error: a quote is not closed");
        return DispatchResult::BadQuotes;
    }
    if (argc == kTooManyWords) {
        out.printf("error: more than %d words\r\n", kMaxWords);
        return DispatchResult::TooManyWords;
    }
    if (argc == 0) return DispatchResult::Empty;
    const Command* cmd = find(argv[0]);
    if (cmd == nullptr) {
        out.printf("unknown command: %s - type 'help' for the list\r\n", argv[0]);
        return DispatchResult::Unknown;
    }
    cmd->fn(argc, argv, out, cmd->ctx);
    return DispatchResult::Ok;
}

void CommandTable::printHelp(Output& out, const char* name) const {
    if (name != nullptr) {
        const Command* cmd = find(name);
        if (cmd == nullptr) {
            out.printf("unknown command: %s\r\n", name);
            return;
        }
        out.printf("%s %s\r\n  %s\r\n", cmd->name, cmd->usage, cmd->help);
        return;
    }
    for (int i = 0; i < count_; ++i) {
        char left[40];
        snprintf(left, sizeof(left), "%s %s", cmds_[i].name, cmds_[i].usage);
        out.printf("  %-26s %s\r\n", left, cmds_[i].help);
    }
}

// ---- line reader -----------------------------------------------------------------------------

bool LineReader::feed(char c) {
    if (ready_) {  // the previous line has been used: start a new one
        ready_ = false;
        truncated_ = false;
        len_ = 0;
        buf_[0] = '\0';
    }
    if (c == '\n' && lastWasCr_) {  // the LF of a CRLF: the line already ended at the CR
        lastWasCr_ = false;
        return false;
    }
    lastWasCr_ = (c == '\r');
    if (c == '\r' || c == '\n') {
        buf_[len_] = '\0';
        truncated_ = overflow_;
        overflow_ = false;
        ready_ = true;
        return true;
    }
    if (c == '\b' || c == 0x7F) {  // backspace, or DEL as sent by many terminals
        if (len_ > 0) --len_;
        return false;
    }
    if (static_cast<unsigned char>(c) < 0x20) return false;
    if (len_ < kMaxLength) {
        buf_[len_++] = c;
    } else {
        overflow_ = true;
    }
    return false;
}

}  // namespace mantis
