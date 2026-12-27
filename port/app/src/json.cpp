#include "json.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define MAX_DEPTH 32

const Json& Json::operator[](const char* key) const {
  static const Json none;
  for (const auto& field : fields)
    if (field.first == key) return field.second;
  return none;
}

std::string Json::str() const {
  if (type != NUMBER) return text;
  char out[32];
  snprintf(out, sizeof out, "%.0f", number);
  return out;
}

int JsonReader::peek() {
  if (at_ == size_) {
    at_ = 0;
    size_ = source_(buffer_, (int)sizeof buffer_);
    if (size_ <= 0) { size_ = 0; return -1; }
  }
  return (unsigned char)buffer_[at_];
}

int JsonReader::next() {
  const int c = peek();
  if (c >= 0) ++at_;
  return c;
}

int JsonReader::token() {
  int c;
  while ((c = peek()) == ' ' || c == '\n' || c == '\r' || c == '\t') ++at_;
  return c;
}

bool JsonReader::word(const char* rest) {
  for (; *rest; ++rest)
    if (next() != *rest) return fail();
  return true;
}

bool JsonReader::string(std::string* out) {
  if (token() != '"') return fail();
  ++at_;
  unsigned high = 0;
  for (;;) {
    int c = next();
    if (c < 0x20) return fail();
    if (c == '"') return true;
    if (c != '\\') {
      if (out) out->push_back((char)c);
      continue;
    }
    c = next();
    if (c != 'u') {
      static const char FROM[] = "\"\\/bfnrt", TO[] = "\"\\/\b\f\n\r\t";
      const char* at = c > 0 ? strchr(FROM, c) : nullptr;
      if (!at) return fail();
      if (out) out->push_back(TO[at - FROM]);
      continue;
    }
    unsigned u = 0;
    for (int i = 0; i < 4; ++i) {
      c = next();
      const int digit = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
      if (digit < 0) return fail();
      u = u * 16 + (unsigned)digit;
    }
    if (u >= 0xD800 && u < 0xDC00) { high = u; continue; }
    if (u >= 0xDC00 && u < 0xE000) {
      if (!high) continue;
      u = 0x10000 + ((high - 0xD800) << 10) + (u - 0xDC00);
    }
    high = 0;
    if (!out) continue;
    if (u < 0x80) out->push_back((char)u);
    else if (u < 0x800) { out->push_back((char)(0xC0 | (u >> 6))); out->push_back((char)(0x80 | (u & 63))); }
    else if (u < 0x10000) {
      out->push_back((char)(0xE0 | (u >> 12)));
      out->push_back((char)(0x80 | ((u >> 6) & 63)));
      out->push_back((char)(0x80 | (u & 63)));
    } else {
      out->push_back((char)(0xF0 | (u >> 18)));
      out->push_back((char)(0x80 | ((u >> 12) & 63)));
      out->push_back((char)(0x80 | ((u >> 6) & 63)));
      out->push_back((char)(0x80 | (u & 63)));
    }
  }
}

bool JsonReader::object(const std::function<bool(const std::string&)>& field) {
  if (failed_ || token() != '{') return fail();
  ++at_;
  if (token() == '}') { ++at_; return true; }
  for (;;) {
    std::string key;
    if (!string(&key) || token() != ':') return fail();
    ++at_;
    if (!field(key) || failed_) return fail();
    const int c = token();
    ++at_;
    if (c == '}') return true;
    if (c != ',') return fail();
  }
}

bool JsonReader::array(const std::function<bool()>& item) {
  if (failed_ || token() != '[') return fail();
  ++at_;
  if (token() == ']') { ++at_; return true; }
  for (;;) {
    if (!item() || failed_) return fail();
    const int c = token();
    ++at_;
    if (c == ']') return true;
    if (c != ',') return fail();
  }
}

bool JsonReader::value(Json* out, int depth) {
  if (failed_ || depth > MAX_DEPTH) return fail();
  const int c = token();
  if (c == '{') {
    if (out) out->type = Json::OBJECT;
    return object([&](const std::string& key) {
      if (!out) return value(nullptr, depth + 1);
      out->fields.emplace_back(key, Json());
      return value(&out->fields.back().second, depth + 1);
    });
  }
  if (c == '[') {
    if (out) out->type = Json::ARRAY;
    return array([&] {
      if (!out) return value(nullptr, depth + 1);
      out->items.emplace_back();
      return value(&out->items.back(), depth + 1);
    });
  }
  if (c == '"') {
    if (out) out->type = Json::STRING;
    return string(out ? &out->text : nullptr);
  }
  if (c == 't' || c == 'f') {
    if (out) { out->type = Json::BOOL; out->number = c == 't'; }
    return word(c == 't' ? "true" : "false");
  }
  if (c == 'n') return word("null");
  char number[48];
  int n = 0;
  for (int d; (d = peek()) >= 0 && strchr("+-.0123456789eE", d) && d; ++at_)
    if (n < (int)sizeof number - 1) number[n++] = (char)d;
  number[n] = 0;
  char* end;
  const double v = strtod(number, &end);
  if (!n || *end) return fail();
  if (out) { out->type = Json::NUMBER; out->number = v; out->whole = !strpbrk(number, ".eE"); }
  return true;
}

Json::Type JsonReader::type() {
  switch (const int c = failed_ ? -1 : token()) {
    case '{': return Json::OBJECT;
    case '[': return Json::ARRAY;
    case '"': return Json::STRING;
    case 't': case 'f': return Json::BOOL;
    default: return c == '-' || (c >= '0' && c <= '9') ? Json::NUMBER : Json::NONE;
  }
}

bool JsonReader::scalar(Json* out) {
  const Json::Type kind = type();
  if (out) *out = Json();
  if (kind != Json::ARRAY && kind != Json::OBJECT) return value(out);
  if (out) out->type = kind;
  return value(nullptr);
}

JsonReader::Source json_source(const std::string& text) {
  size_t at = 0;
  return [&text, at](char* buffer, int size) mutable {
    const size_t n = std::min((size_t)size, text.size() - at);
    memcpy(buffer, text.data() + at, n);
    at += n;
    return (int)n;
  };
}

bool json_parse(const std::string& text, Json* out) {
  JsonReader reader(json_source(text));
  *out = Json();
  return reader.value(out);
}

std::string json_quote(const std::string& text) {
  std::string out = "\"";
  for (char c : text) {
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if ((unsigned char)c < 0x20) { char u[8]; snprintf(u, sizeof u, "\\u%04x", c); out += u; }
    else out += c;
  }
  return out + "\"";
}

std::string json_text(const Json& v) {
  switch (v.type) {
    case Json::BOOL: return v.number != 0 ? "true" : "false";
    case Json::NUMBER: {
      char number[40];
      snprintf(number, sizeof number, "%.17g", v.number);
      return number;
    }
    case Json::STRING: return json_quote(v.text);
    case Json::ARRAY: {
      std::string out = "[";
      for (size_t i = 0; i < v.items.size(); ++i) out += (i ? "," : "") + json_text(v.items[i]);
      return out + "]";
    }
    case Json::OBJECT: {
      std::string out = "{";
      for (size_t i = 0; i < v.fields.size(); ++i) out += (i ? "," : "") + json_quote(v.fields[i].first) + ":" + json_text(v.fields[i].second);
      return out + "}";
    }
    default: return "null";
  }
}
