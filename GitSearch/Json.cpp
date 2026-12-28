#include "pch.h"
#include "Json.h"

namespace json {

const Value* Value::Get(const char* key) const
{
	if (type != Type::Object)
		return nullptr;
	for (const auto& kv : members)
		if (kv.first == key)
			return &kv.second;
	return nullptr;
}

std::string Value::GetString(const char* key, const std::string& fallback) const
{
	const Value* v = Get(key);
	if (!v || v->type != Type::String)
		return fallback;
	return v->text;
}

double Value::GetNumber(const char* key, double fallback) const
{
	const Value* v = Get(key);
	if (!v || v->type != Type::Number)
		return fallback;
	return v->number;
}

bool Value::GetBool(const char* key, bool fallback) const
{
	const Value* v = Get(key);
	if (!v || v->type != Type::Bool)
		return fallback;
	return v->boolean;
}

namespace {

class Parser
{
public:
	Parser(const std::string& s) : m_s(s) {}

	bool Run(Value& out, std::string* error)
	{
		SkipWs();
		if (!ParseValue(out, 0))
		{
			if (error)
				*error = m_error.empty() ? "invalid JSON" : m_error;
			return false;
		}
		SkipWs();
		if (m_pos != m_s.size())
		{
			if (error)
				*error = "trailing characters";
			return false;
		}
		return true;
	}

private:
	const std::string& m_s;
	size_t m_pos = 0;
	std::string m_error;

	bool Fail(const char* msg)
	{
		if (m_error.empty())
			m_error = msg;
		return false;
	}

	void SkipWs()
	{
		while (m_pos < m_s.size())
		{
			char c = m_s[m_pos];
			if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
				++m_pos;
			else
				break;
		}
	}

	bool Literal(const char* lit)
	{
		size_t n = ::strlen(lit);
		if (m_s.compare(m_pos, n, lit) != 0)
			return Fail("bad literal");
		m_pos += n;
		return true;
	}

	bool ParseValue(Value& out, int depth)
	{
		if (depth > 64)
			return Fail("too deep");
		if (m_pos >= m_s.size())
			return Fail("unexpected end");

		char c = m_s[m_pos];
		switch (c)
		{
		case '{': return ParseObject(out, depth);
		case '[': return ParseArray(out, depth);
		case '"':
			out.type = Type::String;
			return ParseString(out.text);
		case 't':
			out.type = Type::Bool;
			out.boolean = true;
			return Literal("true");
		case 'f':
			out.type = Type::Bool;
			out.boolean = false;
			return Literal("false");
		case 'n':
			out.type = Type::Null;
			return Literal("null");
		default:
			if (c == '-' || (c >= '0' && c <= '9'))
				return ParseNumber(out);
			return Fail("unexpected character");
		}
	}

	bool ParseNumber(Value& out)
	{
		size_t start = m_pos;
		if (m_pos < m_s.size() && m_s[m_pos] == '-')
			++m_pos;
		while (m_pos < m_s.size() && ((m_s[m_pos] >= '0' && m_s[m_pos] <= '9') || m_s[m_pos] == '.' ||
									  m_s[m_pos] == 'e' || m_s[m_pos] == 'E' || m_s[m_pos] == '+' || m_s[m_pos] == '-'))
			++m_pos;
		if (start == m_pos)
			return Fail("bad number");
		out.type = Type::Number;
		out.number = ::strtod(m_s.substr(start, m_pos - start).c_str(), nullptr);
		return true;
	}

	static void AppendUtf8(std::string& out, unsigned int cp)
	{
		if (cp < 0x80)
		{
			out += (char)cp;
		}
		else if (cp < 0x800)
		{
			out += (char)(0xC0 | (cp >> 6));
			out += (char)(0x80 | (cp & 0x3F));
		}
		else if (cp < 0x10000)
		{
			out += (char)(0xE0 | (cp >> 12));
			out += (char)(0x80 | ((cp >> 6) & 0x3F));
			out += (char)(0x80 | (cp & 0x3F));
		}
		else
		{
			out += (char)(0xF0 | (cp >> 18));
			out += (char)(0x80 | ((cp >> 12) & 0x3F));
			out += (char)(0x80 | ((cp >> 6) & 0x3F));
			out += (char)(0x80 | (cp & 0x3F));
		}
	}

