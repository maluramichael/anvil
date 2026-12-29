// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Lock between the game thread and the threads for sound and music. A CRITICAL_SECTION on Windows on purpose: SRW
// locks need Vista, and std::mutex of the v141 runtime is not reliable on XP. Elsewhere std::mutex.
#pragma once
#ifdef _WIN32
#include <windows.h>
#else
#include <mutex>
#endif

namespace re {

class Lock {
public:
#ifdef _WIN32
    Lock() { InitializeCriticalSection(&cs_); }
    ~Lock() { DeleteCriticalSection(&cs_); }
    void lock() { EnterCriticalSection(&cs_); }
    void unlock() { LeaveCriticalSection(&cs_); }
#else
    Lock() = default;
    void lock() { mutex_.lock(); }
    void unlock() { mutex_.unlock(); }
#endif
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;

private:
#ifdef _WIN32
    CRITICAL_SECTION cs_ = {};
#else
    std::mutex mutex_;
#endif
};

// Holds the lock for the time of a block.
class LockGuard {
public:
    explicit LockGuard(Lock& lock) : lock_(lock) { lock_.lock(); }
    ~LockGuard() { lock_.unlock(); }
    LockGuard(const LockGuard&) = delete;
    LockGuard& operator=(const LockGuard&) = delete;

private:
    Lock& lock_;
};

}  // namespace re
