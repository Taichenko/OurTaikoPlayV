// Fractions of any size, as TJAParser's TjaFraction: what a long note scores by is measured in them, and two games
// have to come to the same ones to the last digit. For a chart's few hundred sums, not for speed.
#ifndef OT_FRACTION_HPP
#define OT_FRACTION_HPP

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace ot {
namespace tja {

class Whole {  // 0 and up, 32 bits a place, the lowest first
 public:
  Whole(uint64_t v = 0) {
    for (; v; v >>= 32) d_.push_back((uint32_t)v);
  }
  bool zero() const { return d_.empty(); }
  bool small() const { return d_.size() <= 2; }
  uint64_t low() const { return (d_.size() > 1 ? (uint64_t)d_[1] << 32 : 0) | (d_.empty() ? 0 : d_[0]); }

  static int compare(const Whole& a, const Whole& b) {
    if (a.d_.size() != b.d_.size()) return a.d_.size() < b.d_.size() ? -1 : 1;
    for (std::size_t i = a.d_.size(); i-- > 0;)
      if (a.d_[i] != b.d_[i]) return a.d_[i] < b.d_[i] ? -1 : 1;
    return 0;
  }
  friend Whole operator+(const Whole& a, const Whole& b) {
    Whole out;
    uint64_t carry = 0;
    for (std::size_t i = 0; i < std::max(a.d_.size(), b.d_.size()) || carry; ++i, carry >>= 32) {
      carry += (uint64_t)a.at(i) + b.at(i);
      out.d_.push_back((uint32_t)carry);
    }
    return out;
  }
  friend Whole operator-(const Whole& a, const Whole& b) {  // of a not less than b
    Whole out;
    int64_t left = 0;
    for (std::size_t i = 0; i < a.d_.size(); ++i, left >>= 32) {
      left += (int64_t)a.d_[i] - b.at(i);
      out.d_.push_back((uint32_t)left);
    }
    return out.cut();
  }
  friend Whole operator*(const Whole& a, const Whole& b) {
    Whole out;
    out.d_.assign(a.d_.size() + b.d_.size(), 0);
    for (std::size_t i = 0; i < a.d_.size(); ++i) {
      uint64_t carry = 0;
      for (std::size_t k = 0; k < b.d_.size() || carry; ++k, carry >>= 32) {
        carry += (uint64_t)a.d_[i] * b.at(k) + out.d_[i + k];
        out.d_[i + k] = (uint32_t)carry;
      }
    }
    return out.cut();
  }
  static Whole divide(const Whole& a, const Whole& b, Whole* rest) {  // b is not 0
    if (a.small() && b.small()) {
      *rest = Whole(a.low() % b.low());
      return Whole(a.low() / b.low());
    }
    Whole out, r;
    out.d_.assign(a.d_.size(), 0);
    for (std::size_t i = a.d_.size(); i-- > 0;)
      for (int bit = 31; bit >= 0; --bit) {
        uint32_t carry = a.d_[i] >> bit & 1;
        for (uint32_t& place : r.d_) {
          const uint32_t top = place >> 31;
          place = place << 1 | carry;
          carry = top;
        }
        if (carry) r.d_.push_back(carry);
        if (compare(r, b) < 0) continue;
        r = r - b;
        out.d_[i] |= 1u << bit;
      }
    *rest = r;
    return out.cut();
  }
  static Whole common(Whole a, Whole b) {
    while (!b.zero()) {
      Whole rest;
      divide(a, b, &rest);
      a = b;
      b = rest;
    }
    return a;
  }
  static Whole power_of_ten(int n) {
    Whole out(1);
    for (; n >= 9; n -= 9) out = out * Whole(1000000000);
    for (; n > 0; --n) out = out * Whole(10);
    return out;
  }
  std::string text() const {
    if (zero()) return "0";
    std::string out;
    for (Whole left = *this, rest; !left.zero();) {
      left = divide(left, Whole(1000000000), &rest);
      uint64_t v = rest.low();
      for (int i = 0; i < 9 && (v || !left.zero()); ++i, v /= 10) out.push_back((char)('0' + v % 10));
    }
    std::reverse(out.begin(), out.end());
    return out;
  }

 private:
  uint32_t at(std::size_t i) const { return i < d_.size() ? d_[i] : 0; }
  Whole& cut() {
    while (!d_.empty() && !d_.back()) d_.pop_back();
    return *this;
  }
  std::vector<uint32_t> d_;
};

class Fraction {  // in its lowest terms
 public:
  Fraction(uint64_t whole = 0) : over_(whole), under_(1) {}
  Fraction(const Whole& over, const Whole& under, bool negative = false) {  // `under` is not 0
    Whole rest;
    const Whole by = Whole::common(over, under);
    over_ = Whole::divide(over, by, &rest);
    under_ = Whole::divide(under, by, &rest);
    negative_ = negative && !over_.zero();
  }
  bool zero() const { return over_.zero(); }
  bool negative() const { return negative_; }
  bool whole() const { return Whole::compare(under_, Whole(1)) == 0; }

  friend Fraction operator+(const Fraction& a, const Fraction& b) {
    const Whole x = a.over_ * b.under_, y = b.over_ * a.under_, under = a.under_ * b.under_;
    if (a.negative_ == b.negative_) return Fraction(x + y, under, a.negative_);
    return Whole::compare(x, y) >= 0 ? Fraction(x - y, under, a.negative_) : Fraction(y - x, under, b.negative_);
  }
  friend Fraction operator-(const Fraction& a, Fraction b) {
    b.negative_ = !b.negative_ && !b.over_.zero();
    return a + b;
  }
  friend Fraction operator*(const Fraction& a, const Fraction& b) {
    return Fraction(a.over_ * b.over_, a.under_ * b.under_, a.negative_ != b.negative_);
  }
  friend Fraction operator/(const Fraction& a, const Fraction& b) {  // b is not 0
    return Fraction(a.over_ * b.under_, a.under_ * b.over_, a.negative_ != b.negative_);
  }
  friend bool operator<(const Fraction& a, const Fraction& b) { return (a - b).negative_; }
  Fraction floor() const {  // of one not negative
    Whole rest;
    return Fraction(Whole::divide(over_, under_, &rest), Whole(1));
  }
  std::string text() const { return (negative_ ? "-" : "") + over_.text() + "/" + under_.text(); }

  // TjaFraction.TryParse of a number as TjaNumber.Normalized leaves it: exactly, but to forty decimals (halves away
  // from zero). false where it is none, or has over 400 digits.
  static bool read(const std::string& s, Fraction* out) {
    std::size_t i = 0;
    const bool negative = i < s.size() && s[i] == '-';
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
    Whole digits;
    int64_t scale = 0;
    int seen = 0;
    bool point = false;
    for (; i < s.size() && ((s[i] >= '0' && s[i] <= '9') || (s[i] == '.' && !point)); ++i) {
      if (s[i] == '.') { point = true; continue; }
      digits = digits * Whole(10) + Whole((uint64_t)(s[i] - '0'));
      scale += point;
      ++seen;
    }
    if (!seen) return false;
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
      const bool down = ++i < s.size() && s[i] == '-';
      if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
      if (i == s.size()) return false;
      int64_t power = 0;
      for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) power = std::min<int64_t>(power * 10 + (s[i] - '0'), 1 << 30);
      scale += down ? power : -power;
    }
    if (i != s.size()) return false;
    *out = Fraction();
    if (digits.zero()) return true;
    if (scale < -400) return false;
    if (scale < 0) return *out = Fraction(digits * Whole::power_of_ten((int)-scale), Whole(1), negative), true;
    if (scale > 40) {
      if (scale - 40 > seen + 2) return true;
      const Whole unit = Whole::power_of_ten((int)scale - 40);
      Whole rest;
      digits = Whole::divide(digits * Whole(2) + unit, unit * Whole(2), &rest);
      scale = 40;
    }
    *out = Fraction(digits, Whole::power_of_ten((int)scale), negative);
    return true;
  }

 private:
  Whole over_, under_;
  bool negative_ = false;
};

}  // namespace tja
}  // namespace ot

#endif  // OT_FRACTION_HPP
