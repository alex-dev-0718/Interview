// Json.h : tiny read-only JSON DOM used to parse GitHub API responses.
#pragma once

#include <string>
#include <vector>
#include <utility>

namespace json {

enum class Type { Null, Bool, Number, String, Array, Object };

class Value
{
public:
	Type type = Type::Null;
	bool boolean = false;
	double number = 0.0;
	std::string text;
	std::vector<Value> items;
	std::vector<std::pair<std::string, Value>> members;

	const Value* Get(const char* key) const;
	std::string GetString(const char* key, const std::string& fallback = std::string()) const;
	double GetNumber(const char* key, double fallback = 0.0) const;
	bool GetBool(const char* key, bool fallback = false) const;
	size_t Size() const { return type == Type::Array ? items.size() : members.size(); }
	const Value& At(size_t index) const { return items[index]; }
};

bool Parse(const std::string& text, Value& out, std::string* error = nullptr);

} // namespace json
