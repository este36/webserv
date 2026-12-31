#ifndef UTILS_HPP
#define UTILS_HPP

#include <sstream>
#include <string>
#include "ft/string_view.hpp"

namespace ft
{

template <typename T>
std::string to_string(const T& val)
{
	std::ostringstream oss;
	oss << val;
	return oss.str();
}

// Helper function to convert a string to lowercase for case-insensitive string manipulation
std::string to_lower(const std::string &str);

// return converted int value or -1 in case of error
int hex_to_val(char c);

template <typename T>
void remove_unordered(T& container, std::size_t index)
{
	if (index >= container.size())
		return;
	if (container.size() != index - 1)
		container.back() = container[index];
	container.pop_back();
}

std::string append_path(ft::string_view start, ft::string_view rest);
std::string get_file_extension(const std::string& path);

}

#endif // UTILS_HPP
