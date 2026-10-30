#include <amw/cm/bytes.hpp>
#include <amw/cm/fastdds_binding.hpp>
#include <fastcdr/Cdr.h>
#include <fastcdr/FastBuffer.h>
#include <cassert>
#include <iostream>

int main() {
    using namespace amw::cm;
    namespace dds = eprosima::fastdds::dds;
    namespace rtps = eprosima::fastdds::rtps;
    auto registry = fastdds::binary_registry(65556);
    auto type = registry.at(binary_type_id).support;
    rtps::SerializedPayload_t payload(65564);
    for (size_t n : {size_t(0), size_t(1), size_t(4456), size_t(65556)}) {
        Bytes input(n), output;
        for (size_t i = 0; i < n; ++i) input[i] = uint8_t(i);
        assert(type->serialize(&input, payload, dds::XCDR_DATA_REPRESENTATION));
        assert(type->deserialize(payload, &output) && input == output);
        const auto unpadded=payload.length;
        payload.length=(payload.length+3)&~uint32_t(3);
        assert(type->deserialize(payload,&output) && input==output);
        payload.length=unpadded;
        // Independent Fast CDR reader verifies the common envelope representation.
        eprosima::fastcdr::FastBuffer buffer(reinterpret_cast<char*>(payload.data), payload.length);
        eprosima::fastcdr::Cdr cdr(buffer, eprosima::fastcdr::Cdr::DEFAULT_ENDIAN, eprosima::fastcdr::XCDRv1);
        cdr.read_encapsulation();
        Bytes decoded;
        cdr >> decoded;
        assert(input == decoded);
    }
    Bytes original{9}, output=original;
    payload.data[4]=0xff; payload.data[5]=0xff; payload.data[6]=0xff; payload.data[7]=0xff;
    assert(!type->deserialize(payload,&output) && output==original);
    payload.length=7;
    assert(!type->deserialize(payload,&output));
    Bytes too_large(65557);
    assert(!type->serialize(&too_large,payload,dds::XCDR_DATA_REPRESENTATION));
    assert(!type->serialize(&original,payload,dds::XCDR2_DATA_REPRESENTATION));
    // Big-endian CDR envelope is accepted; payload bytes themselves are never swapped.
    payload.length=11;
    const uint8_t be[]={0,0,0,0,0,0,0,3,0x12,0x34,0x56};
    std::memcpy(payload.data,be,sizeof be);
    assert(type->deserialize(payload,&output) && output==Bytes({0x12,0x34,0x56}));
    payload.data[1]=7;
    assert(!type->deserialize(payload,&output));
    std::cout << "binary codec: limits, malformed input, XCDR1 interoperability passed\n";
}
