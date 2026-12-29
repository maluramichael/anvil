// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Owning pointer to a COM object (the SDK 7.1A of the XP builds has no Microsoft::WRL::ComPtr). Move only: a second
// owner is asked for on purpose with copy().
#pragma once
#include <utility>
#ifdef _WIN32
#include <unknwn.h>
#endif

namespace re {

template <class T>
class ComPtr {
public:
    ComPtr() = default;
    explicit ComPtr(T* p) : p_(p) {}  // takes over the reference of p
    ComPtr(const ComPtr&) = delete;
    ComPtr(ComPtr&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    ComPtr& operator=(const ComPtr&) = delete;
    ComPtr& operator=(ComPtr&& o) noexcept {
        ComPtr moved(std::move(o));
        std::swap(p_, moved.p_);
        return *this;
    }
    ~ComPtr() { reset(); }

    ComPtr copy() const {
        if (p_) p_->AddRef();
        return ComPtr(p_);
    }
    void reset() {
        if (p_) p_->Release();
        p_ = nullptr;
    }

    T* get() const { return p_; }
    T* operator->() const { return p_; }
    T& operator*() const { return *p_; }
    explicit operator bool() const { return p_ != nullptr; }

    // For creation functions with a T** out parameter: releases what it holds, then gives the address.
    T** put() {
        reset();
        return &p_;
    }

#ifdef _WIN32
    // Interface U of the same object. The pointer must hold an object.
    template <class U>
    HRESULT as(U** out) const {
        return p_->QueryInterface(__uuidof(U), reinterpret_cast<void**>(out));
    }
#endif

private:
    T* p_ = nullptr;
};

}  // namespace re
