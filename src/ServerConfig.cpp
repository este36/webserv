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
