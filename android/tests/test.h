// Minimal test harness: no external dependencies so it builds on any CI runner and in Termux.
#pragma once
#include <cstdio>
#include <cstdlib>

namespace testing
{
inline int &failures() { static int f = 0; return f; }
inline int &checks() { static int c = 0; return c; }
} // namespace testing

#define CHECK(cond)                                                                                              \
    do                                                                                                           \
    {                                                                                                            \
        ++testing::checks();                                                                                     \
        if (!(cond))                                                                                             \
        {                                                                                                        \
            ++testing::failures();                                                                               \
            std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                               \
        }                                                                                                        \
    } while (0)

#define CHECK_EQ(a, b) CHECK((a) == (b))

#define RUN(fn)                                                                                                  \
    do                                                                                                           \
    {                                                                                                            \
        int before = testing::failures();                                                                       \
        fn();                                                                                                    \
        std::printf("[%s] %s\n", testing::failures() == before ? " ok " : "FAIL", #fn);                         \
    } while (0)

#define TEST_MAIN_END()                                                                                          \
    std::printf("%d checks, %d failures\n", testing::checks(), testing::failures());                            \
    return testing::failures() ? 1 : 0
