#pragma once

#include <cstddef>
#include <optional>
#include <vector>

namespace perflens::core {

template <typename T>
class RingBuffer {
public:
    explicit RingBuffer(std::size_t capacity)
        : capacity_(capacity == 0 ? 1 : capacity)
        , storage_(capacity_) {}

    void push(T value) {
        storage_[head_] = std::move(value);
        head_ = (head_ + 1) % capacity_;
        if (size_ < capacity_) {
            ++size_;
        } else {
            full_cycles_ = true;
        }
    }

    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

    [[nodiscard]] std::optional<T> latest() const {
        if (size_ == 0) {
            return std::nullopt;
        }
        const std::size_t index = (head_ + capacity_ - 1) % capacity_;
        return storage_[index];
    }

    template <typename Fn>
    void for_each_chronological(Fn&& fn) const {
        if (size_ == 0) {
            return;
        }
        const std::size_t start = full_cycles_ ? head_ : 0;
        for (std::size_t i = 0; i < size_; ++i) {
            fn(storage_[(start + i) % capacity_]);
        }
    }

    void clear() {
        head_ = 0;
        size_ = 0;
        full_cycles_ = false;
    }

private:
    std::size_t capacity_;
    std::vector<T> storage_;
    std::size_t head_{0};
    std::size_t size_{0};
    bool full_cycles_{false};
};

} // namespace perflens::core
