// Copyright (c) 2023, Ruan Kunliang.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#pragma once
#ifndef PROTOCACHE_ACCESS_EX_H_
#define PROTOCACHE_ACCESS_EX_H_

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <atomic>
#include <memory>
#include <bitset>
#include <vector>
#include <unordered_map>
#include <type_traits>
#include "access.h"
#include "serialize.h"
#include "perfect_hash.h"

namespace protocache {

template <typename T>
struct Adapter { using TypeEX = T; };

template <>
struct Adapter<bool> { using TypeEX = uint8_t; };

template <>
struct Adapter<Slice<char>> { using TypeEX = std::string; };

template <>
struct Adapter<Slice<uint8_t>> { using TypeEX = std::string; };

template <typename T>
struct Unwrapper { using Type = T; };

template <typename T>
struct Unwrapper<std::unique_ptr<T>> { using Type = T; };

template <typename T>
class BaseArrayEX {
protected:
	using TypeEX = typename Adapter<T>::TypeEX;
	using Iterator = typename std::vector<TypeEX>::iterator;
	using ConstIterator = typename std::vector<TypeEX>::const_iterator;
	std::vector<TypeEX> core_;

public:
	static Slice<uint32_t> Detect(const uint32_t* ptr, const uint32_t* end=nullptr) noexcept {
		return ArrayT<typename Unwrapper<T>::Type>::Detect(ptr, end);
	}

	size_t size() const noexcept { return core_.size(); }
	bool empty() const noexcept { return core_.empty(); }
	void clear() noexcept { core_.clear(); }
	void reserve(size_t n) { core_.reserve(n); }
	void resize(size_t n) { core_.resize(n); }
	Iterator begin() noexcept { return core_.begin(); }
	ConstIterator begin() const noexcept { return core_.begin(); }
	Iterator end() noexcept { return core_.end(); }
	ConstIterator end() const noexcept { return core_.end(); }
	TypeEX& operator[](size_t pos) noexcept { return core_[pos]; }
	const TypeEX& operator[](size_t pos) const noexcept { return core_[pos]; }
	TypeEX& front() noexcept { return core_.front(); }
	const TypeEX& front() const noexcept { return core_.front(); }
	TypeEX& back() noexcept { return core_.back(); }
	const TypeEX& back() const noexcept { return core_.back(); }
	void pop_back() noexcept { core_.pop_back(); }

	template< class... Args >
	void emplace_back(Args&&... args) {
		core_.emplace_back(std::forward<Args>(args)...);
	}
};

template <typename T> class ArrayEX;
template <typename K, typename V> class MapEX;

template <typename T>
static inline bool Serialize(const T& obj, const uint32_t*, Buffer& buf, Unit& unit) {
	return Serialize(obj, buf, unit);
}

static inline bool Serialize(Adapter<bool>::TypeEX obj, const uint32_t*, Buffer& buf, Unit& unit) {
	return Serialize(static_cast<bool>(obj), buf, unit);
}

template <typename T>
static inline bool Serialize(const ArrayEX<T>& obj, const uint32_t* end, Buffer& buf, Unit& unit) {
	return obj.Serialize(buf, unit, end);
}

template <typename K, typename V>
static inline bool Serialize(const MapEX<K,V>& obj, const uint32_t* end, Buffer& buf, Unit& unit) {
	return obj.Serialize(buf, unit, end);
}

template <typename T>
static inline bool Serialize(const std::unique_ptr<T>& obj, const uint32_t* end, Buffer& buf, Unit& unit) {
	if (obj == nullptr) {
		return false;
	}
	return obj->Serialize(buf, unit, end);
}

template <typename T>
class ArrayEX final : public BaseArrayEX<T> {
private:
	template <typename U>
	static void Extract(const uint32_t* data, const uint32_t* end, U& out) {
		out = U(data, end);
	}

