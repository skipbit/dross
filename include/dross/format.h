/**
 * @file format.h
 * @brief Format layer header for the dross library.
 *
 * This header provides access to all format parsing and serialization
 * functionality in the dross library. It includes support for various
 * structured data formats like TOML and CBOR, with JSON and YAML planned for
 * future releases.
 *
 * Usage:
 * @code
 * #include <dross/format.h>
 *
 * // TOML parsing
 * dross::data toml_data{"title = \"Example\""};
 * auto toml_result = dross::toml::deserialize(toml_data);
 * if (toml_result) {
 *     auto& config = toml_result.value();
 *     // Use dictionary directly
 * }
 *
 * // TOML serialization
 * dross::dictionary config;
 * config["key"] = dross::value(dross::string{"value"});
 * auto serialized = dross::toml::serialize(config);
 *
 * // The same dictionary as CBOR
 * auto packed = dross::cbor::serialize(config);
 * @endcode
 *
 * Supported formats:
 * - TOML: Type-safe parsing with dictionary API (dross::toml)
 * - CBOR: Binary format for every kind of dross::value (dross::cbor)
 * - JSON: Planned for future release (dross::json)
 * - YAML: Planned for future release (dross::yaml)
 *
 * Design principles:
 * - Type-safe APIs reflecting format specifications
 * - Zero-dependency parsing implementations
 * - Modern C++23 error handling with std::expected
 * - Consistent namespace organization per format
 *
 * @author Yuma Endo
 * @date 2025
 * @copyright MIT License
 */

#pragma once

#include <dross/format/cbor.h>
#include <dross/format/toml.h>

/**
 * @brief Format layer namespace containing all parsing and serialization functionality.
 *
 * The format namespace provides sub-namespaces for different structured data formats.
 * Each format namespace contains deserialize/serialize functions appropriate for
 * that format's specification.
 *
 * Available formats:
 * - dross::toml: TOML v1.0.0 with dictionary root type
 * - dross::cbor: CBOR (RFC 8949) with value root type (any type allowed)
 *
 * Planned formats:
 * - dross::json: JSON with value root type (any type allowed)
 * - dross::yaml: YAML with value root type (any type allowed)
 *
 * @namespace dross::format
 */