	bool ParseHex4(unsigned int& value)
	{
		if (m_pos + 4 > m_s.size())
			return Fail("bad escape");
		value = 0;
		for (int i = 0; i < 4; ++i)
		{
			char c = m_s[m_pos++];
			value <<= 4;
			if (c >= '0' && c <= '9')
				value |= (unsigned int)(c - '0');
			else if (c >= 'a' && c <= 'f')
				value |= (unsigned int)(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F')
				value |= (unsigned int)(c - 'A' + 10);
			else
				return Fail("bad hex");
		}
		return true;
	}

	bool ParseString(std::string& out)
	{
		if (m_pos >= m_s.size() || m_s[m_pos] != '"')
			return Fail("expected string");
		++m_pos;
		out.clear();
		while (m_pos < m_s.size())
		{
			char c = m_s[m_pos++];
			if (c == '"')
				return true;
			if (c != '\\')
			{
				out += c;
				continue;
			}
			if (m_pos >= m_s.size())
				return Fail("bad escape");
			char e = m_s[m_pos++];
			switch (e)
			{
			case '"':  out += '"'; break;
			case '\\': out += '\\'; break;
			case '/':  out += '/'; break;
			case 'b':  out += '\b'; break;
			case 'f':  out += '\f'; break;
			case 'n':  out += '\n'; break;
			case 'r':  out += '\r'; break;
			case 't':  out += '\t'; break;
			case 'u':
			{
				unsigned int cp = 0;
				if (!ParseHex4(cp))
					return false;
				if (cp >= 0xD800 && cp <= 0xDBFF && m_pos + 6 <= m_s.size() &&
					m_s[m_pos] == '\\' && m_s[m_pos + 1] == 'u')
				{
					m_pos += 2;
					unsigned int low = 0;
					if (!ParseHex4(low))
						return false;
					cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
				}
				AppendUtf8(out, cp);
				break;
			}
			default:
				return Fail("bad escape");
			}
		}
		return Fail("unterminated string");
	}

	bool ParseArray(Value& out, int depth)
	{
		out.type = Type::Array;
		++m_pos;
		SkipWs();
		if (m_pos < m_s.size() && m_s[m_pos] == ']')
		{
			++m_pos;
			return true;
		}
		for (;;)
		{
			SkipWs();
			Value item;
			if (!ParseValue(item, depth + 1))
				return false;
			out.items.push_back(std::move(item));
			SkipWs();
			if (m_pos >= m_s.size())
				return Fail("unterminated array");
			if (m_s[m_pos] == ',')
			{
				++m_pos;
				continue;
			}
			if (m_s[m_pos] == ']')
			{
				++m_pos;
				return true;
			}
			return Fail("expected , or ]");
		}
	}

	bool ParseObject(Value& out, int depth)
	{
		out.type = Type::Object;
		++m_pos;
		SkipWs();
		if (m_pos < m_s.size() && m_s[m_pos] == '}')
		{
			++m_pos;
			return true;
		}
		for (;;)
		{
			SkipWs();
			std::string key;
			if (!ParseString(key))
				return false;
			SkipWs();
			if (m_pos >= m_s.size() || m_s[m_pos] != ':')
				return Fail("expected :");
			++m_pos;
			SkipWs();
			Value item;
			if (!ParseValue(item, depth + 1))
				return false;
			out.members.emplace_back(std::move(key), std::move(item));
			SkipWs();
			if (m_pos >= m_s.size())
				return Fail("unterminated object");
			if (m_s[m_pos] == ',')
			{
				++m_pos;
				continue;
			}
			if (m_s[m_pos] == '}')
			{
				++m_pos;
				return true;
			}
			return Fail("expected , or }");
		}
	}
};

} // namespace

bool Parse(const std::string& text, Value& out, std::string* error)
{
	Parser p(text);
	return p.Run(out, error);
}

} // namespace json
