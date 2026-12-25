// The parts of a glTF 2.0 binary that the Don's models use (Glb.cs): its JSON, and accessors as floats or ints. The
// file comes from the site and is trusted in nothing: whatever it names is looked for within it, or the read fails.
#ifndef OTPV_GLB_H
#define OTPV_GLB_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "json.h"

class Glb {
 public:
  // The bytes stay the caller's, and must stay. False when they are no glb with a JSON chunk of a sensible size.
  bool parse(const uint8_t* data, size_t size);
  const Json& operator[](const char* name) const { return json_[name]; }
  // A top-level array's item; NONE when there is none.
  const Json& item(const char* array, const Json& index) const;
  // An accessor of at most `most` elements; `width` is how many numbers one has. Normalized integers come out in 0..1
  // (or -1..1) as floats, as they are as ints. A float that is no number fails.
  bool floats(const Json& accessor, int most, std::vector<float>* out, int* width) const;
  bool ints(const Json& accessor, int most, std::vector<int>* out, int* width) const;
  // The file that an image is; false when it has none here.
  bool image(int index, const uint8_t** at, size_t* size) const;

 private:
  struct Layout { const uint8_t* at; size_t stride; int count, width, type, size; bool normalized; };
  bool layout(const Json& accessor, int most, Layout* out) const;
  Json json_;
  const uint8_t* bin_ = nullptr;  // up to the file's end
  size_t bin_size_ = 0;
};

// A whole number of 0..most, or -1.
int glb_index(const Json& value, int most);

#endif  // OTPV_GLB_H
