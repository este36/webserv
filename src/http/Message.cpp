#include "http/MessageHead.hpp"
#include "ft/utils.hpp"

namespace http
{

MessageHead::MessageHead() :
	version_major(1),
	version_minor(1),
	headers()
{}

Headers::iterator find_first_header(MessageHead& head, std::string key)
{
	key = ft::to_lower(key);

	for (Headers::iterator it = head.headers.begin(); it != head.headers.end(); ++it)
	{
		if (key == ft::to_lower(it->first))
			return it;
	}
	return head.headers.end();
}

std::vector<Headers::iterator> find_headers(MessageHead& head, std::string key)
{
	std::vector<Headers::iterator> res;
	key = ft::to_lower(key);

	for (Headers::iterator it = head.headers.begin(); it != head.headers.end(); ++it)
	{
		if (key == ft::to_lower(it->first))
			res.push_back(it);
	}
	return res;
}

bool check_header(const MessageHead& head, std::string key, std::string value)
{
	key = ft::to_lower(key);
	value = ft::to_lower(value);

	for (Headers::const_iterator it = head.headers.begin(); it != head.headers.end(); ++it)
	{
		if (key == ft::to_lower(it->first)
			&& value == ft::to_lower(it->second))
			return true;
	}
	return false;
}

void serialize_headers(std::ostream& out, const MessageHead& head)
{
	for (Headers::const_iterator it = head.headers.begin(); it != head.headers.end(); ++it)
		out << it->first << ": " << it->second << CRLF;
}

void serialize_version(std::ostream& out, const MessageHead& head)
{
	out << "HTTP/" << head.version_major << "." << head.version_minor;
}

}
