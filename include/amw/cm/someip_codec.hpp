#pragma once
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace amw::cm::someip::wire {
// R25-11 PRS_SOMEIP_00759: length prefixes always use network order.
inline void check_width(size_t width) {
    if (width != 1 && width != 2 && width != 4)
        throw std::invalid_argument("invalid length width");
}
inline bool utf8(const std::string &s) {
    for (size_t i = 0; i < s.size();) {
        auto c = static_cast<uint8_t>(s[i++]);
        if (!c)
            return false;
        if (c < 0x80)
            continue;
        unsigned n;
        uint32_t cp;
        if (c >= 0xc2 && c <= 0xdf) {
            n = 1;
            cp = c & 31;
        } else if (c >= 0xe0 && c <= 0xef) {
            n = 2;
            cp = c & 15;
        } else if (c >= 0xf0 && c <= 0xf4) {
            n = 3;
            cp = c & 7;
        } else
            return false;
        if (s.size() - i < n)
            return false;
        const auto count = n;
        while (n--) {
            c = static_cast<uint8_t>(s[i++]);
            if ((c & 0xc0) != 0x80)
                return false;
            cp = (cp << 6) | (c & 63);
        }
        if ((count == 2 && cp < 0x800) || (count == 3 && cp < 0x10000) || cp > 0x10ffff ||
            (cp >= 0xd800 && cp <= 0xdfff))
            return false;
    }
    return true;
}
class Encoder {
    size_t limit_;

  public:
    std::vector<uint8_t> data;
    explicit Encoder(size_t limit) : limit_(limit) {}
    template <class T> void scalar(T v, bool little = false) {
        static_assert(std::is_arithmetic<T>::value, "arithmetic required");
        if (sizeof(T) > limit_ - data.size())
            throw std::length_error("SOME/IP payload limit exceeded");
        if constexpr (std::is_same<T, bool>::value)
            data.push_back(v ? 1 : 0);
        else {
            using U = std::conditional_t<
                sizeof(T) == 1, uint8_t,
                std::conditional_t<sizeof(T) == 2, uint16_t,
                                   std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>>>;
            U bits = 0;
            std::memcpy(&bits, &v, sizeof(T));
            for (size_t i = 0; i < sizeof(T); ++i)
                data.push_back(static_cast<uint8_t>(bits >> ((little ? i : sizeof(T) - 1 - i) * 8)));
        }
    }
    size_t begin_length(size_t width = 4) {
        check_width(width);
        auto mark = data.size();
        if (width > limit_ - mark)
            throw std::length_error("SOME/IP payload limit exceeded");
        data.resize(mark + width);
        return mark;
    }
    void end_length(size_t mark, size_t width = 4) {
        check_width(width);
        if (mark > data.size() || width > data.size() - mark)
            throw std::invalid_argument("bad length mark");
        auto length = data.size() - mark - width;
        if (length >= (uint64_t{1} << (8 * width)))
            throw std::length_error("SOME/IP length overflow");
        for (size_t i = 0; i < width; ++i)
            data[mark + i] = static_cast<uint8_t>(length >> (8 * (width - i - 1)));
    }
    void string(const std::string &s, size_t bound, size_t width = 4) {
        if (s.size() > bound || !utf8(s))
            throw std::invalid_argument("invalid SOME/IP UTF-8 string");
        auto p = begin_length(width);
        scalar<uint8_t>(0xef);
        scalar<uint8_t>(0xbb);
        scalar<uint8_t>(0xbf);
        for (unsigned char c : s)
            scalar<uint8_t>(c);
        scalar<uint8_t>(0);
        end_length(p, width);
    }
};
class Decoder {
    const uint8_t *data_;
    size_t size_, pos_ = 0;

  public:
    Decoder(const uint8_t *data, size_t size) : data_(data), size_(size) {
        if (size && !data)
            throw std::invalid_argument("null SOME/IP payload");
    }
    size_t remaining() const {
        return size_ - pos_;
    }
    template <class T> T scalar(bool little = false) {
        if (remaining() < sizeof(T))
            throw std::invalid_argument("truncated SOME/IP payload");
        if constexpr (std::is_same<T, bool>::value) {
            auto v = data_[pos_++];
            if (v > 1)
                throw std::invalid_argument("invalid SOME/IP boolean");
            return v != 0;
        } else {
            using U = std::conditional_t<
                sizeof(T) == 1, uint8_t,
                std::conditional_t<sizeof(T) == 2, uint16_t,
                                   std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>>>;
            U bits = 0;
            for (size_t i = 0; i < sizeof(T); ++i)
                bits |= static_cast<U>(data_[pos_++]) << (8 * (little ? i : sizeof(T) - 1 - i));
            T out{};
            std::memcpy(&out, &bits, sizeof(T));
            return out;
        }
    }
    Decoder block(size_t width = 4) {
        check_width(width);
        size_t n = 0;
        for (size_t i = 0; i < width; ++i)
            n = (n << 8) | scalar<uint8_t>();
        if (n > remaining())
            throw std::invalid_argument("truncated SOME/IP length block");
        Decoder out(data_ + pos_, n);
        pos_ += n;
        return out;
    }
    std::string string(size_t bound, size_t width = 4) {
        auto b = block(width);
        if (b.remaining() < 4 || b.remaining() - 4 > bound)
            throw std::invalid_argument("SOME/IP string bound");
        if (b.scalar<uint8_t>() != 0xef || b.scalar<uint8_t>() != 0xbb || b.scalar<uint8_t>() != 0xbf)
            throw std::invalid_argument("missing UTF-8 BOM");
        std::string s;
        while (b.remaining() > 1)
            s.push_back(static_cast<char>(b.scalar<uint8_t>()));
        if (b.scalar<uint8_t>() != 0 || !utf8(s))
            throw std::invalid_argument("invalid SOME/IP UTF-8 string");
        return s;
    }
    void finish() const {
        if (remaining())
            throw std::invalid_argument("trailing SOME/IP payload bytes");
    }
};
} // namespace amw::cm::someip::wire
