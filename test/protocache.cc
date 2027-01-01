// Copyright (c) 2023, Ruan Kunliang.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <gtest/gtest.h>
#include <google/protobuf/message.h>
#include <google/protobuf/dynamic_message.h>
#include <google/protobuf/descriptor.pb.h>
#include <google/protobuf/util/json_util.h>
#include "protocache/extension/reflection.h"
#include "protocache/extension/utils.h"
#include "test.pc.h"
#include "test.pc-ex.h"

TEST(PtotoCache, Empty) {
	// no crash
	protocache::String str;
	ASSERT_TRUE(!str);
	auto t0 = str.Get();
	ASSERT_EQ(t0.size(), 0);
	protocache::Message obj;
	ASSERT_TRUE(!obj);
	ASSERT_TRUE(!obj.GetField(0));
	protocache::Array arr;
	ASSERT_TRUE(!arr);
	ASSERT_EQ(arr.Size(), 0);
	ASSERT_EQ(arr.begin(), arr.end());
	protocache::Map map;
	ASSERT_TRUE(!map);
	ASSERT_EQ(map.Size(), 0);
	ASSERT_EQ(map.begin(), map.end());
	ASSERT_EQ(map.Find(0), map.end());
	protocache::Field field;
	ASSERT_TRUE(!field);
	ASSERT_EQ(protocache::FieldT<int32_t>(field).Get(), 0);
	ASSERT_EQ(protocache::FieldT<bool>(field).Get(), false);
	ASSERT_EQ(protocache::FieldT<protocache::Slice<bool>>(field).Get().size(), 0);
	ASSERT_EQ(protocache::FieldT<protocache::Slice<char>>(field).Get().size(), 0);
	ASSERT_TRUE(!protocache::FieldT<protocache::Array>(field).Get());
	ASSERT_TRUE(!protocache::FieldT<protocache::Message>(field).Get());
}

static bool SerializeByProtobuf(const std::string& json, protocache::Buffer& buf) {
	std::string err;
	google::protobuf::FileDescriptorProto file;
	if (!protocache::ParseProtoFile("test.proto", &file, &err)) {
		std::cerr << "fail to parse proto: " << err << std::endl;
		return false;
	}

	google::protobuf::DescriptorPool pool(google::protobuf::DescriptorPool::generated_pool());
	if (pool.BuildFile(file) == nullptr) {
		std::cerr << "fail to prepare protobuf pool" << std::endl;
		return false;
	}

	auto descriptor = pool.FindMessageTypeByName("test.Main");
	if (descriptor == nullptr) {
		std::cerr << "fail to get root" << std::endl;
		return false;
	}

	google::protobuf::DynamicMessageFactory factory(&pool);
	auto prototype = factory.GetPrototype(descriptor);
	if (prototype == nullptr) {
		std::cerr << "fail to create protobuf" << std::endl;
		return false;
	}
	std::unique_ptr<google::protobuf::Message> message(prototype->New());

	if (!protocache::LoadJson(json, message.get())) {
		std::cerr << "fail to load json: " << json << std::endl;
		return false;
	}
	return protocache::Serialize(*message, &buf);
}

