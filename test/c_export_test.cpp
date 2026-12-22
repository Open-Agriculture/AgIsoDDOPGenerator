//================================================================================================
/// @file c_export_test.cpp
///
/// @brief Checks the names and the header text that the C/C++ export writes
/// @author Sujan Dumaru
///
/// @copyright 2026 The Open-Agriculture developers
//================================================================================================

#include "c_export.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace isobus::task_controller_object;

// Not assert(): the repository builds Release by default, and NDEBUG would delete the check
#define CHECK(condition) check_condition((condition), #condition, __LINE__)

static void check_condition(bool result, const char *text, int line)
{
	if (!result)
	{
		std::fprintf(stderr, "FAIL line %d: %s\n", line, text);
		std::exit(1);
	}
}

static void check_identifiers()
{
	CHECK("BOOM_1" == make_c_identifier("Boom 1"));
	CHECK("SECTION_WIDTH" == make_c_identifier("  Section--width! "));
	CHECK("ACTUAL_RATE_L_HA" == make_c_identifier("Actual rate (L/ha)"));
	CHECK("D_BIT" == make_c_identifier(std::string("D\xC3\xBC") + "bit")); // "Dübit": the accented letter's bytes become one underscore
	CHECK("" == make_c_identifier(""));
	CHECK("" == make_c_identifier("%"));
	CHECK("" == make_c_identifier("\xC2\xB5")); // "µ" alone
	CHECK("M" == make_c_identifier("\xC2\xB5m")); // "µm"
}

static void check_prefixes()
{
	CHECK("SPRAYER_DDOP" == c_export_prefix_from_path("/home/me/sprayer_ddop.h"));
	CHECK("SPRAYER_DDOP" == c_export_prefix_from_path("sprayer ddop.hpp"));
	CHECK("SEEDER" == c_export_prefix_from_path("seeder"));
	CHECK("DDOP_2026_SEEDER" == c_export_prefix_from_path("/tmp/2026-seeder.h"));
	CHECK("DDOP" == c_export_prefix_from_path("/tmp/%.h"));
	CHECK("DDOP" == c_export_prefix_from_path("/tmp/folder.with.dots/"));
	CHECK("SPRAYER_V2" == c_export_prefix_from_path("sprayer.v2.h"));
}

static void add_named_objects(isobus::DeviceDescriptorObjectPool &pool)
{
	std::array<std::uint8_t, 7> localization = { 'e', 'n', 0x50, 0x00, 0x00, 0x00, 0xFF };

	CHECK(pool.add_device("Sprayer", "1.0", "SN1", "STRUCT1", localization, {}, 0xA000000000000000));
	CHECK(pool.add_device_element("Root", 0, 0, DeviceElementObject::Type::Device, 1));
	CHECK(pool.add_device_element("Boom", 1, 1, DeviceElementObject::Type::Function, 2));
	CHECK(pool.add_device_element("Boom", 2, 1, DeviceElementObject::Type::Function, 3));
	CHECK(pool.add_device_element("Boom 2", 3, 1, DeviceElementObject::Type::Function, 4));
	CHECK(pool.add_device_element(std::string("Spr\xC3\xBC") + "her", 4, 1, DeviceElementObject::Type::Section, 5));
	CHECK(pool.add_device_value_presentation("mm", 0, 1.0f, 0, 6));
	CHECK(pool.add_device_value_presentation("%", 0, 1.0f, 0, 7));
	CHECK(pool.add_device_process_data("Width", 70, 6, 0x01, 0x01, 8));
	CHECK(pool.add_device_property("Width", 3000, 67, 6, 9));
}

static void check_object_names()
{
	isobus::DeviceDescriptorObjectPool pool(4);
	add_named_objects(pool);

	const auto names = make_c_object_names(pool);

	CHECK(10 == names.size());
	CHECK("DVC_SPRAYER" == names.at(0));
	CHECK("DET_ROOT" == names.at(1));
	CHECK("DET_BOOM_obj2" == names.at(2)); // both "Boom" elements get their object ID
	CHECK("DET_BOOM_obj3" == names.at(3));
	CHECK("DET_BOOM_2" == names.at(4)); // "Boom 2" keeps its name whatever the others are called
	CHECK("DET_SPR_HER" == names.at(5));
	CHECK("DVP_MM" == names.at(6));
	CHECK("DVP_obj7" == names.at(7)); // "%" has nothing to name it by
	CHECK("DPD_WIDTH" == names.at(8)); // the table ID keeps a DPD and a DPT of the same name apart
	CHECK("DPT_WIDTH" == names.at(9));

	std::set<std::string> uniqueNames;

	for (const auto &name : names)
	{
		uniqueNames.insert(name.second);
	}
	CHECK(names.size() == uniqueNames.size());
}

// The value of "#define name value", or an empty string when the header has no such line
static std::string find_define(const std::string &header, const std::string &name)
{
	std::istringstream lines(header);
	std::string line;
	const std::string start = "#define " + name + " ";

	while (std::getline(lines, line))
	{
		if (0 == line.compare(0, start.size(), start))
		{
			return line.substr(start.size());
		}
	}
	return "";
}

// The bytes of "static const uint8_t name[...] ... = { 0x.., ... };"
static std::vector<std::uint8_t> find_byte_array(const std::string &header, const std::string &name)
{
	std::vector<std::uint8_t> retVal;
	const auto start = header.find("static const uint8_t " + name + "[");

	if (std::string::npos != start)
	{
		const auto open = header.find('{', start);
		const auto close = header.find('}', open);
		std::istringstream bytes(header.substr(open + 1, close - open - 1));
		std::string byte;

		while (bytes >> byte)
		{
			retVal.push_back(static_cast<std::uint8_t>(std::stoul(byte, nullptr, 16)));
		}
	}
	return retVal;
}

