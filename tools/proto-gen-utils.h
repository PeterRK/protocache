#pragma once

#include <cctype>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <algorithm>
#include <google/protobuf/descriptor.pb.h>
#include <google/protobuf/compiler/plugin.pb.h>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#ifndef STDIN_FILENO
#define STDIN_FILENO 0
#endif
#ifndef STDOUT_FILENO
#define STDOUT_FILENO 1
#endif
#else
#include <unistd.h>
#endif

static inline bool PrepareProtocPluginIO() noexcept {
#if defined(_WIN32)
	return _setmode(_fileno(stdin), _O_BINARY) != -1 &&
		   _setmode(_fileno(stdout), _O_BINARY) != -1;
#else
	return true;
#endif
}

static inline std::string NaiveJoinName(const std::string& ns, const std::string& name) {
	std::string fullname;
	fullname.reserve(ns.size() + 1 + name.size());
	fullname += ns;
	fullname += '.';
	fullname += name;
	return fullname;
}

static void Split(const std::string& raw, char delim, std::vector<std::string>* out) {
	unsigned begin = 0;
	for (unsigned i = 0; i < raw.size(); i++) {
		if (raw[i] == delim) {
			out->push_back(raw.substr(begin, i-begin));
			begin = i+1;
		}
	}
	out->push_back(raw.substr(begin));
}

static std::string AddIndent(const std::string& raw) {
	std::string out;
	out.reserve(raw.size()+raw.size()/8);
	if (!raw.empty() && raw.front() != '\n') {
		out.push_back('\t');
	}
	for (auto str = raw.c_str(); *str; str++) {
		out += *str;
		if (*str == '\n' && (str[1] != '\n' && str[1] != '\0')) {
			out += '\t';
		}
	}
	return out;
}

static constexpr ::google::protobuf::FieldDescriptorProto::Type TYPE_NONE = static_cast<::google::protobuf::FieldDescriptorProto::Type>(0);

static inline bool CanBeKey(::google::protobuf::FieldDescriptorProto::Type type) {
	switch (type) {
		case ::google::protobuf::FieldDescriptorProto::TYPE_STRING:
		case ::google::protobuf::FieldDescriptorProto::TYPE_FIXED64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_UINT64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_FIXED32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_UINT32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_SFIXED64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_SINT64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_INT64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_SFIXED32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_SINT32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_INT32:
			return true;
		default:
			return false;
	}
}

struct AliasUnit {
	::google::protobuf::FieldDescriptorProto::Type key_type = TYPE_NONE;
	::google::protobuf::FieldDescriptorProto::Type value_type = TYPE_NONE;
	std::string value_class;
};

static std::vector<const ::google::protobuf::FieldDescriptorProto*> FieldsInOrder(const ::google::protobuf::DescriptorProto& proto) {
	std::vector<const ::google::protobuf::FieldDescriptorProto*> out;
	out.reserve(proto.field_size());
	for (auto& one : proto.field()) {
		if (!one.options().deprecated()) {
			out.push_back(&one);
		}
	}
	std::sort(out.begin(), out.end(),
			  [](const ::google::protobuf::FieldDescriptorProto* a, const ::google::protobuf::FieldDescriptorProto* b)->bool{
				  return a->number() < b->number();
			  });
	return out;
}

static inline bool IsRepeated(const ::google::protobuf::FieldDescriptorProto& proto) {
	return proto.label() == ::google::protobuf::FieldDescriptorProto::LABEL_REPEATED;
}

static inline bool IsAlias(
		const ::google::protobuf::DescriptorProto& proto,
		bool extended = false) {
	if (proto.field_size() != 1) return false;
	const auto& name = proto.field(0).name();
	return name == "_" || (extended && name == "_x_");
}

static inline bool IsSupportedProtoCacheFieldType(
		::google::protobuf::FieldDescriptorProto::Type type) noexcept {
	switch (type) {
		case ::google::protobuf::FieldDescriptorProto::TYPE_DOUBLE:
		case ::google::protobuf::FieldDescriptorProto::TYPE_FLOAT:
		case ::google::protobuf::FieldDescriptorProto::TYPE_INT64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_UINT64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_INT32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_FIXED64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_FIXED32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_BOOL:
		case ::google::protobuf::FieldDescriptorProto::TYPE_STRING:
		case ::google::protobuf::FieldDescriptorProto::TYPE_MESSAGE:
		case ::google::protobuf::FieldDescriptorProto::TYPE_BYTES:
		case ::google::protobuf::FieldDescriptorProto::TYPE_UINT32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_ENUM:
		case ::google::protobuf::FieldDescriptorProto::TYPE_SFIXED32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_SFIXED64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_SINT32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_SINT64:
			return true;
		default:
			return false;
	}
}

static inline bool ProtoCacheSchemaError(
		std::string* error, const std::string& message) {
	if (error != nullptr) *error = message;
	return false;
}

// Collect names before checking references so declaration order and cycles do not matter.
static void CollectGeneratorTypes(
		const std::string& ns,
		const google::protobuf::RepeatedPtrField<google::protobuf::DescriptorProto>& messages,
		const google::protobuf::RepeatedPtrField<google::protobuf::EnumDescriptorProto>& enums,
		std::unordered_set<std::string>& types) {
	for (const auto& item : enums) {
		if (!item.options().deprecated()) types.insert(NaiveJoinName(ns, item.name()));
	}
	for (const auto& message : messages) {
		if (message.options().deprecated() || message.options().map_entry()) continue;
		if (std::none_of(message.field().begin(), message.field().end(),
				[](const auto& field) { return !field.options().deprecated(); })) continue;
		auto name = NaiveJoinName(ns, message.name());
		types.insert(name);
		CollectGeneratorTypes(name, message.nested_type(), message.enum_type(), types);
	}
}

