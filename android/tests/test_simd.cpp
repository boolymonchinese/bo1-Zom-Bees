// The x86 MMX operations the CPU skinning code uses. On x86 this runs the real instructions, which checks the
// expected values; on ARM64 it checks android/compat (sse2neon plus the additions) against the same values.
#include <mmintrin.h>
#include <xmmintrin.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

static int checks, failures;

static uint64_t Bits(__m64 v)
{
    uint64_t out;
    std::memcpy(&out, &v, sizeof(out));
    return out;
}

static __m64 Make(uint64_t bits)
{
    __m64 out;
    std::memcpy(&out, &bits, sizeof(out));
    return out;
}

#define CHECK_EQ(a, b)                                                                                      \
    do {                                                                                                    \
        ++checks;                                                                                           \
        const uint64_t x = (a), y = (b);                                                                    \
        if (x != y) {                                                                                       \
            ++failures;                                                                                     \
            std::printf("FAIL line %d: %016llx != %016llx\n", __LINE__, (unsigned long long)x, (unsigned long long)y); \
        }                                                                                                   \
    } while (0)

int main()
{
    CHECK_EQ(Bits(_mm_setzero_si64()), 0);
    CHECK_EQ(Bits(_mm_cvtsi32_si64(0x11223344)), 0x0000000011223344ull);
    CHECK_EQ(Bits(_mm_cvtsi32_si64(-1)), 0x00000000FFFFFFFFull);  // movd zero-extends
    CHECK_EQ(Bits(_m_punpcklbw(Make(0x0807060504030201ull), Make(0x1817161514131211ull))), 0x1404130312021101ull);
    CHECK_EQ(Bits(_m_punpcklwd(Make(0x0004000300020001ull), Make(0x0008000700060005ull))), 0x0006000200050001ull);
    // words {-5, 0, 200, 300} and {255, 256, 127, -32768} saturate to bytes {0,0,200,255, 255,255,127,0}
    CHECK_EQ(Bits(_m_packuswb(Make(0x012C00C80000FFFBull), Make(0x8000007F010000FFull))), 0x007FFFFFFFC80000ull);

    float f[4];
    _mm_storeu_ps(f, _mm_cvtpu16_ps(Make(0xFFFF800000010000ull)));
    CHECK_EQ(f[0] == 0.0f && f[1] == 1.0f && f[2] == 32768.0f && f[3] == 65535.0f, 1);

    // cvtps2pi rounds to nearest even (the default rounding mode), it does not truncate
    const float in[4] = {2.5f, -1.5f, 99.0f, 99.0f};
    CHECK_EQ(Bits(_mm_cvt_ps2pi(_mm_loadu_ps(in))), 0xFFFFFFFE00000002ull);
#if defined(__x86_64__) || defined(__i386__)
    _mm_empty();
#endif
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