TEST(PtotoCache, Basic) {
	protocache::Buffer buffer;
	ASSERT_TRUE(SerializeByProtobuf("test.json", buffer));
	auto data = buffer.View();
	ASSERT_EQ(195, data.size());
	auto end = data.data() + data.size();
	auto& root = *protocache::Message(data).Cast<test::Main>();
	ASSERT_FALSE(!root);

	ASSERT_EQ(-999, root.i32(end));
	ASSERT_EQ(1234, root.u32(end));
	ASSERT_EQ(-9876543210LL, root.i64(end));
	ASSERT_EQ(98765432123456789ULL, root.u64(end));
	ASSERT_TRUE(root.flag(end));
	ASSERT_EQ(test::Mode::MODE_C, root.mode(end));
	std::string expected_str = "Hello World!";
	ASSERT_EQ(root.str(end), expected_str);
	expected_str = "abc123!?$*&()'-=@~";
	auto bytes = root.data(end);
	ASSERT_EQ(protocache::SliceCast<char>(bytes), expected_str);
	ASSERT_EQ(-2.1f, root.f32(end));
	ASSERT_EQ(1.0, root.f64(end));

	auto& leaf = *root.object(end);
	ASSERT_FALSE(!leaf);
	ASSERT_EQ(88, leaf.i32(end));
	ASSERT_FALSE(leaf.flag(end));
	expected_str = "tmp";
	ASSERT_EQ(leaf.str(end), expected_str);

	auto i32v = root.i32v(end);
	ASSERT_FALSE(!i32v);
	ASSERT_EQ(i32v.Size(), 2);
	ASSERT_EQ(i32v[0], 1);
	ASSERT_EQ(i32v[1], 2);

	auto u64v = root.u64v(end);
	ASSERT_FALSE(!u64v);
	ASSERT_EQ(u64v.Size(), 1);
	ASSERT_EQ(u64v[0], 12345678987654321ULL);

	std::vector<std::string> expected_strv = {"abc","apple","banana","orange","pear","grape",
											  "strawberry","cherry","mango","watermelon"};
	auto strv = root.strv(end);
	ASSERT_FALSE(!strv);
	ASSERT_EQ(strv.Size(), expected_strv.size());
	auto sit = expected_strv.begin();
	for (const auto& one : strv) {
		ASSERT_EQ(one, *sit++);
	}

	auto f32v = root.f32v(end);
	ASSERT_FALSE(!f32v);
	ASSERT_EQ(f32v.Size(), 2);
	ASSERT_EQ(f32v[0], 1.1f);
	ASSERT_EQ(f32v[1], 2.2f);

	std::vector<double> expected_f64v = {9.9,8.8,7.7,6.6,5.5};
	auto f64v = root.f64v(end);
	ASSERT_FALSE(!f64v);
	ASSERT_EQ(f64v.Size(), expected_f64v.size());
	for (unsigned i = 0; i < f64v.Size(); i++) {
		ASSERT_EQ(f64v[i], expected_f64v[i]);
	}

	std::vector<double> expected_flags = {true,true,false,true,false,false,false};
	auto flags = root.flags(end);
	ASSERT_FALSE(!flags);
	ASSERT_EQ(flags.Size(), expected_flags.size());
	for (unsigned i = 0; i < flags.Size(); i++) {
		ASSERT_EQ(flags[i], expected_flags[i]);
	}

	auto objects = root.objectv(end);
	ASSERT_FALSE(!objects);
	ASSERT_EQ(objects.Size(), 3);
	ASSERT_EQ(objects[0]->i32(end), 1);
	ASSERT_TRUE(objects[1]->flag(end));
	expected_str = "good luck!";
	ASSERT_EQ(objects[2]->str(end), expected_str);

	ASSERT_TRUE(root.HasField(::test::Main::_::objectv));
	ASSERT_FALSE(root.HasField(::test::Main::_::t_i32));

	auto map1 = root.index(end);
	ASSERT_FALSE(!map1);
	ASSERT_EQ(map1.Size(), 6);
	auto mit = map1.Find(protocache::Slice<char>("abc-1"));
	ASSERT_NE(mit, map1.end());
	ASSERT_EQ(1, (*mit).Value(end));
	mit = map1.Find(protocache::Slice<char>("abc-2"));
	ASSERT_NE(mit, map1.end());
	ASSERT_EQ(2, (*mit).Value(end));
	mit = map1.Find(protocache::Slice<char>("abc-3"));
	ASSERT_EQ(mit, map1.end());
	mit = map1.Find(protocache::Slice<char>("abc-4"));
	ASSERT_EQ(mit, map1.end());

	auto map2 = root.objects(end);
	ASSERT_FALSE(!map2);
	ASSERT_EQ(map2.Size(), 4);
	auto mit2 = map2.Find(1, end);
	ASSERT_NE(mit2, map2.end());
	ASSERT_EQ((*mit2).Key(end), 1);
	ASSERT_EQ((*mit2).Value(end)->i32(end), 1);
	mit2 = map2.Find(5, end);
	ASSERT_EQ(mit2, map2.end());
	for (const auto& pair : map2) {
		auto key = pair.Key(end);
		ASSERT_NE(key, 0);
		auto& val = *pair.Value(end);
		ASSERT_FALSE(!val);
		ASSERT_EQ(key, val.i32(end));
	}

	auto matrix = root.matrix(end);
	ASSERT_FALSE(!matrix);
	ASSERT_EQ(matrix.Size(), 3);
	ASSERT_EQ(matrix[2].Size(), 3);
	ASSERT_EQ(matrix[2][2], 9);

	auto vector = root.vector(end);
	ASSERT_FALSE(!vector);
	ASSERT_EQ(vector.Size(), 2);
	auto map3 = vector[0];
	ASSERT_EQ(map3.Size(), 2);
	auto mit3 = map3.Find(protocache::Slice<char>("lv2"));
	ASSERT_NE(mit3, map3.end());
	auto vec = (*mit3).Value();
	ASSERT_EQ(vec.Size(), 2);
	ASSERT_EQ(vec[0], 21);
	ASSERT_EQ(vec[1], 22);

	auto map4 = root.arrays(end);
	ASSERT_FALSE(!map4);
	auto mit4 = map4.Find(protocache::Slice<char>("lv5"));
	ASSERT_NE(mit4, map4.end());
	vec = (*mit4).Value();
	ASSERT_EQ(vec.Size(), 2);
	ASSERT_EQ(vec[0], 51);
	ASSERT_EQ(vec[1], 52);
}

TEST(PtotoCache, Alias) {
	protocache::Buffer buffer;
	ASSERT_TRUE(SerializeByProtobuf("test-alias.json", buffer));
	auto data = buffer.View();
	ASSERT_EQ(data.size(), 17);
	ASSERT_EQ(data[5], 0xd);
	ASSERT_EQ(data[6], 1);
	ASSERT_EQ(data[7], 1);
}

