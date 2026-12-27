// A small JSON reader. JsonReader walks a document as it comes in, so the servers' catalog never has
// to be in memory whole; Json is a value of it that does.
#ifndef OTPV_JSON_H
#define OTPV_JSON_H

#include <functional>
#include <string>
#include <utility>
#include <vector>

struct Json {
  enum Type { NONE, BOOL, NUMBER, STRING, ARRAY, OBJECT } type = NONE;
  bool whole = false;  // a NUMBER written without a point or an exponent
  double number = 0;  // 0 or 1 for a BOOL
  std::string text;
  std::vector<Json> items;
  std::vector<std::pair<std::string, Json>> fields;

  const Json& operator[](const char* key) const;  // NONE when there is none
  bool is_number() const { return type == NUMBER; }
  // A string, or a number written as one.
  std::string str() const;
};

class JsonReader {
 public:
  // Fills a buffer with what comes next, returning how much; 0 at the end.
  using Source = std::function<int(char*, int)>;
  explicit JsonReader(Source source) : source_(std::move(source)) {}

  // Each returns false once the document is broken, and so does everything after it.
  bool object(const std::function<bool(const std::string& key)>& field);  // `field` reads or skips the value
  bool array(const std::function<bool()>& item);
  bool value(Json* out, int depth = 0);  // NULL skips it
  bool scalar(Json* out);  // the same, but of an array or an object it keeps no more than that it is one
  Json::Type type();       // of the value that comes next, which is not taken; NONE for null and what is none
  bool failed() const { return failed_; }

 private:
  int peek();
  int next();
  int token();  // the next character that is no space, not taken
  bool fail() { failed_ = true; return false; }
  bool string(std::string* out);
  bool word(const char* rest);

  Source source_;
  char buffer_[16384];
  int at_ = 0, size_ = 0;
  bool failed_ = false;
};

JsonReader::Source json_source(const std::string& text);  // which has to stay
bool json_parse(const std::string& text, Json* out);
std::string json_quote(const std::string& text);
std::string json_text(const Json& value);

#endif  // OTPV_JSON_H
