// Copyright (c) 2025, Ruan Kunliang.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#include <cctype>
#include <string>
#include <vector>
#include <sstream>
#include <iostream>
#include <unordered_set>
#include <unordered_map>
#include "proto-gen-utils.h"

static std::unordered_map<std::string, std::string> g_cs_names;

static const char* BasicCsType(::google::protobuf::FieldDescriptorProto::Type type) {
	switch (type) {
		case ::google::protobuf::FieldDescriptorProto::TYPE_BYTES:
			return "Bytes";
		case ::google::protobuf::FieldDescriptorProto::TYPE_STRING:
			return "String";
		case ::google::protobuf::FieldDescriptorProto::TYPE_DOUBLE:
			return "Float64";
		case ::google::protobuf::FieldDescriptorProto::TYPE_FLOAT:
			return "Float32";
		case ::google::protobuf::FieldDescriptorProto::TYPE_FIXED64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_UINT64:
			return "UInt64";
		case ::google::protobuf::FieldDescriptorProto::TYPE_SFIXED64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_SINT64:
		case ::google::protobuf::FieldDescriptorProto::TYPE_INT64:
			return "Int64";
		case ::google::protobuf::FieldDescriptorProto::TYPE_FIXED32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_UINT32:
			return "UInt32";
		case ::google::protobuf::FieldDescriptorProto::TYPE_SFIXED32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_SINT32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_INT32:
		case ::google::protobuf::FieldDescriptorProto::TYPE_ENUM:
			return "Int32";
		case ::google::protobuf::FieldDescriptorProto::TYPE_BOOL:
			return "Bool";
		default:
			return nullptr;
	}
}

static std::string CalcAliasName(const AliasUnit& alias) {
	const char* value_type = nullptr;
	if (alias.value_type == ::google::protobuf::FieldDescriptorProto::TYPE_MESSAGE) {
		auto it = g_cs_names.find(alias.value_class);
		if (it == g_cs_names.end()) {
			std::cerr << "missing C# namespace for type: " << alias.value_class << std::endl;
			return {};
		}
		value_type = it->second.c_str();
	}
	std::string out;
	if (alias.key_type == TYPE_NONE) {
		if (value_type != nullptr) {
			out.reserve(128);
			out += "ProtoCache.ObjectArray<global::";
			out += value_type;
			out += '>';
		} else {
			value_type = BasicCsType(alias.value_type);
			if (value_type == nullptr) {
				return {};
			}
			out.reserve(64);
			out += "ProtoCache.";
			out += value_type;
			out += "Array";
		}
	} else {
		if (!CanBeKey(alias.key_type)) {
			std::cerr << "illegal map key type: " << alias.key_type << std::endl;
			return {};
		}
		auto key_type =  BasicCsType(alias.key_type);
		if (key_type == nullptr) {
			return {};
		}
		out.reserve(160);
		out += "ProtoCache.";
		out += key_type;
		if (value_type == nullptr) {
			value_type = BasicCsType(alias.value_type);
			if (value_type == nullptr) {
				return {};
			}
			out += "Dict.";
			out += value_type;
			out += "Value";
		} else {
			out += "Dict.ObjectValue<global::";
			out += value_type;
			out += '>';
		}
	}
	return out;
}


static std::string GenEnum(const ::google::protobuf::EnumDescriptorProto& proto) {
	std::ostringstream oss;
	oss << "public class " << proto.name() << " {\n";
	for (auto& value : proto.value()) {
		if (!value.options().deprecated()) {
			oss << "\tpublic const int " << value.name() << " = " << value.number() << ";\n";
		}
	}
	oss << "}\n\n";
	return oss.str();
}

