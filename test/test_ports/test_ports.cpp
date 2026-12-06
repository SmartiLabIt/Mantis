// Host unit tests of the common-ports table (lib/MantisCore/src/mantis_ports):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_ports.h"

namespace ports = mantis::ports;

void setUp() {}
void tearDown() {}

void test_known_ports_have_names() {
    TEST_ASSERT_EQUAL_STRING("SSH", ports::name(22));
    TEST_ASSERT_EQUAL_STRING("HTTP", ports::name(80));
    TEST_ASSERT_EQUAL_STRING("HTTPS", ports::name(443));
    TEST_ASSERT_EQUAL_STRING("SMB", ports::name(445));
    TEST_ASSERT_EQUAL_STRING("Telnet", ports::name(23));
    TEST_ASSERT_EQUAL_STRING("printer", ports::name(9100));
    TEST_ASSERT_EQUAL_STRING("RDP", ports::name(3389));
}

void test_unknown_port_is_empty() {
    TEST_ASSERT_EQUAL_STRING("", ports::name(0));
    TEST_ASSERT_EQUAL_STRING("", ports::name(12345));
    TEST_ASSERT_EQUAL_STRING("", ports::name(65535));
}

void test_common_list_is_sane() {
    const int n = ports::commonCount();
    TEST_ASSERT_TRUE(n > 0);
    // Every probed port must carry a name, so a result always reads as a service.
    for (int i = 0; i < n; ++i) {
        TEST_ASSERT_TRUE(ports::kCommon[i] > 0);
        TEST_ASSERT_TRUE(ports::name(ports::kCommon[i])[0] != '\0');
    }
}

void test_common_list_has_no_duplicates() {
    const int n = ports::commonCount();
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            TEST_ASSERT_NOT_EQUAL(ports::kCommon[i], ports::kCommon[j]);
        }
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_known_ports_have_names);
    RUN_TEST(test_unknown_port_is_empty);
    RUN_TEST(test_common_list_is_sane);
    RUN_TEST(test_common_list_has_no_duplicates);
    return UNITY_END();
}