	template <typename U>
	static void Extract(const uint32_t* data, const uint32_t* end, std::unique_ptr<U>& out) {
		out = std::make_unique<U>(data, end);
	}

public:
	ArrayEX() = default;
	ArrayEX(const uint32_t* data, const uint32_t* end) {
		if constexpr (std::is_same_v<T, Slice<char>> || std::is_same_v<T, Slice<uint8_t>>) {
			auto view = ArrayT<Slice<char>>(data, end);
			this->core_.reserve(view.Size());
			for (auto one : view) {
				this->core_.emplace_back(one.data(), one.size());
			}
		} else {
			auto view = Array(data, end);
			this->core_.resize(view.Size());
			for (size_t i = 0; i < this->core_.size(); i++) {
				Extract(view[i].GetObject(end), end, this->core_[i]);
			}
		}
	}
	bool Serialize(Buffer* buf, const uint32_t* end=nullptr) const {
		Unit dummy;
		return Serialize(*buf, dummy, end) && Spill(*buf, dummy);
	}
	bool Serialize(Buffer& buf, Unit& unit, const uint32_t* end) const {
		std::vector<Unit> elements(this->size());
		auto last = buf.Size();
		for (size_t i = this->size(); i-- > 0;) {
			if (!::protocache::Serialize(this->core_[i], end, buf, elements[i])) {
				return false;
			}
		}
		return SerializeArray(elements, buf, last, unit);
	}
};

template<typename T>
struct ScalarArrayEX : public BaseArrayEX<T> {
	ScalarArrayEX() = default;
	ScalarArrayEX(const uint32_t* data, const uint32_t* end) {
		static_assert(std::is_scalar_v<T>);
		auto view = Array(data, end).Numbers<T>();
		this->core_.assign(view.begin(), view.end());
	};
	bool Serialize(Buffer* buf, const uint32_t* end=nullptr) const {
		Unit dummy;
		return Serialize(*buf, dummy, end) && Spill(*buf, dummy);
	}
	bool Serialize(Buffer& buf, Unit& unit, const uint32_t*) const {
		static_assert(sizeof(T) == 4 || sizeof(T) == 8);
		constexpr unsigned m = sizeof(T) / 4;
		if (this->size() == 0) {
			unit.len = 1;
			unit.data[0] = m;
			return true;
		} else if (m*this->size() >= (1U << 30U)) {
			return false;
		}
		auto last = buf.Size();
		auto dest = buf.Expand(1 + m*this->size());
		dest[0] = (this->size() << 2U) | m;
		memcpy(dest + 1, this->core_.data(), this->size()*sizeof(T));
		unit = Segment(last, buf.Size());
		return true;
	}
};

template <>
struct ArrayEX<bool> final : BaseArrayEX<bool> {
	ArrayEX() = default;
	ArrayEX(const uint32_t* data, const uint32_t* end) {
		auto view = String(data, end).GetBoolArray();
		this->core_.resize(view.size());
		memcpy(this->core_.data(), view.data(), view.size());
	}
	bool Serialize(Buffer* buf, const uint32_t* end=nullptr) const {
		Unit dummy;
		return Serialize(*buf, dummy, end) && Spill(*buf, dummy);
	}
	bool Serialize(Buffer& buf, Unit& unit, const uint32_t*) const {
		return ::protocache::Serialize(Slice<uint8_t>(core_), buf, unit);
	}
};

template <>
struct ArrayEX<int32_t> final : ScalarArrayEX<int32_t> {
	ArrayEX() = default;
	ArrayEX(const uint32_t* data, const uint32_t* end) : ScalarArrayEX<int32_t>(data, end) {}
};

template <>
struct ArrayEX<uint32_t> final : ScalarArrayEX<uint32_t> {
	ArrayEX() = default;
	ArrayEX(const uint32_t* data, const uint32_t* end) : ScalarArrayEX<uint32_t>(data, end) {}
};

template <>
struct ArrayEX<int64_t> final : ScalarArrayEX<int64_t> {
	ArrayEX() = default;
	ArrayEX(const uint32_t* data, const uint32_t* end) : ScalarArrayEX<int64_t>(data, end) {}
};

template <>
struct ArrayEX<uint64_t> final : ScalarArrayEX<uint64_t> {
	ArrayEX() = default;
	ArrayEX(const uint32_t* data, const uint32_t* end) : ScalarArrayEX<uint64_t>(data, end) {}
};

template <>
struct ArrayEX<float> final : ScalarArrayEX<float> {
	ArrayEX() = default;
	ArrayEX(const uint32_t* data, const uint32_t* end) : ScalarArrayEX<float>(data, end) {}
};

template <>
struct ArrayEX<double> final : ScalarArrayEX<double> {
	ArrayEX() = default;
	ArrayEX(const uint32_t* data, const uint32_t* end) : ScalarArrayEX<double>(data, end) {}
};

template <typename Key, typename Val>
class MapEX final {
private:
	using KeyEX = typename Adapter<Key>::TypeEX;
	using ValEX = typename Adapter<Val>::TypeEX;
	using Iterator = typename std::unordered_map<KeyEX,ValEX>::iterator;
	using ConstIterator = typename std::unordered_map<KeyEX,ValEX>::const_iterator;
	std::unordered_map<KeyEX,ValEX> core_;

	template <typename T>
	struct IsUniquePtr : std::false_type {};