// Check producer constraints here, without imposing them on reflection or readers.
static bool ValidateGeneratorMessage(
		const std::string& ns,
		const ::google::protobuf::DescriptorProto& proto,
		const std::unordered_set<std::string>& types,
		std::string* error,
		bool extended_alias) {
	using FieldProto = ::google::protobuf::FieldDescriptorProto;
	if (proto.options().map_entry() || proto.options().deprecated()) return true;
	const auto fullname = NaiveJoinName(ns, proto.name());
	std::unordered_map<std::string, const ::google::protobuf::DescriptorProto*> map_entries;
	for (const auto& nested : proto.nested_type()) {
		if (nested.options().deprecated()) continue;
		if (nested.options().map_entry()) {
			map_entries.emplace(NaiveJoinName(fullname, nested.name()), &nested);
		} else if (!ValidateGeneratorMessage(fullname, nested, types, error, extended_alias)) {
			return false;
		}
	}

	auto validate_type = [&](const FieldProto& field)->bool {
		const auto* value = &field;
		if (field.type() == FieldProto::TYPE_MESSAGE) {
			auto found = map_entries.find(field.type_name());
			if (found != map_entries.end()) {
				const auto& entry = *found->second;
				if (entry.field_size() != 2 || !CanBeKey(entry.field(0).type())) {
					return ProtoCacheSchemaError(error, "unsupported map key type: " + fullname + "." + field.name());
				}
				value = &entry.field(1);
			}
		}
		if (!value->has_type() || !IsSupportedProtoCacheFieldType(value->type())) {
			return ProtoCacheSchemaError(error, "unsupported field type: " + fullname + "." + field.name());
		}
		if ((value->type() == FieldProto::TYPE_MESSAGE || value->type() == FieldProto::TYPE_ENUM) &&
				!types.count(value->type_name())) {
			return ProtoCacheSchemaError(error, "unavailable type " + value->type_name() +
				" referenced by " + fullname + "." + field.name());
		}
		return true;
	};

	if (IsAlias(proto, extended_alias)) {
		const auto& field = proto.field(0);
		if (!IsRepeated(field) || field.number() != 1) {
			return ProtoCacheSchemaError(
				error, "container alias must be repeated and numbered 1: " + fullname + "." + field.name());
		}
		if (field.options().deprecated()) {
			return ProtoCacheSchemaError(
				error, "deprecate the alias message instead of its field: " + fullname + "." + field.name());
		}
		return validate_type(field);
	}

	std::unordered_set<int> numbers;
	std::unordered_set<std::string> names;
	int max_number = 0;
	bool active = false;
	for (const auto& field : proto.field()) {
		if (field.name() == "_") {
			return ProtoCacheSchemaError(error, "non-alias message contains reserved alias field: " + fullname + "._");
		}
		if (field.number() <= 0 || field.number() > 6387) {
			return ProtoCacheSchemaError(error, "field number is outside the ProtoCache range: " +
				fullname + "." + field.name());
		}
		if (!numbers.insert(field.number()).second || !names.insert(field.name()).second) {
			return ProtoCacheSchemaError(error, "duplicate field name or number: " + fullname + "." + field.name());
		}
		// Retired fields reserve their number and count towards density.
		max_number = std::max(max_number, field.number());
		if (field.options().deprecated()) continue;
		if (!validate_type(field)) return false;
		active = true;
	}
	if (!active) {
		return ProtoCacheSchemaError(error, "message has no active fields: " + fullname);
	}
	const int count = proto.field_size();
	if (max_number - count > 6 && max_number > count * 2) {
		return ProtoCacheSchemaError(error, "field numbers are too sparse: " + fullname);
	}
	return true;
}

static bool ValidateGeneratorInput(
		const ::google::protobuf::compiler::CodeGeneratorRequest& request,
		std::string* error,
		bool extended_alias = false) {
	std::unordered_set<std::string> files;
	files.reserve(request.file_to_generate_size());
	for (const auto& file : request.file_to_generate()) files.insert(file);
	std::unordered_set<std::string> types;
	for (const auto& file : request.proto_file()) {
		const std::string ns = file.package().empty() ? "" : "." + file.package();
		CollectGeneratorTypes(ns, file.message_type(), file.enum_type(), types);
	}
	for (const auto& file : request.proto_file()) {
		if (files.find(file.name()) == files.end()) continue;
		if (file.syntax() != "proto3") {
			return ProtoCacheSchemaError(error, "ProtoCache requires proto3: " + file.name());
		}
		const std::string ns = file.package().empty() ? "" : "." + file.package();
		for (const auto& message : file.message_type()) {
			if (!ValidateGeneratorMessage(ns, message, types, error, extended_alias)) return false;
		}
	}
	return true;
}

static std::string ToPascal(const std::string& name) {
	std::string out;
	out.reserve(name.size());
	bool word_end = true;
	for (auto ch : name) {
		if (ch == '_') {
			word_end = true;
			continue;
		}
		if (std::isalpha(ch)) {
			if (word_end) {
				out += std::toupper(ch);
			} else {
				out += ch;
			}
			word_end = false;
		} else {
			out += ch;
			word_end = true;
		}
	}
	return out;
}