TEST(PtotoCache, Reflection) {
	std::string err;
	google::protobuf::FileDescriptorProto file;
	ASSERT_TRUE(protocache::ParseProtoFile("reflect-test.proto", &file, &err));

	protocache::reflection::DescriptorPool pool;
	ASSERT_TRUE(pool.Register(file));

	auto root = pool.Find("test.Main");
	ASSERT_NE(root, nullptr);
	ASSERT_EQ(root->tags.size(), 1);
	ASSERT_NE(root->tags.find("test_b"), root->tags.end());

	file = google::protobuf::FileDescriptorProto();
	ASSERT_TRUE(protocache::ParseProtoFile("test.proto", &file, &err));

	auto it = root->fields.find("f64");
	ASSERT_NE(it, root->fields.end());
	ASSERT_FALSE(it->second.repeated);
	ASSERT_EQ(it->second.value, protocache::reflection::Field::TYPE_DOUBLE);
	ASSERT_EQ(it->second.tags.size(), 1);
	ASSERT_NE(it->second.tags.find("mark"), it->second.tags.end());

	it = root->fields.find("strv");
	ASSERT_NE(it, root->fields.end());
	ASSERT_TRUE(it->second.repeated);
	ASSERT_EQ(it->second.value, protocache::reflection::Field::TYPE_STRING);

	it = root->fields.find("mode");
	ASSERT_NE(it, root->fields.end());
	ASSERT_FALSE(it->second.repeated);
	ASSERT_EQ(it->second.value, protocache::reflection::Field::TYPE_ENUM);

	it = root->fields.find("object");
	ASSERT_NE(it, root->fields.end());
	ASSERT_FALSE(it->second.repeated);
	ASSERT_EQ(it->second.value, protocache::reflection::Field::TYPE_MESSAGE);
	auto object = pool.Find(it->second.value_type);
	ASSERT_NE(object, nullptr);
	ASSERT_FALSE(object->IsAlias());
	it = object->fields.find("flag");
	ASSERT_NE(it, object->fields.end());
	ASSERT_FALSE(it->second.repeated);
	ASSERT_EQ(it->second.value, protocache::reflection::Field::TYPE_BOOL);

	it = root->fields.find("index");
	ASSERT_NE(it, root->fields.end());
	ASSERT_TRUE(it->second.repeated);
	ASSERT_TRUE(it->second.IsMap());

	it = root->fields.find("matrix");
	ASSERT_NE(it, root->fields.end());
	ASSERT_FALSE(it->second.repeated);
	ASSERT_EQ(it->second.value, protocache::reflection::Field::TYPE_MESSAGE);
	object = pool.Find(it->second.value_type);
	ASSERT_NE(object, nullptr);
	ASSERT_TRUE(object->IsAlias());
	ASSERT_TRUE(object->alias.repeated);
	ASSERT_FALSE(object->alias.IsMap());
	ASSERT_EQ(object->alias.value, protocache::reflection::Field::TYPE_MESSAGE);
	object = pool.Find(object->alias.value_type);
	ASSERT_NE(object, nullptr);
	ASSERT_TRUE(object->IsAlias());
	ASSERT_TRUE(object->alias.repeated);
	ASSERT_FALSE(object->alias.IsMap());
	ASSERT_EQ(object->alias.value, protocache::reflection::Field::TYPE_FLOAT);

	it = root->fields.find("arrays");
	ASSERT_NE(it, root->fields.end());
	ASSERT_FALSE(it->second.repeated);
	ASSERT_EQ(it->second.value, protocache::reflection::Field::TYPE_MESSAGE);
	object = pool.Find(it->second.value_type);
	ASSERT_NE(object, nullptr);
	ASSERT_TRUE(object->IsAlias());
	ASSERT_TRUE(object->alias.repeated);
	ASSERT_TRUE(object->alias.IsMap());
	ASSERT_EQ(object->alias.key, protocache::reflection::Field::TYPE_STRING);
	ASSERT_EQ(object->alias.value, protocache::reflection::Field::TYPE_MESSAGE);
	object = pool.Find(object->alias.value_type);
	ASSERT_NE(object, nullptr);
	ASSERT_TRUE(object->IsAlias());
	ASSERT_TRUE(object->alias.repeated);
	ASSERT_FALSE(object->alias.IsMap());
	ASSERT_EQ(object->alias.value, protocache::reflection::Field::TYPE_FLOAT);

	google::protobuf::DescriptorPool pb(google::protobuf::DescriptorPool::generated_pool());
	ASSERT_NE(pb.BuildFile(file), nullptr);

	auto descriptor = pb.FindMessageTypeByName("test.Main");
	ASSERT_NE(descriptor, nullptr);

	google::protobuf::DynamicMessageFactory factory(&pb);
	auto prototype = factory.GetPrototype(descriptor);
	ASSERT_NE(prototype, nullptr);
	std::unique_ptr<google::protobuf::Message> message(prototype->New());

	ASSERT_TRUE(protocache::LoadJson("test.json", message.get()));
	protocache::Buffer buffer;
	ASSERT_TRUE(protocache::Serialize(*message, &buffer));
	auto data = buffer.View();
	auto end = data.data() + data.size();
	protocache::Message unit(data);

	it = root->fields.find("f32");
	ASSERT_NE(it, root->fields.end());
	ASSERT_FALSE(it->second.repeated);
	ASSERT_EQ(it->second.value, protocache::reflection::Field::TYPE_FLOAT);
	ASSERT_EQ(-2.1f, protocache::GetField<float>(unit, it->second.id, end));
}

TEST(PtotoCache, ReflectionAbsoluteTypes) {
	const std::string source = R"proto(
		syntax = "proto3";
		package test;
		import "dependency.proto";
		enum Mode { ZERO = 0; ONE = 1; }
		message Small { int32 value = 1; }
		message Rows { repeated .test.Small _ = 1; }
		message Index { map<string, .test.Small> _ = 1; }
		message Root {
			message Small { bool flag = 1; }
			message Nested { .test.Small child = 1; }
			.test.Small object = 1;
			.test.Mode mode = 2;
			repeated .test.Root.Nested items = 3;
			.test.Root self = 4;
			map<string, .test.Small> objects = 5;
			map<int32, .test.Mode> modes = 6;
			.test.Rows rows = 7;
			.test.Index index = 8;
			.other.Child external = 9 [deprecated = false];
			int32 obsolete = 10 [deprecated = true];
			message Old { option deprecated = true; int32 value = 1; }
		}
	)proto";
	for (bool resolved : {false, true}) {
		SCOPED_TRACE(resolved ? "resolved descriptor" : "parsed proto");
		google::protobuf::FileDescriptorProto dependency;
		dependency.set_name("dependency.proto");
		ASSERT_TRUE(protocache::ParseProto(
			"syntax = \"proto3\"; package other; message Child { int32 value = 1; }", &dependency));
		google::protobuf::FileDescriptorProto file;
		file.set_name("absolute.proto");
		ASSERT_TRUE(protocache::ParseProto(source, &file));
		if (resolved) {
			google::protobuf::DescriptorPool protobuf;
			ASSERT_NE(protobuf.BuildFile(dependency), nullptr);
			auto descriptor = protobuf.BuildFile(file);
			ASSERT_NE(descriptor, nullptr);
			file.Clear();
			descriptor->CopyTo(&file);
		}
		protocache::reflection::DescriptorPool pool;
		ASSERT_TRUE(pool.Register(file));
		ASSERT_TRUE(pool.Register(dependency));
		auto root = pool.Find("test.Root");
		ASSERT_NE(root, nullptr);
		ASSERT_EQ(pool.Find(".test.Root"), root);
		EXPECT_EQ(root->fields.count("obsolete"), 0U);
		EXPECT_EQ(pool.Find("test.Root.Old"), nullptr);
		auto small = pool.Find("test.Small");
		auto nested = pool.Find("test.Root.Nested");
		ASSERT_NE(small, nullptr);
		ASSERT_NE(nested, nullptr);
		ASSERT_NE(pool.Find("test.Root.Small"), small);
		auto check_message = [&](const protocache::reflection::Field& field,
								 const std::string& name) {
			ASSERT_EQ(field.value, protocache::reflection::Field::TYPE_MESSAGE);
			ASSERT_EQ(field.value_type, name);
			ASSERT_NE(field.value_descriptor, nullptr);
			ASSERT_EQ(field.value_descriptor, pool.Find(name));
		};
		check_message(root->fields.at("object"), "test.Small");
		check_message(nested->fields.at("child"), "test.Small");
		check_message(root->fields.at("items"), "test.Root.Nested");
		ASSERT_TRUE(root->fields.at("items").repeated);
		check_message(root->fields.at("self"), "test.Root");
		check_message(root->fields.at("external"), "other.Child");
		ASSERT_EQ(root->fields.at("mode").value, protocache::reflection::Field::TYPE_ENUM);
		auto& objects = root->fields.at("objects");
		ASSERT_TRUE(objects.IsMap());
		ASSERT_EQ(objects.key, protocache::reflection::Field::TYPE_STRING);
		check_message(objects, "test.Small");
		auto& modes = root->fields.at("modes");
		ASSERT_TRUE(modes.IsMap());
		ASSERT_EQ(modes.key, protocache::reflection::Field::TYPE_INT32);
		ASSERT_EQ(modes.value, protocache::reflection::Field::TYPE_ENUM);
		check_message(root->fields.at("rows"), "test.Rows");
		auto rows = pool.Find("test.Rows");
		ASSERT_NE(rows, nullptr);
		ASSERT_TRUE(rows->IsAlias());
		ASSERT_TRUE(rows->alias.repeated);
		check_message(rows->alias, "test.Small");
		check_message(root->fields.at("index"), "test.Index");
		auto index = pool.Find("test.Index");
		ASSERT_NE(index, nullptr);
		ASSERT_TRUE(index->IsAlias());
		ASSERT_TRUE(index->alias.IsMap());
		ASSERT_EQ(index->alias.key, protocache::reflection::Field::TYPE_STRING);
		check_message(index->alias, "test.Small");
	}
}