	template <typename U>
	struct IsUniquePtr<std::unique_ptr<U>> : std::true_type {};

		template <typename K>
		static Slice<uint8_t> ReadKeyBytes(const K& key) {
			if constexpr (std::is_same_v<K, std::string>) {
				return {reinterpret_cast<const uint8_t*>(key.data()), key.size()};
			} else {
				return {reinterpret_cast<const uint8_t*>(&key), sizeof(K)};
			}
		}

	template <typename T>
	static typename Adapter<T>::TypeEX Extract(Field field, const uint32_t* end) {
		if constexpr (std::is_same_v<T, Slice<char>> || std::is_same_v<T, Slice<uint8_t>>) {
			auto view = FieldT<Slice<char>>(field).Get(end);
			return {view.data(), view.size()};
		} else if constexpr (IsUniquePtr<T>::value) {
			using U = typename T::element_type;
			auto out = std::make_unique<U>();
			*out = FieldT<U>(field).Get(end);
			return out;
		} else {
			return FieldT<T>(field).Get(end);
		}
	}

		template <typename K, typename V>
		class MapKeyReader : public KeyReader {
		public:
			explicit MapKeyReader(const std::vector<const std::pair<const K,V>*>& core) : core_(core) {}
			void Reset() override { idx_ = 0; }
			size_t Total() override { return core_.size(); }
			Slice<uint8_t> Read() override {
				if (idx_ >= core_.size()) {
					return {};
				}
				auto pair = core_[idx_++];
				return ReadKeyBytes(pair->first);
			}

		private:
			const std::vector<const std::pair<const K,V>*>& core_;
			size_t idx_ = 0;
		};

public:
	MapEX() = default;
	MapEX(const uint32_t* data, const uint32_t* end) {
		auto view = Map(data, end);
		core_.reserve(view.Size());
		for (auto pair : view) {
			auto key = Extract<Key>(pair.Key(), end);
			auto val = Extract<Val>(pair.Value(), end);
			core_.emplace(std::move(key), std::move(val));
		}
	}
	static Slice<uint32_t> Detect(const uint32_t* ptr, const uint32_t* end=nullptr) noexcept {
		return MapT<Key,typename Unwrapper<Val>::Type>::Detect(ptr, end);
	}
	bool Serialize(Buffer* buf, const uint32_t* end=nullptr) const {
		Unit dummy;
		return Serialize(*buf, dummy, end) && Spill(*buf, dummy);
	}
	bool Serialize(Buffer& buf, Unit& unit, const uint32_t* end) const {
		std::vector<const std::pair<const KeyEX,ValEX>*> memo;
		memo.reserve(this->size());
		for (auto& p : core_) {
			memo.push_back(&p);
		}
		MapKeyReader<KeyEX,ValEX> reader(memo);
		std::vector<uint32_t> slot_to_input;
		auto index = PerfectHashObject::BuildWithOrder(reader, slot_to_input, true);
		if (!index) {
			return false;
		}
		std::vector<std::pair<Unit,Unit>> units(slot_to_input.size());
		auto last = buf.Size();
		for (size_t i = slot_to_input.size(); i-- > 0;) {
			auto& pair = *memo[slot_to_input[i]];
			if (!::protocache::Serialize(pair.second, end, buf, units[i].second)
				|| !::protocache::Serialize(pair.first, buf, units[i].first)) {
				return false;
			}
		}
		return ::protocache::SerializeMap(index.Data(), units, buf, last, unit);
	}

	size_t size() const noexcept { return core_.size(); }
	bool empty() const noexcept { return core_.empty(); }
	void clear() noexcept { core_.clear(); }
	void reserve(size_t n) { core_.reserve(n); }
	Iterator find(const KeyEX& key) { return core_.find(key); }
	ConstIterator find(const KeyEX& key) const { return core_.find(key); }
	Iterator begin() noexcept { return core_.begin(); }
	ConstIterator begin() const noexcept { return core_.begin(); }
	Iterator end() noexcept { return core_.end(); }
	ConstIterator end() const noexcept { return core_.end(); }
	Iterator erase(Iterator pos) { return core_.erase(pos); }
	bool erase(const KeyEX& key) { return core_.erase(key) != 0; }

	template< class... Args >
	std::pair<Iterator , bool> emplace(Args&&... args) {
		return core_.emplace(std::forward<Args>(args)...);
	}
};

static inline bool Copy(const Slice<uint32_t>& src, Buffer& buf, Unit& unit, bool fold=false) {
	if (fold && src.size() < 4) {
		unit.len = src.size();
		for (unsigned i = 0; i < unit.len; i++) {
			unit.data[i] = src[i];
		}
		return true;
	}
	auto last = buf.Size();
	buf.Put(src);
	unit = Segment(last, buf.Size());
	return true;
}

template <size_t N>
class MessageEX final : private Message {
private:
	std::bitset<N> _accessed;