static std::string GenMessage(const std::string& ns, const ::google::protobuf::DescriptorProto& proto) {
	auto fullname = NaiveJoinName(ns, proto.name());
	std::ostringstream oss;
	const auto map_entries = CollectMapEntries(fullname, proto);

	oss << "public class " << proto.name() << " : global::";
	const bool alias = IsAlias(proto, kJavaAndCSharp.extended_alias);
	if (alias) {
		auto cs_type = CalcAliasName(ContainerType(proto.field(0), map_entries));
		if (cs_type.empty()) return {};
		oss << cs_type;
	} else {
		oss << "ProtoCache.IUnit";
	}
	oss << " {\n";

	for (auto& one : proto.enum_type()) {
		if (!one.options().deprecated()) {
			oss << AddIndent(GenEnum(one));
		}
	}
	for (const auto& one : proto.nested_type()) {
		if (one.options().deprecated() || one.options().map_entry()) continue;
		auto piece = GenMessage(fullname, one);
		if (piece.empty()) {
			std::cerr << "fail to gen code for message: " << one.name() << std::endl;
			return {};
		}
		oss << AddIndent(piece);
	}

	if (alias) {
		oss << "}\n\n";
		return oss.str();
	}
	auto fields = FieldsInOrder(proto);
	std::unordered_set<std::string> member_names {
		proto.name(), "Init", "HasField", "_core_"
	};
	auto reserve_name = [&](const std::string& name) {
		if (member_names.insert(name).second) {
			return true;
		}
		std::cerr << "C# member name collision in " << fullname << ": " << name << std::endl;
		return false;
	};
	for (auto& one : proto.enum_type()) {
		if (!one.options().deprecated() && !reserve_name(one.name())) {
			return {};
		}
	}
	for (auto& one : proto.nested_type()) {
		if (!one.options().deprecated() && !one.options().map_entry()
			&& !reserve_name(one.name())) {
			return {};
		}
	}
	for (auto one : fields) {
		if (!reserve_name("_" + one->name())) {
			return {};
		}
		if ((IsRepeated(*one) || one->type() == ::google::protobuf::FieldDescriptorProto::TYPE_MESSAGE
			|| one->type() == ::google::protobuf::FieldDescriptorProto::TYPE_STRING)
			&& !reserve_name(one->name() + "_")) {
			return {};
		}
	}
	std::unordered_map<const ::google::protobuf::FieldDescriptorProto*, std::string> property_names;
	for (auto one : fields) {
		auto name = ToPascal(one->name());
		while (!member_names.insert(name).second) {
			name += '_';
		}
		property_names.emplace(one, std::move(name));
	}

	for (auto one : fields) {
		oss << "\tpublic const ushort _" << one->name() << " = " << (one->number()-1) << ";\n";
	}
	oss << "\n\tprivate global::ProtoCache.Message _core_;\n"
		<< "\tpublic " << proto.name() << "() {}\n"
		<< "\tpublic " << proto.name() << "(byte[] data) => Init(new global::ProtoCache.DataView(data));\n"
		<< "\tpublic bool HasField(ushort id) => _core_.HasField(id);\n"
		<< "\tpublic void Init(global::ProtoCache.DataView data) {\n"
		<< "\t\t_core_.Init(data);\n";
	for (auto one : fields) {
		if (IsRepeated(*one)
			|| one->type() == ::google::protobuf::FieldDescriptorProto::TYPE_MESSAGE
			|| one->type() == ::google::protobuf::FieldDescriptorProto::TYPE_STRING) {
			oss << "\t\t" << one->name() << "_ = null;\n";
		}
	}
	oss << "\t}\n\n";

	auto handle_simple_field = [&oss, &property_names](
			const ::google::protobuf::FieldDescriptorProto& field,
			const char* raw_type, const char* boxed_type, bool primary=true) {
		if (IsRepeated(field)) {
			oss << "\tprivate global::ProtoCache." << boxed_type << "Array? " << field.name() << "_ = null;\n"
				<< "\tpublic global::ProtoCache." << boxed_type << "Array " << property_names.at(&field) << " { get {\n"
				<< "\t\t" << field.name() << "_ \?\?= _core_.GetObject<global::ProtoCache." << boxed_type << "Array>(_" << field.name() << ");\n"
				<< "\t\treturn " << field.name() << "_;\n"
				<< "\t}}\n";
		} else if (primary) {
			oss << "\tpublic " << raw_type << ' ' << property_names.at(&field)
				<< " => _core_.Get" << boxed_type << "(_" << field.name() << ");\n";
		} else {
			oss << "\tprivate " << raw_type << "? " << field.name() << "_ = null;\n"
				<< "\tpublic " << raw_type << ' ' << property_names.at(&field) << " { get {\n"
				<< "\t\t" << field.name() << "_ \?\?= _core_.Get" << boxed_type << "(_" << field.name() << ");\n"
				<< "\t\treturn " << field.name() << "_;\n"
				<< "\t}}\n";
		}
	};

	for (auto one : fields) {
		switch (one->type()) {
			case ::google::protobuf::FieldDescriptorProto::TYPE_MESSAGE:
			{
				std::string cs_type;
				if (IsRepeated(*one)) {
					cs_type = CalcAliasName(ContainerType(*one, map_entries));
				} else {
					auto it = g_cs_names.find(one->type_name());
					if (it == g_cs_names.end()) {
						std::cerr << "missing C# namespace for type: " << one->type_name() << std::endl;
						return {};
					}
					cs_type = it->second;
				}
				if (cs_type.empty()) {
					return {};
				}
				oss << "\tprivate global::" << cs_type << "? " << one->name() << "_ = null;\n"
					<< "\tpublic global::" << cs_type << ' ' << property_names.at(one) << " { get {\n"
					<< "\t\t" << one->name() << "_ \?\?= _core_.GetObject<global::" << cs_type << ">(_" << one->name() << ");\n"
					<< "\t\treturn " << one->name() << "_;\n"
					<< "\t}}\n";
			}
				break;
			case ::google::protobuf::FieldDescriptorProto::TYPE_BYTES:
				handle_simple_field(*one, "global::System.ReadOnlySpan<byte>", "Bytes");
				break;
			case ::google::protobuf::FieldDescriptorProto::TYPE_STRING:
				handle_simple_field(*one, "string", "String", false);
				break;
			case ::google::protobuf::FieldDescriptorProto::TYPE_DOUBLE:
				handle_simple_field(*one, "double", "Float64");
				break;
			case ::google::protobuf::FieldDescriptorProto::TYPE_FLOAT:
				handle_simple_field(*one, "float", "Float32");
				break;
			case ::google::protobuf::FieldDescriptorProto::TYPE_FIXED64:
			case ::google::protobuf::FieldDescriptorProto::TYPE_UINT64:
				handle_simple_field(*one, "ulong", "UInt64");
				break;
			case ::google::protobuf::FieldDescriptorProto::TYPE_SFIXED64:
			case ::google::protobuf::FieldDescriptorProto::TYPE_SINT64:
			case ::google::protobuf::FieldDescriptorProto::TYPE_INT64:
				handle_simple_field(*one, "long", "Int64");
				break;
			case ::google::protobuf::FieldDescriptorProto::TYPE_FIXED32:
			case ::google::protobuf::FieldDescriptorProto::TYPE_UINT32:
				handle_simple_field(*one, "uint", "UInt32");
				break;
			case ::google::protobuf::FieldDescriptorProto::TYPE_SFIXED32:
			case ::google::protobuf::FieldDescriptorProto::TYPE_SINT32:
			case ::google::protobuf::FieldDescriptorProto::TYPE_INT32:
			case ::google::protobuf::FieldDescriptorProto::TYPE_ENUM:
				handle_simple_field(*one, "int", "Int32");
				break;
			case ::google::protobuf::FieldDescriptorProto::TYPE_BOOL:
				handle_simple_field(*one, "bool", "Bool");
				break;
			default:
				std::cerr << "unsupported field " << one->name() << " in message " << proto.name() << std::endl;
				return {};
		}
	}

	oss << "}\n\n";
	return oss.str();
}

