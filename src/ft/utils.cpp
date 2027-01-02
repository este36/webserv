#include "ft/utils.hpp"
#include "ft/StringBuilder.hpp"

#include <algorithm>

namespace ft
{

int hex_to_val(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

std::string to_lower(const std::string& str)
{
	std::string s = str;
	std::transform(s.begin(), s.end(), s.begin(), static_cast<int(*)(int)>(std::tolower));
	return s;
}

std::string append_path(ft::string_view start, ft::string_view rest)
{
	if (!start.empty() && *(start.end() - 1) == '/')
		start.remove_suffix(1);
	if (!rest.empty() && rest[0] == '/')
		rest.remove_prefix(1);

	ft::StringBuilder res;
	res << start << '/' << rest;

	return res.str();
}

std::string get_file_extension(const std::string& path)
{
	if (path.empty() || path[path.size() - 1] == '/')
		return "";

	const std::size_t dot = path.rfind('.');
	if (dot == std::string::npos)
		return "";

	const std::string extension = path.substr(dot);

	std::size_t i = 1;
	while (i < extension.size())
	{
		if (!std::isalnum(static_cast<unsigned char>(extension[i])))
			return "";
		++i;
	}

	return extension;
}



}