	template <typename T>
	void ExtractField(unsigned id, const uint32_t* end, T& out) {
		out = FieldT<T>(Message::GetField(id, end)).Get(end);
	}

	template <typename T>
	void ExtractField(unsigned id, const uint32_t* end, std::unique_ptr<T>& out) {
		out = std::make_unique<T>();
		*out = FieldT<T>(Message::GetField(id, end)).Get(end);
	}

	void ExtractField(unsigned id, const uint32_t* end, std::string& out) {
		auto view = FieldT<Slice<char>>(Message::GetField(id, end)).Get(end);
		out.assign(view.data(), view.size());
	}

	static bool MarkNil(Unit& unit) {
		unit.len = 0;
		unit.seg.len = 0;
		return true;
	}

	static bool Fold(Buffer& buf, Unit& unit) {
		FoldField(buf, unit);
		return true;
	}

	template <typename T>
	bool CopyOrRebuild(unsigned id, const uint32_t* end, Buffer& buf, Unit& unit) const {
		FieldT<typename Unwrapper<T>::Type> field(Message::GetField(id, end));
		if (!field) {
			return MarkNil(unit);
		}

		auto view = field.Detect(end);
		if (!view.empty()) {
			return Copy(view, buf, unit, true);
		}

		// The field exists, but its full extent is unknown. Rebuild from known fields.
		return field.Get(end).Serialize(buf, unit, end) && Fold(buf, unit);
	}

public:
	MessageEX() = default;
	MessageEX(const uint32_t* ptr, const uint32_t* end) : Message(ptr, end) {}
	const uint32_t* CleanHead() const noexcept {
		if (_accessed.none()) {
			return ptr_;
		} else {
			return nullptr;
		}
	}
	using Message::HasField;

	template <typename T>
	T& GetField(unsigned id, const uint32_t* end, T& field) {
		if (!_accessed.test(id)) {
			_accessed.set(id);
			ExtractField(id, end, field);
		}
		return field;
	}

	bool SerializeField(unsigned id, const uint32_t* end, const std::string& field, Buffer& buf, Unit& unit) const {
		if (!_accessed.test(id)) {
			return Copy(DetectField<Slice<char>>(*this, id, end), buf, unit, true);
		} else if (field.empty()) {
			return MarkNil(unit);
		}
		return ::protocache::Serialize(field, buf, unit) && Fold(buf, unit);
	}

	template <typename T>
	bool SerializeField(unsigned id, const uint32_t* end, const T& field, Buffer& buf, Unit& unit) const {
		if constexpr (std::is_scalar_v<T>) {
			if (!_accessed.test(id)) {
				return Copy(DetectField<T>(*this, id, end), buf, unit, true);
			} else if (field == 0) {
				return MarkNil(unit);
			}
			return ::protocache::Serialize(field, buf, unit);	// scalar is always folded
		} else {
			bool ok = _accessed.test(id)
				? ::protocache::Serialize(field, end, buf, unit)
				: CopyOrRebuild<T>(id, end, buf, unit);
			if (!ok) return false;
		}
		// Dropping unknown fields can leave just the empty message header.
		if (unit.size() == 1) {
			if (unit.len == 0) {
				buf.Shrink(1);
			}
			return MarkNil(unit);
		}
		return Fold(buf, unit);
	}

	template <typename T>
	bool SerializeField(unsigned id, const uint32_t* end, const ArrayEX<T>& field, Buffer& buf, Unit& unit) const {
		if (!_accessed.test(id)) {
			return CopyOrRebuild<ArrayEX<T>>(id, end, buf, unit);
		} else if (field.empty()) {
			return MarkNil(unit);
		}
		return ::protocache::Serialize(field, end, buf, unit) && Fold(buf, unit);
	}

	template <typename K, typename V>
	bool SerializeField(unsigned id, const uint32_t* end, const MapEX<K,V>& field, Buffer& buf, Unit& unit) const {
		if (!_accessed.test(id)) {
			return CopyOrRebuild<MapEX<K,V>>(id, end, buf, unit);
		} else if (field.empty()) {
			return MarkNil(unit);
		}
		return ::protocache::Serialize(field, end, buf, unit) && Fold(buf, unit);
	}
};

} // protocache
#endif // PROTOCACHE_ACCESS_EX_H_
