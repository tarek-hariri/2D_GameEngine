#pragma once

#include <cstdlib>
#include <map>
#include <string>
#include <vector>

// A small JSON reader: enough for Pokemon Showdown's |request| messages and Tiled maps.
// Missing keys / out-of-range indexes give a null value instead of throwing, so lookups can be chained:
//   json["side"]["pokemon"].at(0)["condition"].asString()
class Json {
public:
	enum class Type { Null, Bool, Number, String, Array, Object };

	// Returns a null value if the text isn't valid JSON.
	static Json Parse(const std::string& text) {
		size_t pos = 0;
		Json value;
		if (!ParseValue(text, pos, value)) return Json();
		SkipSpace(text, pos);
		return pos == text.size() ? value : Json();
	}

	Type type() const { return t; }
	bool isNull() const { return t == Type::Null; }
	bool isString() const { return t == Type::String; }

	bool asBool(bool fallback = false) const { return t == Type::Bool ? b : fallback; }
	double asNumber(double fallback = 0) const { return t == Type::Number ? n : fallback; }
	int asInt(int fallback = 0) const { return t == Type::Number ? static_cast<int>(n) : fallback; }
	const std::string& asString() const { static const std::string empty; return t == Type::String ? s : empty; }

	// JavaScript-style truthiness (Showdown's "disabled" can be true or a string).
	bool truthy() const {
		switch (t) {
		case Type::Bool: return b;
		case Type::Number: return n != 0;
		case Type::String: return !s.empty();
		case Type::Array: case Type::Object: return true;
		default: return false;
		}
	}

	size_t size() const { return t == Type::Array ? arr.size() : t == Type::Object ? obj.size() : 0; }
	const Json& at(size_t i) const { return t == Type::Array && i < arr.size() ? arr[i] : Null(); }
	const std::vector<Json>& items() const { static const std::vector<Json> none; return t == Type::Array ? arr : none; }
	bool has(const std::string& key) const { return t == Type::Object && obj.count(key) > 0; }
	const Json& operator[](const std::string& key) const {
		if (t != Type::Object) return Null();
		auto it = obj.find(key);
		return it == obj.end() ? Null() : it->second;
	}

private:
	Type t = Type::Null;
	bool b = false;
	double n = 0;
	std::string s;
	std::vector<Json> arr;
	std::map<std::string, Json> obj;

	static const Json& Null() { static const Json null; return null; }

	static void SkipSpace(const std::string& x, size_t& p) {
		while (p < x.size() && (x[p] == ' ' || x[p] == '\t' || x[p] == '\n' || x[p] == '\r')) p++;
	}

	static void AppendUtf8(std::string& out, unsigned cp) {
		if (cp < 0x80) out += char(cp);
		else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
		else if (cp < 0x10000) { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
		else { out += char(0xF0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 0x3F)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
	}

	static bool ParseHex4(const std::string& x, size_t p, unsigned& out) {
		if (p + 4 > x.size()) return false;
		out = 0;
		for (size_t i = p; i < p + 4; i++) {
			const char c = x[i];
			out <<= 4;
			if (c >= '0' && c <= '9') out |= c - '0';
			else if (c >= 'a' && c <= 'f') out |= c - 'a' + 10;
			else if (c >= 'A' && c <= 'F') out |= c - 'A' + 10;
			else return false;
		}
		return true;
	}

	static bool ParseString(const std::string& x, size_t& p, std::string& out) {
		if (x[p] != '"') return false;
		p++;
		while (p < x.size()) {
			const char c = x[p++];
			if (c == '"') return true;
			if (c != '\\') { out += c; continue; }
			if (p >= x.size()) return false;
			const char e = x[p++];
			switch (e) {
			case '"': out += '"'; break;
			case '\\': out += '\\'; break;
			case '/': out += '/'; break;
			case 'b': out += '\b'; break;
			case 'f': out += '\f'; break;
			case 'n': out += '\n'; break;
			case 'r': out += '\r'; break;
			case 't': out += '\t'; break;
			case 'u': {
				unsigned cp;
				if (!ParseHex4(x, p, cp)) return false;
				p += 4;
				if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= x.size() && x[p] == '\\' && x[p + 1] == 'u') {
					unsigned low;
					if (ParseHex4(x, p + 2, low) && low >= 0xDC00 && low <= 0xDFFF) {
						cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
						p += 6;
					}
				}
				AppendUtf8(out, cp);
				break;
			}
			default: return false;
			}
		}
		return false;
	}

	static bool ParseValue(const std::string& x, size_t& p, Json& out) {
		SkipSpace(x, p);
		if (p >= x.size()) return false;
		const char c = x[p];
		if (c == '{') {
			out.t = Type::Object;
			p++;
			SkipSpace(x, p);
			if (p < x.size() && x[p] == '}') { p++; return true; }
			while (p < x.size()) {
				SkipSpace(x, p);
				std::string key;
				if (p >= x.size() || !ParseString(x, p, key)) return false;
				SkipSpace(x, p);
				if (p >= x.size() || x[p++] != ':') return false;
				Json value;
				if (!ParseValue(x, p, value)) return false;
				out.obj[key] = std::move(value);
				SkipSpace(x, p);
				if (p >= x.size()) return false;
				if (x[p] == ',') { p++; continue; }
				if (x[p] == '}') { p++; return true; }
				return false;
			}
			return false;
		}
		if (c == '[') {
			out.t = Type::Array;
			p++;
			SkipSpace(x, p);
			if (p < x.size() && x[p] == ']') { p++; return true; }
			while (p < x.size()) {
				Json value;
				if (!ParseValue(x, p, value)) return false;
				out.arr.push_back(std::move(value));
				SkipSpace(x, p);
				if (p >= x.size()) return false;
				if (x[p] == ',') { p++; continue; }
				if (x[p] == ']') { p++; return true; }
				return false;
			}
			return false;
		}
		if (c == '"') { out.t = Type::String; return ParseString(x, p, out.s); }
		if (x.compare(p, 4, "true") == 0) { out.t = Type::Bool; out.b = true; p += 4; return true; }
		if (x.compare(p, 5, "false") == 0) { out.t = Type::Bool; out.b = false; p += 5; return true; }
		if (x.compare(p, 4, "null") == 0) { out.t = Type::Null; p += 4; return true; }
		if (c == '-' || (c >= '0' && c <= '9')) {
			const char* start = x.c_str() + p;
			char* end = nullptr;
			out.n = std::strtod(start, &end);
			if (end == start) return false;
			out.t = Type::Number;
			p += end - start;
			return true;
		}
		return false;
	}
};
