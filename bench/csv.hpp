#pragma once
// Append-only CSV output. One run appends rows; the header is written only
// when the file is new, and a file whose header differs is refused, so two
// schemas never get mixed in one file.
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

#include <unistd.h>   // gethostname (macOS and Linux)

namespace csv {

// "results/x.csv" + "-interval" -> "results/x-interval.csv"
inline std::string with_suffix(const std::string& path, const std::string& suffix) {
  const std::string ext = ".csv";
  if (path.size() >= ext.size() && path.compare(path.size() - ext.size(), ext.size(), ext) == 0)
    return path.substr(0, path.size() - ext.size()) + suffix + ext;
  return path + suffix;
}

inline std::string timestamp_now() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
  localtime_r(&t, &tm);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
  return buf;
}

inline std::string hostname() {
  char buf[256] = {};
  if (gethostname(buf, sizeof(buf) - 1) != 0) return "unknown";
  return buf;
}

inline double load_avg_1m() {
  double l[1] = {-1};
  return getloadavg(l, 1) == 1 ? l[0] : -1;
}

// Builds one comma-separated row: Row r; r << "mutex" << 4 << 1.5; r.str()
class Row {
 public:
  Row() { os_.precision(6); }
  template <typename T>
  Row& operator<<(const T& v) {
    if (!first_) os_ << ',';
    first_ = false;
    os_ << v;
    return *this;
  }
  std::string str() const { return os_.str(); }

 private:
  std::ostringstream os_;
  bool first_ = true;
};

inline void append(const std::string& path, const std::string& header, const std::string& row) {
  namespace fs = std::filesystem;
  const fs::path p(path);
  if (p.has_parent_path()) fs::create_directories(p.parent_path());
  bool is_new = true;
  if (fs::exists(p) && fs::file_size(p) > 0) {
    std::ifstream in(path);
    std::string first;
    std::getline(in, first);
    if (first != header)
      throw std::runtime_error(path + " has a different header; write to a new file");
    is_new = false;
  }
  std::ofstream out(path, std::ios::app);
  if (!out) throw std::runtime_error("cannot open " + path);
  if (is_new) out << header << '\n';
  out << row << '\n';
}

}  // namespace csv