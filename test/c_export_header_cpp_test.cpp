//================================================================================================
/// @file c_export_header_cpp_test.cpp
///
/// @brief Compiles an exported DDOP header as C++ and loads its pool with AgIsoStack++
/// @author Sujan Dumaru
///
/// @copyright 2026 The Open-Agriculture developers
//================================================================================================

#include "example_ddop.h"

#include "isobus/isobus/isobus_device_descriptor_object_pool.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

int main()
{
	std::vector<std::uint8_t> headerBytes(EXAMPLE_DDOP_DATA, EXAMPLE_DDOP_DATA + EXAMPLE_DDOP_SIZE);
	isobus::DeviceDescriptorObjectPool pool(EXAMPLE_DDOP_TC_VERSION);
	std::vector<std::uint8_t> savedBytes;

	if (!pool.deserialize_binary_object_pool(EXAMPLE_DDOP_DATA, EXAMPLE_DDOP_SIZE, isobus::NAME(0)) ||
	    !pool.generate_binary_object_pool(savedBytes) ||
	    (savedBytes != headerBytes))
	{
		std::fprintf(stderr, "FAIL: AgIsoStack++ cannot load the header's pool unchanged\n");
		return EXIT_FAILURE;
	}

	std::printf("PASS: the C++ header compiles and AgIsoStack++ loads its %u objects\n", pool.size());
	return EXIT_SUCCESS;
}
