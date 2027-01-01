// Copyright (c) 2023, Ruan Kunliang.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#include <iostream>
#include "common.h"


int main() {
	int failures = 0;
	failures += BenchmarkProtobuf() != 0;
	failures += BenchmarkProtobufReflect() != 0;
	failures += BenchmarkProtoCache() != 0;
	failures += BenchmarkProtoCacheReflect() != 0;
	failures += BenchmarkFlatBuffers() != 0;
	failures += BenchmarkFlatBuffersReflect() != 0;
	failures += BenchmarkCapnProto(false) != 0;
	failures += BenchmarkCapnProto(true) != 0;
	failures += BenchmarkCapnProtoReflect(false) != 0;
	failures += BenchmarkCapnProtoReflect(true) != 0;
	failures += BenchmarkFory() != 0;

	failures += BenchmarkProtoCacheEX() != 0;
	std::cout << "========serialize========" << std::endl;
	failures += BenchmarkProtobufSerialize(false) != 0;
	failures += BenchmarkProtobufSerialize(true) != 0;
	failures += BenchmarkProtoCacheSerialize(true) != 0;
	failures += BenchmarkProtoCacheSerialize(false) != 0;

	std::cout << "========compress========" << std::endl;
	failures += BenchmarkCompress("pb", "test.pb") != 0;
	failures += BenchmarkCompress("pc", "test.pc") != 0;
	failures += BenchmarkCompress("fb", "test.fb") != 0;
	failures += BenchmarkCompress("fr", "test.fr") != 0;
	if (failures != 0) {
		std::cerr << "failed benchmarks: " << failures << std::endl;
		return 1;
	}
	return 0;
}