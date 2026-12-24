// Mantis - tables that live in PSRAM instead of the internal RAM.
//
// The S3's internal RAM is what the Wi-Fi driver, the network stack, the tasks' stacks and DMA need, and
// it is short; its 8 MB of PSRAM are nearly all free. The tools' big tables (scan results, node lists,
// chat histories, captures) only need to be memory, so they go to PSRAM:
//
//   PsramArray<Network, 64> g_nets;    // instead of  Network g_nets[64];
//   PsramBox<Handshakes> g_hs;         // instead of  Handshakes g_hs;   (g_hs->..., *g_hs)
//
// The memory is taken on first use (a tool's begin() touches it, so it is there before any other task
// can race for it), zeroed and default-constructed like a static array. Without PSRAM (a board that has
// none) it comes from the internal heap instead. Not for data that an interrupt handler or DMA touches,
// nor for a task that writes the flash while using it.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <esp_heap_caps.h>

#include <cstddef>
#include <cstdlib>
#include <new>
#include <type_traits>
#include <utility>

namespace mantis {

namespace psram {

// Zeroed memory for `bytes`, from PSRAM if the board has it, else the internal heap. Never nullptr: the
// device cannot run without its tables, so it stops with a clear reason instead of crashing later.
inline void* zalloc(size_t bytes) {
    void* p = heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == nullptr) p = heap_caps_calloc(1, bytes, MALLOC_CAP_8BIT);
    if (p == nullptr) abort();  // out of memory at start: nothing sensible to do
    return p;
}

}  // namespace psram

// A fixed array of N elements in PSRAM, used like T[N]: a[i], &a[i], for (T& x : a), a.size().
template <typename T, size_t N>
class PsramArray {
public:
    constexpr PsramArray() = default;
    PsramArray(const PsramArray&) = delete;
    PsramArray& operator=(const PsramArray&) = delete;

    T& operator[](size_t i) { return data()[i]; }
    const T& operator[](size_t i) const { return data()[i]; }
    T* data() const {
        if (p_ == nullptr) {
            T* p = static_cast<T*>(psram::zalloc(sizeof(T) * N));  // zeroed: a static array's start
            if constexpr (!std::is_trivially_default_constructible<T>::value)
                for (size_t i = 0; i < N; ++i) new (&p[i]) T();  // default member values, as a static array gets
            p_ = p;
        }
        return p_;
    }
    T* begin() { return data(); }
    T* end() { return data() + N; }
    const T* begin() const { return data(); }
    const T* end() const { return data() + N; }
    static constexpr size_t size() { return N; }
    static constexpr size_t bytes() { return sizeof(T) * N; }

private:
    mutable T* p_ = nullptr;
};

// One object in PSRAM, used through -> and *. Default-constructed on first use, or constructed with
// arguments by emplace() before that (in the tool's begin()).
template <typename T>
class PsramBox {
public:
    constexpr PsramBox() = default;
    PsramBox(const PsramBox&) = delete;
    PsramBox& operator=(const PsramBox&) = delete;

    template <typename... A>
    T& emplace(A&&... args) {
        if (p_ == nullptr) p_ = new (psram::zalloc(sizeof(T))) T(std::forward<A>(args)...);
        return *p_;
    }
    T* get() const {
        if (p_ == nullptr) {
            if constexpr (std::is_default_constructible<T>::value) p_ = new (psram::zalloc(sizeof(T))) T();
            else abort();  // a type without a default constructor must be emplace()d in begin()
        }
        return p_;
    }
    T* operator->() const { return get(); }
    T& operator*() const { return *get(); }

private:
    mutable T* p_ = nullptr;
};

}  // namespace mantis
