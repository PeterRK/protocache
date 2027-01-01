// Copyright (c) 2023, Ruan Kunliang.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#include "protocache/extension/reflection.h"
#include <string_view>

namespace protocache {
namespace reflection {

static inline std::string Fullname(std::string_view ns, std::string_view name) {
	if (ns.empty()) {
		return std::string(name);
	}
	std::string fullname;
	fullname.reserve(ns.size()+1+name.size());
	fullname.assign(ns.data(), ns.size());
	fullname += '.';
	fullname.append(name.data(), name.size());
	return fullname;
}

template <typename T>
static bool IsDeprecated(const T& proto) {
	const auto& options = proto.options();
	if (options.has_deprecated()) {
		return options.deprecated();
	}
	// ParseProto leaves built-in options uninterpreted until protobuf resolves them.
	for (const auto& one : options.uninterpreted_option()) {
		if (one.name_size() == 1 && !one.name(0).is_extension() && one.name(0).name_part() == "deprecated") {
			return one.identifier_value() == "true";
		}
	}
	return false;
}

// collect custom options with simple name and string value
static std::unordered_map<std::string, std::string> CollectTags(
		const google::protobuf::RepeatedPtrField<google::protobuf::UninterpretedOption>& options) {
	std::unordered_map<std::string, std::string> tags;
	for (const auto& one : options) {
		if (one.name_size() == 1 && one.has_string_value()) {
			tags.emplace(one.name(0).name_part(), one.string_value());
		}
	}
	return tags;
}

static inline Field::Type ConvertType(const google::protobuf::FieldDescriptorProto& field) noexcept {
	if (!field.has_type()) {
		return Field::TYPE_UNKNOWN;
	}
	switch (field.type()) {
		case google::protobuf::FieldDescriptorProto::TYPE_MESSAGE:
			return Field::TYPE_MESSAGE;
		case google::protobuf::FieldDescriptorProto::TYPE_BYTES:
			return Field::TYPE_BYTES;
		case google::protobuf::FieldDescriptorProto::TYPE_STRING:
			return Field::TYPE_STRING;
		case google::protobuf::FieldDescriptorProto::TYPE_DOUBLE:
			return Field::TYPE_DOUBLE;
		case google::protobuf::FieldDescriptorProto::TYPE_FLOAT:
			return Field::TYPE_FLOAT;
		case google::protobuf::FieldDescriptorProto::TYPE_FIXED64:
		case google::protobuf::FieldDescriptorProto::TYPE_UINT64:
			return Field::TYPE_UINT64;
		case google::protobuf::FieldDescriptorProto::TYPE_FIXED32:
		case google::protobuf::FieldDescriptorProto::TYPE_UINT32:
			return Field::TYPE_UINT32;
		case google::protobuf::FieldDescriptorProto::TYPE_SFIXED64:
		case google::protobuf::FieldDescriptorProto::TYPE_SINT64:
		case google::protobuf::FieldDescriptorProto::TYPE_INT64:
			return Field::TYPE_INT64;
		case google::protobuf::FieldDescriptorProto::TYPE_SFIXED32:
		case google::protobuf::FieldDescriptorProto::TYPE_SINT32:
		case google::protobuf::FieldDescriptorProto::TYPE_INT32:
			return Field::TYPE_INT32;
		case google::protobuf::FieldDescriptorProto::TYPE_BOOL:
			return Field::TYPE_BOOL;
		case google::protobuf::FieldDescriptorProto::TYPE_ENUM:
			return Field::TYPE_ENUM;
		default:
			return Field::TYPE_NONE;
	}
}

static inline bool CanBeKey(Field::Type type) noexcept {
	switch (type) {
		case Field::TYPE_STRING:
		case Field::TYPE_UINT64:
		case Field::TYPE_UINT32:
		case Field::TYPE_INT64:
		case Field::TYPE_INT32:
			return true;
		default:
			return false;
	}
}

bool DescriptorPool::FixUnknownType(const std::string& fullname, Descriptor& descriptor) const {
	auto bind_type = [this](const std::string& name, Field& field)->bool {
		if (enum_.find(name) != enum_.end()) {
			field.value = Field::TYPE_ENUM;
			field.value_type.clear();
			return true;
		}
		if (auto it = pool_.find(name); it != pool_.end()) {
			field.value = Field::TYPE_MESSAGE;
			field.value_type = name;
			field.value_descriptor = &it->second;
			return true;
		}
		return false;
	};

	auto check_type = [&fullname, &bind_type](Field& field)->bool {
		if ((field.value != Field::TYPE_UNKNOWN && field.value != Field::TYPE_MESSAGE) ||
			field.value_descriptor != nullptr) {
			return true;
		}
		if (field.value_type.empty()) {
			return false;
		}
		if (field.value_type.front() == '.') {
			return bind_type(field.value_type.substr(1), field);
		}
		auto name = Fullname(fullname, field.value_type);
		if (bind_type(name, field)) {
			return true;
		}
		name.resize(fullname.size());
		while (true) {
			auto pos = name.rfind('.');
			if (pos == std::string::npos) {
				break;
			}
			name.resize(pos+1);
			name += field.value_type;
			if (bind_type(name, field)) {
				return true;
			}
			name.resize(pos);
		}
		return bind_type(field.value_type, field);
	};

	if (descriptor.IsAlias()) {
		if (!check_type(descriptor.alias)) {
			return false;
		}
	} else {
		for (auto& [_, field] : descriptor.fields) {
			if (!check_type(field)) {
				return false;
			}
		}
	}
	return true;
}

const Descriptor* DescriptorPool::Find(const std::string& fullname) noexcept {
	auto it = pool_.find(!fullname.empty() && fullname.front() == '.' ? fullname.substr(1) : fullname);
	if (it == pool_.end()) {
		return nullptr;
	}
	auto descriptor = &it->second;
	if (descriptor->alias.id == 0) {
		return descriptor;
	} else if (descriptor->alias.id != UINT_MAX) {
		return nullptr;
	}
	descriptor->alias.id--;
	if (!FixUnknownType(it->first, *descriptor)) {
		return nullptr;
	}
	descriptor->alias.id = 0;
	return descriptor;
}

bool DescriptorPool::Register(const std::string& ns, const google::protobuf::DescriptorProto& proto) {
	auto fullname = Fullname(ns, proto.name());
	for (const auto& one : proto.enum_type()) {
		if (!IsDeprecated(one)) {
			enum_.insert(Fullname(fullname, one.name()));
		}
	}
	std::unordered_map<std::string, const google::protobuf::DescriptorProto*> map_entries;
	for (const auto& one : proto.nested_type()) {
		if (IsDeprecated(one)) {
			continue;
		}
		if (one.options().map_entry()) {
			map_entries.emplace(one.name(), &one);
			map_entries.emplace(Fullname(fullname, one.name()), &one);
			continue;
		}
		if (!Register(fullname, one)) {
			return false;
		}
	}

	auto convert_field = [&map_entries](const google::protobuf::FieldDescriptorProto& src, Field& out)->bool {
		out.repeated = src.label() == google::protobuf::FieldDescriptorProto::LABEL_REPEATED;
		out.value = ConvertType(src);
		if (out.value == Field::TYPE_NONE) {
			return false;
		}
		if (out.value == Field::TYPE_MESSAGE || out.value == Field::TYPE_UNKNOWN) {
			const auto& type_name = src.type_name();
			auto it = map_entries.find(!type_name.empty() && type_name.front() == '.' ? type_name.substr(1) : type_name);
			if (it != map_entries.end()) {
				out.key = ConvertType(it->second->field(0));
				out.value = ConvertType(it->second->field(1));
				if (!CanBeKey(out.key) || out.value == Field::TYPE_NONE) {
					return false;
				}
				out.value_type = it->second->field(1).type_name();
			} else {
				out.value_type = src.type_name();
			}
		}
		out.tags = CollectTags(src.options().uninterpreted_option());
		return true;
	};

	Descriptor descriptor;
	descriptor.alias.id = UINT_MAX;
	if (proto.field_size() == 1 && proto.field(0).name() == "_") {
		if (!convert_field(proto.field(0), descriptor.alias)) {
			return false;
		}
	} else {
		descriptor.fields.reserve(proto.field_size());
		for (const auto& one : proto.field()) {
			if (IsDeprecated(one)) {
				continue;
			}
			auto& field = descriptor.fields[one.name()];
			if (one.number() <= 0) {
				return false;
			}
			field.id = one.number() - 1;
			if (!convert_field(one, field)) {
				return false;
			}
		}
	}
	descriptor.tags = CollectTags(proto.options().uninterpreted_option());
	return pool_.emplace(std::move(fullname), std::move(descriptor)).second;
}

bool DescriptorPool::Register(const google::protobuf::FileDescriptorProto& proto) {
	for (const auto& one : proto.enum_type()) {
		if (!IsDeprecated(one)) {
			enum_.insert(Fullname(proto.package(), one.name()));
		}
	}
	for (const auto& one : proto.message_type()) {
		if (IsDeprecated(one)) {
			continue;
		}
		if (!Register(proto.package(), one)) {
			return false;
		}
	}
	for (auto& [name, descriptor] : pool_) {
		if (descriptor.alias.id != 0 && FixUnknownType(name, descriptor)) {
			descriptor.alias.id = 0;
		}
	}
	return true;
}

} // reflection
} // protocache
