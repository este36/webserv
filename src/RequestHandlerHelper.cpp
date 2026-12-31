#include "RequestHandler.hpp"

bool RequestHandler::build_target(
	const LocationConfig& location,
	const http::Request& request,
	std::string& target)
{
	const std::string& uri_path = request.head.uri.path;
	const std::string& location_path = location.path;

	if (location.root.empty() || uri_path.empty() || uri_path[0] != '/')
		return false;

	std::string relative_path;
	if (location_path.empty() || location_path == "/")
		relative_path = uri_path.substr(1);
	else
	{
		if (uri_path.compare(0, location_path.size(), location_path) != 0)
			return false;
		if (uri_path.size() > location_path.size()
			&& uri_path[location_path.size()] != '/'
			&& location_path[location_path.size() - 1] != '/')
			return false;

		relative_path = uri_path.substr(location_path.size());
		if (!relative_path.empty() && relative_path[0] == '/')
			relative_path.erase(0, 1);
	}

	target = location.root;
	if (!target.empty() && target[target.size() - 1] != '/'
		&& !relative_path.empty())
		target += '/';
	target += relative_path;
	return true;
}
