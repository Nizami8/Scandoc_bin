/*
 * test_harness.h — минимальный раннер юнит-тестов для хостовой сборки.
 */
#ifndef VCI_TEST_HARNESS_H
#define VCI_TEST_HARNESS_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_test_failures = 0;
static int g_test_count = 0;

#define TEST(name) static void name(void)

#define RUN_TEST(name)                                                                 \
    do {                                                                               \
        g_test_count++;                                                                \
        printf("  %s ... ", #name);                                                    \
        fflush(stdout);                                                                \
        const int _fail_before = g_test_failures;                                      \
        name();                                                                        \
        if (g_test_failures == _fail_before) {                                         \
            printf("OK\n");                                                            \
        }                                                                              \
    } while (0)

#define FAIL(msg)                                                                      \
    do {                                                                               \
        printf("FAIL\n    %s:%d: %s\n", __FILE__, __LINE__, (msg));                    \
        g_test_failures++;                                                             \
        return;                                                                        \
    } while (0)

#define ASSERT_TRUE(cond)                                                                \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            FAIL(#cond);                                                               \
        }                                                                              \
    } while (0)

#define ASSERT_FALSE(cond) ASSERT_TRUE(!(cond))

#define ASSERT_EQ(a, b)                                                                \
    do {                                                                               \
        if ((a) != (b)) {                                                              \
            printf("FAIL\n    %s:%d: %s != %s (%ld vs %ld)\n", __FILE__, __LINE__, #a, \
                   #b, (long)(a), (long)(b));                                         \
            g_test_failures++;                                                         \
            return;                                                                    \
        }                                                                              \
    } while (0)

#define ASSERT_NE(a, b)                                                                \
    do {                                                                               \
        if ((a) == (b)) {                                                              \
            FAIL(#a " == " #b);                                                        \
        }                                                                              \
    } while (0)

#define ASSERT_MEMEQ(a, b, n)                                                          \
    do {                                                                               \
        if (memcmp((a), (b), (n)) != 0) {                                              \
            FAIL("memcmp(" #a ", " #b ", " #n ")");                                    \
        }                                                                              \
    } while (0)

static inline int test_harness_failures(void)
{
    return g_test_failures;
}

static inline int test_harness_count(void)
{
    return g_test_count;
}

#endif /* VCI_TEST_HARNESS_H */