TEST(PtotoCache, ReflectionAbsoluteGlobalTypes) {
	google::protobuf::FileDescriptorProto file;
	ASSERT_TRUE(protocache::ParseProto(
		"syntax = \"proto3\"; message Child { int32 value = 1; } "
		"message Root { message Child { bool flag = 1; } "
		".Child child = 1; Child local = 2; Root self = 3; }", &file));
	protocache::reflection::DescriptorPool pool;
	ASSERT_TRUE(pool.Register(file));
	auto root = pool.Find("Root");
	ASSERT_NE(root, nullptr);
	ASSERT_EQ(pool.Find(".Root"), root);
	ASSERT_EQ(root->fields.at("child").value_type, "Child");
	ASSERT_EQ(root->fields.at("child").value_descriptor, pool.Find("Child"));
	ASSERT_EQ(root->fields.at("local").value_descriptor, pool.Find("Root.Child"));
	ASSERT_EQ(root->fields.at("self").value_descriptor, root);
}

TEST(PtotoCache, BigObject) {
	const int fields_cnt = 1000;
	std::ostringstream oss;
	oss << "syntax = \"proto3\";\n"
		<< "message Object {\n";
	for (int i = 1; i <= fields_cnt; i++) {
		oss << "int32 i" << i << " = " << i << ";\n";
	}
	oss << "}\n";

	google::protobuf::FileDescriptorProto file;
	file.set_name("big-object.proto");
	ASSERT_TRUE(protocache::ParseProto(oss.str(), &file));

	google::protobuf::DescriptorPool pb_pool(google::protobuf::DescriptorPool::generated_pool());
	ASSERT_NE (pb_pool.BuildFile(file), nullptr);

	auto descriptor = pb_pool.FindMessageTypeByName("Object");
	ASSERT_NE (descriptor, nullptr);

	google::protobuf::DynamicMessageFactory factory(&pb_pool);
	auto prototype = factory.GetPrototype(descriptor);
	ASSERT_NE (prototype, nullptr);

	std::unique_ptr<google::protobuf::Message> message(prototype->New());
	auto reflection = message->GetReflection();
	ASSERT_NE (reflection, nullptr);

	char name[8];
	for (int i = 1; i <= fields_cnt; i++) {
		snprintf(name, sizeof(name), "i%d", i);
		auto field = descriptor->FindFieldByName(name);
		ASSERT_NE (field, nullptr);
		reflection->SetInt32(message.get(), field, i);
	}

	protocache::reflection::DescriptorPool pool;
	ASSERT_TRUE(pool.Register(file));
	auto root = pool.Find("Object");
	ASSERT_NE(root, nullptr);

	protocache::Buffer buf;
	ASSERT_TRUE(protocache::Serialize(*message, &buf));
	auto view = buf.View();
	auto end = view.data() + view.size();
	protocache::Message unit(view.data(), end);

	for (int i = 1; i <= fields_cnt; i++) {
		snprintf(name, sizeof(name), "i%d", i);
		auto it = root->fields.find(name);
		ASSERT_NE(it, root->fields.end());
		ASSERT_EQ(it->second.id, i-1);
		ASSERT_EQ(protocache::GetField<int32_t>(unit, it->second.id, end), i);
	}
}

