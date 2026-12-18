#pragma once
#include "types.hpp"
#include <amw/cm/bytes.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace amw_binary {
inline constexpr size_t payload_limit = @LIMIT@;
inline constexpr uint32_t magic = @MAGIC@u;
static_assert(sizeof(float)==4 && sizeof(double)==8 && std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559);
struct ProtocolError : std::runtime_error { using std::runtime_error::runtime_error; };
inline void require(bool condition, const char *message) {
    if (!condition) throw ProtocolError(message);
}

template<class T> void little_endian(T& value) {
    const uint16_t one = 1;
    if (*reinterpret_cast<const unsigned char*>(&one) == 0) {
        auto first = reinterpret_cast<unsigned char*>(&value);
        std::reverse(first, first + sizeof(T));
    }
}

class Writer {
    size_t position = 0;
public:
    amw::cm::Bytes bytes;
    explicit Writer(size_t size = 0) {
        require(size <= payload_limit, "binary sample too large");
        if(size) bytes.resize(size);
    }
    void append(const void* src, size_t n) {
        require(n <= payload_limit-position, "binary sample too large");
        if(position+n > bytes.size()) bytes.resize(position+n);
        if(n) std::memcpy(bytes.data()+position,src,n);
        position+=n;
    }
    size_t size() const { return position; }
    amw::cm::Bytes finish() { bytes.resize(position); return std::move(bytes); }
    template<class T> void operator()(const T& v) {
        if constexpr(std::is_enum_v<T>) {
            require(known(v),"unknown enumerator");
            (*this)(static_cast<int32_t>(v));
        } else if constexpr(std::is_same_v<T,bool>) {
            (*this)(static_cast<uint8_t>(v));
        } else if constexpr(std::is_arithmetic_v<T>) {
            if constexpr(std::is_floating_point_v<T>) require(std::isfinite(v),"non-finite number");
            T scalar=v;
            little_endian(scalar);
            append(&scalar,sizeof(T));
        } else visit(*this,v);
    }
    void operator()(const std::string& v,size_t max) {
        require(v.size()<=max,"string too long");
        (*this)(uint32_t(v.size()));
        append(v.data(),v.size());
    }
    template<class T,size_t N,class... B> void operator()(const std::array<T,N>& v,B... bounds) {
        for(const auto& item:v) (*this)(item,bounds...);
    }
    template<class T,class... B> void operator()(const std::vector<T>& v,size_t max,B... bounds) {
        require(v.size()<=max,"sequence too long");
        (*this)(uint32_t(v.size()));
        if constexpr(std::is_same_v<T,uint8_t>) append(v.data(),v.size());
        else for(const T& item:v) (*this)(item,bounds...);
    }
};

class Reader {
    const amw::cm::Bytes& data;
    size_t position = 0;
    // Bound allocations even for nested containers with tiny serialized lengths.
    size_t budget = payload_limit * 16;
    void read(void* dest,size_t n) {
        require(n<=remaining(),"incomplete binary sample");
        if(n) std::memcpy(dest,data.data()+position,n);
        position+=n;
    }
    uint32_t count(size_t max,size_t unit) {
        uint32_t n;
        (*this)(n);
        require(n<=max && n<=remaining() && n<=budget/unit,"invalid binary length");
        budget-=n*unit;
        return n;
    }
public:
    explicit Reader(const amw::cm::Bytes& input):data(input) {
        require(data.size()<=payload_limit,"binary sample too large");
    }
    size_t remaining() const { return data.size()-position; }
    template<class T> void operator()(T& v) {
        if constexpr(std::is_enum_v<T>) {
            int32_t n; (*this)(n);
            v=static_cast<T>(n);
            require(known(v),"unknown enumerator");
        } else if constexpr(std::is_same_v<T,bool>) {
            uint8_t n; (*this)(n);
            require(n<=1,"invalid boolean");
            v=n!=0;
        } else if constexpr(std::is_arithmetic_v<T>) {
            read(&v,sizeof(T)); little_endian(v);
            if constexpr(std::is_floating_point_v<T>) require(std::isfinite(v),"non-finite number");
        } else visit(*this,v);
    }
    void operator()(std::string& v,size_t max) {
        v.resize(count(max,1));
        read(v.data(),v.size());
    }
    template<class T,size_t N,class... B> void operator()(std::array<T,N>& v,B... bounds) {
        for(auto& item:v) (*this)(item,bounds...);
    }
    template<class T,class... B> void operator()(std::vector<T>& v,size_t max,B... bounds) {
        v.resize(count(max,sizeof(T)));
        if constexpr(std::is_same_v<T,bool>) {
            for(size_t i=0; i<v.size(); ++i) { bool item; (*this)(item); v[i]=item; }
        } else if constexpr(std::is_same_v<T,uint8_t>) read(v.data(),v.size());
        else for(auto& item:v) (*this)(item,bounds...);
    }
};

template<class T> amw::cm::Bytes encode(const T& value) {
    constexpr auto length=FixedPayloadSize<T>::value;
    Writer w(length?length+8:0);
    w(magic); w(Signature<T>::value); w(value);
    require(!length || w.size()==length+8,"encoded size mismatch");
    return w.finish();
}
template<class T> void unpack(Reader& r,T& value) {
    uint32_t prefix,signature;
    r(prefix); r(signature);
    require(prefix==magic && signature==Signature<T>::value,"binary profile or type mismatch");
    r(value);
    require(!r.remaining(),"unexpected trailing bytes");
}
template<class T> T decode(const amw::cm::Bytes& bytes) {
    T value{};
    Reader r(bytes);
    unpack(r,value);
    return value;
}
template<class T> std::shared_ptr<const T> decode_shared(const amw::cm::Bytes& bytes) {
    auto value=std::make_shared<T>();
    Reader r(bytes);
    unpack(r,*value);
    return value;
}
template<class T> class Publisher {
    amw::cm::BinaryPublisher& raw;
public:
    explicit Publisher(amw::cm::BinaryPublisher& p):raw(p){}
    amw::cm::Result try_publish(const T& sample) {
        try { return raw.try_publish(encode(sample)); }
        catch(const ProtocolError& ex) { return {amw::cm::Code::invalid_sample,ex.what()}; }
    }
    int matches() const { return raw.matches(); }
    amw::cm::Metrics metrics() const { return raw.metrics(); }
};
template<class T> auto receiver(std::function<void(std::shared_ptr<const T>,amw::cm::SampleInfo)> callback) {
    if(!callback) throw std::invalid_argument("empty object callback");
    return [callback=std::move(callback)](std::shared_ptr<const amw::cm::Bytes> bytes,amw::cm::SampleInfo info) {
        callback(decode_shared<T>(*bytes),info);
    };
}
} // namespace amw_binary
