#include <amw/cm/bytes.hpp>
#include <amw/cm/fastdds_binding.hpp>
#include <cstring>

namespace amw::cm::fastdds {
namespace dds = eprosima::fastdds::dds;
namespace rtps = eprosima::fastdds::rtps;
namespace {
// Fixed XCDR1 envelope: encapsulation + sequence<uint8> length + opaque bytes.
// No business TypeObjects, recursive conversions, alignment or enum interpretation.
class BinaryType final : public dds::TopicDataType {
  public:
    explicit BinaryType(size_t limit) : limit_(limit) {
        set_name("amw::wire::BytesV1");
        // Fast DDS 3.6's preallocated pool requires a nonzero advertised size.
        // Binary generation defaults to DYNAMIC_REUSABLE to avoid reserving this
        // ceiling for every history slot. Data-sharing remains unsupported.
        max_serialized_type_size = uint32_t(limit + 8);
    }
    uint32_t calculate_serialized_size(const void* data, dds::DataRepresentationId_t representation) override {
        const auto n = static_cast<const Bytes*>(data)->size();
        return representation == dds::XCDR_DATA_REPRESENTATION && n <= limit_ ? uint32_t(n + 8) : 0;
    }
    bool serialize(const void* data, rtps::SerializedPayload_t& payload,
                   dds::DataRepresentationId_t representation) override {
        const auto size = calculate_serialized_size(data, representation);
        if (!size || size > payload.max_size || !payload.data) return false;
        const auto& bytes = *static_cast<const Bytes*>(data);
        auto* p = payload.data;
        p[0] = 0; p[1] = 1; p[2] = 0; p[3] = 0; // CDR_LE
        const uint32_t n = uint32_t(bytes.size());
        for (unsigned i = 0; i < 4; ++i) p[4 + i] = uint8_t(n >> (8 * i));
        if (n) std::memcpy(p + 8, bytes.data(), n);
        payload.encapsulation = CDR_LE;
        payload.length = size;
        return true;
    }
    bool deserialize(rtps::SerializedPayload_t& payload, void* data) override {
        const auto* p = payload.data;

        if (!p || payload.length < 8 || payload.length > payload.max_size || p[0] || p[1] > 1 || p[2] || p[3]) return false;
        uint32_t n = 0;
        for (unsigned i = 0; i < 4; ++i) n |= uint32_t(p[4 + i]) << (8 * (p[1] ? i : 3 - i));
        // RTPS submessages may append up to three alignment bytes. They are not
        // part of the application payload. Validate before allocating.
        if (n > limit_ || n > payload.length - 8 || payload.length - 8 - n > 3) return false;
        try { static_cast<Bytes*>(data)->assign(p + 8, p + 8 + n); }
        catch (...) { return false; }
        payload.encapsulation = p[1] ? CDR_LE : CDR_BE;
        return true;
    }
    void* create_data() override { return new Bytes; }
    void delete_data(void* data) override { delete static_cast<Bytes*>(data); }
    bool compute_key(rtps::SerializedPayload_t&, rtps::InstanceHandle_t&, bool) override { return false; }
    bool compute_key(const void*, rtps::InstanceHandle_t&, bool) override { return false; }
  private:
    size_t limit_;
};
}
TypeRegistry binary_registry(size_t max_payload_bytes) {
    if (!max_payload_bytes || max_payload_bytes > binary_wire_limit)
        throw std::invalid_argument("invalid binary payload limit");
    TypeRegistry registry;
    registry[binary_type_id] = {dds::TypeSupport(new BinaryType(max_payload_bytes)), {},
        [](const void* data) -> Sample { return std::make_shared<const Bytes>(*static_cast<const Bytes*>(data)); }};
    return registry;
}
} // namespace amw::cm::fastdds
