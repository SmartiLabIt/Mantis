// Host unit tests of lib/MantisCore: pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "mantis_cli.h"

using namespace mantis;

namespace {

class StringOutput : public Output {
public:
    void write(const char* text) override { text_ += text; }
    std::string text_;
};

int g_calls = 0;
int g_lastArgc = 0;
std::string g_lastArg1;

void recordFn(int argc, const char* const argv[], Output& out, void* ctx) {
    (void)out;
    ++g_calls;
    g_lastArgc = argc;
    g_lastArg1 = argc > 1 ? argv[1] : "";
    if (ctx != nullptr) ++*static_cast<int*>(ctx);
}

int tok(const char* text, const char* argv[], int max = 8) {
    static char buf[200];
    strncpy(buf, text, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    return tokenize(buf, argv, max);
}

}  // namespace

void setUp() {
    g_calls = 0;
    g_lastArgc = 0;
    g_lastArg1.clear();
}
void tearDown() {}

// ---- tokenize --------------------------------------------------------------------------------

void test_tokenize_empty_and_blank() {
    const char* argv[8];
    TEST_ASSERT_EQUAL_INT(0, tok("", argv));
    TEST_ASSERT_EQUAL_INT(0, tok("   \t  ", argv));
}

void test_tokenize_words_and_spaces() {
    const char* argv[8];
    TEST_ASSERT_EQUAL_INT(3, tok("  scan   wifi\t5  ", argv));
    TEST_ASSERT_EQUAL_STRING("scan", argv[0]);
    TEST_ASSERT_EQUAL_STRING("wifi", argv[1]);
    TEST_ASSERT_EQUAL_STRING("5", argv[2]);
}

void test_tokenize_quotes_group_words() {
    const char* argv[8];
    TEST_ASSERT_EQUAL_INT(3, tok("ssid \"My Home Wi-Fi\" save", argv));
    TEST_ASSERT_EQUAL_STRING("ssid", argv[0]);
    TEST_ASSERT_EQUAL_STRING("My Home Wi-Fi", argv[1]);
    TEST_ASSERT_EQUAL_STRING("save", argv[2]);
}

void test_tokenize_quotes_inside_a_word() {
    const char* argv[8];
    TEST_ASSERT_EQUAL_INT(1, tok("ab\"c d\"e", argv));
    TEST_ASSERT_EQUAL_STRING("abc de", argv[0]);
}

void test_tokenize_empty_quotes_make_an_empty_word() {
    const char* argv[8];
    TEST_ASSERT_EQUAL_INT(2, tok("name \"\"", argv));
    TEST_ASSERT_EQUAL_STRING("", argv[1]);
}

void test_tokenize_escape_inside_quotes() {
    const char* argv[8];
    TEST_ASSERT_EQUAL_INT(1, tok("\"say \\\"hi\\\" \\\\ ok\"", argv));
    TEST_ASSERT_EQUAL_STRING("say \"hi\" \\ ok", argv[0]);
}

void test_tokenize_backslash_outside_quotes_is_literal() {
    const char* argv[8];
    TEST_ASSERT_EQUAL_INT(1, tok("a\\b", argv));
    TEST_ASSERT_EQUAL_STRING("a\\b", argv[0]);
}

void test_tokenize_unclosed_quote() {
    const char* argv[8];
    TEST_ASSERT_EQUAL_INT(kUnclosedQuote, tok("ssid \"open", argv));
}

void test_tokenize_too_many_words() {
    const char* argv[3];
    TEST_ASSERT_EQUAL_INT(3, tok("a b c", argv, 3));
    TEST_ASSERT_EQUAL_INT(kTooManyWords, tok("a b c d", argv, 3));
}

// ---- command table ---------------------------------------------------------------------------

void test_table_add_rejects_duplicates_and_empty() {
    CommandTable t;
    TEST_ASSERT_TRUE(t.add({"info", "", "System info", recordFn, nullptr}));
    TEST_ASSERT_FALSE(t.add({"INFO", "", "again", recordFn, nullptr}));
    TEST_ASSERT_FALSE(t.add({"", "", "empty", recordFn, nullptr}));
    TEST_ASSERT_FALSE(t.add({"nofn", "", "no function", nullptr, nullptr}));
    TEST_ASSERT_EQUAL_INT(1, t.count());
}

void test_table_add_stops_when_full() {
    CommandTable t;
    static char names[CommandTable::kMaxCommands + 1][8];
    for (int i = 0; i <= CommandTable::kMaxCommands; ++i) {
        snprintf(names[i], sizeof(names[i]), "c%d", i);
        const bool ok = t.add({names[i], "", "", recordFn, nullptr});
        TEST_ASSERT_EQUAL(i < CommandTable::kMaxCommands, ok);
    }
    TEST_ASSERT_EQUAL_INT(CommandTable::kMaxCommands, t.count());
    TEST_ASSERT_EQUAL_INT(1, t.dropped());  // the one that did not fit is counted, not lost silently
}

void test_dispatch_runs_command_case_insensitive() {
    CommandTable t;
    int owner = 0;
    t.add({"scan", "<band>", "Scan", recordFn, &owner});
    StringOutput out;
    char line[] = "SCAN 5ghz";
    TEST_ASSERT_EQUAL(DispatchResult::Ok, t.dispatch(line, out));
    TEST_ASSERT_EQUAL_INT(1, g_calls);
    TEST_ASSERT_EQUAL_INT(2, g_lastArgc);
    TEST_ASSERT_EQUAL_STRING("5ghz", g_lastArg1.c_str());
    TEST_ASSERT_EQUAL_INT(1, owner);
    TEST_ASSERT_EQUAL_STRING("", out.text_.c_str());
}

void test_dispatch_errors() {
    CommandTable t;
    t.add({"scan", "", "Scan", recordFn, nullptr});
    StringOutput out;
    char empty[] = "   ";
    TEST_ASSERT_EQUAL(DispatchResult::Empty, t.dispatch(empty, out));
    char unknown[] = "jam now";
    TEST_ASSERT_EQUAL(DispatchResult::Unknown, t.dispatch(unknown, out));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, out.text_.find("unknown command: jam"));
    char quotes[] = "scan \"x";
    TEST_ASSERT_EQUAL(DispatchResult::BadQuotes, t.dispatch(quotes, out));
    char many[] = "a b c d e f g h i j k l m";
    TEST_ASSERT_EQUAL(DispatchResult::TooManyWords, t.dispatch(many, out));
    TEST_ASSERT_EQUAL_INT(0, g_calls);
}

