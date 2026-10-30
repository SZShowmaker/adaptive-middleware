#pragma once
#include <amw/cm/cm.hpp>
#include <cstring>

namespace amw::cm {
using Bytes = std::vector<uint8_t>;
// This is a transport ceiling, not a business schema or a preallocation size.
inline constexpr size_t binary_wire_limit = 16 * 1024 * 1024;
inline constexpr const char* binary_type_id = "amw.binary.v1";

class BinaryPublisher {
  public:
    BinaryPublisher() = default;
    BinaryPublisher(PublisherBase base, size_t limit) : base_(std::move(base)), limit_(limit) {}
    Result try_publish(Bytes bytes) {
        if (bytes.size() > limit_) return {Code::invalid_sample, "binary payload exceeds limit"};
        return base_.submit(std::make_shared<const Bytes>(std::move(bytes)));
    }
    // Copies before returning: the caller may immediately reuse its source buffer.
    Result try_publish(const void* data, size_t size) {
        if (size > limit_ || (size && !data))
            return {Code::invalid_sample, "invalid binary payload"};
        Bytes bytes(size);
        if (size) std::memcpy(bytes.data(), data, size);
        return try_publish(std::move(bytes));
    }
    Metrics metrics() const { return base_.metrics(); }
    int matches() const { return base_.matches(); }
  private:
    PublisherBase base_;
    size_t limit_{};
};
// Byte accounting includes retained vector capacity, not only logical size.
inline void configure_binary_event(Event& event, size_t limit) {
    event.type_id = binary_type_id;
    event.validate = [limit](const void* p) { return static_cast<const Bytes*>(p)->size() <= limit; };
    event.size = [](const void* p) { return sizeof(Bytes) + static_cast<const Bytes*>(p)->capacity(); };
}
} // namespace amw::cm
