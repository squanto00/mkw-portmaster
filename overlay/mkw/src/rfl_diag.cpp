// RMCE01-only diagnostic wrappers for RFL::DrawXlu (0x800c0d80) and RFL::DrawXluCore (0x800c1400).
// Active only when GCRT_GX_LOGCOPIES is set (auto-enabled by copy_diag = on in Launcher Settings).
#include "gcrt/gx.hpp"
#include "gcrt/gx_starlet.hpp"
#include "gcrt/runtime.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

bool valid_guest_va(std::uint32_t va, std::uint32_t bytes) {
    const std::uint32_t hi = va >> 28;
    return (hi == 8 || hi == 9 || hi == 0xc || hi == 0xd) && (va & 3u) == 0 && gcrt::phys_ok(va, bytes);
}

void read_words(std::uint32_t va, std::uint32_t* out, unsigned count) {
    for (unsigned i = 0; i < count; ++i) out[i] = gcrt::read32(va + i * 4);
}

void format_words(const std::uint32_t* w, unsigned count, char* buf, std::size_t buf_size) {
    std::size_t off = 0;
    for (unsigned i = 0; i < count && off + 10 < buf_size; ++i) {
        const int n = std::snprintf(buf + off, buf_size - off, "%s%08x", i ? " " : "", w[i]);
        if (n <= 0) break;
        off += static_cast<std::size_t>(n);
    }
}

struct XluFrame {
    bool active = false;
    std::uint32_t lr = 0;
    std::uint32_t r3 = 0, r4 = 0, r5 = 0, r6 = 0;
};

thread_local XluFrame g_xlu;

} // namespace

extern "C" __attribute__((visibility("default"), used)) void wrap_RFLDrawXlu(gc_ctx* c, gc_func run) {
    const XluFrame prev = g_xlu;
    g_xlu = {true, c->lr, c->r[3], c->r[4], c->r[5], c->r[6]};
    run(c);
    g_xlu = prev;
}

extern "C" __attribute__((visibility("default"), used)) void wrap_RFLDrawXluCore(gc_ctx* c, gc_func run) {
    static const bool enabled = std::getenv("GCRT_GX_LOGCOPIES") != nullptr;
    static unsigned total_checked = 0;
    static unsigned drawn_logs = 0;
    static unsigned empty_logs = 0;
    if (!enabled || (drawn_logs >= 120 && empty_logs >= 20) || total_checked >= 400) {
        run(c);
        return;
    }
    ++total_checked;
    const XluFrame outer = g_xlu;
    const std::uint32_t core_lr = c->lr;
    const std::uint32_t r3 = c->r[3], r4 = c->r[4], r5 = c->r[5], r6 = c->r[6], r7 = c->r[7];

    std::uint32_t r3_before[32] = {};
    const bool r3_ok = valid_guest_va(r3, sizeof r3_before);
    if (r3_ok) read_words(r3, r3_before, 32);

    std::uint32_t r4_before[16] = {};
    const bool r4_ok = valid_guest_va(r4, sizeof r4_before);
    if (r4_ok) read_words(r4, r4_before, 16);

    struct PtrSnap {
        unsigned off = 0;
        std::uint32_t addr = 0;
        std::uint32_t words[16] = {};
    };
    PtrSnap ptrs[3];
    unsigned ptr_count = 0;
    if (r3_ok) {
        for (unsigned i = 0; i < 8 && ptr_count < 3; ++i) {
            const std::uint32_t p = r3_before[i];
            if (!valid_guest_va(p, 64)) continue;
            bool dup = false;
            for (unsigned j = 0; j < ptr_count; ++j)
                if (ptrs[j].addr == p) dup = true;
            if (dup) continue;
            ptrs[ptr_count].off = i * 4;
            ptrs[ptr_count].addr = p;
            read_words(p, ptrs[ptr_count].words, 16);
            ++ptr_count;
        }
    }

    gcrt::gx_drain();
    const gcrt::MiiDrawCounts before = gcrt::mii_draw_counts();
    run(c);
    gcrt::gx_drain();
    const gcrt::MiiDrawCounts after = gcrt::mii_draw_counts();

    const std::uint64_t d_mask = after.mask - before.mask;
    const std::uint64_t d_nl = after.noseline - before.noseline;
    const std::uint64_t d_gl = after.glasses - before.glasses;
    const bool any = (d_mask | d_nl | d_gl) != 0;
    if (any) {
        if (drawn_logs >= 120) return;
        ++drawn_logs;
    } else {
        if (empty_logs >= 20) return;
        ++empty_logs;
    }

    gcrt::log("rfl_xlu #%u f=%llu d=%llu..%llu from_xlu=%d xlu_lr=%08x xlu_r3=%08x xlu_r4=%08x core_lr=%08x r3=%08x r4=%08x r5=%08x r6=%08x r7=%08x -> mask=%llu nl=%llu gl=%llu (m=%08x nl=%08x gl=%08x)\n",
              any ? drawn_logs : empty_logs,
              static_cast<unsigned long long>(after.frame),
              static_cast<unsigned long long>(before.draws),
              static_cast<unsigned long long>(after.draws),
              outer.active ? 1 : 0, outer.lr, outer.r3, outer.r4,
              core_lr, r3, r4, r5, r6, r7,
              static_cast<unsigned long long>(d_mask),
              static_cast<unsigned long long>(d_nl),
              static_cast<unsigned long long>(d_gl),
              after.last_mask_addr, after.last_noseline_addr, after.last_glasses_addr);

    char hex[200];
    if (r3_ok) {
        format_words(r3_before, 16, hex, sizeof hex);
        gcrt::log("  r3[00..3f]: %s\n", hex);
        format_words(r3_before + 16, 16, hex, sizeof hex);
        gcrt::log("  r3[40..7f]: %s\n", hex);
    }
    if (r4_ok) {
        format_words(r4_before, 16, hex, sizeof hex);
        gcrt::log("  r4[00..3f]: %s\n", hex);
    }
    for (unsigned j = 0; j < ptr_count; ++j) {
        format_words(ptrs[j].words, 16, hex, sizeof hex);
        gcrt::log("  *(r3+%02x)=%08x: %s\n", ptrs[j].off, ptrs[j].addr, hex);
    }
    if (r3_ok) {
        std::uint32_t r3_after[32];
        read_words(r3, r3_after, 32);
        std::size_t off = 0;
        hex[0] = '\0';
        for (unsigned i = 0; i < 32 && off + 24 < sizeof hex; ++i) {
            if (r3_after[i] != r3_before[i]) {
                const int n = std::snprintf(hex + off, sizeof hex - off, "%s+%02x:%08x->%08x",
                                            off ? " " : "", i * 4, r3_before[i], r3_after[i]);
                if (n > 0) off += static_cast<std::size_t>(n);
            }
        }
        if (off) gcrt::log("  r3_changed: %s\n", hex);
    }
}
