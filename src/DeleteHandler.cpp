#include "RequestHandler.hpp"

#include <cerrno>
#include <cstdio>
#include <sys/stat.h>

static bool build_delete_target(
	const LocationConfig& location,
	const http::Request& request,
	std::string& target)
{
	const std::string& uri_path = request.head.uri.path;
	if (location.root.empty() || uri_path.empty() || uri_path[0] != '/')
		return false;

	target = location.root;
	if (target[target.length() - 1] == '/')
		target += uri_path.substr(1);
	else
		target += uri_path;
	return true;
}

static int validate_delete_target(const std::string& target)
{
	struct stat info;
	if (stat(target.c_str(), &info) < 0)
	{
		const int error = errno;
		if (error == ENOENT || error == ENOTDIR)
			return 404;
		if (error == EACCES || error == EPERM || error == EROFS)
			return 403;
		return 500;
	}

	if (S_ISDIR(info.st_mode))
		return 409;

	if (std::remove(target.c_str()) == 0)
		return 204;

	const int error = errno;
	if (error == ENOENT || error == ENOTDIR)
		return 404;
	if (error == EACCES || error == EPERM || error == EROFS)
		return 403;
	if (error == EISDIR || error == ENOTEMPTY || error == EEXIST)
		return 409;
	return 500;
}

net::PollTask *handle_delete(
	const LocationConfig& location,
	const http::Request& request,
	http::Response& response)
{
	std::string target;
	if (!build_delete_target(location, request, target))
	{
		response.head().status_code = 500;
		return NULL;
	}

	response.head().status_code = validate_delete_target(target);
	return NULL;
}
