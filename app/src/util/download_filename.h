#pragma once

#include <string>

namespace orion {

// Inserts suffix before the first dot, ignoring a dot in position 0 (a hidden file, not an
// extension): ("a.tar.gz", "(1)") -> "a(1).tar.gz".
std::string insert_suffix_into_filename(std::string filename, std::string suffix);

} // namespace orion
