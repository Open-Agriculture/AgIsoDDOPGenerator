//================================================================================================
/// @file c_export.cpp
///
/// @brief Implements the C/C++ header export, which lets firmware include a DDOP made in the editor
/// @author Sujan Dumaru
///
/// @copyright 2026 The Open-Agriculture developers
//================================================================================================
#include "c_export.hpp"

#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

using ObjectTypes = isobus::task_controller_object::ObjectTypes;
using DeviceElementObject = isobus::task_controller_object::DeviceElementObject;
using DeviceProcessDataObject = isobus::task_controller_object::DeviceProcessDataObject;
using DevicePropertyObject = isobus::task_controller_object::DevicePropertyObject;

constexpr std::size_t BYTES_PER_LINE = 12;

static bool is_ascii_digit(char character)
{
	return (character >= '0') && (character <= '9');
}

std::string make_c_identifier(const std::string &text)
{
	std::string retVal;

	for (char character : text)
	{
		if ((character >= 'a') && (character <= 'z'))
		{
			character = static_cast<char>(character - 'a' + 'A');
		}

		if (is_ascii_digit(character) || ((character >= 'A') && (character <= 'Z')))
		{
			retVal.push_back(character);
		}
		else if (!retVal.empty() && ('_' != retVal.back()))
		{
			retVal.push_back('_');
		}
	}

	if (!retVal.empty() && ('_' == retVal.back()))
	{
		retVal.pop_back();
	}
	return retVal;
}

std::string c_export_prefix_from_path(const std::string &path)
{
	std::string retVal = make_c_identifier(std::filesystem::u8path(path).stem().u8string());

	if (retVal.empty())
	{
		retVal = "DDOP";
	}
	else if (is_ascii_digit(retVal.front()))
	{
		retVal = "DDOP_" + retVal;
	}
	return retVal;
}

// Lower case, which make_c_identifier() never produces, so no designator can take the name of another object
static std::string object_id_suffix(std::uint16_t objectID)
{
	return "_obj" + std::to_string(objectID);
}

std::map<std::uint16_t, std::string> make_c_object_names(isobus::DeviceDescriptorObjectPool &pool)
{
	std::map<std::uint16_t, std::string> retVal;
	std::map<std::string, std::size_t> timesUsed;

	for (std::uint16_t i = 0; i < pool.size(); i++)
	{
		const auto object = pool.get_object_by_index(i);

		if (nullptr != object)
		{
			const std::string designator = make_c_identifier(object->get_designator());
			const std::string name = object->get_table_id() + (designator.empty() ? object_id_suffix(object->get_object_id()) : ("_" + designator));

			retVal[object->get_object_id()] = name;
			timesUsed[name]++;
		}
	}

	for (auto &name : retVal)
	{
		if (timesUsed[name.second] > 1)
		{
			name.second += object_id_suffix(name.first);
		}
	}
	return retVal;
}

// Printable ASCII only, so a designator can't open or end a comment inside the one it is quoted in, or break a line
static std::string make_comment_safe(const std::string &text)
{
	std::string retVal;

	for (const char character : text)
	{
		const bool printable = (character >= ' ') && (character <= '~');
		const bool endsComment = ('/' == character) && !retVal.empty() && ('*' == retVal.back());
		const bool opensComment = ('*' == character) && !retVal.empty() && ('/' == retVal.back());
		retVal.push_back((printable && !endsComment && !opensComment) ? character : '?');
	}
	return retVal;
}

static void append_define(std::string &header, const std::string &name, const std::string &value)
{
	header += "#define " + name + (value.empty() ? "" : " ") + value + "\n";
}

bool generate_c_header(isobus::DeviceDescriptorObjectPool &pool, const std::string &prefix, std::string &header)
{
	std::vector<std::uint8_t> binaryPool;

	header.clear();

	const auto device = pool.get_object_by_id(0);

	if ((nullptr == device) || !pool.generate_binary_object_pool(binaryPool) || binaryPool.empty())
	{
		return false;
	}

	const auto names = make_c_object_names(pool);
	const std::string unusedMacro = prefix + "_MAYBE_UNUSED";
	std::string objectIDs;
	std::string elementNumbers;
	std::string ddis;

	for (std::uint16_t i = 0; i < pool.size(); i++)
	{
		const auto object = pool.get_object_by_index(i);

		if (nullptr == object)
		{
			continue;
		}

		const std::string name = prefix + "_" + names.at(object->get_object_id());
		append_define(objectIDs, name + "_ID", std::to_string(object->get_object_id()) + "u");

		if (ObjectTypes::DeviceElement == object->get_object_type())
		{
			append_define(elementNumbers, name + "_ELEMENT", std::to_string(std::static_pointer_cast<DeviceElementObject>(object)->get_element_number()) + "u");
		}
		else if (ObjectTypes::DeviceProcessData == object->get_object_type())
		{
			append_define(ddis, name + "_DDI", std::to_string(std::static_pointer_cast<DeviceProcessDataObject>(object)->get_ddi()) + "u");
		}
		else if (ObjectTypes::DeviceProperty == object->get_object_type())
		{
			append_define(ddis, name + "_DDI", std::to_string(std::static_pointer_cast<DevicePropertyObject>(object)->get_ddi()) + "u");
		}
	}

	const std::string sizeText = std::to_string(binaryPool.size());
	const std::string versionText = std::to_string(pool.get_task_controller_compatibility_level());

	header = "/*\n";
	header += " * Device descriptor object pool (DDOP) of \"" + make_comment_safe(device->get_designator()) + "\"\n";
	header += " *\n";
	header += " * Generated by AgIsoDDOPGenerator with File > Export as C/C++. Don't edit it by hand:\n";
	header += " * change the DDOP in the editor and export it again.\n";
	header += " *\n";
	header += " * Task controller version " + versionText + ", " + sizeText + " bytes\n";
	header += " */\n";
	header += "#ifndef " + prefix + "_H\n";
	header += "#define " + prefix + "_H\n\n";
	header += "#include <stdint.h>\n\n";
	header += "#if defined(__GNUC__) || defined(__clang__)\n";
	append_define(header, unusedMacro, "__attribute__((unused))");
	header += "#else\n";
	append_define(header, unusedMacro, "");
	header += "#endif\n\n";

	header += "/* The pool */\n";
	append_define(header, prefix + "_TC_VERSION", versionText + "u");
	append_define(header, prefix + "_SIZE", sizeText + "u");
	header += "\n/* Object IDs */\n" + objectIDs;

	if (!elementNumbers.empty())
	{
		header += "\n/* Device element numbers */\n" + elementNumbers;
	}
	if (!ddis.empty())
	{
		header += "\n/* DDIs of the process data and properties */\n" + ddis;
	}

	header += "\n/* The binary pool to hand to the task controller client, byte for byte what File > Save as writes at this version */\n";
	header += "static const uint8_t " + prefix + "_DATA[" + prefix + "_SIZE] " + unusedMacro + " = {";

	for (std::size_t i = 0; i < binaryPool.size(); i++)
	{
		char byteText[8];
		std::snprintf(byteText, sizeof(byteText), "0x%02X", static_cast<unsigned int>(binaryPool[i]));
		header += (0 == (i % BYTES_PER_LINE)) ? "\n\t" : " ";
		header += byteText;
		header += (i + 1 < binaryPool.size()) ? "," : "";
	}
	header += "\n};\n";
	header += "\n#endif /* " + prefix + "_H */\n";
	return true;
}
