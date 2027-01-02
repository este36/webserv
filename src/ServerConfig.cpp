#include "ServerConfig.hpp"

static bool route_matches(const std::string& path, const std::string& route)
{
	if (route.empty())
		return false;
	if (route == "/")
		return !path.empty() && path[0] == '/';
	if (path.compare(0, route.length(), route) != 0)
		return false;
	return path.length() == route.length()
		|| route[route.length() - 1] == '/'
		|| path[route.length()] == '/';
}

ServerConfig::ServerConfig() :
	port(0),
	client_max_body_size(1048576)		//comment: c'est 1Mb par defaut
{}

ServerConfig::~ServerConfig()
{}

const LocationConfig *ServerConfig::find_location(const std::string& uri_path) const
{
	const LocationConfig *match = NULL;
	for (std::vector<LocationConfig>::const_iterator it = location.begin();
		it != location.end(); ++it)
	{
		if (route_matches(uri_path, it->path)
			&& (match == NULL || it->path.length() > match->path.length()))
			match = &*it;
	}
	return match;
}

std::ostream& operator<<(std::ostream& out, const ServerConfig& server_config)
{
	out << "{"
		<< "\"port\": " << server_config.port << ","
		<< "\"client_max_body_size\":" << server_config.client_max_body_size << ","
		<< "\"server_name\":\"" << server_config.server_name << "\","
		<< "\"location\":[";

	for (std::vector<LocationConfig>::const_iterator it = server_config.location.begin();
			it != server_config.location.end(); ++it)
	{
		std::vector<LocationConfig>::const_iterator next = it + 1;
		out << *it;
		if (next != server_config.location.end())
			out << ",";
	}
	out << "],"

		<< "\"error_pages\":[";

	for (std::map<int, std::string>::const_iterator it = server_config.error_pages.begin();
			it != server_config.error_pages.end(); ++it)
	{
		std::map<int, std::string>::const_iterator next = it;
		out << "["<< it->first << "," << "\""<< it->second << "\"]";
		if (next != server_config.error_pages.end())
			out << ",";
	}
	out << "]}";
	return out;
}