void test_help_lists_and_details() {
    CommandTable t;
    t.add({"info", "", "System information", recordFn, nullptr});
    t.add({"log", "<level>", "Set the log level", recordFn, nullptr});
    StringOutput all;
    t.printHelp(all);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, all.text_.find("System information"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, all.text_.find("log <level>"));
    StringOutput one;
    t.printHelp(one, "LOG");
    TEST_ASSERT_NOT_EQUAL(std::string::npos, one.text_.find("Set the log level"));
    TEST_ASSERT_EQUAL(std::string::npos, one.text_.find("System information"));
}

// ---- line reader -----------------------------------------------------------------------------

bool feedAll(LineReader& r, const char* s) {
    bool done = false;
    for (; *s; ++s) done = r.feed(*s);
    return done;
}

void test_reader_cr_lf_crlf() {
    LineReader r;
    TEST_ASSERT_TRUE(feedAll(r, "info\r"));
    TEST_ASSERT_EQUAL_STRING("info", r.line());
    TEST_ASSERT_FALSE(r.feed('\n'));  // LF of the CRLF: no empty line
    TEST_ASSERT_TRUE(feedAll(r, "help\n"));
    TEST_ASSERT_EQUAL_STRING("help", r.line());
    TEST_ASSERT_TRUE(r.feed('\n'));  // a lone LF is an empty line
    TEST_ASSERT_EQUAL_STRING("", r.line());
}

void test_reader_backspace_and_controls() {
    LineReader r;
    TEST_ASSERT_TRUE(feedAll(r, "inff\bo\x07\x7f" "o\r"));
    TEST_ASSERT_EQUAL_STRING("info", r.line());
    TEST_ASSERT_TRUE(feedAll(r, "\b\b\bok\r"));  // backspace on an empty line is ignored
    TEST_ASSERT_EQUAL_STRING("ok", r.line());
}

void test_reader_overflow_is_reported() {
    LineReader r;
    std::string longLine(LineReader::kMaxLength + 20, 'x');
    longLine += '\r';
    TEST_ASSERT_TRUE(feedAll(r, longLine.c_str()));
    TEST_ASSERT_TRUE(r.truncated());
    TEST_ASSERT_EQUAL_UINT(LineReader::kMaxLength, strlen(r.line()));
    TEST_ASSERT_TRUE(feedAll(r, "next\r"));
    TEST_ASSERT_FALSE(r.truncated());
    TEST_ASSERT_EQUAL_STRING("next", r.line());
}

// The console echoes a character when length() grows: after a completed line, the first
// character of the next one must count as growth (it was lost in the echo on the device).
void test_reader_length_restarts_after_a_line() {
    LineReader r;
    TEST_ASSERT_TRUE(feedAll(r, "version\r"));
    TEST_ASSERT_EQUAL_UINT(0, r.length());
    const size_t before = r.length();
    TEST_ASSERT_FALSE(r.feed('i'));
    TEST_ASSERT_TRUE(r.length() > before);
    TEST_ASSERT_EQUAL_UINT(1, r.length());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_tokenize_empty_and_blank);
    RUN_TEST(test_tokenize_words_and_spaces);
    RUN_TEST(test_tokenize_quotes_group_words);
    RUN_TEST(test_tokenize_quotes_inside_a_word);
    RUN_TEST(test_tokenize_empty_quotes_make_an_empty_word);
    RUN_TEST(test_tokenize_escape_inside_quotes);
    RUN_TEST(test_tokenize_backslash_outside_quotes_is_literal);
    RUN_TEST(test_tokenize_unclosed_quote);
    RUN_TEST(test_tokenize_too_many_words);
    RUN_TEST(test_table_add_rejects_duplicates_and_empty);
    RUN_TEST(test_table_add_stops_when_full);
    RUN_TEST(test_dispatch_runs_command_case_insensitive);
    RUN_TEST(test_dispatch_errors);
    RUN_TEST(test_help_lists_and_details);
    RUN_TEST(test_reader_cr_lf_crlf);
    RUN_TEST(test_reader_backspace_and_controls);
    RUN_TEST(test_reader_overflow_is_reported);
    RUN_TEST(test_reader_length_restarts_after_a_line);
    return UNITY_END();
}
