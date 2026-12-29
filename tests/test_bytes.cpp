// SPDX-License-Identifier: Apache-2.0
// re/bytes.h, re/com_ptr.h and re/lock.h.
#include <cstdint>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>

#include "re/bytes.h"
#include "re/com_ptr.h"
#include "re/lock.h"
#include "re/test.h"

using re::test::check;

namespace {

// The games report a cut file by catching exactly std::out_of_range.
template <class F>
bool past_the_end(F&& read) {
    try {
        read();
    } catch (const std::out_of_range&) {
        return true;
    }
    return false;
}

const uint8_t kData[] = {1, 0, 0, 0, 'a', 'b', 'c', 0};
const re::ByteView kView(kData, sizeof(kData));

struct Counted {
    int refs = 1;
    void AddRef() { ++refs; }
    void Release() { --refs; }
};

static_assert(!std::is_copy_constructible<re::ComPtr<Counted>>::value, "ComPtr is move only");
static_assert(!std::is_copy_assignable<re::ComPtr<Counted>>::value, "ComPtr is move only");

}  // namespace

RE_TEST(bytes_view_reads_up_to_the_end) {
    check(kView.read<uint32_t>(0) == 1, "little endian value");
    check(kView.read<uint32_t>(4) == 0x00636261u, "last four bytes");
    check(past_the_end([] { kView.read<uint32_t>(5); }), "one byte past the end");
    check(past_the_end([] { kView[sizeof(kData)]; }), "index past the end");
    check(kView.sub(4, 4).size == 4 && kView.from(sizeof(kData)).empty(), "parts that end at the end");
    check(past_the_end([] { kView.sub(4, 5); }), "sub past the end");
    check(past_the_end([] { kView.from(sizeof(kData) + 1); }), "from past the end");
    check(kView.read_string(4, 2) == "ab", "read_string stops at max_len");
    check(kView.read_string(4, 4) == "abc", "read_string stops at the zero byte");
}

RE_TEST(bytes_reader_stops_at_the_end) {
    re::ByteReader r(kView);
    check(r.i32() == 1 && r.cstring() == "abc" && r.remaining() == 0, "value, then text with its zero byte");
    check(past_the_end([&] { r.u8(); }), "one byte past the end");
    check(past_the_end([&] { r.skip(1); }), "skip past the end");
    r.seek(sizeof(kData) - 1);
    check(r.u8() == 0 && r.pos() == sizeof(kData), "the last byte");
    check(past_the_end([&] { r.seek(sizeof(kData) + 1); }), "seek past the end");
    re::ByteReader beyond(kView, sizeof(kData) + 1);
    check(beyond.remaining() == 0 && past_the_end([&] { beyond.skip(1); }), "a start past the end");
    check(re::align_up(5, 4) == 8 && re::align_up(8, 4) == 8, "align_up");
}

RE_TEST(com_ptr_counts_references) {
    Counted a;
    Counted b;
    {
        re::ComPtr<Counted> first(&a);
        re::ComPtr<Counted> second = first.copy();
        check(a.refs == 2 && second.get() == &a, "copy() adds a reference");
        re::ComPtr<Counted> moved(std::move(second));
        // NOLINTNEXTLINE(bugprone-use-after-move): the empty source is what this checks
        check(a.refs == 2 && !second && (*moved).refs == 2, "a move adds none");
        moved = re::ComPtr<Counted>(&b);
        check(a.refs == 1 && moved.get() == &b, "move assignment releases the old one");
        check(*moved.put() == nullptr && b.refs == 0, "put() releases first");
        first.reset();
        check(a.refs == 0 && !first, "reset");
    }
    check(a.refs == 0 && b.refs == 0, "nothing is released twice");
}

#ifdef _WIN32
namespace {

struct __declspec(uuid("6c9c1f5e-6536-4a0b-9c57-2f6d6c1a0001")) Other {};

struct Queried : Counted {
    Other other;
    HRESULT QueryInterface(REFIID id, void** out) {
        *out = id == __uuidof(Other) ? &other : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
};

}  // namespace

RE_TEST(com_ptr_asks_for_an_interface) {
    Queried q;
    const re::ComPtr<Queried> p(&q);
    Other* other = nullptr;
    check(p.as(&other) == S_OK && other == &q.other, "as() asks with the id of the interface");
}
#endif

RE_TEST(lock_guard_keeps_two_threads_apart) {
    re::Lock lock;
    int counter = 0;
    const auto add = [&] {
        for (int i = 0; i < 100000; ++i) {
            const re::LockGuard guard(lock);
            ++counter;
        }
    };
    std::thread other(add);
    add();
    other.join();
    check(counter == 200000, "no addition is lost");
}
