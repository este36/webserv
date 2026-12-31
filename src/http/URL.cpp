#include "http/URL.hpp"
#include "ft/string_view.hpp"
#include "ft/utils.hpp"

#include <sstream>
#include <cctype>
#include <algorithm>
#include <vector>
#include <exception>
#include <iostream>

namespace http
{

static bool is_valid_url_byte(unsigned char c)
{
	return c >= 0x20 && c <= 0x7E;
}

std::string URL::get_extension() const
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

std::pair<URL, URL::ParsingResult> URL::create_from_raw_target(const std::string& src)
{
	URL url;

	url.path = "/";
	ft::string_view s(src);

	if (s.find('#') != ft::string_view::npos)
		return std::make_pair(url, URL::BAD_SYNTAX);

	ft::string_view::const_iterator start = s.begin();
	ft::string_view::const_iterator path_start = start;

	ft::string_view protocol = s.substr(0, 4);
	if (protocol == "http" || protocol == "HTTP")
	{
		ft::string_view::const_iterator it = start + 4;
		if (it != s.end() && *it == 's')
			++it;
		if (s.end() - it < 3 || s.substr(it - start, 3) != "://")
			return std::make_pair(url, URL::BAD_SYNTAX);
		it += 3;

		if (!std::isalnum(*it))
			return std::make_pair(url, URL::BAD_SYNTAX);

		ft::string_view::const_iterator auth_end = std::find(it, s.end(), '/');
		if (auth_end == s.end())
			auth_end = std::find(it, s.end(), '?');

		url.host = s.substr(it - start, auth_end - it).str();
		path_start = auth_end;
		if (s.end() == auth_end)
			return std::make_pair(url, URL::OK);
	}
	else if (s.empty() || s[0] != '/')
		return std::make_pair(url, URL::BAD_SYNTAX);

	ft::string_view::const_iterator path_end = std::find(path_start, s.end(), '?');

	if (path_end != s.end())
		url.query = s.substr(path_end - start + 1, s.end() - path_end - 1).str();

	std::string raw_path = s.substr(path_start - start, path_end - path_start).str();
	if (raw_path.empty())
		raw_path = "/";

	std::pair<std::string, bool> decoded = URL::decode(raw_path);
	if (!decoded.second)
		return std::make_pair(url, URL::BAD_SYNTAX);

	std::pair<std::string, bool> normalized = URL::normalize(decoded.first);
	if (!normalized.second)
		return std::make_pair(url, URL::OUTSIDE_ROOT);

	url.path = normalized.first;

	return std::make_pair(url, URL::OK);
}

std::string URL::encode(const std::string& s)
{
	static const char hex_base[] = "0123456789ABCDEF";

	std::string res;
	res.reserve(s.length() * 3);

	char	buf[4] = {0};
	unsigned char c;

	for (std::string::const_iterator it = s.begin(); it != s.end(); ++it)
	{
		c = *it;
		if (std::isalnum(c) || c == '-' || c == '_'
			|| c == '.' || c == '~') {
			buf[0] = c;
			buf[1] = '\0';
		} else {
			buf[0] = '%';
			buf[1] = hex_base[c >> 4];
			buf[2] = hex_base[c & 0x0F];
		}
		res += buf;
	}
	return res;
}

std::pair<std::string, bool> URL::decode(const std::string& s)
{
	std::string res;
	res.reserve(s.length());

	int percent_code;
	int tmp;
	unsigned char c;

	for (std::string::const_iterator it = s.begin(); it != s.end(); ++it)
	{
		c = *it;
		if (std::isspace(c))
			return std::make_pair("", false);
		if (c == '%')
		{
			if (++it == s.end())
				return std::make_pair("", false);
			tmp = ft::hex_to_val(*it);
			if (tmp == -1)
				return std::make_pair("", false);
			percent_code = tmp << 4;
			if (++it == s.end())
				return std::make_pair("", false);
			tmp = ft::hex_to_val(*it);
			if (tmp == -1)
				return std::make_pair("", false);
			percent_code |= tmp;

			c = static_cast<unsigned char>(percent_code);
		}
		else if (!is_valid_url_byte(c))
			return std::make_pair("", false);
		if (c == 0 || c == '\r' || c == '\n')
			return std::make_pair("", false);
		res += c;
	}
	return std::make_pair(res, true);
}

std::pair<std::string, bool> URL::normalize(const std::string& s)
{
	if (s.find("..") == std::string::npos)
		return std::make_pair(s, true);

	std::vector<std::string> segments;

	{
		std::size_t pos = 0;
		std::size_t end = 0;

		while (true)
		{
			if (s[pos] == '/')
				pos++;
			end = s.find("/", pos);
			if (pos != end) 
				segments.push_back(s.substr(pos, end - pos));
			if (end == std::string::npos)
				break;
			pos = end;
		}

	}

	{
		std::vector<std::string>::iterator it = segments.begin();
		while (it != segments.end())
		{
			if (*it == "." || *it == "")
				it = segments.erase(it);
			else
				++it;
		}
	}

	if (segments.empty())
		return std::make_pair("/", true);

	{
		std::vector<std::string>::iterator it = segments.begin();
		while (it != segments.end())
		{
			if (*it == "..")
			{
				if (it == segments.begin())
					return std::make_pair("", false);
				it = segments.erase(it);
				if (it == segments.begin())
					return std::make_pair("", false);
				--it;
				it = segments.erase(it);
			}
			else
				++it;
		}
	}

	if (segments.empty())
		return std::make_pair("/", true);

	std::string res;
	res.reserve(s.length());

	for (std::vector<std::string>::iterator it = segments.begin(); it != segments.end(); ++it)
		res += "/" + *it;
	if (*s.rbegin() == '/')
		res += "/";

	return std::make_pair(res, true);
}

std::ostream& operator<<(std::ostream& out, const URL& url)
{
	std::stringstream ss;

	ss << url.host << url.path;
	if (!url.query.empty())
		ss << "?" << url.query;
	return out << ss.str();
}

}