TEST(PtotoCacheEX, Basic) {
	protocache::Buffer buffer;
	ASSERT_TRUE(SerializeByProtobuf("test.json", buffer));
	auto data = buffer.View();
	ASSERT_FALSE(data.empty());
	::ex::test::Main root(data);

	ASSERT_EQ(-999, root.i32());
	ASSERT_EQ(1234, root.u32());
	ASSERT_EQ(-9876543210LL, root.i64());
	ASSERT_EQ(98765432123456789ULL, root.u64());
	ASSERT_TRUE(root.flag());
	ASSERT_EQ(test::Mode::MODE_C, root.mode());
	ASSERT_EQ(root.str(), "Hello World!");
	ASSERT_EQ(root.data(), "abc123!?$*&()'-=@~");
	ASSERT_EQ(-2.1f, root.f32());
	ASSERT_EQ(1.0, root.f64());

	ASSERT_EQ(88, root.object()->i32());
	ASSERT_FALSE(root.object()->flag());
	ASSERT_EQ(root.object()->str(), "tmp");

	ASSERT_EQ(root.i32v().size(), 2);
	ASSERT_EQ(root.i32v()[0], 1);
	ASSERT_EQ(root.i32v()[1], 2);

	ASSERT_EQ(root.u64v().size(), 1);
	ASSERT_EQ(root.u64v()[0], 12345678987654321ULL);

	std::vector<std::string> expected_strv = {"abc","apple","banana","orange","pear","grape",
											  "strawberry","cherry","mango","watermelon"};

	ASSERT_EQ(root.strv().size(), expected_strv.size());
	auto sit = expected_strv.begin();
	for (const auto& one : root.strv()) {
		ASSERT_EQ(one, *sit++);
	}

	ASSERT_EQ(root.f32v().size(), 2);
	ASSERT_EQ(root.f32v()[0], 1.1f);
	ASSERT_EQ(root.f32v()[1], 2.2f);

	std::vector<double> expected_f64v = {9.9,8.8,7.7,6.6,5.5};
	ASSERT_EQ(root.f64v().size(), expected_f64v.size());
	for (unsigned i = 0; i < root.f64v().size(); i++) {
		ASSERT_EQ(root.f64v()[i], expected_f64v[i]);
	}

	std::vector<double> expected_flags = {true,true,false,true,false,false,false};
	ASSERT_EQ(root.flags().size(), expected_flags.size());
	for (unsigned i = 0; i < root.flags().size(); i++) {
		ASSERT_EQ(root.flags()[i], expected_flags[i]);
	}

	ASSERT_EQ(root.objectv().size(), 3);
	ASSERT_EQ(root.objectv()[0]->i32(), 1);
	ASSERT_TRUE(root.objectv()[1]->flag());
	ASSERT_EQ(root.objectv()[2]->str(), "good luck!");

	ASSERT_EQ(root.index().size(), 6);
	auto mit = root.index().find("abc-1");
	ASSERT_NE(mit, root.index().end());
	ASSERT_EQ(1, mit->second);
	mit  = root.index().find("abc-2");
	ASSERT_NE(mit, root.index().end());
	ASSERT_EQ(2,  mit->second);
	mit = root.index().find("abc-3");
	ASSERT_EQ(mit, root.index().end());
	mit  = root.index().find("abc-4");
	ASSERT_EQ(mit, root.index().end());

	ASSERT_EQ(root.objects().size(), 4);
	for (auto& pair : root.objects()) {
		ASSERT_NE(pair.first, 0);
		ASSERT_EQ(pair.first, pair.second->i32());
	}

	ASSERT_EQ(root.matrix().size(), 3);
	ASSERT_EQ(root.matrix()[2].size(), 3);
	ASSERT_EQ(root.matrix()[2][2], 9);

	ASSERT_EQ(root.vector().size(), 2);
	auto& map3 = root.vector()[0];
	ASSERT_EQ(map3.size(), 2);
	auto mit3 = map3.find("lv2");
	ASSERT_NE(mit3, map3.end());
	auto& vec3 = mit3->second;
	ASSERT_EQ(vec3.size(), 2);
	ASSERT_EQ(vec3[0], 21);
	ASSERT_EQ(vec3[1], 22);

	auto mit4 = root.arrays().find("lv5");
	ASSERT_NE(mit4, root.arrays().end());
	auto& vec4 = mit4->second;
	ASSERT_EQ(vec4.size(), 2);
	ASSERT_EQ(vec4[0], 51);
	ASSERT_EQ(vec4[1], 52);

	// check compile error
	::ex::test::CyclicA cyclic;
	ASSERT_FALSE(cyclic.HasField(::test::CyclicA::_::cyclic));
	ASSERT_NE(cyclic.cyclic(), nullptr);
}

TEST(PtotoCache, Tiny) {
	protocache::Buffer buffer;
	ASSERT_TRUE(SerializeByProtobuf("test-empty.json", buffer));
	ASSERT_EQ(1, buffer.Size());

	buffer.Clear();
	ASSERT_TRUE(SerializeByProtobuf("test-tiny.json", buffer));
	ASSERT_EQ(2, buffer.Size());
}

TEST(PtotoCacheEX, Serialize) {
	protocache::Buffer buffer;
	ASSERT_TRUE(SerializeByProtobuf("test.json", buffer));
	auto data = buffer.View();
	auto end = data.data() + data.size();
	::ex::test::Main ex(data);

	ex.objectv();
	ex.strv(end)[0] = "xyz";
	ex.matrix(end)[1][1] = 999;
	auto& arrays = ex.arrays(end);
	auto it = arrays.find("lv5");
	ASSERT_NE(it, arrays.end());
	it->second.emplace_back(53.0f);
	::ex::test::ArrMap::Array::ALIAS inserted;
	inserted.emplace_back(91.0f);
	inserted.emplace_back(92.0f);
	ASSERT_TRUE(arrays.emplace("lv9", std::move(inserted)).second);

	for (auto& pair : ex.objects(end)) {
		pair.second->i32(end) = pair.first + 1;
	}

	protocache::Buffer buf;
	ASSERT_TRUE(ex.Serialize(&buf));
	auto modified = buf.View();
	ASSERT_GT(modified.size(), data.size());
	end = modified.data() + modified.size();
	::ex::test::Main root(modified);

	ASSERT_EQ(root.str(end), "Hello World!");
	ASSERT_EQ(root.data(end), "abc123!?$*&()'-=@~");
	ASSERT_EQ(-2.1f, root.f32(end));
	ASSERT_EQ(1.0, root.f64(end));

	std::vector<std::string> expected_strv = {"xyz","apple","banana","orange","pear","grape",
											  "strawberry","cherry","mango","watermelon"};

	ASSERT_EQ(root.strv(end).size(), expected_strv.size());
	auto sit = expected_strv.begin();
	for (const auto& one : root.strv(end)) {
		ASSERT_EQ(one, *sit++);
	}

	ASSERT_EQ(root.matrix(end).size(), 3);
	ASSERT_EQ(root.matrix(end)[1][1], 999);
	ASSERT_EQ(root.matrix(end)[2][2], 9);

	ASSERT_EQ(root.objects(end).size(), 4);
	for (auto& pair : root.objects(end)) {
		ASSERT_EQ(pair.first+1, pair.second->i32(end));
	}

	auto mit4 = root.arrays().find("lv5");
	ASSERT_NE(mit4, root.arrays().end());
	auto& vec4 = mit4->second;
	ASSERT_EQ(vec4.size(), 3);
	ASSERT_EQ(vec4[0], 51);
	ASSERT_EQ(vec4[1], 52);
	ASSERT_EQ(vec4[2], 53.0f);

	auto mit5 = root.arrays().find("lv9");
	ASSERT_NE(mit5, root.arrays().end());
	auto& vec5 = mit5->second;
	ASSERT_EQ(vec5.size(), 2);
	ASSERT_EQ(vec5[0], 91.0f);
	ASSERT_EQ(vec5[1], 92.0f);
}

