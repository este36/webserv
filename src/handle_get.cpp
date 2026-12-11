#include "RequestParser.hpp"
#include "RequestHandler.hpp"
#include "http/PlainBody.hpp"
#include "http/FileBody.hpp"
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sstream>

static bool create_directory_structure(std::ostringstream& body, const std::string& target)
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
"  <h1>Directory structure for /" << target << "</h1>\r\n"
"  <ul>\r\n";

	DIR *dirp = opendir(target.c_str());
	if (!dirp)
		return false;

	struct dirent *dp;

	while ((dp = readdir(dirp)) != NULL)
	{
		struct stat statbuf;
		std::memset(&statbuf, 0, sizeof(statbuf));

		if (stat(dp->d_name, &statbuf) == -1)
			continue;

		if (~(statbuf.st_mode & S_IRUSR))
			continue;

		body <<
"    <li>\r\n"
"      <a href=\"" << "/" << target << "/" << dp->d_name << "\">\r\n"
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
	const std::string target = request.head.uri.path.substr(1); // remove '/' at the beginning

	(void)server_config;

	// check if the target exists
	if (access(target.c_str(), F_OK) == -1)
	{
		response.head().status_code = 404;
		return NULL;
	}

	// check if the target is readable
	if (access(target.c_str(), R_OK) == -1)
	{
		response.head().status_code = 403;
		return NULL;
	}

	struct stat statbuf;
	std::memset(&statbuf, 0, sizeof(statbuf));

	if (stat(target.c_str(), &statbuf) == -1)
	{
		response.head().status_code = 500;
		return NULL;
	}

	if (statbuf.st_mode & S_IFDIR)
	{
		// TODO: check if auto_index is on
		std::ostringstream body;

		if (!create_directory_structure(body, target))
		{
			response.head().status_code = 500;
			return NULL;
		}

		response.head().status_code = 200;
		response.set_body(new http::PlainBody(body.str()));

		return NULL;
	}
	else if (statbuf.st_mode & S_IFREG)
	{
		response.head().status_code = 200;
		response.set_body(new http::FileBody(target));
		return NULL;
	}

	response.head().status_code = 403;
	return NULL;
}
