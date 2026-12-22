//================================================================================================
/// @file c_export.hpp
///
/// @brief Defines the C/C++ header export, which lets firmware include a DDOP made in the editor
/// @author Sujan Dumaru
///
/// @copyright 2026 The Open-Agriculture developers
//================================================================================================
#ifndef C_EXPORT_HPP
#define C_EXPORT_HPP

#include "isobus/isobus/isobus_device_descriptor_object_pool.hpp"

#include <cstdint>
#include <map>
#include <string>

/// @brief Turns text into part of an upper case C identifier
/// @details ASCII letters and digits are kept and upper cased. Every run of anything else, including
/// spaces and the bytes of accented letters, becomes one underscore, and underscores at either end are dropped.
/// @param[in] text The text to convert, such as a designator
/// @returns The identifier part, which is empty when the text has no ASCII letters or digits
std::string make_c_identifier(const std::string &text);

/// @brief The prefix of every name in a header exported to a path
/// @details The file name without its folder and extension, as a C identifier. It is DDOP when nothing
/// is left, and starts with DDOP_ when it would otherwise start with a digit.
/// @param[in] path The path the header is written to
/// @returns A valid C identifier, such as SPRAYER_DDOP for /home/me/sprayer_ddop.h
std::string c_export_prefix_from_path(const std::string &path);

/// @brief Gives every object in a pool a unique name for the constants in an exported header
/// @details A name is the table ID and the designator as a C identifier, such as DET_BOOM_1. An object
/// whose designator has no ASCII letters or digits, and every object whose name would clash with
/// another's, gets a lower case suffix with its object ID, such as DET_BOOM_obj2. A designator is
/// always upper cased, so the two forms never clash.
/// @param[in] pool The object pool to name the objects of
/// @returns The name of each object, keyed by object ID
std::map<std::uint16_t, std::string> make_c_object_names(isobus::DeviceDescriptorObjectPool &pool);

/// @brief Writes a DDOP as a C99 header that C and C++ firmware can include
/// @details The header holds the binary pool, byte for byte what File > Save as writes at the pool's
/// TC version, its size and TC version, and a constant for every object ID, device element number
/// and DDI, named by make_c_object_names().
/// @param[in,out] pool The object pool to export. It is serialized, but never modified.
/// @param[in] prefix The prefix of every name in the header, such as one from c_export_prefix_from_path()
/// @param[out] header The text of the header
/// @returns true if the pool serialized and the header was written, false if the pool has an error
bool generate_c_header(isobus::DeviceDescriptorObjectPool &pool, const std::string &prefix, std::string &header);

#endif // C_EXPORT_HPP
