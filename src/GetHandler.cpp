#include "RequestParser.hpp"
#include "RequestHandler.hpp"
#include "http/PlainBody.hpp"
#include "http/FileBody.hpp"
#include "ft/string_view.hpp"
#include "ft/utils.hpp"
#include "ft/StringBuilder.hpp"
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <cstring>
#include <sstream>
#include <iostream>
#include "LocationConfig.hpp"

static bool create_directory_structure(std::ostringstream& body, const std::string& full_path, const std::string& target)
{
	body <<
"<!DOCTYPE html>\r\n"
"<html lang=\"en\">\r\n"
"<head>\r\n"
"  <meta charset=\"utf-8\">\r\n"
"  <meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\r\n"
"  <style>\r\n"
"    * {\r\n"
"        margin: 0;\r\n"
"        padding: 0;\r\n"
"        box-sizing: border-box;\r\n"
"    }\r\n"
"    :root {\r\n"
"        color-scheme: light dark;\r\n"
"    }\r\n"
"    body {\r\n"
"        padding: 1rem;\r\n"
"        font-family: Arial, sans-serif;\r\n"
"        line-height: 1.5;\r\n"
"    	width: 100vw;\r\n"
"    	height: 100vh;\r\n"
"    }\r\n"
"    h1 {\r\n"
"    	width: 100%;\r\n"
"    	height: 5rem;\r\n"
"    	padding: .5rem;\r\n"
"    }\r\n"
"    hr {\r\n"
"    	margin: 10px 0px;\r\n"
"    }\r\n"
"    li {\r\n"
"    	width: 100%;\r\n"
"    	margin-left: 1rem;\r\n"
"    }\r\n"
"  </style>\r\n"
"  <title>Directory listing for " << http::escape_unsafe_data(target) << "</title>\r\n"
"</head>\r\n"
"<body>\r\n"
"  <h1>Directory listing for " << http::escape_unsafe_data(target) << "</h1>\r\n"
"  <hr>\r\n"
"  <ul>\r\n";

	DIR *dirp = opendir(full_path.c_str());
	if (!dirp)
		return false;

	struct dirent *dp;

	while ((dp = readdir(dirp)) != NULL)
	{
		struct stat statbuf;
		std::memset(&statbuf, 0, sizeof(statbuf));

		if (std::strcmp(dp->d_name, ".") == 0 || std::strcmp(dp->d_name, "..") == 0)
			continue;

		std::string path = ft::append_path(full_path, dp->d_name);

		if (stat(path.c_str(), &statbuf) == -1)
			continue;

		if (access(path.c_str(), R_OK) == -1)
		 	continue;

		std::string raw_link = ft::append_path(target, const_cast<char *>(dp->d_name));
		std::string safe_link =  http::escape_unsafe_data(raw_link);

		body <<
"    <li><a href=\"" << safe_link << "\">"
		<< http::escape_unsafe_data(dp->d_name) << (statbuf.st_mode & S_IFDIR ? "/" : "") << "</a></li>\r\n";
	}

	body <<
"  </ul>\r\n"
"  <hr>\r\n"
"</body>\r\n"
"</html>\r\n";

	closedir(dirp);
	return true;
}

net::PollTask	*handle_get(
					const LocationConfig& location,
					const http::Request& request,
					http::Response& response)
{
	std::string target;

	if (!RequestHandler::build_target(location, request, target))
	{
		response.head().status_code = 500;
		return NULL;
	}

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
		std::cerr << "Server Error: file " << target << "should be accessible" << std::endl;
		return NULL;
	}

	if (statbuf.st_mode & S_IFREG)
	{
		try {
			response.set_body(new http::FileBody(target));
		}
		catch (std::exception&) {

			response.reset();
			response.head().status_code = 500;

			std::cerr << "Server Error: file " << target << "should be accessible" << std::endl;
			return NULL;
		}

		response.head().status_code = 200;
		return NULL;
	}

	// to traverse a directory we need execution permission on that directory
	if (statbuf.st_mode & S_IFDIR && access(target.c_str(), X_OK) == -1)
	{
		response.head().status_code = 403;
		return NULL;
	}

	// if the target is a directory and the index file is configured, then append index file
	// and check if the index file exists and just send it
	if (statbuf.st_mode & S_IFDIR && !location.index.empty())
	{
		std::string index_path = ft::append_path(target, location.index);
		struct stat index_statbuf;

		std::memset(&index_statbuf, 0, sizeof(index_statbuf));

		if (access(index_path.c_str(), F_OK) != -1
			&& access(index_path.c_str(), R_OK) != -1
			&& stat(index_path.c_str(), &index_statbuf) != -1
			&& index_statbuf.st_mode & S_IFREG)
		{
			try {
				response.set_body(new http::FileBody(index_path));
			}
			catch (std::exception&) {

				response.reset();
				response.head().status_code = 500;

				std::cerr << "Server Error: file " << index_path << "should be accessible" << std::endl;
				return NULL;
			}

			response.head().status_code = 200;
			return NULL;
		}
	}

	if (statbuf.st_mode & S_IFDIR && location.auto_index)
	{
		std::ostringstream body;

		if (!create_directory_structure(body, target, request.head.uri.path))
		{
			response.head().status_code = 500;

			std::cerr << "Server Error: unable to create directory listing at " << target << std::endl;
			return NULL;
		}

		response.set_body(new http::PlainBody(body.str(), "text/html"));
		response.head().status_code = 200;
		return NULL;
	}

	response.head().status_code = 403;
	return NULL;
}
