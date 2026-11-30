file(READ "${CMAKE_CURRENT_LIST_DIR}/../dependencies.lock.json" _amw_versions)
foreach(_component amw fastdds fastcdr fastdds_gen vsomeip)
  string(JSON AMW_${_component}_VERSION GET "${_amw_versions}" "${_component}")
endforeach()
