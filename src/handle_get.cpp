#include "RequestParser.hpp"
#include "RequestHandler.hpp"
#include "http/PlainBody.hpp"
#include "http/FileBody.hpp"
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <cstring>
#include <sstream>
#include <iostream>
#include "LocationConfig.hpp"

//TODO: TEMPORARY: WE NEED a ServerConfig::find_location instead
static const LocationConfig *find_location(const ServerConfig &serverConfig, const std::string &uri_path)
{
	const LocationConfig *match = NULL;
	size_t longest_match = 0;

	for (size_t i = 0; i < serverConfig.location.size(); ++i)
	{
		const LocationConfig &current_loc = serverConfig.location[i];
		const std::string &loc_path = current_loc.path;

 		//comment: Si l'un des deux est vide, on ne peut pas faire de correspondance
		if (loc_path.empty() || uri_path.empty())
			continue;
 		//comment: Si l'URI est plus courte que le chemin de la location, on ne peut pas faire de correspondance
		if (uri_path.length() < loc_path.length())
			continue;

		//comment: Si l'URI ne commence pas par le chemin de la location, on ne peut pas faire de correspondance
		if (uri_path.compare(0, loc_path.length(), loc_path) != 0)
			continue;

		const bool path_boundary =						//comment: Vérifie si la correspondance est sur une frontière de chemin (ex: /cgi-bin/ vs /cgi-bin/script.py)
			uri_path.length() == loc_path.length()
			|| loc_path[loc_path.length() - 1] == '/'
			|| uri_path[loc_path.length()] == '/';

		if (path_boundary && loc_path.length() > longest_match)
		{
			match = &current_loc;
			longest_match = loc_path.length();
		}
	}

	return match;
}



static bool create_directory_structure(std::ostringstream& body, const std::string& full_path, const std::string& target)
{
	body <<
"<!DOCTYPE html>\r\n"
"<html lang=\"fr\">\r\n"
"<head>\r\n"
"  <meta charset=\"utf-8\">\r\n"
"  <meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\r\n"
"  <title>" << target << "</title>\r\n"
"</head>\r\n"
"<body>\r\n"
"  <h1>Directory structure for " << target << "</h1>\r\n"
"  <ul>\r\n";

	DIR *dirp = opendir(full_path.c_str());
	if (!dirp)
		return false;

	struct dirent *dp;

	while ((dp = readdir(dirp)) != NULL)
	{
		struct stat statbuf;
		std::memset(&statbuf, 0, sizeof(statbuf));

		std::string path = full_path + "/" + dp->d_name;

		if (stat(path.c_str(), &statbuf) == -1)
			continue;

		if (!(statbuf.st_mode & S_IRUSR))
		 	continue;

		body <<
"    <li>\r\n"
"      <a href=\"" << target << "/" << dp->d_name << "\">\r\n"
"        " << dp->d_name << (statbuf.st_mode & S_IFDIR ? "/" : "") << "\r\n"
"      </a>\r\n"
"    </li>\r\n";
	}

	body <<
"  </ul>\r\n"
"</body>\r\n"
"</html>\r\n";
	return true;
}

net::PollTask	*handle_get(
					const ServerConfig& server_config,
					const http::Request& request,
					http::Response& response)
{
	const LocationConfig *location = find_location(server_config, request.head.uri.path);
	if (location == NULL)
	{
		response.head().status_code = 404;
		return NULL;
	}

	std::string full_path = location->root + request.head.uri.path;

	if (request.head.uri.path == "/" && !location->index.empty())
		full_path += location->index;

	// check if the target exists
	if (access(full_path.c_str(), F_OK) == -1)
	{
		response.head().status_code = 404;
		return NULL;
	}

	// check if the target is readable
	if (access(full_path.c_str(), R_OK) == -1)
	{
		response.head().status_code = 403;
		return NULL;
	}

	struct stat statbuf;
	std::memset(&statbuf, 0, sizeof(statbuf));

	if (stat(full_path.c_str(), &statbuf) == -1)
	{
		response.head().status_code = 500;
		return NULL;
	}

	if (statbuf.st_mode & S_IFREG)
	{
		response.head().status_code = 200;
		response.set_body(new http::FileBody(full_path));
		return NULL;
	}

	if (statbuf.st_mode & S_IFDIR && location->auto_index)
	{
		std::ostringstream body;

		if (!create_directory_structure(body, full_path, request.head.uri.path))
		{
			response.head().status_code = 500;
			return NULL;
		}

		response.head().status_code = 200;
		response.set_body(new http::PlainBody(body.str()));

		return NULL;
	}

	response.head().status_code = 403;
	return NULL;
}
