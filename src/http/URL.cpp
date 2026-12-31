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

ft::unordered_map<std::string, std::string> URL::mime_types;

void URL::init_mime_types()
{
	// extracted from https://developer.mozilla.org/en-US/docs/Web/HTTP/Guides/MIME_types/Common_types
	URL::mime_types[".aac"] = "audio/aac";
	URL::mime_types[".abw"] = "application/x-abiword";
	URL::mime_types[".apng"] = "image/apng";
	URL::mime_types[".arc"] = "application/x-freearc";
	URL::mime_types[".avif"] = "image/avif";
	URL::mime_types[".avi"] = "video/x-msvideo";
	URL::mime_types[".azw"] = "application/vnd.amazon.ebook";
	URL::mime_types[".bin"] = "application/octet-stream";
	URL::mime_types[".bmp"] = "image/bmp";
	URL::mime_types[".bz"] = "application/x-bzip";
	URL::mime_types[".bz2"] = "application/x-bzip2";
	URL::mime_types[".cda"] = "application/x-cdf";
	URL::mime_types[".csh"] = "application/x-csh";
	URL::mime_types[".css"] = "text/css";
	URL::mime_types[".csv"] = "text/csv";
	URL::mime_types[".doc"] = "application/msword";
	URL::mime_types[".docx"] = "application/vnd.openxmlformats-officedocument.wordprocessingml.document";
	URL::mime_types[".eot"] = "application/vnd.ms-fontobject";
	URL::mime_types[".epub"] = "application/epub+zip";
	URL::mime_types[".gz"] = "application/gzip";
	URL::mime_types[".gif"] = "image/gif";
	URL::mime_types[".htm"] = "text/html";
	URL::mime_types[".html"] = "text/html";
	URL::mime_types[".ico"] = "image/vnd.microsoft.icon";
	URL::mime_types[".ics"] = "text/calendar";
	URL::mime_types[".jar"] = "application/java-archive";
	URL::mime_types[".jpeg"] = "image/jpeg";
	URL::mime_types[".js"] = "text/javascript";
	URL::mime_types[".json"] = "application/json";
	URL::mime_types[".jsonld"] = "application/ld+json";
	URL::mime_types[".md"] = "text/markdown";
	URL::mime_types[".mid"] = "audio/midi";
	URL::mime_types[".mjs"] = "text/javascript";
	URL::mime_types[".m4a"] = "audio/mp4";
	URL::mime_types[".mp3"] = "audio/mpeg";
	URL::mime_types[".mp4"] = "video/mp4";
	URL::mime_types[".mpeg"] = "video/mpeg";
	URL::mime_types[".mpkg"] = "application/vnd.apple.installer+xml";
	URL::mime_types[".odp"] = "application/vnd.oasis.opendocument.presentation";
	URL::mime_types[".ods"] = "application/vnd.oasis.opendocument.spreadsheet";
	URL::mime_types[".odt"] = "application/vnd.oasis.opendocument.text";
	URL::mime_types[".oga"] = "audio/ogg";
	URL::mime_types[".ogv"] = "video/ogg";
	URL::mime_types[".ogx"] = "application/ogg";
	URL::mime_types[".opus"] = "audio/ogg";
	URL::mime_types[".otf"] = "font/otf";
	URL::mime_types[".png"] = "image/png";
	URL::mime_types[".pdf"] = "application/pdf";
	URL::mime_types[".php"] = "application/x-httpd-php";
	URL::mime_types[".ppt"] = "application/vnd.ms-powerpoint";
	URL::mime_types[".pptx"] = "application/vnd.openxmlformats-officedocument.presentationml.presentation";
	URL::mime_types[".rar"] = "application/vnd.rar";
	URL::mime_types[".rtf"] = "application/rtf";
	URL::mime_types[".sh"] = "application/x-sh";
	URL::mime_types[".svg"] = "image/svg+xml";
	URL::mime_types[".tar"] = "application/x-tar";
	URL::mime_types[".tif"] = "image/tiff";
	URL::mime_types[".ts"] = "video/mp2t";
	URL::mime_types[".ttf"] = "font/ttf";
	URL::mime_types[".txt"] = "text/plain";
	URL::mime_types[".vsd"] = "application/vnd.visio";
	URL::mime_types[".wasm"] = "application/wasm";
	URL::mime_types[".wav"] = "audio/wav";
	URL::mime_types[".weba"] = "audio/webm";
	URL::mime_types[".webm"] = "video/webm";
	URL::mime_types[".webmanifest"] = "application/manifest+json";
	URL::mime_types[".webp"] = "image/webp";
	URL::mime_types[".woff"] = "font/woff";
	URL::mime_types[".woff2"] = "font/woff2";
	URL::mime_types[".xhtml"] = "application/xhtml+xml";
	URL::mime_types[".xls"] = "application/vnd.ms-excel";
	URL::mime_types[".xlsx"] = "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet";
	URL::mime_types[".xml"] = "application/xml";
	URL::mime_types[".xul"] = "application/vnd.mozilla.xul+xml";
	URL::mime_types[".zip"] = "application/zip";
	URL::mime_types[".3gp"] = "video/3gpp";
	URL::mime_types[".3g2"] = "video/3gpp2";
	URL::mime_types[".7z"] = "application/x-7z-compressed";
}

static bool is_valid_url_byte(unsigned char c)
{
	return c >= 0x20 && c <= 0x7E;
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
