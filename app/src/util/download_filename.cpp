#include "download_filename.h"

namespace orion {

std::string
insert_suffix_into_filename(std::string filename, std::string suffix)
{
    size_t first_dot_pos = filename.find('.', 1);
    if(first_dot_pos == std::string::npos)
    {
        return filename + suffix;
    }
    else
    {
        return filename.substr(0, first_dot_pos) + suffix + filename.substr(first_dot_pos);
    }
}

} // namespace orion