static std::string GenFile(const ::google::protobuf::FileDescriptorProto& proto) {
	std::ostringstream oss;
	oss << "namespace " << proto.options().csharp_namespace() << " {\n\n";

	for (auto& one : proto.enum_type()) {
		if (!one.options().deprecated()) {
			oss << GenEnum(one);
		}
	}

	std::string ns;
	if (!proto.package().empty()) {
		ns = '.' + proto.package();
	}
	for (auto& one : proto.message_type()) {
		if (one.options().deprecated()) {
			continue;
		}
		auto piece = GenMessage(ns, one);
		if (piece.empty()) {
			std::cerr << "fail to gen code for message: " << one.name() << std::endl;
			return {};
		}
		oss << piece;
	}

	oss << "}\n";
	return oss.str();
}

static std::string ConvertFilename(const std::string& name) {
	std::string out;
	auto pos = name.rfind('.');
	if (pos == std::string::npos) {
		out = name + ".pc.cs";
	} else {
		out = name.substr(0, pos+1) + "pc.cs";
	}
	out.front() = (char)std::toupper(out.front());
	return out;
}

int main() {
	if (!PrepareProtocPluginIO()) {
		std::cerr << "fail to configure protoc plugin IO" << std::endl;
		return 1;
	}
	::google::protobuf::compiler::CodeGeneratorRequest request;
	::google::protobuf::compiler::CodeGeneratorResponse response;

	if (!request.ParseFromFileDescriptor(STDIN_FILENO)) {
		std::cerr << "fail to get request" << std::endl;
		return 1;
	}

	response.set_supported_features(
		::google::protobuf::compiler::CodeGeneratorResponse::FEATURE_PROTO3_OPTIONAL);
	std::string schema_error;
	if (!ValidateGeneratorInput(request, &schema_error, kJavaAndCSharp)) {
		response.set_error(schema_error);
		response.SerializeToFileDescriptor(STDOUT_FILENO);
		return 0;
	}

	for (const auto& proto : request.proto_file()) {
		const auto& cs_ns = proto.options().csharp_namespace();
		if (cs_ns.empty()) continue;
		const std::string ns = proto.package().empty() ? "" : "." + proto.package();
		for (const auto& one : proto.message_type()) CollectMessageNames(ns, cs_ns, one, g_cs_names);
	}

	std::unordered_set<std::string> files(request.file_to_generate().begin(), request.file_to_generate().end());
	for (const auto& proto : request.proto_file()) {
		if (!files.count(proto.name())) continue;
		if (proto.options().csharp_namespace().empty()) {
			std::cerr << "cs namespace is unspecified in file: " << proto.name() << std::endl;
			return -1;
		}
		auto one = response.add_file();
		one->set_name(ConvertFilename(proto.name()));
		one->set_content(GenFile(proto));
		if (one->content().empty()) {
			std::cerr << "fail to generate code for file: " << proto.name() << std::endl;
			return -2;
		}
	}

	if (!response.SerializeToFileDescriptor(STDOUT_FILENO)) {
		std::cerr << "fail to response" << std::endl;
		return 2;
	}
	return 0;
}