TEST(PtotoCacheEX, UnknownFields) {
	// Add a string in the first and extended sections, keeping EX on the old schema.
	google::protobuf::FileDescriptorProto file;
	ASSERT_TRUE(protocache::ParseProtoFile("test.proto", &file));
	for (auto& type : *file.mutable_message_type()) {
		if (type.name() != "Small" && type.name() != "Main") continue;
		auto* note = type.add_field();
		note->set_name("note");
		note->set_number(type.name() == "Small" ? 6 : 33);
		note->set_type(google::protobuf::FieldDescriptorProto::TYPE_STRING);
	}
	google::protobuf::DescriptorPool pool;
	ASSERT_NE(pool.BuildFile(file), nullptr);
	auto* descriptor = pool.FindMessageTypeByName("test.Main");
	ASSERT_NE(descriptor, nullptr);
	google::protobuf::DynamicMessageFactory factory(&pool);
	std::unique_ptr<google::protobuf::Message> input(factory.GetPrototype(descriptor)->New());

	auto get_child = [](const test::Main& root, const uint32_t* end) {
		if (root.objectv(end).Size()) return root.objectv(end).At(0, end);
		if (root.objects(end).Size()) return (*root.objects(end).begin()).Value(end);
		return root.object(end);
	};
	for (auto json : {
		R"({"object":{"i32":11,"note":"original child note"}})",
		R"({"objectv":[{"i32":12,"note":"original child note"}]})",
		R"({"objects":{"7":{"i32":13,"note":"original child note"}}})",
		R"({"object":{"i32":14,"flag":true,"note":"original child note"},"strv":["another field entirely"]})",
		R"({"object":{"note":"only unknown fields"}})",
		R"({"object":{"i32":15},"note":"unknown root field"})",
	}) {
		SCOPED_TRACE(json);
		input->Clear();
		ASSERT_TRUE(google::protobuf::util::JsonStringToMessage(json, input.get()).ok());
		protocache::Buffer source;
		ASSERT_TRUE(protocache::Serialize(*input, &source));
		auto raw = source.View();
		auto* original = protocache::Message(raw).Cast<test::Main>();
		auto* before = get_child(*original, raw.end());
		ASSERT_TRUE(before->HasField(5, raw.end()) || original->HasField(32, raw.end()));
		ex::test::Main root(raw);
		for (bool update : {false, true}) {
			SCOPED_TRACE(update);
			if (update) root.i32(raw.end()) = 42;
			protocache::Buffer result;
			ASSERT_TRUE(root.Serialize(&result, raw.end()));
			auto view = result.View();
			auto* out = protocache::Message(view).Cast<test::Main>();
			auto end = view.end();
			EXPECT_EQ(out->i32(end), update ? 42 : 0);
			EXPECT_FALSE(out->HasField(32, end));
			if (!before->i32(raw.end())) {
				EXPECT_FALSE(out->HasField(test::Main::_::object, end));
				continue;
			}
			auto* child = get_child(*out, end);
			ASSERT_FALSE(!*child);
			EXPECT_EQ(child->i32(end), before->i32(raw.end()));
			// A complete copy may preserve note. Rebuilding may drop it, never leave a stale offset.
			if (child->HasField(5, end)) {
				auto note = protocache::GetField<protocache::Slice<char>>(
					protocache::Message::Cast(child), 5, end);
				EXPECT_EQ(note, std::string("original child note"));
			}
		}
	}
}

TEST(PtotoCacheEX, Alias) {
	::ex::test::Main root;
	root.object()->i32() = 0;
	auto& matrix = root.matrix();
	matrix.resize(3);
	matrix[2].resize(3);
	protocache::Buffer buffer;
	ASSERT_TRUE(root.Serialize(&buffer));
	auto view = buffer.View();
	ASSERT_EQ(view.size(), 12);
	ASSERT_EQ(view[4], 0xd);
	ASSERT_EQ(view[5], 1);
	ASSERT_EQ(view[6], 1);
}