// Every object ID of the pool is defined exactly once, by the name make_c_object_names() gave it
static void check_object_id_defines(isobus::DeviceDescriptorObjectPool &pool, const std::string &prefix, const std::string &header)
{
	const auto names = make_c_object_names(pool);
	std::size_t objectIDLines = 0;
	std::istringstream lines(header);
	std::string line;

	for (const auto &name : names)
	{
		CHECK((std::to_string(name.first) + "u") == find_define(header, prefix + "_" + name.second + "_ID"));
	}

	while (std::getline(lines, line))
	{
		if ((0 == line.compare(0, 8, "#define ")) && (line.find("_ID ") != std::string::npos))
		{
			objectIDLines++;
		}
	}
	CHECK(pool.size() == objectIDLines);
}

static void check_header()
{
	isobus::DeviceDescriptorObjectPool pool(4);
	std::string header;
	std::vector<std::uint8_t> binaryPool;

	add_named_objects(pool);
	CHECK(pool.generate_binary_object_pool(binaryPool));
	CHECK(generate_c_header(pool, "TEST", header));
	CHECK(binaryPool == find_byte_array(header, "TEST_DATA"));
	CHECK((std::to_string(binaryPool.size()) + "u") == find_define(header, "TEST_SIZE"));
	CHECK("4u" == find_define(header, "TEST_TC_VERSION"));
	CHECK("1u" == find_define(header, "TEST_DET_BOOM_obj2_ELEMENT"));
	CHECK("3u" == find_define(header, "TEST_DET_BOOM_2_ELEMENT"));
	CHECK("70u" == find_define(header, "TEST_DPD_WIDTH_DDI"));
	CHECK("67u" == find_define(header, "TEST_DPT_WIDTH_DDI"));
	CHECK(std::string::npos != header.find("#ifndef TEST_H\n#define TEST_H\n"));
	check_object_id_defines(pool, "TEST", header);

	// Exporting must not change the pool
	std::vector<std::uint8_t> binaryPoolAfterExport;
	CHECK(pool.generate_binary_object_pool(binaryPoolAfterExport));
	CHECK(binaryPool == binaryPoolAfterExport);

	pool.set_task_controller_compatibility_level(3);
	CHECK(generate_c_header(pool, "TEST", header));
	CHECK("3u" == find_define(header, "TEST_TC_VERSION"));

	// A designator can't close the comment it is quoted in
	isobus::DeviceDescriptorObjectPool commentPool(4);
	std::array<std::uint8_t, 7> localization = { 'e', 'n', 0x50, 0x00, 0x00, 0x00, 0xFF };
	CHECK(commentPool.add_device("A */ B /* C\nD", "1.0", "SN1", "STRUCT1", localization, {}, 0xA000000000000000));
	CHECK(commentPool.add_device_element("Root", 0, 0, DeviceElementObject::Type::Device, 1));
	CHECK(generate_c_header(commentPool, "TEST", header));
	CHECK(std::string::npos != header.find("of \"A *? B /? C?D\""));

	// A pool that can't be saved can't be exported
	isobus::DeviceDescriptorObjectPool emptyPool(4);
	CHECK(!generate_c_header(emptyPool, "TEST", header));
	CHECK(header.empty());
}

// The header of a DDOP file holds exactly the bytes that File > Save writes for it
static std::string check_example(const char *path, std::uint8_t version)
{
	std::ifstream inputFile(path, std::ios::binary);
	CHECK(static_cast<bool>(inputFile));

	std::vector<std::uint8_t> fileBytes((std::istreambuf_iterator<char>(inputFile)), std::istreambuf_iterator<char>());
	std::vector<std::uint8_t> loadedBytes = fileBytes;
	isobus::DeviceDescriptorObjectPool pool(version);
	std::string header;

	CHECK(pool.deserialize_binary_object_pool(loadedBytes, isobus::NAME(0)));
	CHECK(generate_c_header(pool, "EXAMPLE_DDOP", header));
	CHECK(fileBytes == find_byte_array(header, "EXAMPLE_DDOP_DATA"));
	CHECK((std::to_string(fileBytes.size()) + "u") == find_define(header, "EXAMPLE_DDOP_SIZE"));
	CHECK((std::to_string(version) + "u") == find_define(header, "EXAMPLE_DDOP_TC_VERSION"));
	check_object_id_defines(pool, "EXAMPLE_DDOP", header);

	std::printf("PASS: %s exports as %zu bytes and %u object IDs at version %u\n", path, fileBytes.size(), pool.size(), version);
	return header;
}

int main(int argc, char **argv)
{
	if ((3 == argc) || (4 == argc))
	{
		const std::string header = check_example(argv[1], ("4" == std::string(argv[2])) ? 4 : 3);

		if (4 == argc)
		{
			std::ofstream outputFile(argv[3], std::ios::binary);
			outputFile << header;
			outputFile.close();
			CHECK(static_cast<bool>(outputFile));
		}
		return EXIT_SUCCESS;
	}
	if (1 != argc)
	{
		std::fprintf(stderr, "usage: %s [<path to .ddop> <task controller version: 3 or 4> [<path to write the header to>]]\n", argv[0]);
		return EXIT_FAILURE;
	}

	check_identifiers();
	check_prefixes();
	check_object_names();
	check_header();

	std::printf("PASS: C/C++ export names and header\n");
	return EXIT_SUCCESS;
}