TEST(PtotoCacheEX, RootContainers) {
	for (int size : {0, 1}) {
		SCOPED_TRACE(size);
		protocache::ArrayEX<protocache::Slice<char>> array;
		protocache::MapEX<int32_t, int32_t> map;
		if (size != 0) {
			array.emplace_back("x");
			map.emplace(7, 11);
		}
		protocache::Buffer buffer;
		ASSERT_TRUE(array.Serialize(&buffer));
		ASSERT_EQ(buffer.Size(), size == 0 ? 1U : 2U);
		auto raw = buffer.View();
		protocache::ArrayT<protocache::Slice<char>> array_view(raw.data(), raw.end());
		ASSERT_FALSE(!array_view);
		ASSERT_EQ(array_view.Size(), size);
		if (size == 0) EXPECT_EQ(raw[0], 1U);
		else EXPECT_EQ(array_view[0], std::string("x"));

		buffer.Clear();
		ASSERT_TRUE(map.Serialize(&buffer));
		ASSERT_EQ(buffer.Size(), size == 0 ? 1U : 3U);
		raw = buffer.View();
		protocache::MapT<int32_t, int32_t> map_view(raw.data(), raw.end());
		ASSERT_FALSE(!map_view);
		ASSERT_EQ(map_view.Size(), size);
		if (size == 0) EXPECT_EQ(raw[0], 5U << 28U);
		else {
			auto it = map_view.Find(7, raw.end());
			ASSERT_NE(it, map_view.end());
			EXPECT_EQ((*it).Value(raw.end()), 11);
		}
	}

	for (int size : {0, 1, 4}) {
		SCOPED_TRACE(size);
		protocache::ArrayEX<int64_t> numbers;
		protocache::ArrayEX<bool> flags;
		for (int i = 0; i < size; i++) {
			numbers.emplace_back((1LL << 40) + i);
			flags.emplace_back(i % 2 == 0);
		}
		protocache::Buffer buffer;
		ASSERT_TRUE(numbers.Serialize(&buffer));
		auto raw = buffer.View();
		ASSERT_EQ(raw.size(), 1U + 2U * size);
		protocache::ArrayT<int64_t> values(raw.data(), raw.end());
		ASSERT_EQ(values.Size(), size);
		for (int i = 0; i < size; i++) EXPECT_EQ(values[i], numbers[i]);

		buffer.Clear();
		ASSERT_TRUE(flags.Serialize(&buffer));
		raw = buffer.View();
		ASSERT_EQ(raw.size(), protocache::WordSize(size + 1));
		protocache::ArrayT<bool> bits(raw.data(), raw.end());
		ASSERT_EQ(bits.Size(), size);
		for (int i = 0; i < size; i++) EXPECT_EQ(bits[i], flags[i]);
	}

	for (bool value : {false, true}) {
		protocache::MapEX<int32_t, bool> flags;
		flags.emplace(7, value);
		protocache::Buffer buffer;
		ASSERT_TRUE(flags.Serialize(&buffer));
		ASSERT_EQ(buffer.Size(), 3U);
		EXPECT_EQ(buffer.View()[2], static_cast<uint32_t>(value));
	}
}

TEST(PtotoCacheEX, Tiny) {
	protocache::Buffer buffer;
	::ex::test::Main root;
	ASSERT_TRUE(root.Serialize(&buffer));
	ASSERT_EQ(1, buffer.Size());
}

TEST(PtotoCacheEX, StringKeyMapStress) {
	::ex::test::Main root;
	auto& arrays = root.arrays();
	std::vector<std::string> keys;
	keys.reserve(64);
	for (int i = 0; i < 64; i++) {
		char suffix[16];
		snprintf(suffix, sizeof(suffix), "%03d", i);
		keys.emplace_back("very_long_key_prefix_to_disable_sso_" + std::string(suffix));

		::ex::test::ArrMap::Array::ALIAS val;
		val.emplace_back(static_cast<float>(i));
		val.emplace_back(static_cast<float>(i) + 0.5f);
		ASSERT_TRUE(arrays.emplace(keys.back(), std::move(val)).second);
	}

	protocache::Buffer buf;
	ASSERT_TRUE(root.Serialize(&buf));
	auto view = buf.View();
	auto end = view.data() + view.size();
	auto& basic = *protocache::Message(view).Cast<test::Main>();
	auto map = basic.arrays(end);
	ASSERT_FALSE(!map);

	for (int i = 0; i < static_cast<int>(keys.size()); i++) {
		auto it = map.Find(protocache::Slice<char>(keys[i]), end);
		ASSERT_NE(it, map.end()) << "missing key: " << keys[i];
		auto vec = (*it).Value(end);
		ASSERT_EQ(2, vec.Size());
		ASSERT_EQ(static_cast<float>(i), vec[0]);
		ASSERT_EQ(static_cast<float>(i) + 0.5f, vec[1]);
	}
}

TEST(Compress, All) {
	protocache::Buffer buffer;
	ASSERT_TRUE(SerializeByProtobuf("test.json", buffer));
	auto data = buffer.View();

	protocache::Slice<uint8_t> view(reinterpret_cast<const uint8_t*>(data.data()), data.size()*4);
	std::string cooked;
	protocache::Compress(view.data(), view.size(), &cooked);
	ASSERT_NE(0, cooked.size());
	ASSERT_LT(cooked.size(), view.size());

	std::string raw;
	ASSERT_TRUE(protocache::Decompress(cooked, &raw));
	ASSERT_EQ(protocache::SliceCast<char>(view), protocache::Slice<char>(raw));
}

static bool BuildDynamicSchema(const std::string& proto_src,
							   const std::string& root_message,
							   google::protobuf::DescriptorPool& pool,
							   const google::protobuf::Descriptor** descriptor,
							   std::string* err = nullptr) {
	google::protobuf::FileDescriptorProto file;
	if (!protocache::ParseProto(proto_src, &file, err)) {
		return false;
	}
	if (file.name().empty()) {
		file.set_name("coverage-dynamic.proto");
	}
	if (pool.BuildFile(file) == nullptr) {
		return false;
	}
	*descriptor = pool.FindMessageTypeByName(root_message);
	return *descriptor != nullptr;
}

TEST(PtotoCache, ShortAlias) {
	google::protobuf::DescriptorPool pool;
	const google::protobuf::Descriptor* descriptor = nullptr;
	ASSERT_TRUE(BuildDynamicSchema(
		"syntax = \"proto3\"; "
		"message BoolRow { repeated bool _ = 1; } "
		"message IntRow { repeated int32 _ = 1; } "
		"message LongRow { repeated int64 _ = 1; } "
		"message Holder { BoolRow bool_row = 1; IntRow int_row = 2; LongRow long_row = 3; }",
		"Holder", pool, &descriptor));
	google::protobuf::DynamicMessageFactory factory(&pool);
	std::unique_ptr<google::protobuf::Message> holder(factory.GetPrototype(descriptor)->New());

	for (int index : {0, 1, 2}) {
		auto* field = descriptor->field(index);
		SCOPED_TRACE(field->name());
		auto* row_descriptor = field->message_type();
		const bool is_bool = index == 0;
		const unsigned width = index;
		std::unique_ptr<google::protobuf::Message> row(factory.GetPrototype(row_descriptor)->New());
		for (int size = 0; size <= 4; ++size) {
			SCOPED_TRACE(size);
			row->Clear();
			for (int i = 0; i < size; ++i) {
				if (is_bool) {
					row->GetReflection()->AddBool(row.get(), row_descriptor->field(0), i % 2 != 0);
				} else if (index == 2) {
					row->GetReflection()->AddInt64(row.get(), row_descriptor->field(0), (int64_t(i) << 33) - 1);
				} else {
					row->GetReflection()->AddInt32(row.get(), row_descriptor->field(0), i - 1);
				}
			}
			holder->Clear();
			holder->GetReflection()->MutableMessage(holder.get(), field)->CopyFrom(*row);
			for (const auto* input : {row.get(), holder.get()}) {
				SCOPED_TRACE(input->GetDescriptor()->name());
				protocache::Buffer buffer;
				ASSERT_TRUE(protocache::Serialize(*input, &buffer));
				ASSERT_GT(buffer.Size(), 0U);
				if (input == row.get()) {
					EXPECT_EQ(buffer.Size(), is_bool ? protocache::WordSize(1 + size) : 1 + size * width);
					EXPECT_EQ(buffer.Head()[0] & 0xffU, (size << 2U) | width);
				}
				std::unique_ptr<google::protobuf::Message> output(input->New());
				ASSERT_TRUE(protocache::Deserialize(buffer.View(), output.get()));
				// Compare array contents; empty nested aliases may lose message presence.
				const auto& decoded = input == row.get() ? *output
					: output->GetReflection()->GetMessage(*output, field);
				EXPECT_EQ(decoded.SerializeAsString(), row->SerializeAsString());
			}
		}
	}
}

TEST(PtotoCache, ExtensionUtilsFailurePaths) {
	std::string err;
	google::protobuf::FileDescriptorProto file;
	ASSERT_FALSE(protocache::ParseProto("syntax = \"proto3\"; message {", &file, &err));
	ASSERT_FALSE(protocache::ParseProtoFile("missing-file.proto", &file, &err));

	google::protobuf::DescriptorPool pool(google::protobuf::DescriptorPool::generated_pool());
	const google::protobuf::Descriptor* descriptor = nullptr;
	ASSERT_TRUE(BuildDynamicSchema(
			"syntax = \"proto3\";\n"
			"package cov;\n"
			"message Tiny {\n"
			"  int32 id = 1;\n"
			"}\n",
			"cov.Tiny", pool, &descriptor, &err));
	google::protobuf::DynamicMessageFactory factory(&pool);
	auto prototype = factory.GetPrototype(descriptor);
	ASSERT_NE(prototype, nullptr);
	std::unique_ptr<google::protobuf::Message> message(prototype->New());
	ASSERT_FALSE(protocache::LoadJson("missing-file.json", message.get()));

	const auto bad_json_path =
			std::filesystem::temp_directory_path() / "protocache-bad-json-test.json";
	{
		std::ofstream out(bad_json_path);
		ASSERT_TRUE(out.good());
		out << "{this is not valid json}";
	}
	ASSERT_FALSE(protocache::LoadJson(bad_json_path.string(), message.get()));
	std::filesystem::remove(bad_json_path);
}

TEST(PtotoCache, SerializeRejectsUnsupportedShapes) {
	google::protobuf::FileDescriptorProto file;
	file.set_name("compatibility.proto");
	ASSERT_TRUE(protocache::ParseProto(R"proto(
		syntax = "proto3";
		message Empty {}
		message Retired { int32 old = 1 [deprecated = true]; }
		message Sparse { int32 value = 8; }
		message Valid { int32 old = 1 [deprecated = true]; int32 value = 8; }
		message BadAlias { repeated int32 _ = 2; }
		message Mixed { repeated int32 _ = 1; int32 value = 2; }
	)proto", &file));
	protocache::reflection::DescriptorPool reflection;
	ASSERT_TRUE(reflection.Register(file));
	google::protobuf::DescriptorPool pool;
	auto* descriptor = pool.BuildFile(file);
	ASSERT_NE(descriptor, nullptr);
	google::protobuf::DynamicMessageFactory factory(&pool);
	const uint32_t empty = 0;
	for (int i = 0; i < descriptor->message_type_count(); i++) {
		auto* type = descriptor->message_type(i);
		SCOPED_TRACE(std::string(type->name()));
		ASSERT_NE(reflection.Find(std::string(type->name())), nullptr);
		std::unique_ptr<google::protobuf::Message> message(factory.GetPrototype(type)->New());
		ASSERT_TRUE(protocache::Deserialize({&empty, 1}, message.get()));
		protocache::Buffer buffer;
		EXPECT_EQ(protocache::Serialize(*message, &buffer), type->name() == "Valid");
	}

	std::string err;
	{
		google::protobuf::DescriptorPool pool(google::protobuf::DescriptorPool::generated_pool());
		const google::protobuf::Descriptor* descriptor = nullptr;
		ASSERT_TRUE(BuildDynamicSchema(
				"syntax = \"proto3\";\n"
				"package cov;\n"
				"message BadMap {\n"
				"  map<bool, int32> m = 1;\n"
				"}\n",
				"cov.BadMap", pool, &descriptor, &err));
		google::protobuf::DynamicMessageFactory factory(&pool);
		auto prototype = factory.GetPrototype(descriptor);
		ASSERT_NE(prototype, nullptr);
		std::unique_ptr<google::protobuf::Message> message(prototype->New());
		protocache::Buffer buf;
		ASSERT_FALSE(protocache::Serialize(*message, &buf));
		auto* reflection = message->GetReflection();
		ASSERT_NE(reflection, nullptr);
		const auto* field = descriptor->FindFieldByName("m");
		ASSERT_NE(field, nullptr);
		auto* entry = reflection->AddMessage(message.get(), field);
		ASSERT_NE(entry, nullptr);
		const auto* key_field = field->message_type()->field(0);
		const auto* value_field = field->message_type()->field(1);
		auto* entry_reflection = entry->GetReflection();
		entry_reflection->SetBool(entry, key_field, true);
		entry_reflection->SetInt32(entry, value_field, 7);
		ASSERT_FALSE(protocache::Serialize(*message, &buf));
	}
}
